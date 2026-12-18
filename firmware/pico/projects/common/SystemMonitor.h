//
//  Created by Jay Coggin on 9/26/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "electrosleuth/utility/Timer.h"
#include "elog/elog.h"
#include "crp_platform.h"

#include "pico/stdlib.h"
#include "hardware/watchdog.h"
#include "hardware/pwm.h"
#include "hardware/pio.h"

#include "FreeRTOSConfig.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <memory>
#include <functional>

class SystemMonitor;

static SystemMonitor* _sPrivSystemMonitor = nullptr;

class SystemMonitor
{
public:

    static constexpr uint8_t kMaxNumClocks = 3;

    // our time window we'll gate on, in ms
    static constexpr uint32_t kGateTimeMS = 2;

    enum class ClockType : uint8_t {
        mclk,
        bclk,
        lrclk
    };

    struct ClockInfo {
        uint32_t nominalRate;
        int8_t pin;

        // pointer to a function that returns a nominal rate for a given frequency
        uint32_t (*getNominalRate)(uint32_t measuredFreq, uint8_t pctErrorAllowed);
    };

    struct Config {
        uint8_t numClocks;
        ClockInfo clocks[kMaxNumClocks];
        uint8_t pctErrorAllowed;
        uint32_t monitorPeriodMs;
        std::function<void(void)> onClocksAcquiredIRQ;
    };

    SystemMonitor(Config const& config)
        : mConfig(config)
    {
        _sPrivSystemMonitor = this;

        mEnableMask = 0;
        for (uint8_t i = 0; i < mConfig.numClocks; i++) {
            mPWMSlices[i] = freqCounterInit(mConfig.clocks[i].pin);
            mEnableMask |= (1 << mPWMSlices[i]);
        }

        mAlarmNum = hardware_alarm_claim_unused(true);
        hardware_alarm_set_callback(mAlarmNum, [](uint alarmNum) {

            switch (_sPrivSystemMonitor->mState) {
                case State::idle:
                    _sPrivSystemMonitor->mState = State::acquiring;
                    _sPrivSystemMonitor->enableCounters(true);
                    hardware_alarm_set_target(_sPrivSystemMonitor->mAlarmNum, delayed_by_ms(get_absolute_time(), kGateTimeMS));
                    break;
                case State::acquiring:
                {
                    _sPrivSystemMonitor->enableCounters(false);
                    _sPrivSystemMonitor->mState = State::idle;
                    _sPrivSystemMonitor->mConfig.onClocksAcquiredIRQ();
                    break;
                }
            }
        });

        mTimer = std::make_unique<es::Timer>(mConfig.monitorPeriodMs, true, [this]() {

            // check for fatal errors in the PIO state machines
            if (pio0->fdebug) {
                eloge("Fatal PIO0 FIFO error: {:08X}. Restarting...", pio0->fdebug);
                software_reset();
            }
            if (pio1->fdebug) {
                eloge("Fatal PIO1 FIFO error: {:08X}. Restarting...", pio1->fdebug);
                software_reset();
            }

            mState = State::idle;
            enableCounters(false);
            resetCounters();
            hardware_alarm_force_irq(mAlarmNum);
        });
        mTimer->start();
    }

    void processAcquiredClocks()
    {
        bool forceReset = false;

        for (uint8_t i = 0; i < mConfig.numClocks; i++) {
            // calculate the frequency for this clock
            uint32_t freq = getFrequencyFromCounter(pwm_get_counter(mPWMSlices[i]), kGateTimeMS);

            // find the nominal rate for this clock
            uint32_t nominalFreq = mConfig.clocks[i].getNominalRate(freq, mConfig.pctErrorAllowed);

            // if the nominal frequency isn't the same as the initial nominal frequency, flag to reset
            if (nominalFreq != mConfig.clocks[i].nominalRate) {
                printf("Clock %d frequency changed. Initial Nominal: %d, Now (nominal): %d, Now actual: %d. Restarting...\n\n\n",
                    i, mConfig.clocks[i].nominalRate, nominalFreq, freq);
                forceReset = true;
                break;
            }
        }

        if (forceReset) {

            // allow IO to flush before restarting so all printf's are seen - the actual stdio_flush() call doesn't seem to actually block until flushed
            sleep_ms(10);
            software_reset();
        }
    }

