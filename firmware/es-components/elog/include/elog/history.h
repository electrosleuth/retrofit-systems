//
//  history.h
//
//  RAM ring buffer holding recent log output (ESP-IDF only), kept across resets for
//  crash reports and diagnostics. Every elog line is written here automatically.
//
//  Created by Jay Coggin on 2/28/22.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <string>
#include <string_view>

namespace elog::history {

// Clears the buffer and starts capturing. Until this is called, the previous boot's log is
// preserved (the buffer lives in no-init RAM) so it can be read for crash reporting.
void init();

// Returns the entire buffered log, oldest first.
std::string read();

// Appends text to the buffer, dropping ANSI escape sequences. Thread safe.
void write(std::string_view text);

// Also captures ESP-IDF's own ESP_LOGx output into the buffer.
void capture_esp_idf_logs();

}  // namespace elog::history
