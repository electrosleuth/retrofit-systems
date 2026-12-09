//
// rplog.h
//
//  Created by Jay Coggin on 9/26/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "InterCoreQueueTypes.h"
#if LIB_FREERTOS_KERNEL
#include "FreeRTOS.h"
#include "task.h"
#endif
#include "pico/stdlib.h"
#include "pico/util/queue.h"
#include <string>
#include <cstdarg>

#define RLOG_LEVEL_NONE    0
#define RLOG_LEVEL_ERROR   1
#define RLOG_LEVEL_WARN    2
#define RLOG_LEVEL_INFO    3
#define RLOG_LEVEL_DEBUG   4
#define RLOG_LEVEL_TRACE   5

// set the maximum log level to compile in if not set elsewhere
#ifndef RLOG_MAX_COMPILE_LVL
#define RLOG_MAX_COMPILE_LVL   RLOG_LEVEL_DEBUG
#endif

namespace rlog {

inline void doLogC(char prefix, const char* format, ...)
{
    // get the current time in ms on the Pi Pico
    int64_t nowMS = to_ms_since_boot(get_absolute_time());
    va_list args;
    va_start(args, format);
#if LIB_FREERTOS_KERNEL
    TaskStatus_t status;
    vTaskGetInfo(NULL, &status, pdFALSE, eRunning);
    printf("%c %8s %4lld.%03lld ", prefix, status.xHandle ? status.pcTaskName : "[BARE]", nowMS / 1000, (nowMS % 1000));
#else
    printf("%c %4lld.%03lld ", prefix, nowMS / 1000, (nowMS % 1000));
#endif
    vprintf(format, args);
    va_end(args);
    printf("\n");
}

inline void doLogBuffer(char prefix, uint8_t const* buffer, uint16_t len, const char* format, ...)
{
    int64_t nowMS = to_ms_since_boot(get_absolute_time());
    va_list args;
    va_start(args, format);
#if LIB_FREERTOS_KERNEL
    TaskStatus_t status;
    vTaskGetInfo(NULL, &status, pdFALSE, eRunning);
    printf("%c %8s %4lld.%03lld ", prefix, status.xHandle ? status.pcTaskName : "[BARE]", nowMS / 1000, (nowMS % 1000));
#else
    printf("%c %4lld.%03lld ", prefix, nowMS / 1000, (nowMS % 1000));
#endif
    vprintf(format, args);
    va_end(args);

    // loop over the buffer bytes and print in hex
    printf("len=%d: [ ", len);
    for (uint16_t i = 0; i < len; i++) {
        printf("%02X ", buffer[i]);
    }
    printf("]\n");

}

}   // namespace rlog

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_TRACE
#define rlogt( ... )                                    rlog::doLogC('T',  __VA_ARGS__ );
#else
#define rlogt( ... )
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_DEBUG
#define rlogd( ... )                                    rlog::doLogC('D',  __VA_ARGS__ );
#define rlogd_buf( BUF, LEN, ... )                      rlog::doLogBuffer('D', BUF, LEN, __VA_ARGS__ );
#else
#define rlogd( ... )
#define rlogd_buf( BUF, LEN, ... )
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_INFO
#define rlogi( ... )                                    rlog::doLogC('I',  __VA_ARGS__ );
#else
#define rlogi( ... )
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_WARN
#define rlogw( ... )                                    rlog::doLogC('W',  __VA_ARGS__ );
#else
#define rlogw( ... )
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_ERROR
#define rloge( ... )                                    rlog::doLogC('E',  __VA_ARGS__ );
#else
#define rloge( ... )
#endif