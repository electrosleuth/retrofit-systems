//
//  Created by Jay Coggin on 3/20/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>
#include <string>

namespace es {

// possible buttons to be pressed
enum class Button : uint8_t {
    num0,
    num1,
    num2,
    num3,
    num4,
    num5,
    num6,
    num7,
    num8,
    num9,

    up,
    down,
    left,
    right,

    band,
    mode,
    scan,

    program,
    eject,
    rewind,
    fastForward,
    seekBack,
    seekForward,

    pmPush, // platform module push button
};

static inline std::string getString(Button const& b)
{
    switch (b) {
        case Button::num0:              return "num0";
        case Button::num1:              return "num1";
        case Button::num2:              return "num2";
        case Button::num3:              return "num3";
        case Button::num4:              return "num4";
        case Button::num5:              return "num5";
        case Button::num6:              return "num6";
        case Button::num7:              return "num7";
        case Button::num8:              return "num8";
        case Button::num9:              return "num9";
        case Button::up:                return "up";
        case Button::down:              return "down";
        case Button::left:              return "left";
        case Button::right:             return "right";
        case Button::band:              return "band";
        case Button::mode:              return "mode";
        case Button::program:           return "program";
        case Button::eject:             return "eject";
        case Button::rewind:            return "rewind";
        case Button::fastForward:       return "fastForward";
        case Button::seekBack:          return "seekBack";
        case Button::seekForward:       return "seekForward";
        case Button::scan:              return "scan";
        case Button::pmPush:            return "pmPush";
        default:                        return "UNKNOWN";
    }
}

}