//
//  elog.h
//
//  Created by Jay Coggin on 5/22/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "emio/emio.hpp"
#include "elog/history.h"

#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string>

namespace es {
namespace log {

#define ELOG_LEVEL_ERROR   0
#define ELOG_LEVEL_WARN    1
#define ELOG_LEVEL_INFO    2
#define ELOG_LEVEL_DEBUG   3
#define ELOG_LEVEL_TRACE   4

#define ELOG_MAX_COMPILE_LVL   ELOG_LEVEL_DEBUG

// Transitional: the RAM history buffer now lives in the shared elog component.
inline std::string readBuffer() { return ::elog::history::read(); }
inline void init() { ::elog::history::init(); }
inline void registerESPIDFRedirect() { ::elog::history::capture_esp_idf_logs(); }
inline void writeToBuffer(std::string const& str) { ::elog::history::write(str); }

inline void doLog(char prefix, std::string&& subsystem, std::string&& logStr)
{
    int64_t nowMS = esp_timer_get_time() / 1000;
    TaskStatus_t status;
    vTaskGetInfo(NULL, &status, pdFALSE, eRunning);

    emio::static_buffer<256> buf{};
    emio::format_to(buf, "{} {:>8} {:>6} {:>4}.{:03} {}\n", prefix, status.pcTaskName, subsystem, nowMS / 1000, (nowMS % 1000), logStr).value();
    emio::print("{}", buf.view());

    ::elog::history::write(buf.view());
}

}
}

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_TRACE
#define elogt( SUB , ... )                         es::log::doLog('T', SUB, emio::format( __VA_ARGS__ ) );
#else
#define elogt( SUB , ... )
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_DEBUG
#define elogd( SUB , ... )                         es::log::doLog('D', SUB, emio::format( __VA_ARGS__ ) );
#define etlogd( ... )                              es::log::doLog('D', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define elogd( SUB , ... )
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_INFO
#define elogi( SUB , ... )                          es::log::doLog('I', SUB, emio::format( __VA_ARGS__ ) );
#define etlogi( ... )                               es::log::doLog('I', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define elogi( SUB , ... )
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_WARN
#define elogw( SUB , ... )                          es::log::doLog('W', SUB, emio::format( __VA_ARGS__ ) );
#define etlogw( ... )                               es::log::doLog('W', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define elogw( SUB , ... )
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_ERROR
#define eloge( SUB , ... )                         es::log::doLog('E', SUB, emio::format( __VA_ARGS__ ) );
#define etloge( ... )                              es::log::doLog('E', LOGTAG, emio::format( __VA_ARGS__ ) );
#else
#define eloge( SUB , ... )
#endif