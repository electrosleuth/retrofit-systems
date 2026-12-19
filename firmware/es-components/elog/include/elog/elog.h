//
//  elog.h
//
//  Shared logging facility for Electrosleuth firmware (ESP-IDF and Pico SDK).
//
//  Created by Jay Coggin on 9/26/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include "emio/emio.hpp"

// ---- platform selection --------------------------------------------------------------------
#if defined(ESP_PLATFORM)
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "elog/history.h"
#include <cstdio>
#define ELOG_HAS_FREERTOS 1
// ESP-IDF reserves TLS index 0 for pthreads. configNUM_THREAD_LOCAL_STORAGE_POINTERS is doubled
// when deletion callbacks are enabled, so the usable slot count comes from the Kconfig value.
#define ELOG_TLS_SLOTS CONFIG_FREERTOS_THREAD_LOCAL_STORAGE_POINTERS
#ifndef ELOG_TLS_INDEX
#define ELOG_TLS_INDEX 1
#endif
#elif defined(LIB_PICO_STDLIB)
#include "pico/stdlib.h"
#if LIB_FREERTOS_KERNEL
#include "FreeRTOS.h"
#include "task.h"
#define ELOG_HAS_FREERTOS 1
#define ELOG_TLS_SLOTS configNUM_THREAD_LOCAL_STORAGE_POINTERS
#ifndef ELOG_TLS_INDEX
#define ELOG_TLS_INDEX 0
#endif
#endif
#else
#error "elog: unsupported platform (expected ESP-IDF or Pico SDK)"
#endif

#ifndef ELOG_HAS_FREERTOS
#define ELOG_HAS_FREERTOS 0
#endif

#define ELOG_LEVEL_NONE    0
#define ELOG_LEVEL_ERROR   1
#define ELOG_LEVEL_WARN    2
#define ELOG_LEVEL_INFO    3
#define ELOG_LEVEL_DEBUG   4
#define ELOG_LEVEL_TRACE   5

// set the maximum log level to compile in if not set elsewhere
#ifndef ELOG_MAX_COMPILE_LVL
#define ELOG_MAX_COMPILE_LVL   ELOG_LEVEL_DEBUG
#endif

// stack cache used per elog call; lines longer than this are still printed, just in chunks
#ifndef ELOG_LINE_BUFFER_SIZE
#define ELOG_LINE_BUFFER_SIZE  128
#endif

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

// A custom log label used in place of the task name. Define one as a constexpr object; that
// object is the handle (no runtime registration or lookup), e.g.
//   inline constexpr elog::Tag nvs_tag{"NVS", elog::ansi::magenta};
//   elogi(nvs_tag, "loaded {} keys", n);
// Tags are drawn inverted (color as background) to distinguish them from task names.
struct Tag {
    std::string_view name;
    std::string_view color;
};

#if ELOG_HAS_FREERTOS
// Each task's label color lives in FreeRTOS thread-local storage slot ELOG_TLS_INDEX.
static_assert(ELOG_TLS_SLOTS > ELOG_TLS_INDEX,
              "elog task colors need a free FreeRTOS thread-local storage slot at ELOG_TLS_INDEX "
              "(ESP-IDF: CONFIG_FREERTOS_THREAD_LOCAL_STORAGE_POINTERS >= 2)");

// Sets the color used for a task's name in log lines (defaults to the calling task). Only the
// address of `color` is stored, so it must be a long-lived constant such as elog::ansi::cyan.
inline void set_task_color(const std::string_view& color, TaskHandle_t task = nullptr) noexcept
{
    vTaskSetThreadLocalStoragePointer(task, ELOG_TLS_INDEX, const_cast<std::string_view*>(&color));
}
// Rejects temporaries like set_task_color("\x1b[36m"), which would leave a dangling pointer.
void set_task_color(const std::string_view&& color, TaskHandle_t task = nullptr) = delete;
#endif

namespace detail {

inline uint32_t uptime_ms() noexcept
{
#if defined(ESP_PLATFORM)
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
#else
    return to_ms_since_boot(get_absolute_time());
#endif
}

// Sends one chunk of a formatted log line to every output.
inline void write_out(std::string_view chunk) noexcept
{
#if defined(ESP_PLATFORM)
    std::fwrite(chunk.data(), 1, chunk.size(), stdout);
    history::write(chunk);
#else
    // same path as the SDK printf, bypassing newlib's FILE layer and its heap-allocated stdout buffer
    stdio_put_string(chunk.data(), static_cast<int>(chunk.size()), false, true);
#endif
}

// emio buffer that formats into a small stack cache and hands it to the platform outputs.
// Lines that fit in the cache go out in one write, so they won't interleave with other
// tasks' output; longer lines are written in chunks instead of being truncated or failing.
class Line_Buffer final : public emio::buffer {
public:
    Line_Buffer() noexcept { set_write_area(cache_); }

