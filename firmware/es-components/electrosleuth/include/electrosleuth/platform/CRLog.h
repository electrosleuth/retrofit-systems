//
//  CRLog.h
//
//  Created by Jay Coggin on 5/22/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "emio/emio.hpp"

#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string>

namespace es {
namespace log {

#define CRLOG_LEVEL_ERROR   0
#define CRLOG_LEVEL_WARN    1
#define CRLOG_LEVEL_INFO    2
#define CRLOG_LEVEL_DEBUG   3
#define CRLOG_LEVEL_TRACE   4

#define CRLOG_MAX_COMPILE_LVL   CRLOG_LEVEL_DEBUG

// read the entire historical contents of the log
std::string readBuffer();

void init();

void registerESPIDFRedirect();

void writeToBuffer(std::string const& str);

inline void doLog(char prefix, std::string&& subsystem, std::string&& logStr)
{
    int64_t nowMS = esp_timer_get_time() / 1000;
    TaskStatus_t status;
    vTaskGetInfo(NULL, &status, pdFALSE, eRunning);

    emio::static_buffer<256> buf{};
    emio::format_to(buf, "{} {:>8} {:>6} {:>4}.{:03} {}\n", prefix, status.pcTaskName, subsystem, nowMS / 1000, (nowMS % 1000), logStr).value();
    emio::print("{}", buf.view());

    writeToBuffer(std::string(buf.view()));
}

}
}

#if CRLOG_MAX_COMPILE_LVL >= CRLOG_LEVEL_TRACE
#define CRLogTrace( SUB , ... )                         es::log::doLog('T', SUB, emio::format( __VA_ARGS__ ) );
#else
#define CRLogTrace( SUB , ... )
#endif

#if CRLOG_MAX_COMPILE_LVL >= CRLOG_LEVEL_DEBUG
#define CRLogDebug( SUB , ... )                         es::log::doLog('D', SUB, emio::format( __VA_ARGS__ ) );
#define CRTLogDebug( ... )                              es::log::doLog('D', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define CRLogDebug( SUB , ... )
#endif

#if CRLOG_MAX_COMPILE_LVL >= CRLOG_LEVEL_INFO
#define CRLogInfo( SUB , ... )                          es::log::doLog('I', SUB, emio::format( __VA_ARGS__ ) );
#define CRTLogInfo( ... )                               es::log::doLog('I', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define CRLogInfo( SUB , ... )
#endif

#if CRLOG_MAX_COMPILE_LVL >= CRLOG_LEVEL_WARN
#define CRLogWarn( SUB , ... )                          es::log::doLog('W', SUB, emio::format( __VA_ARGS__ ) );
#define CRTLogWarn( ... )                               es::log::doLog('W', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define CRLogWarn( SUB , ... )
#endif

#if CRLOG_MAX_COMPILE_LVL >= CRLOG_LEVEL_ERROR
#define CRLogError( SUB , ... )                         es::log::doLog('E', SUB, emio::format( __VA_ARGS__ ) );
#define CRTLogError( ... )                              es::log::doLog('E', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define CRLogError( SUB , ... )
#endif