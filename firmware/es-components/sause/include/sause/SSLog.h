//
//  SSLog.h
//
//  Created by Jay Coggin on 5/22/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "emio/emio.hpp"

#include <functional>

#define SSLog_LEVEL_ERROR   0
#define SSLog_LEVEL_WARN    1
#define SSLog_LEVEL_INFO    2
#define SSLog_LEVEL_DEBUG   3
#define SSLog_LEVEL_TRACE   4

namespace sause {
namespace log {

#define SSLog_MAX_COMPILE_LVL   SSLog_LEVEL_DEBUG

using Callback = std::function<void(std::string const&)>;

void doLog(char prefix, std::string&& subsystem, std::string&& logStr);

void setCallback(Callback callback);

}
}

#if SSLog_MAX_COMPILE_LVL >= SSLog_LEVEL_TRACE
#define SSLogTrace( SUB , ... )                         sause::log::doLog('T', SUB, emio::format( __VA_ARGS__ ) );
#else
#define SSLogTrace( SUB , ... )
#endif

#if SSLog_MAX_COMPILE_LVL >= SSLog_LEVEL_DEBUG
#define SSLogDebug( SUB , ... )                         sause::log::doLog('D', SUB, emio::format( __VA_ARGS__ ) );
#else
#define SSLogDebug( SUB , ... )
#endif

#if SSLog_MAX_COMPILE_LVL >= SSLog_LEVEL_INFO
#define SSLogInfo( SUB , ... )                          sause::log::doLog('I', SUB, emio::format( __VA_ARGS__ ) );
#else
#define SSLogInfo( SUB , ... )
#endif

#if SSLog_MAX_COMPILE_LVL >= SSLog_LEVEL_WARN
#define SSLogWarn( SUB , ... )                          sause::log::doLog('W', SUB, emio::format( __VA_ARGS__ ) );
#else
#define SSLogWarn( SUB , ... )
#endif

#if SSLog_MAX_COMPILE_LVL >= SSLog_LEVEL_ERROR
#define SSLogError( SUB , ... )                         sause::log::doLog('E', SUB, emio::format( __VA_ARGS__ ) );
#else
#define SSLogError( SUB , ... )
#endif