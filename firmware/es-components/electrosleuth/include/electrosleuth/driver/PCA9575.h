//
//  PCA9575.h
//
//  Created by Jay Coggin on 4/28/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "driver/i2c_master.h"
#include <stdint.h>

// NXP PCA9575
// 16-bit I2C IO Expander, level translating, low voltage GPIO with reset and interrupt
// datasheet: https://www.nxp.com/docs/en/data-sheet/PCA9575.pdf

class PCA9575
{
public:

    struct Config
    {
        // the configured i2c port to which we'll write/read
        i2c_port_num_t i2cPort;

        // the i2c address for this instance of the IC. Partially set via hardware pins
        uint8_t i2cAddr;
    };

    PCA9575(Config const& conf);

    // port-wide configuration

    void enableBusHold(uint8_t port, bool enable);

    // enable pull-up/pull-down resistors for a port
    void enablePullUpDown(uint8_t port, bool enable);

    // pin-specific configuration

    void setInputPolarityInvert(uint8_t port, uint8_t pin, bool invert);

    // set true for pull-up, false for pull-down
    void setPullDirection(uint8_t port, uint8_t pin, bool pullUp);

    // set true to make pin input, false for output
    void setDirection(uint8_t port, uint8_t pin, bool isInput);

    // set ouptut logic level
    void setLevel(uint8_t port, uint8_t pin, bool level);

    // read the input level of a particular pin
    bool getLevel(uint8_t port, uint8_t pin);

    // read all input levels as a single bitfield
    uint16_t readLevels();

    // enable interrupts for changes on an input pin, all are disabled by default
    void enableInterrupt(uint8_t port, uint8_t pin, bool enable);

    bool getInterruptStatus(uint8_t port, uint8_t pin);

private:
    Config const mConfig;

    void applyBitfieldChange(uint8_t port, uint8_t bitNum, uint8_t reg, uint8_t* regVals, bool setBit);
    void writeByteI2C(uint8_t reg_addr, uint8_t value);
    void readBytesI2C(uint8_t reg_addr, uint8_t len, uint8_t* outValues);

    uint8_t mInvert[2];
    uint8_t mBusHold[2];
    uint8_t mPullUpDown[2];
    uint8_t mPortConfig[2];
    uint8_t mPortOutputs[2];
    uint8_t mIntMask[2];
};