    static uint32_t getNominalMclkFrequency(uint32_t calculatedFreq, uint8_t pctErrorAllowed)
    {
        static const uint32_t kNominalMclkFreqs[] = {
            5644800,
            6144000,
            11289600,
            12288000,
            22579200,
            24576000
        };
        uint32_t nominal = 0;

        // iterate through the nominal rates and see if we're within our error bounds
        for (uint32_t i = 0; i < sizeof(kNominalMclkFreqs) / sizeof(kNominalMclkFreqs[0]); i++) {
            uint32_t error = (kNominalMclkFreqs[i] * pctErrorAllowed) / 100;
            if (calculatedFreq >= kNominalMclkFreqs[i] - error && calculatedFreq <= kNominalMclkFreqs[i] + error) {
                nominal = kNominalMclkFreqs[i];
                break;
            }
        }
        return nominal;
    }

    static uint32_t getNominalSampleRate(uint32_t calculatedFreq, uint8_t pctErrorAllowed)
    {
        static const uint32_t kNominalFreqs[] = {
            44100,
            48000,
            88200,
            96000
        };
        uint32_t nominal = 0;

        // iterate through the nominal rates and see if we're within our error bounds
        for (uint32_t i = 0; i < sizeof(kNominalFreqs) / sizeof(kNominalFreqs[0]); i++) {
            uint32_t error = (kNominalFreqs[i] * pctErrorAllowed) / 100;
            if (calculatedFreq >= kNominalFreqs[i] - error && calculatedFreq <= kNominalFreqs[i] + error) {
                nominal = kNominalFreqs[i];
                break;
            }
        }
        return nominal;
    }

    static uint32_t getNominalBclkRate(uint32_t calculatedFreq, uint8_t pctErrorAllowed)
    {
        static const uint32_t kNominalFreqs[] = {
            1411200,
            1536000,
            2822400,
            3072000,
            5644800,
            6144000,
            11289600,
            12288000,
            22579200,
            24576000,
        };
        uint32_t nominal = 0;

        // iterate through the nominal rates and see if we're within our error bounds
        for (uint32_t i = 0; i < sizeof(kNominalFreqs) / sizeof(kNominalFreqs[0]); i++) {
            uint32_t error = (kNominalFreqs[i] * pctErrorAllowed) / 100;
            if (calculatedFreq >= kNominalFreqs[i] - error && calculatedFreq <= kNominalFreqs[i] + error) {
                nominal = kNominalFreqs[i];
                break;
            }
        }
        return nominal;
    }

    static uint32_t getFrequencyFromCounter(uint counts, uint periodMS)
    {
        return (counts * 1000) / periodMS;
    }

    static void software_reset()
    {
        watchdog_enable(1, 1);
        while(1);
    }

private:

    uint freqCounterInit(int pin)
    {
        assert(pwm_gpio_to_channel(pin) == PWM_CHAN_B);
        uint slice = pwm_gpio_to_slice_num(pin);

        gpio_set_function(pin, GPIO_FUNC_PWM);
        pwm_config cfg = pwm_get_default_config();
        pwm_config_set_clkdiv_mode(&cfg, PWM_DIV_B_RISING);
        pwm_config_set_clkdiv(&cfg, 1);
        pwm_init(slice, &cfg, false);

        return slice;
    }

    void resetCounters()
    {
        for (uint8_t i = 0; i < mConfig.numClocks; i++) {
            pwm_set_counter(mPWMSlices[i], 0);
        }
    }
    void enableCounters(bool enabled)
    {
        pwm_set_mask_enabled(enabled ? mEnableMask : 0);
    }

    Config mConfig;
    std::unique_ptr<es::Timer> mTimer;
    uint32_t mEnableMask = 0;
    uint mPWMSlices[kMaxNumClocks];
    uint mAlarmNum;

    enum class State {
        idle,
        acquiring
    };
    State mState = State::idle;
};

class CentralConnectionMonitor;

// monitors for a TWAC host to connect by watching for the MCLK line to go low
class CentralConnectionMonitor
{
public:

    struct Config {
        int8_t mclkPin;
        std::function<void(void)> onConnectionDetectedIRQ;
    };

    CentralConnectionMonitor(Config const& config)
        : mConfig(config)
    {
        crp_gpio_input_conf_t mclkGPIOConf = {
            .pin = (uint8_t)mConfig.mclkPin,
            .pull = crp_gpio_pull_t::none,
            .edge = crp_gpio_trigger_edge_t::falling,
            .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
                if (!mIRQConnectDetectCalled) {
                    mIRQConnectDetectCalled = true;
                    mConfig.onConnectionDetectedIRQ();
                }
            }
        };
        crp_gpio_register_input(mclkGPIOConf);

        // do an initial read. It's probably still high, but if it's already low, call back the client
        if (!gpio_get(mConfig.mclkPin)) {
            mIRQConnectDetectCalled = true;
            mConfig.onConnectionDetectedIRQ();
        }
    }

private:

    Config const mConfig;
    bool mIRQConnectDetectCalled = false;
};