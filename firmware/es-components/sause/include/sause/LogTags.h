//
//  LogTags.h
//
//  elog tags (log labels and colors) for the sause component. Adjust names/colors here.
//
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "elog/elog.h"

namespace sause {

inline constexpr elog::Tag kClientLogTag{"SAUCLI", elog::ansi::cyan};
inline constexpr elog::Tag kServerLogTag{"SAUSVR", elog::ansi::magenta};

}  // namespace sause
