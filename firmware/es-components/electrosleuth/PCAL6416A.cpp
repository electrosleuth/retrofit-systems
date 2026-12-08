//
//  Created by Jay Coggin on 8/15/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "driver/PCAL6416A.h"
#include "platform/Platform.h"

// register addresses
#define PCAL6416A_REG_IN0         0x00
#define PCAL6416A_REG_IN1         0x01
#define PCAL6416A_REG_OUT0        0x02
#define PCAL6416A_REG_OUT1        0x03
#define PCAL6416A_REG_INVRT0      0x04
#define PCAL6416A_REG_INVRT1      0x05
#define PCAL6416A_REG_CFG0        0x06
#define PCAL6416A_REG_CFG1        0x07
#define PCAL6416A_REG_PUDEN0      0x46
#define PCAL6416A_REG_PUDEN1      0x47
#define PCAL6416A_REG_PUDDIR0     0x48
#define PCAL6416A_REG_PUDDIR1     0x49
#define PCAL6416A_REG_MSK0        0x4A
#define PCAL6416A_REG_MSK1        0x4B
#define PCAL6416A_REG_INTS0       0x4C
#define PCAL6416A_REG_INTS1       0x4D

PCAL6416A::PCAL6416A(Config const& conf) :
    mConfig(conf)
{
    es::platform::registerI2CDevice(conf.i2cAddr);

    // set initial values to POR default values of IC
    for (int i = 0; i < 2; i++) {
        mPullEnable[i] = 0;
        mPullDirection[i] = 0;
        mPortConfig[i] = 0xFF;
        mPortOutputs[i] = 0;
        mIntMask[i] = 0xFF;
    }
}

void PCAL6416A::applyBitfieldChange(uint8_t port, uint8_t bitNum, uint8_t reg, uint8_t* regVals, bool setBit)
{
    assert(port < 2);
    uint8_t mask = 1 << bitNum;
    if (setBit) regVals[port] |= mask;
    else regVals[port] &= ~mask;
    writeByteI2C(reg + port, regVals[port]);
}

void PCAL6416A::enablePullUpDown(uint8_t port, uint8_t pin, bool enable)
{
    applyBitfieldChange(port, pin, PCAL6416A_REG_PUDEN0, mPullEnable, enable);
}
// set true for pull-up, false for pull-down
void PCAL6416A::setPullDirection(uint8_t port, uint8_t pin, bool pullUp)
{
    applyBitfieldChange(port, pin, PCAL6416A_REG_PUDDIR0, mPullDirection, pullUp);
}
// set true to make pin input, false for output
void PCAL6416A::setDirection(uint8_t port, uint8_t pin, bool isInput)
{
    applyBitfieldChange(port, pin, PCAL6416A_REG_CFG0, mPortConfig, isInput);
}
void PCAL6416A::setLevel(uint8_t port, uint8_t pin, bool level)
{
    applyBitfieldChange(port, pin, PCAL6416A_REG_OUT0, mPortOutputs, level);
}
void PCAL6416A::enableInterrupt(uint8_t port, uint8_t pin, bool enable)
{
    applyBitfieldChange(port, pin, PCAL6416A_REG_MSK0, mIntMask, !enable); // active low enable
}

bool PCAL6416A::getLevel(uint8_t port, uint8_t pin)
{
    assert(port < 2);
    uint8_t regVal;
    readBytesI2C(PCAL6416A_REG_IN0 + port, 1, &regVal);
    return regVal & (1 << pin);
}

bool PCAL6416A::getInterruptStatus(uint8_t port, uint8_t pin)
{
    assert(port < 2);
    uint8_t regVal;
    readBytesI2C(PCAL6416A_REG_INTS0 + port, 1, &regVal);
    return regVal & (1 << pin);
}

uint16_t PCAL6416A::readLevels()
{
    uint8_t regVals[2];
    readBytesI2C(PCAL6416A_REG_IN0, 2, regVals);
    return regVals[0] | (regVals[1] << 8);
}

void PCAL6416A::writeByteI2C(uint8_t reg_addr, uint8_t value)
{
    es::platform::writeByteI2C(mConfig.i2cAddr, reg_addr, value, mConfig.i2cPort);
}

void PCAL6416A::readBytesI2C(uint8_t reg_addr, uint8_t len, uint8_t* outValues)
{
    es::platform::readBytesI2C(mConfig.i2cAddr, reg_addr, outValues, len, mConfig.i2cPort);
}