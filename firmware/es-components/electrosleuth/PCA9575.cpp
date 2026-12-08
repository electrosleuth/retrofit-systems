//
//  PCA9575.cpp
//
//  Created by Jay Coggin on 4/28/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "driver/PCA9575.h"
#include "platform/Platform.h"

// register addresses

#define PCA9575_REG_IN0         0x00
#define PCA9575_REG_IN1         0x01
#define PCA9575_REG_INVRT0      0x02
#define PCA9575_REG_INVRT1      0x03
#define PCA9575_REG_BKEN0       0x04
#define PCA9575_REG_BKEN1       0x05
#define PCA9575_REG_PUPD0       0x06
#define PCA9575_REG_PUPD1       0x07
#define PCA9575_REG_CFG0        0x08
#define PCA9575_REG_CFG1        0x09
#define PCA9575_REG_OUT0        0x0A
#define PCA9575_REG_OUT1        0x0B
#define PCA9575_REG_MSK0        0x0C
#define PCA9575_REG_MSK1        0x0D
#define PCA9575_REG_INTS0       0x0E
#define PCA9575_REG_INTS1       0x0F

PCA9575::PCA9575(Config const& conf) :
    mConfig(conf)
{
    es::platform::registerI2CDevice(conf.i2cAddr);

    // set initial values to POR default values of IC
    for (int i = 0; i < 2; i++) {
        mInvert[i] = 0;
        mBusHold[i] = 0;
        mPullUpDown[i] = 0xFF;
        mPortConfig[i] = 0xFF;
        mPortOutputs[i] = 0;
        mIntMask[i] = 0xFF;
    }
}

void PCA9575::applyBitfieldChange(uint8_t port, uint8_t bitNum, uint8_t reg, uint8_t* regVals, bool setBit)
{
    assert(port < 2);
    uint8_t mask = 1 << bitNum;
    if (setBit) regVals[port] |= mask;
    else regVals[port] &= ~mask;
    writeByteI2C(reg + port, regVals[port]);
}

void PCA9575::enableBusHold(uint8_t port, bool enable)
{
    applyBitfieldChange(port, 0, PCA9575_REG_BKEN0, mBusHold, enable);
}
void PCA9575::enablePullUpDown(uint8_t port, bool enable)
{
    applyBitfieldChange(port, 1, PCA9575_REG_BKEN0, mBusHold, enable);
}
void PCA9575::setInputPolarityInvert(uint8_t port, uint8_t pin, bool invert)
{
    applyBitfieldChange(port, pin, PCA9575_REG_IN0, mInvert, invert);
}
// set true for pull-up, false for pull-down
void PCA9575::setPullDirection(uint8_t port, uint8_t pin, bool pullUp)
{
    applyBitfieldChange(port, pin, PCA9575_REG_PUPD0, mPullUpDown, pullUp);
}
// set true to make pin input, false for output
void PCA9575::setDirection(uint8_t port, uint8_t pin, bool isInput)
{
    applyBitfieldChange(port, pin, PCA9575_REG_CFG0, mPortConfig, isInput);
}
void PCA9575::setLevel(uint8_t port, uint8_t pin, bool level)
{
    applyBitfieldChange(port, pin, PCA9575_REG_OUT0, mPortOutputs, level);
}
void PCA9575::enableInterrupt(uint8_t port, uint8_t pin, bool enable)
{
    applyBitfieldChange(port, pin, PCA9575_REG_MSK0, mIntMask, !enable); // active low enable
}

bool PCA9575::getLevel(uint8_t port, uint8_t pin)
{
    assert(port < 2);
    uint8_t regVal;
    readBytesI2C(PCA9575_REG_IN0 + port, 1, &regVal);
    return regVal & (1 << pin);
}

bool PCA9575::getInterruptStatus(uint8_t port, uint8_t pin)
{
    assert(port < 2);
    uint8_t regVal;
    readBytesI2C(PCA9575_REG_INTS0 + port, 1, &regVal);
    return regVal & (1 << pin);
}

uint16_t PCA9575::readLevels()
{
    uint8_t regVals[2];
    readBytesI2C(PCA9575_REG_IN0, 2, regVals);
    return regVals[0] | (regVals[1] << 8);
}

void PCA9575::writeByteI2C(uint8_t reg_addr, uint8_t value)
{
    es::platform::writeByteI2C(mConfig.i2cAddr, reg_addr, value, mConfig.i2cPort);
}

void PCA9575::readBytesI2C(uint8_t reg_addr, uint8_t len, uint8_t* outValues)
{
    // set the auto-increment top bit so we can read sequentially
    reg_addr |= 0x80;

    es::platform::readBytesI2C(mConfig.i2cAddr, reg_addr, outValues, len, mConfig.i2cPort);
}