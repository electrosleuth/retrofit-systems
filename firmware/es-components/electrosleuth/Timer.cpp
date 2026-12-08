//
//  Timer.cpp
//
//  Created by Jay Coggin on 1/17/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "electrosleuth/utility/Timer.h"

namespace es
{

Timer::Timer(float periodSecs, bool repeat, std::function<void(void)> handler) :
    Timer((uint32_t)(periodSecs * 1000.f), repeat, handler)
{
}

Timer::Timer(uint32_t periodMS, bool repeat, std::function<void(void)> handler) :
    mHandler(handler)
{
    mTimer = xTimerCreate("CRTimer", pdMS_TO_TICKS(periodMS), repeat ? pdTRUE : pdFALSE, this, [](TimerHandle_t timer) {
        static_cast<Timer*>(pvTimerGetTimerID(timer))->mHandler();
    });
    assert(mTimer);
}

Timer::~Timer()
{
    xTimerDelete(mTimer, 0);
}

void Timer::start()
{
    assert(xTimerStart(mTimer, 0) == pdPASS);
}

void Timer::stop()
{
    assert(xTimerStop(mTimer, 0) == pdPASS);
}

bool Timer::isActive()
{
    return xTimerIsTimerActive(mTimer) != pdFALSE;
}

void Timer::setPeriodAndRestart(float periodSecs)
{
    xTimerChangePeriod(mTimer, pdMS_TO_TICKS((periodSecs * 1000.f)), 100);
}

}   // namespace electrosleuth