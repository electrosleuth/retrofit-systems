//
//  Created by Jay Coggin on 12/12/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "PIOSerialAudio.pio.h"
#include "electrosleuth/utility/CircularBuffer.h"

#include <stdio.h>
#include <vector>
#include <memory>

enum class MCLKFrequency {
    none,
    _6p144MHz,
    _12p288MHz,
    _24p576MHz,
    autoDetect,
};

static inline uint32_t mclkFrequenyToHz(MCLKFrequency freq)
{
    switch (freq) {
        case MCLKFrequency::_6p144MHz: return 6144000;
        case MCLKFrequency::_12p288MHz: return 12288000;
        case MCLKFrequency::_24p576MHz: return 24576000;
        default: assert(0); // must handle
    }
}

// PIO-based serial audio peripheral for the RP2040. Requires external DMA configuration to interface PIO FIFOs with DMA channels.
class PIOSerialAudio
{
public:

    enum class Format {
        i2s,
        tdm8,
    };

    struct Config {

        // only relevant if running in master mode
        MCLKFrequency mclkFrequency;
        PIO pio;
        bool masterMode;
        bool peripheralCompactMode;
        Format format;
        uint8_t inPinBase;
        uint8_t outDataPinBase;
        int8_t sideSetDebugPin;
        int8_t saiRunningFlagOutPin;
        uint8_t numRxChannels;
        uint8_t numTxChannels;
        uint8_t bitsPerSample;

        // applies in master mode only. If set to >= 0, BCLK and LRCLK/FSYNC will wait until this pin is high before starting
        int8_t clockGenGatePin = -1;
    };

    PIOSerialAudio(Config conf)
        : mConfig(conf)
        , mNumRxWordsPerFrame((mConfig.numRxChannels * conf.bitsPerSample) / 32)
        , mNumTxWordsPerFrame((mConfig.numTxChannels * conf.bitsPerSample) / 32)
    {
        // only supporting 16 or 32 bit samples for now - 24 means partial frames and other logic we can add later
        assert(conf.bitsPerSample == 16 || conf.bitsPerSample == 32);

        pio_gpio_init(mConfig.pio, BCLK_PIN);
        pio_gpio_init(mConfig.pio, LRCLK_PIN);

        switch (mConfig.mclkFrequency) {
            case MCLKFrequency::_6p144MHz:
                mClkRegenPhaseDelayMCLKCycles = 97;
                mMclkRisingEdgesPerBCLKTransition = 1;
                mMclkRisingEdgesPerLRCLKLowPhase = 64;
                mMclkRisingEdgesPerLRCLKHighPhase = 64;
                break;
            case MCLKFrequency::_12p288MHz:
                if (mConfig.format == Format::i2s) {
                    mClkRegenPhaseDelayMCLKCycles = 222;
                    mMclkRisingEdgesPerBCLKTransition = 2;
                    mMclkRisingEdgesPerLRCLKLowPhase = 128;
                    mMclkRisingEdgesPerLRCLKHighPhase = 128;
                }
                break;
            case MCLKFrequency::_24p576MHz:
                if (mConfig.format == Format::tdm8) {
                    mClkRegenPhaseDelayMCLKCycles = 1;  // min value is 1
                    mMclkRisingEdgesPerBCLKTransition = 1;
                    mMclkRisingEdgesPerLRCLKLowPhase = 510;
                    mMclkRisingEdgesPerLRCLKHighPhase = 2;
                }
                break;
            default: assert(0);
        }

        if (mConfig.masterMode) {
            loadCLKGenProgram();
            initBCLKRegenPIOSM();
            initLRCLKRegenPIOSM();
        }

        switch (mConfig.format) {
            case Format::i2s:
                initI2SPIO(mConfig.sideSetDebugPin);
                break;
            case Format::tdm8:
                initTDM8PIO(mConfig.sideSetDebugPin);
                break;
        }
    }

    // get the PIO state machine allocated to serial audio I/O. Needed to link up with DMA.
    uint getPIOSM() const { return mPIOSM; }