    void flush() noexcept
    {
        if (const size_t used = get_used_count(); used > 0) {
            write_out({cache_.data(), used});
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

// Writes the label column. Tags are drawn as a fixed-width highlighted box spanning the whole
// column; task names use the same column without a highlight. Both are right-aligned with one
// space before the column's right edge when the whole name still fits, so all names share the
// same right edge.
inline void write_label(emio::buffer& buf, std::string_view name, std::string_view color, bool inverted) noexcept
{
    static constexpr size_t label_width = 8;
    static constexpr std::string_view spaces = "        ";
    const std::string_view trail = (name.size() + 1 <= label_width) ? " " : "";
    const size_t used = name.size() + trail.size();
    const std::string_view lead = spaces.substr(0, used < label_width ? label_width - used : 0);
    if (inverted && !color.empty()) {
        (void)emio::format_to(buf, " {}{}{}{}{}{}", color, ansi::inverse, lead, name, trail, ansi::reset);
    } else if (!color.empty()) {
        (void)emio::format_to(buf, " {}{}{}{}{}", lead, color, name, ansi::reset, trail);
    } else {
        (void)emio::format_to(buf, " {}{}{}", lead, name, trail);
    }
}

// Single out-of-line formatting path shared by every elog call site, so the formatting
// machinery's stack lives here (only while logging) instead of in each caller's frame.
[[gnu::noinline]] inline void vlog(char prefix, std::string_view color, const Tag* tag, const emio::format_args& args,
                                   const uint8_t* data = nullptr, size_t data_len = 0) noexcept
{
    const uint32_t now_ms = uptime_ms();
    Line_Buffer buf;
    (void)emio::format_to(buf, "{}{}{}", color, prefix, ansi::reset);
    if (tag != nullptr) {
        write_label(buf, tag->name, tag->color, true);
    }
#if ELOG_HAS_FREERTOS
    else if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        auto* task_color = static_cast<const std::string_view*>(pvTaskGetThreadLocalStoragePointer(nullptr, ELOG_TLS_INDEX));
        write_label(buf, pcTaskGetName(nullptr), task_color ? *task_color : std::string_view{}, false);
    } else {
        write_label(buf, "[BARE]", {}, false);
    }
#endif
    (void)emio::format_to(buf, " {}{:>4}.{:03}{}  ", ansi::bold, now_ms / 1000, now_ms % 1000, ansi::reset);
    (void)emio::vformat_to(buf, args);
    if (data != nullptr) {
        write_hex(buf, std::span<const uint8_t>{data, data_len});
    }
    (void)emio::format_to(buf, "\n");
    buf.flush();
}

}  // namespace detail

// Only builds the type-erased argument list (a few words per arg) in the caller's frame.
// Normal logs are labeled with the current task's name.
template <typename... Args>
inline void log(char prefix, std::string_view color, const emio::valid_format_string<Args...>& format_str, const Args&... args) noexcept
{
    detail::vlog(prefix, color, nullptr, emio::make_format_args(format_str, args...));
}

// Overload selected when the first argument is a Tag: labeled with the tag instead of the task name.
template <typename... Args>
inline void log(char prefix, std::string_view color, const Tag& tag, const emio::valid_format_string<Args...>& format_str, const Args&... args) noexcept
{
    detail::vlog(prefix, color, &tag, emio::make_format_args(format_str, args...));
}

// Logs the formatted message followed by the contents of `data` in hex.
template <typename... Args>
inline void log_buf(char prefix, std::string_view color, const uint8_t* data, size_t data_len,
                    const emio::valid_format_string<Args...>& format_str, const Args&... args) noexcept
{
    detail::vlog(prefix, color, nullptr, emio::make_format_args(format_str, args...), data, data_len);
}

template <typename... Args>
inline void log_buf(char prefix, std::string_view color, const Tag& tag, const uint8_t* data, size_t data_len,
                    const emio::valid_format_string<Args...>& format_str, const Args&... args) noexcept
{
    detail::vlog(prefix, color, &tag, emio::make_format_args(format_str, args...), data, data_len);
}

}  // namespace elog

// Each macro optionally takes an elog::Tag as its first argument, e.g.
//   elogi("loaded {} keys", n);              // labeled with the task name
//   elogi(NVS_LOG_TAG, "loaded {} keys", n); // labeled with the tag
//   elogd_buf([TAG,] BUF, LEN, "fmt", ...)

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_TRACE
#define elogt( ... )                                    elog::log('T', elog::ansi::black, __VA_ARGS__ )
#else
#define elogt( ... )                                    ((void)0)
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_DEBUG
#define elogd( ... )                                    elog::log('D', elog::ansi::blue, __VA_ARGS__ )
#define elogd_buf( ... )                                elog::log_buf('D', elog::ansi::blue, __VA_ARGS__ )
#else
#define elogd( ... )                                    ((void)0)
#define elogd_buf( ... )                                ((void)0)
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_INFO
#define elogi( ... )                                    elog::log('I', elog::ansi::green, __VA_ARGS__ )
#else
#define elogi( ... )                                    ((void)0)
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_WARN
#define elogw( ... )                                    elog::log('W', elog::ansi::yellow, __VA_ARGS__ )
#else
#define elogw( ... )                                    ((void)0)
#endif

#if ELOG_MAX_COMPILE_LVL >= ELOG_LEVEL_ERROR
#define eloge( ... )                                    elog::log('E', elog::ansi::red, __VA_ARGS__ )
#else
#define eloge( ... )                                    ((void)0)
#endif
