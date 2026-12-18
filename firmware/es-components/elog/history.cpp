//
//  history.cpp
//
//  Created by Jay Coggin on 2/28/22.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "elog/history.h"

#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

#include <cstdarg>
#include <cstdint>
#include <cstdio>

namespace elog::history {

#ifndef ELOG_HIST_BUFFER_SIZE
#define ELOG_HIST_BUFFER_SIZE (16 * 1024)
#endif

namespace {

// These must be in NOINIT memory to be useful: they aren't cleared on reset, so the pre-crash
// log can be read after a panic reset for crash reporting.
EXT_RAM_NOINIT_ATTR char s_buffer[ELOG_HIST_BUFFER_SIZE];
EXT_RAM_NOINIT_ATTR uint32_t s_write_head;
EXT_RAM_NOINIT_ATTR bool s_wrapped;

// intentionally NOT in NOINIT, this should be reset on every boot
bool s_initialized = false;
portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
vprintf_like_t s_orig_esp_idf_vprintf = nullptr;

}  // namespace

void init()
{
    taskENTER_CRITICAL(&s_lock);
    s_write_head = 0;
    s_wrapped = false;
    s_initialized = true;
    taskEXIT_CRITICAL(&s_lock);
}

std::string read()
{
    taskENTER_CRITICAL(&s_lock);
    const uint32_t head = s_write_head;
    const bool wrapped = s_wrapped;
    taskEXIT_CRITICAL(&s_lock);

    if (head > ELOG_HIST_BUFFER_SIZE) {
        return "* * * CORRUPT LOG * * *";
    }

    // The copy itself isn't locked to avoid holding off interrupts for a 16 kB copy; lines
    // logged while reading may tear the oldest part of the snapshot.
    std::string out;
    out.reserve(wrapped ? ELOG_HIST_BUFFER_SIZE : head);
    if (wrapped) {
        out.append(s_buffer + head, ELOG_HIST_BUFFER_SIZE - head);
    }
    out.append(s_buffer, head);
    return out;
}

void write(std::string_view text)
{
    if (!s_initialized) {
        return;
    }

    taskENTER_CRITICAL(&s_lock);
    // corrupt (e.g. uninitialized no-init RAM): start over rather than write out of bounds
    if (s_write_head >= ELOG_HIST_BUFFER_SIZE) {
        s_write_head = 0;
        s_wrapped = false;
    }
    bool in_escape = false;
    for (const char c : text) {
        // drop ANSI sequences ("\x1b[...m" etc.), which end at the first letter
        if (in_escape) {
            in_escape = !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'));
            continue;
        }
        if (c == '\x1b') {
            in_escape = true;
            continue;
        }
        s_buffer[s_write_head++] = c;
        if (s_write_head == ELOG_HIST_BUFFER_SIZE) {
            s_write_head = 0;
            s_wrapped = true;
        }
    }
    taskEXIT_CRITICAL(&s_lock);
}

void capture_esp_idf_logs()
{
    s_orig_esp_idf_vprintf = esp_log_set_vprintf([](const char* fmt, va_list args) -> int {
        // format on the stack for typical lines, falling back to the heap for long ones
        char line[160];
        va_list args_copy;
        va_copy(args_copy, args);
        const int len = std::vsnprintf(line, sizeof(line), fmt, args_copy);
        va_end(args_copy);
        if (len > 0 && static_cast<size_t>(len) < sizeof(line)) {
            write({line, static_cast<size_t>(len)});
        } else if (len > 0) {
            std::string long_line(len + 1, '\0');
            va_copy(args_copy, args);
            std::vsnprintf(long_line.data(), long_line.size(), fmt, args_copy);
            va_end(args_copy);
            write({long_line.data(), static_cast<size_t>(len)});
        }
        return s_orig_esp_idf_vprintf ? s_orig_esp_idf_vprintf(fmt, args) : 0;
    });
}

}  // namespace elog::history
