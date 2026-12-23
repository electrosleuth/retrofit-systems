//
//  Created by Jay Coggin on 12/21/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <cstdint>

namespace be780 {

static constexpr uint8_t REG_ADDR_STATUS                = 0x00;
static constexpr uint8_t REG_ADDR_KEY_EVENT             = 0x01;
static constexpr uint8_t REG_ADDR_LCD_BUFFER            = 0x03;
static constexpr uint8_t REG_ADDR_AUDIO_SRC             = 0x13;
static constexpr uint8_t REG_ADDR_AUDIO_SETTINGS        = 0x14;
static constexpr uint8_t REG_ADDR_MOD_FW_VERSION        = 0x1B;
static constexpr uint8_t REG_ADDR_END                   = 0x1D;

enum class Audio_Source : uint8_t {
    radio,
    bt
};

inline constexpr char NVS_KEY_BE780_LAST_SOURCE[] = "be780_lastsrc";

// Primary key codes sent my OE mod firmware
enum class Flat_Key : uint8_t {
    none,
    digit_8,
    digit_7,
    digit_6,
    digit_5,
    antenna,
    star,
    digit_0,
    digit_9,
    seek_up,
    seek_down,
    fine_tune_up,
    fine_tune_down,
    treble,
    bass,
    volume_up,
    volume_down,
    scan_up,
    scan_down,
    digit_2_alt,
    digit_1_alt,
    digit_4,
    digit_3,
    digit_2,
    digit_1,
    off
};

static constexpr Flat_Key KEY_ACTIVATE_BT_SOURCE = Flat_Key::digit_0;
static constexpr Flat_Key KEY_TOGGLE_PLAY_PAUSE = Flat_Key::star;
static constexpr Flat_Key KEY_TOGGLE_NEXT_TRACK = Flat_Key::seek_up;
static constexpr Flat_Key KEY_TOGGLE_PREV_TRACK = Flat_Key::seek_down;
static constexpr Flat_Key KEY_BT_CONNECT = Flat_Key::antenna;

}