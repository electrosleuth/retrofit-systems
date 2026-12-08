//
//  Timer.h
//
//  Created by Jay Coggin on 1/17/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#if RPI_PICO_PLATFORM
#include "FreeRTOS.h"
#include "timers.h"
#else
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#endif

#include <functional>

namespace es
{

// Wrapper for a FreeRTOS Software-based timer. Firing resolution is only as accurate as our tick period (10 ms by default). If you need higher precision,
// use a high-precision hardware timer
class Timer
{
public:
    Timer(float periodSecs, bool repeat, std::function<void(void)> handler);
    Timer(uint32_t periodMS, bool repeat, std::function<void(void)> handler);

    ~Timer();

    // required to be called to start the timer. If called while already running, this resets the running time of the timer to 0
    void start();
    void stop();

    bool isActive();

    void setPeriodAndRestart(float periodSecs);

private:
    TimerHandle_t mTimer;
    std::function<void(void)> mHandler;
};

struct TimerTCConfig {
    uint32_t periodMS;
    bool repeat;
    void (*handler)(void);
};

template <typename Config>
class TimerTC
{
public:

    void init()
    {
        mTimer = xTimerCreate("CRTimer", pdMS_TO_TICKS(Config::periodMS), Config::repeat ? pdTRUE : pdFALSE, this, [](TimerHandle_t timer) {
            Config::handler();
        });
        assert(mTimer);
    }

    ~TimerTC()
    {
        xTimerDelete(mTimer, 0);
    }

    // required to be called to start the timer. If called while already running, this resets the running time of the timer to 0
    void start()
    {
        assert(xTimerStart(mTimer, 0) == pdPASS);
    }

    void stop()
    {
        assert(xTimerStop(mTimer, 0) == pdPASS);
    }

    bool isActive()
    {
        return xTimerIsTimerActive(mTimer) != pdFALSE;
    }

    void setPeriodAndRestart(float periodSecs)
    {
        xTimerChangePeriod(mTimer, pdMS_TO_TICKS((periodSecs * 1000.f)), 100);
    }

private:
    // void timerFired()
    // {
    //     HANDLER();
    // }

    TimerHandle_t mTimer;
};

template <uint32_t PERIOD_MS,
            bool REPEAT,
            void (*HANDLER)(void*)>
class TimerT
{
public:

    void init(void* userArg)
    {
        mTimer = xTimerCreate("CRTimer", pdMS_TO_TICKS(PERIOD_MS), REPEAT ? pdTRUE : pdFALSE, userArg, [](TimerHandle_t timer) {
            HANDLER(pvTimerGetTimerID(timer));
        });
        assert(mTimer);
    }

    ~TimerT()
    {
        xTimerDelete(mTimer, 0);
    }

    // required to be called to start the timer. If called while already running, this resets the running time of the timer to 0
    void start()
    {
        assert(xTimerStart(mTimer, 0) == pdPASS);
    }

    void stop()
    {
        if (!mTimer) return;
        assert(xTimerStop(mTimer, 0) == pdPASS);
    }

    bool isActive()
    {
        return mTimer && xTimerIsTimerActive(mTimer) != pdFALSE;
    }

    void setPeriodAndRestart(uint32_t period_ms)
    {
        xTimerChangePeriod(mTimer, pdMS_TO_TICKS(period_ms), 100);
    }

private:
    TimerHandle_t mTimer = nullptr;
};

}   // namespace electrosleuth