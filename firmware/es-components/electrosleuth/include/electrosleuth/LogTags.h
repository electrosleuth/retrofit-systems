//
//  LogTags.h
//
//  elog tags (log labels and colors) for the electrosleuth component. Adjust names/colors here.
//
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "elog/elog.h"

namespace es {

inline constexpr elog::Tag kA2DPLogTag{"A2DP", elog::ansi::blue};
inline constexpr elog::Tag kBLELogTag{"BLE", elog::ansi::bright_blue};
inline constexpr elog::Tag kDiagLogTag{"DIAG", elog::ansi::red};
inline constexpr elog::Tag kFactoryResetLogTag{"FACRST", elog::ansi::bright_red};
inline constexpr elog::Tag kGAPLogTag{"GAP", elog::ansi::bright_cyan};
inline constexpr elog::Tag kMediaLogTag{"MEDIAC", elog::ansi::green};
inline constexpr elog::Tag kOTALogTag{"OTACOR", elog::ansi::yellow};
inline constexpr elog::Tag kSerialControlLogTag{"UART", elog::ansi::bright_green};
inline constexpr elog::Tag kSettingsLogTag{"settings", elog::ansi::bright_magenta};

}  // namespace es
