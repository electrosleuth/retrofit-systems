//
//  SSLog.cpp
//
//  Created by Jay Coggin on 12/9/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "SSLog.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace sause {
namespace log {

Callback sSauseLogCallback = nullptr;
bool sLogCallbackSet = false;

void doLog(char prefix, std::string&& subsystem, std::string&& logStr)
{
    int64_t nowMS = esp_timer_get_time() / 1000;
    TaskStatus_t status;
    vTaskGetInfo(NULL, &status, pdFALSE, eRunning);

    emio::static_buffer<256> buf{};
    emio::format_to(buf, "{} {:>8} {:>6} {:>4}.{:03} {}\n", prefix, status.pcTaskName, subsystem, nowMS / 1000, (nowMS % 1000), logStr).value();
    emio::print("{}", buf.view());

    if (sLogCallbackSet) {
        sSauseLogCallback(std::string(buf.view()));
    }
}

void setCallback(Callback callback)
{
    sSauseLogCallback = callback;
    sLogCallbackSet = true;
}

}
}