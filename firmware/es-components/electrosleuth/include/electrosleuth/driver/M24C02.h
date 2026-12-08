//
//  Created by Jay Coggin on 10/11/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "../platform/GPIO.h"
#include "../platform/Platform.h"
#include "driver/i2c_master.h"

#include <stdint.h>
#include <optional>

// 256-byte I2C EEPROM driver
class M24C02
{
public:
    struct Config {
        i2c_port_num_t i2cPort;
        uint8_t i2cAddr;

        // referred to as !WC in datasheet
        std::optional<es::gpio::Location> writeProtectPin;
    };

    M24C02(Config const& conf)
        : mConfig(conf)
    {
        es::platform::registerI2CDevice(conf.i2cAddr);

        if (mConfig.writeProtectPin) {
            // writes are disabled when this line is high, leave low to be open-kimono for now TODO
            es::gpio::server::registerOutputSync(*mConfig.writeProtectPin, es::gpio::out::Config::activeHighDrive());
            // es::gpio::server::setOutputModeSync(*mConfig.writeProtectPin, es::gpio::Mode::active);
        }
    }

    void writeByte(uint8_t address, uint8_t value)
    {
        es::platform::writeByteI2C(mConfig.i2cAddr, address, value, mConfig.i2cPort);

        while ( !es::platform::i2cDeviceResponsinve(mConfig.i2cPort, mConfig.i2cAddr)) {
            // wait for the device to respond
            usleep(1000);
        }
    }

    void readBytes(uint8_t startAddr, uint8_t* outData, uint8_t len)
    {
        es::platform::readBytesI2C(mConfig.i2cAddr, startAddr, outData, len, mConfig.i2cPort);
    }

private:
    Config const mConfig;
};