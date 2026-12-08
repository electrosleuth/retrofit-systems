//
//  Created by Jay Coggin on 9/17/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "driver/i2c_master.h"
#include <stdint.h>

// 18-ch LED backlight driver IC controlled via I2C
class IS31FL3209
{
public:

    // Determines the max current allowed as a fraction of iMax (which is set by external resistor)
    enum CurrentScalar : uint8_t {
        iMax,
        _23_24,
        _22_24,
        _21_24,
        _20_24,
        _19_24,
        _18_24,
        _16_24,
        _14_24,
        _12_24,
        _11_24,
        _9_24,
        _7_24,
        _0_24,
    };

    enum class Frequency : uint8_t {
        _23kHz,
        _3p45kHz
    };

    struct Config
    {
        i2c_port_num_t i2cPort;
        uint8_t i2cAddr;
        Frequency frequency;
    };

    IS31FL3209(Config const& conf);

    // set true to shutdown chip, false for normal operation. Defaults to ON at construction
    void setShutdown(bool sd);

    // set the global LED enable register on/off, defaults to ON at reset
    void enableLEDs();
    void disableLEDs();

    // control the output switching frequency of the PWM outputs
    void setFrequency(Frequency freq);

    // control the per channel maximum current attenuation factor
    void setMaxCurrentScalar(uint8_t channel, CurrentScalar scalar);

    // set the PWM duty per channel from 0-255
    void setPWM(uint8_t channel, uint8_t duty);

    // changes to PWM values and max current values do not propogate to output until update() is called.
    // this way, multiple channels can be updated before the result is presented to ouptut synchronously
    void update();

private:
    void writeByteI2C(uint8_t reg_addr, uint8_t value);
    Config const mConfig;
};