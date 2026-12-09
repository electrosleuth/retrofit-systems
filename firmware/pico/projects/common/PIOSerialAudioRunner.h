//
//  Created by Jay Coggin on 10/10/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "PIOSerialAudio.h"
#include "SynchronousDMAEngine.h"
#include "electrosleuth/utility/CircularBuffer.h"

#include "pico/stdlib.h"
#include "hardware/pwm.h"

#include <stdio.h>
#include <vector>
#include <memory>
#include <functional>

class PIOSerialAudioRunner
{
public:

    struct Config {
        PIOSerialAudio::Config pioSAIConfig;

        uint16_t dmaBufferSizeFrames;

        int8_t mclkOuputPin = -1;

        std::function<void(uint32_t const* rawRxBuffer, uint32_t* rawTxBuffer)> onDMAComplete;
    };

    PIOSerialAudioRunner(Config conf)
        : mConfig(conf)
    {
        if (mConfig.mclkOuputPin >= 0) {
            setupMCLKGenOut(mConfig.mclkOuputPin);
        }

        mSAI = make_unique<PIOSerialAudio>(mConfig.pioSAIConfig);

        uint16_t const saiTxWordsPerFrame = mConfig.pioSAIConfig.numTxChannels / (32 / mConfig.pioSAIConfig.bitsPerSample);
        uint16_t const saiRxWordsPerFrame = mConfig.pioSAIConfig.numRxChannels / (32 / mConfig.pioSAIConfig.bitsPerSample);

        SynchronousDMAEngine::Config dmaConf = {
            .rearm_channel_client_id = mConfig.pioSAIConfig.numRxChannels ? PIOSAIDMA_IDX_RX : PIOSAIDMA_IDX_TX,
            .pio_rearm = nullptr,
            .pio_sm_rearm = 0,
            .irq_num = 0,
            .num_channels = 2,
            .period_size_frames = mConfig.dmaBufferSizeFrames,
            .enable_crc_channel = false,
            .rearm_loop_dbg_pin = -1,
            .channels = {
                {
                    // Rx DMA channel
                    .client_id = PIOSAIDMA_IDX_RX,
                    .pio = mConfig.pioSAIConfig.pio,
                    .pio_sm = mSAI->getPIOSM(),
                    .is_tx = false,
                    .words_per_frame = saiRxWordsPerFrame,
                    .requires_hot_swap = false
                },
                {
                    // Tx DMA channel
                    .client_id = PIOSAIDMA_IDX_TX,
                    .pio = mConfig.pioSAIConfig.pio,
                    .pio_sm = mSAI->getPIOSM(),
                    .is_tx = true,
                    .words_per_frame = saiTxWordsPerFrame,
                    .requires_hot_swap = false,
                    .num_tx_prefill_words = (uint8_t)MIN(saiTxWordsPerFrame, 3)
                },
            },
            .onPeriodCompletion = [this]() {

                // save all the just-completed buffers for the main loop to process
                mLatestDMASaiRxBuffer = mDMAEngine->getLastCompletedBuffer(PIOSAIDMA_IDX_RX);
                mLatestDMASaiTxBuffer = mDMAEngine->getLastCompletedBuffer(PIOSAIDMA_IDX_TX);
                mDMAPeriodCompleteCount++;
            }
        };
        
        mDMAEngine = std::make_unique<SynchronousDMAEngine>(dmaConf);

        // Prefill SAI Tx PIO FIFO and initialize DMA buffers
        std::vector<uint32_t> initialSaiTxFrame(saiTxWordsPerFrame, 0);
        mDMAEngine->writeInitialPrefillFrame(PIOSAIDMA_IDX_TX, initialSaiTxFrame.data());

        for (uint8_t b = 0; b < 2; b++) {
            uint32_t* saiTxBuffer = mDMAEngine->getBuffer(PIOSAIDMA_IDX_TX, b);
            uint32_t offset = 0;
            for (uint16_t f = 0; f < mConfig.dmaBufferSizeFrames; f++) {
                memcpy(saiTxBuffer + offset, initialSaiTxFrame.data(), saiTxWordsPerFrame * sizeof(uint32_t));
                offset += saiTxWordsPerFrame;
            }
        }

        mSAI->startClockGenSMs();

        // start DMA, which will still do nothing until PIOs get started
        mDMAEngine->start();
    }

    void start()
    {
        mSAI->start();
    }

    void process()
    {
        // check for PIO FIFO errors
        // if (mConfig.pioSAIConfig.pio->fdebug) {
        //     rlog::sendLogEvent(LogEventCode::pioFIFOError, 0, mConfig.pioSAIConfig.pio->fdebug);
        //     mConfig.pioSAIConfig.pio->fdebug = 0;
        // }

        // do nothing until a DMA period completes and incrementes in the IRQ
        if (mLastProcessedDMAPeriod == mDMAPeriodCompleteCount) {
            return;
        }
        mLastProcessedDMAPeriod = mDMAPeriodCompleteCount;

        // call out to the client with the latest buffers when it's time to process
        mConfig.onDMAComplete(mLatestDMASaiRxBuffer, mLatestDMASaiTxBuffer);

        mDMAEngine->postProcessPrefilledChannel(PIOSAIDMA_IDX_TX);

        // check if the DMA period count has incremented since we began, indicating we have missed our deadline
        if (mLastProcessedDMAPeriod != mDMAPeriodCompleteCount) {
            // deadline missed, TODO: something
        }
    }

private:

    void setupMCLKGenOut(uint gpio_num)
    {
        uint32_t pwm_freq = mclkFrequenyToHz(mConfig.pioSAIConfig.mclkFrequency);
        rlogi("Setting up PWM MCLK output on GPIO %d at frequency %u Hz", gpio_num, pwm_freq);

        // Set the specified GPIO as a PWM output
        gpio_set_function(gpio_num, GPIO_FUNC_PWM);

        // Find out which PWM slice is connected to the specified GPIO
        uint slice_num = pwm_gpio_to_slice_num(gpio_num);

        // Set the PWM frequency
        // The RP2040 PWM counter is driven by the system clock (typically 133 MHz)
        // Calculate the clock divisor required for our desired MCLK frequency
        uint32_t system_clock = clock_get_hz(clk_sys);
        uint16_t counter_res = 2; // number of bits til we wrap
        float divider = (float)system_clock / (pwm_freq * counter_res);

        // The divider must be a value between 1 and 256, inclusive
        if (divider < 1) { assert(0); }
        if (divider > 256) { assert(0); }

        // Configure the PWM slice with the calculated divider
        pwm_set_clkdiv(slice_num, divider);

        // Set the PWM counter wrap value to 1 less than the counter resolution
        pwm_set_wrap(slice_num, counter_res - 1);

        // Set the duty cycle to 50%
        pwm_set_gpio_level(gpio_num, counter_res / 2);

        // Enable the PWM output on the specified slice
        pwm_set_enabled(slice_num, true);
    }

    enum {
        PIOSAIDMA_IDX_TX,
        PIOSAIDMA_IDX_RX,
    };

    Config const mConfig;
    std::unique_ptr<PIOSerialAudio> mSAI;
    std::unique_ptr<SynchronousDMAEngine> mDMAEngine;

    // number of DMA periods that have completed since start
    uint64_t mDMAPeriodCompleteCount = 0;

    // the last DMA period that was processed
    uint64_t mLastProcessedDMAPeriod = 0;

    uint32_t const* mLatestDMASaiRxBuffer;
    uint32_t* mLatestDMASaiTxBuffer;
};