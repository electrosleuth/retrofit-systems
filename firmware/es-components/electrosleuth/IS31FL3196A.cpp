//
//  Created by Jay Coggin on 9/4/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "driver/IS31FL3196A.h"
#include "platform/Platform.h"

static constexpr uint8_t IS31FL3196A_SHUTDOWN   = 0;
static constexpr uint8_t IS31FL3196A_LEDCTL     = 1;
static constexpr uint8_t IS31FL3196A_CONFIG1    = 3;
static constexpr uint8_t IS31FL3196A_CONFIG2    = 4;
static constexpr uint8_t IS31FL3196A_RAMP       = 5;
static constexpr uint8_t IS31FL3196A_BREATH     = 6;
static constexpr uint8_t IS31FL3196A_PWM1       = 7;
static constexpr uint8_t IS31FL3196A_PWM2       = 8;
static constexpr uint8_t IS31FL3196A_PWM3       = 9;
static constexpr uint8_t IS31FL3196A_PWM4       = 0xA;
static constexpr uint8_t IS31FL3196A_PWM5       = 0xB;
static constexpr uint8_t IS31FL3196A_PWM6       = 0xC;
static constexpr uint8_t IS31FL3196A_DUPDATE    = 0x10;
static constexpr uint8_t IS31FL3196A_TO         = 0x11;
static constexpr uint8_t IS31FL3196A_TUPDATE    = 0x26;
static constexpr uint8_t IS31FL3196A_RESET      = 0xFF;


IS31FL3196A::IS31FL3196A(Config const& conf)
    : mConfig(conf)
{
    es::platform::registerI2CDevice(conf.i2cAddr);

    setShutdown(false);

    // setup chip for PWM control with all the audio modulation built-in stuff disabled
    writeByteI2C(IS31FL3196A_CONFIG1, 0x02);
}

void IS31FL3196A::writeByteI2C(uint8_t reg_addr, uint8_t value)
{
    es::platform::writeByteI2C(mConfig.i2cAddr, reg_addr, value, mConfig.i2cPort);
}

void IS31FL3196A::setShutdown(bool sd)
{
    writeByteI2C(IS31FL3196A_SHUTDOWN, !sd);
}

void IS31FL3196A::setMaxCurrent(Current im)
{
    uint8_t imax = (uint8_t)im;
    uint8_t regVal = (imax << 4) | imax;
    writeByteI2C(IS31FL3196A_SHUTDOWN, regVal);
}

void IS31FL3196A::setPWM(uint8_t channel, uint8_t pwm)
{
    writeByteI2C(IS31FL3196A_PWM1 + (channel - 1), pwm);
}