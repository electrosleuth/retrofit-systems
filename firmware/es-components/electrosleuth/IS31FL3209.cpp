//
//  Created by Jay Coggin on 9/17/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "driver/IS31FL3209.h"
#include "platform/Platform.h"

static constexpr uint8_t IS31FL3209_SHUTDOWN    = 0x0;
static constexpr uint8_t IS31FL3209_PWM1        = 0x1;
static constexpr uint8_t IS31FL3209_UPDATE      = 0x13;
static constexpr uint8_t IS31FL3209_LEDCTL1     = 0x14;
static constexpr uint8_t IS31FL3209_GLBCTL      = 0x26;
static constexpr uint8_t IS31FL3209_OUTFREQ     = 0x27;
static constexpr uint8_t IS31FL3209_RESET       = 0x2F;


IS31FL3209::IS31FL3209(Config const& conf)
    : mConfig(conf)
{
    es::platform::registerI2CDevice(conf.i2cAddr);

    setShutdown(false);
    setFrequency(conf.frequency);
}

void IS31FL3209::writeByteI2C(uint8_t reg_addr, uint8_t value)
{
    es::platform::writeByteI2C(mConfig.i2cAddr, reg_addr, value, mConfig.i2cPort);
}

void IS31FL3209::setShutdown(bool sd)
{
    writeByteI2C(IS31FL3209_SHUTDOWN, !sd);
}

void IS31FL3209::enableLEDs()
{
    writeByteI2C(IS31FL3209_GLBCTL, 0);
}

void IS31FL3209::disableLEDs()
{
    writeByteI2C(IS31FL3209_GLBCTL, 1);
}

void IS31FL3209::setMaxCurrentScalar(uint8_t channel, CurrentScalar scalar)
{
    uint8_t regVal = 0;
    switch (scalar) {
        case CurrentScalar::iMax:   regVal = 0x30; break;
        case CurrentScalar::_23_24: regVal = 0x31; break;
        case CurrentScalar::_22_24: regVal = 0x35; break;
        case CurrentScalar::_21_24: regVal = 0x32; break;
        case CurrentScalar::_20_24: regVal = 0x36; break;
        case CurrentScalar::_19_24: regVal = 0x33; break;
        case CurrentScalar::_18_24: regVal = 0x3a; break;
        case CurrentScalar::_16_24: regVal = 0x3e; break;
        case CurrentScalar::_14_24: regVal = 0x3f; break;
        case CurrentScalar::_12_24: regVal = 0x10; break;
        case CurrentScalar::_11_24: regVal = 0x11; break;
        case CurrentScalar::_9_24:  regVal = 0x12; break;
        case CurrentScalar::_7_24:  regVal = 0x13; break;
        case CurrentScalar::_0_24:  regVal = 0; break;
        default: break;
    }
    writeByteI2C(IS31FL3209_LEDCTL1 + channel, regVal);
}

void IS31FL3209::setPWM(uint8_t channel, uint8_t duty)
{
    writeByteI2C(IS31FL3209_PWM1 + channel, duty);
}

void IS31FL3209::update()
{
    writeByteI2C(IS31FL3209_UPDATE, 0);
}

void IS31FL3209::setFrequency(Frequency freq)
{
    writeByteI2C(IS31FL3209_OUTFREQ, (uint8_t)freq);
}