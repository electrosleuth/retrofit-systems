//
//  Created by Jay Coggin on 9/4/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "driver/i2c_master.h"
#include <stdint.h>

// Driver for 6-ch LED backlight driver IC controlled via I2C
class IS31FL3196A
{
public:
    struct Config
    {
        i2c_port_num_t i2cPort;
        uint8_t i2cAddr;
    };

    IS31FL3196A(Config const& conf);

    // set true to shutdown chip, false for normal operation
    void setShutdown(bool sd);

    // 5 to 40 mA in steps of 5mA. Strange ordering is to match indexing in datasheet
    enum Current {
        _20mA,
        _15mA,
        _10mA,
        _5mA,
        _40mA,
        _35mA,
        _30mA,
        _25mA
    };

    void setMaxCurrent(Current imax);

    void setPWM(uint8_t channel, uint8_t pwm);

private:
    void writeByteI2C(uint8_t reg_addr, uint8_t value);

    Config const mConfig;
};