    void unpackRxDMAStream(uint32_t const* dmaRxBuffer, uint32_t** outAudioData, uint16_t numFrames)
    {
        if (mConfig.bitsPerSample == 32) {
            for (uint16_t f = 0; f < numFrames; f++) {
                for (uint16_t c = 0; c < mConfig.numRxChannels; c++) {
                    outAudioData[c][f] = dmaRxBuffer[f * mNumRxWordsPerFrame + c];
                }
            }
        }
    }

    void packTxDMAStream(uint32_t const* const* audioData, uint32_t* dmaTxBuffer, uint16_t numFrames)
    {
        if (mConfig.bitsPerSample == 32) {
            for (uint16_t f = 0; f < numFrames; f++) {
                for (uint16_t c = 0; c < mConfig.numTxChannels; c++) {
                    dmaTxBuffer[f * mNumTxWordsPerFrame + c] = audioData[c][f];
                }
            }
        }
    }

    void start()
    {
        // Set the state machine running
        pio_sm_set_enabled(mConfig.pio, mPIOSM, true);
    }

    void startClockGenSMs()
    {
        if (mConfig.masterMode) {
            // Set the state machine running
            rlogi("Starting SAI BCLK and LRCLK generator SMs");
            pio_enable_sm_mask_in_sync(mConfig.pio, (1 << mBCLKPIOSM) | (1 << mLRCLKPIOSM));
        }
    }

    void checkErrorFlags()
    {
        if (mConfig.pio->fdebug) {
            printf("#PSERR: %X\n", mConfig.pio->fdebug);
            mConfig.pio->fdebug = 0;
        }
    }

private:

    void initI2SPIO(int8_t sideSetDebugPin = -1)
    {
        pio_program_t const* pioProgram = nullptr;
        switch (mConfig.numRxChannels / 2) {
            case 1:
                switch (mConfig.numTxChannels / 2) {
                    case 0: pioProgram = &i2s_rx_single_program; break;
                    case 1:
                        if (!mConfig.peripheralCompactMode) {
                            pioProgram = mConfig.saiRunningFlagOutPin >= 0 ? &i2s_rx_tx_single_with_running_flag_program : &i2s_rx_tx_single_program;
                        } else {
                            pioProgram = &i2s_rx_tx_single_periph_compact_program;
                        }
                        break;
                    default: pioProgram = &i2s_rx_single_program;
                }
                break;
            case 2: pioProgram = &i2s_rx_dual_program; break;
            default: break;
        }

        // Our assembled program needs to be loaded into this PIO's instruction
        // memory. This SDK function will find a location (offset) in the
        // instruction memory where there is enough space for our program. We need
        // to remember this location!
        uint pioOffset = pio_add_program(mConfig.pio, pioProgram);

        // Find a free state machine on our chosen PIO (erroring if there are
        // none). Configure it to run our program, and start it, using the
        // helper function we included in our .pio file.
        mPIOSM = pio_claim_unused_sm(mConfig.pio, true);

        uint8_t numRxDataLanes = mConfig.numRxChannels / 2;
        uint8_t numTxDataLanes = mConfig.numTxChannels / 2;

        pio_sm_config pioConf;

        switch (numRxDataLanes) {
            case 1:
                switch (numTxDataLanes) {
                    case 0: pioConf = i2s_rx_single_program_get_default_config(pioOffset); break;
                    case 1:
                        if (!mConfig.peripheralCompactMode) {
                            pioConf = mConfig.saiRunningFlagOutPin >= 0 ?
                                i2s_rx_tx_single_with_running_flag_program_get_default_config(pioOffset)
                                : i2s_rx_tx_single_program_get_default_config(pioOffset);
                        } else {
                            pioConf = i2s_rx_tx_single_periph_compact_program_get_default_config(pioOffset);
                        }
                        break;
                }
                break;
            case 2:
                pioConf = i2s_rx_dual_program_get_default_config(pioOffset);
                break;
            default:
                break;
        }

        // Connect the data in/outs to this PIO block
        for (uint8_t i = 0; i < numRxDataLanes; i++) {
            pio_gpio_init(mConfig.pio, mConfig.inPinBase + i);
            gpio_disable_pulls(mConfig.inPinBase + i);
        }
        for (uint8_t i = 0; i < numTxDataLanes; i++) {
            pio_gpio_init(mConfig.pio, mConfig.outDataPinBase + i);
            gpio_disable_pulls(mConfig.outDataPinBase + i);
        }

        // set in/out pin references
        sm_config_set_in_pins(&pioConf, mConfig.inPinBase);
        sm_config_set_out_pins(&pioConf, mConfig.outDataPinBase, numTxDataLanes);

        if (mConfig.saiRunningFlagOutPin >= 0) {
            pio_gpio_init(mConfig.pio, mConfig.saiRunningFlagOutPin);
            sm_config_set_set_pins(&pioConf, mConfig.saiRunningFlagOutPin, 1);
            pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, mConfig.saiRunningFlagOutPin, 1, true);
        }

