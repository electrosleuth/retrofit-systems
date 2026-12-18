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
#include <algorithm>
#include <array>
#include <cstdarg>
#include <span>
#include <string>
#include <string_view>
#include "emio/emio.hpp"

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

// stack cache used per elog call; lines longer than this are still printed, just in chunks
#ifndef ELOG_LINE_BUFFER_SIZE
#define ELOG_LINE_BUFFER_SIZE  128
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

namespace elog {

namespace ansi {
// styles
inline constexpr std::string_view reset     = "\x1b[0m";
inline constexpr std::string_view bold      = "\x1b[1m";
inline constexpr std::string_view dim       = "\x1b[2m";
inline constexpr std::string_view italic    = "\x1b[3m";
inline constexpr std::string_view underline = "\x1b[4m";
inline constexpr std::string_view inverse   = "\x1b[7m";

// standard foreground colors (rendered using the terminal theme's palette)
inline constexpr std::string_view black   = "\x1b[30m";
inline constexpr std::string_view red     = "\x1b[31m";
inline constexpr std::string_view green   = "\x1b[32m";
inline constexpr std::string_view yellow  = "\x1b[33m";
inline constexpr std::string_view blue    = "\x1b[34m";
inline constexpr std::string_view magenta = "\x1b[35m";
inline constexpr std::string_view cyan    = "\x1b[36m";
inline constexpr std::string_view white   = "\x1b[37m";

// bright foreground colors
inline constexpr std::string_view bright_black   = "\x1b[90m";
inline constexpr std::string_view bright_red     = "\x1b[91m";
inline constexpr std::string_view bright_green   = "\x1b[92m";
inline constexpr std::string_view bright_yellow  = "\x1b[93m";
inline constexpr std::string_view bright_blue    = "\x1b[94m";
inline constexpr std::string_view bright_magenta = "\x1b[95m";
inline constexpr std::string_view bright_cyan    = "\x1b[96m";
inline constexpr std::string_view bright_white   = "\x1b[97m";

// combined styles, e.g. for errors
inline constexpr std::string_view bold_red    = "\x1b[1;31m";
inline constexpr std::string_view bold_yellow = "\x1b[1;33m";
}  // namespace ansi

namespace detail {

// emio buffer that formats into a small stack cache and hands it straight to Pico stdio (same
// path as the SDK printf, bypassing newlib's FILE layer and its heap-allocated stdout buffer).
// Lines that fit in the cache go out in one stdio write, so they won't interleave with other
// tasks' output; longer lines are written in chunks instead of being truncated or failing.
class Stdio_Buffer final : public emio::buffer {
public:
    Stdio_Buffer() noexcept { set_write_area(cache_); }

    void flush() noexcept
    {
        if (const size_t used = get_used_count(); used > 0) {
            stdio_put_string(cache_.data(), static_cast<int>(used), false, true);
        }
        set_write_area(cache_);
    }

protected:
    emio::result<std::span<char>> request_write_area(const size_t /*used*/, const size_t size) noexcept override
    {
        flush();
        return std::span<char>{cache_}.subspan(0, std::min(size, cache_.size()));
    }

private:
    std::array<char, ELOG_LINE_BUFFER_SIZE> cache_;
};

// Writes " len=N: [ XX XX ... ]" without a format call per byte.
inline void write_hex(emio::buffer& buf, std::span<const uint8_t> data) noexcept
{
    static constexpr char hex_digits[] = "0123456789ABCDEF";
    (void)emio::format_to(buf, " len={}: [ ", data.size());
    for (const uint8_t byte : data) {
        auto area = buf.get_write_area_of(3);
        if (!area) {
            return;
        }
        area.assume_value()[0] = hex_digits[byte >> 4];
        area.assume_value()[1] = hex_digits[byte & 0x0F];
        area.assume_value()[2] = ' ';
    }
    (void)emio::format_to(buf, "]");
}

// Single out-of-line formatting path shared by every elog call site, so the formatting
// machinery's stack lives here (only while logging) instead of in each caller's frame.
[[gnu::noinline]] inline void vlog(char prefix, std::string_view color, const emio::format_args& args,
                                   const uint8_t* data = nullptr, size_t data_len = 0) noexcept
{
    const uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    Stdio_Buffer buf;
#if LIB_FREERTOS_KERNEL
    const char* task_name = (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) ? pcTaskGetName(nullptr) : "[BARE]";
    (void)emio::format_to(buf, "{}{}{} {:>8} {:>4}.{:03} ", color, prefix, ansi::reset, task_name, now_ms / 1000, now_ms % 1000);
#else
    (void)emio::format_to(buf, "{}{}{} {:>4}.{:03} ", color, prefix, ansi::reset, now_ms / 1000, now_ms % 1000);
#endif
    (void)emio::vformat_to(buf, args);
    if (data != nullptr) {
        write_hex(buf, std::span<const uint8_t>{data, data_len});
    }
    (void)emio::format_to(buf, "\n");
    buf.flush();
}

}  // namespace detail

// Only builds the type-erased argument list (a few words per arg) in the caller's frame.
template <typename... Args>
inline void log(char prefix, std::string_view color, const emio::valid_format_string<Args...>& format_str, const Args&... args) noexcept
{
    detail::vlog(prefix, color, emio::make_format_args(format_str, args...));
}

// Logs the formatted message followed by the contents of `data` in hex.
template <typename... Args>
inline void log_buf(char prefix, std::string_view color, const uint8_t* data, size_t data_len,
                    const emio::valid_format_string<Args...>& format_str, const Args&... args) noexcept
{
    detail::vlog(prefix, color, emio::make_format_args(format_str, args...), data, data_len);
}

}  // namespace elog

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_TRACE
#define rlogt( ... )                                    rlog::doLogC('T',  __VA_ARGS__ );
#else
#define rlogt( ... )
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_DEBUG
#define rlogd( ... )                                    rlog::doLogC('D',  __VA_ARGS__ );
#define rlogd_buf( BUF, LEN, ... )                      rlog::doLogBuffer('D', BUF, LEN, __VA_ARGS__ );
#define elogd( ... )                                    elog::log('D', elog::ansi::blue, __VA_ARGS__ )
#define elogd_buf( BUF, LEN, ... )                      elog::log_buf('D', elog::ansi::blue, BUF, LEN, __VA_ARGS__ )
#else
#define rlogd( ... )
#define rlogd_buf( BUF, LEN, ... )
#define elogd( ... )                                    ((void)0)
#define elogd_buf( BUF, LEN, ... )                      ((void)0)
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_INFO
#define rlogi( ... )                                    rlog::doLogC('I',  __VA_ARGS__ );
#define elogi( ... )                                    elog::log('I', elog::ansi::green, __VA_ARGS__ )
#else
#define rlogi( ... )
#define elogi( ... )                                    ((void)0)
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_WARN
#define rlogw( ... )                                    rlog::doLogC('W',  __VA_ARGS__ );
#define elogw( ... )                                    elog::log('W', elog::ansi::yellow, __VA_ARGS__ )
#else
#define rlogw( ... )
#define elogw( ... )                                    ((void)0)
#endif

#if RLOG_MAX_COMPILE_LVL >= RLOG_LEVEL_ERROR
#define rloge( ... )                                    rlog::doLogC('E',  __VA_ARGS__ );
#define eloge( ... )                                    elog::log('E', elog::ansi::red, __VA_ARGS__ )
#else
#define rloge( ... )
#define eloge( ... )                                    ((void)0)
#endif