        if (sideSetDebugPin >= 0) {
            pio_gpio_init(mConfig.pio, sideSetDebugPin);
            sm_config_set_sideset(&pioConf, 2, true, false);
            sm_config_set_sideset_pins(&pioConf, sideSetDebugPin);
            pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, sideSetDebugPin, 1, true);
        }

        // setup output pin directions
        if (numTxDataLanes) {
            pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, mConfig.outDataPinBase, numTxDataLanes, true);
        }

        sm_config_set_in_shift(
            &pioConf,
            false, // Shift-to-right = false (i.e. shift to left)
            true,  // Autopush enabled
            32      // Autopush threshold = 32
        );

        sm_config_set_out_shift(
            &pioConf,
            false, // Shift-to-right = false (i.e. shift to left)
            true,  // Autopush enabled
            32      // Autopush threshold = 32
        );

        // run at full speed
        sm_config_set_clkdiv_int_frac(&pioConf, 1, 0);

        // Load our configuration, and jump to the start of the program
        pio_sm_init(mConfig.pio, mPIOSM, pioOffset, &pioConf);

        // send the number of bits to clock in/out per frame before triggering the IRQ
        if (mConfig.peripheralCompactMode) {
            pio_sm_put_blocking(mConfig.pio, mPIOSM, mConfig.bitsPerSample / 2 + 2 - 1);
        }
    }

    void initTDM8PIO(int8_t sideSetDebugPin = -1)
    {
        pio_program_t const* pioProgram = nullptr;

        uint8_t numRxDataLanes = mConfig.numRxChannels / 8;
        uint8_t numTxDataLanes = mConfig.numTxChannels / 8;

        switch (numRxDataLanes) {
            case 0:
                switch (numTxDataLanes) {
                    case 1:
                        pioProgram = &tdm8_tx_program;
                        break;
                    default:
                        assert(0);
                }
                break;
            case 1:
                switch (numTxDataLanes) {
                    case 1:
                        pioProgram = &tdm8_rx_tx_program;
                        break;
                    default:
                        assert(0);
                }
                break;
            default:
                assert(0);
        }

        uint pioOffset = pio_add_program(mConfig.pio, pioProgram);
        mPIOSM = pio_claim_unused_sm(mConfig.pio, true);

        pio_sm_config pioConf;

        switch (numRxDataLanes) {
            case 0:
                switch (numTxDataLanes) {
                    case 1:
                        pioConf = tdm8_tx_program_get_default_config(pioOffset);
                        break;
                }
                break;
            case 1:
                switch (numTxDataLanes) {
                    case 1:
                        pioConf = tdm8_rx_tx_program_get_default_config(pioOffset);
                        break;
                }
                break;
            default:
                assert(0);
        }

        // Connect the data in/outs to this PIO block
        for (uint8_t i = 0; i < numRxDataLanes; i++) {
            pio_gpio_init(mConfig.pio, mConfig.inPinBase + i);
            gpio_disable_pulls(mConfig.inPinBase + i);
        }
        for (uint8_t i = 0; i < numTxDataLanes; i++) {
            pio_gpio_init(mConfig.pio, mConfig.outDataPinBase + i);
            gpio_disable_pulls(mConfig.outDataPinBase + i);
        }

        // set in/out pin references
        sm_config_set_in_pins(&pioConf, mConfig.inPinBase);
        sm_config_set_out_pins(&pioConf, mConfig.outDataPinBase, numTxDataLanes);

        if (sideSetDebugPin >= 0) {
            pio_gpio_init(mConfig.pio, sideSetDebugPin);
            sm_config_set_sideset(&pioConf, 2, true, false);
            sm_config_set_sideset_pins(&pioConf, sideSetDebugPin);
            pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, sideSetDebugPin, 1, true);
        }

        // setup output pin directions
        if (numTxDataLanes) {
            pio_sm_set_consecutive_pindirs(mConfig.pio, mPIOSM, mConfig.outDataPinBase, numTxDataLanes, true);
        }

        sm_config_set_in_shift(
            &pioConf,
            false, // Shift-to-right = false (i.e. shift to left)
            true,  // Autopush enabled
            32      // Autopush threshold = 32
        );

        sm_config_set_out_shift(
            &pioConf,
            false, // Shift-to-right = false (i.e. shift to left)
            true,  // Autopush enabled
            32      // Autopush threshold = 32
        );

        // Load our configuration, and jump to the start of the program
        pio_sm_init(mConfig.pio, mPIOSM, pioOffset, &pioConf);
    }

    void loadCLKGenProgram()
    {
        pio_program_t const* program = nullptr;
        switch (mConfig.mclkFrequency) {
            case MCLKFrequency::_6p144MHz:
                program = &sai_clk_regen_6mhz_program;
                break;
            case MCLKFrequency::_12p288MHz:
                program = &sai_clk_regen_12mhz_program;
                break;
            case MCLKFrequency::_24p576MHz:
                program = mConfig.clockGenGatePin >= 0 ? &sai_clk_gen_24mhz_gated_program : &sai_clk_gen_24mhz_program;
                break;
        }
        mClkRegenProgramOffset = pio_add_program(mConfig.pio, program);
    }

    void initBCLKRegenPIOSM()
    {
        // Find a free state machine on our chosen PIO
        mBCLKPIOSM = pio_claim_unused_sm(mConfig.pio, true);

        pio_sm_config pioConf;
        switch (mConfig.mclkFrequency) {
            case MCLKFrequency::_6p144MHz:
                pioConf = sai_clk_regen_6mhz_program_get_default_config(mClkRegenProgramOffset);
                break;
            case MCLKFrequency::_12p288MHz:
                pioConf = sai_clk_regen_12mhz_program_get_default_config(mClkRegenProgramOffset);
                break;
            case MCLKFrequency::_24p576MHz:
                pioConf = mConfig.clockGenGatePin >= 0 ?
                    sai_clk_gen_24mhz_gated_program_get_default_config(mClkRegenProgramOffset) :
                    sai_clk_gen_24mhz_program_get_default_config(mClkRegenProgramOffset);
                break;
        }

        // set our BCLK_PIN pin as our optional sideset output pin
        sm_config_set_sideset(&pioConf, 2, true, false);
        sm_config_set_sideset_pins(&pioConf, BCLK_PIN);

        if (mConfig.clockGenGatePin >= 0) {
            sm_config_set_in_pins(&pioConf, mConfig.clockGenGatePin);
        }

        // autopull
        sm_config_set_out_shift(&pioConf, false, true,  32);

        // Load our configuration, and jump to the start of the program
        pio_sm_init(mConfig.pio, mBCLKPIOSM, mClkRegenProgramOffset, &pioConf);

        // set BCLK_PIN as output
        pio_sm_set_consecutive_pindirs(mConfig.pio, mBCLKPIOSM, BCLK_PIN, 1, true);

        // send an initial word to the SM with how many MCLK rising edges per BCLK transition while LOW (-1 for branching logic)
        pio_sm_put_blocking(mConfig.pio, mBCLKPIOSM, mMclkRisingEdgesPerBCLKTransition - 1);

        // send an initial word to the SM with how many MCLK rising edges per BCLK transition while HIGH (-1 for branching logic)
        pio_sm_put_blocking(mConfig.pio, mBCLKPIOSM, mMclkRisingEdgesPerBCLKTransition - 1);

        // send the number of initial MCLK pulses after the first FSYNC before the first rising edge
        pio_sm_put_blocking(mConfig.pio, mBCLKPIOSM, mClkRegenPhaseDelayMCLKCycles - 1);
    }

    void initLRCLKRegenPIOSM()
    {
        // Find a free state machine on our chosen PIO
        mLRCLKPIOSM = pio_claim_unused_sm(mConfig.pio, true);

        pio_sm_config pioConf;
        switch (mConfig.mclkFrequency) {
            case MCLKFrequency::_6p144MHz:
                pioConf = sai_clk_regen_6mhz_program_get_default_config(mClkRegenProgramOffset);
                break;
            case MCLKFrequency::_12p288MHz:
                pioConf = sai_clk_regen_12mhz_program_get_default_config(mClkRegenProgramOffset);
                break;
            case MCLKFrequency::_24p576MHz:
                pioConf = mConfig.clockGenGatePin >= 0 ?
                    sai_clk_gen_24mhz_gated_program_get_default_config(mClkRegenProgramOffset) :
                    sai_clk_gen_24mhz_program_get_default_config(mClkRegenProgramOffset);
                break;
        }

        // set our LRCLK_PIN pin as our optional sideset output pin
        sm_config_set_sideset(&pioConf, 2, true, false);
        sm_config_set_sideset_pins(&pioConf, LRCLK_PIN);

        if (mConfig.clockGenGatePin >= 0) {
            sm_config_set_in_pins(&pioConf, mConfig.clockGenGatePin);
        }

        // autopull
        sm_config_set_out_shift(&pioConf, false, true,  32);

        // Load our configuration, and jump to the start of the program
        pio_sm_init(mConfig.pio, mLRCLKPIOSM, mClkRegenProgramOffset, &pioConf);

        // set LRCLK_PIN as output
        pio_sm_set_consecutive_pindirs(mConfig.pio, mLRCLKPIOSM, LRCLK_PIN, 1, true);

        // send an initial word to the SM with how many MCLK rising edges per LRCLK transition while LOW (-1 for branching logic)
        pio_sm_put_blocking(mConfig.pio, mLRCLKPIOSM, mMclkRisingEdgesPerLRCLKLowPhase - 1);

        // send an initial word to the SM with how many MCLK rising edges per LRCLK transition while HIGH (-1 for branching logic)
        pio_sm_put_blocking(mConfig.pio, mLRCLKPIOSM, mMclkRisingEdgesPerLRCLKHighPhase - 1);

        // send the number of initial MCLK pulses after the first FSYNC before the first rising edge
        pio_sm_put_blocking(mConfig.pio, mLRCLKPIOSM, mClkRegenPhaseDelayMCLKCycles - 1);
    }

    Config const mConfig;
    uint16_t const mNumRxWordsPerFrame;
    uint16_t const mNumTxWordsPerFrame;
    uint mPIOSM;
    uint mBCLKPIOSM;
    uint mLRCLKPIOSM;
    uint mClkRegenProgramOffset;
    uint32_t mClkRegenPhaseDelayMCLKCycles;
    uint32_t mMclkRisingEdgesPerBCLKTransition;
    uint32_t mMclkRisingEdgesPerLRCLKHighPhase;
    uint32_t mMclkRisingEdgesPerLRCLKLowPhase;

};