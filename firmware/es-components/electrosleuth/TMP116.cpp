//
//  Created by Jay Coggin on 9/29/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "driver/TMP116.h"
#include "electrosleuth/platform/CRLog.h"

int16_t convertToNativeInt16(uint16_t value) {
    // Check the sign bit (most significant bit)
    if (value & 0x8000) {
        // It's a negative number, apply two's complement
        return static_cast<int16_t>(-(0x10000 - value));
    } else {
        // It's a positive number
        return static_cast<int16_t>(value);
    }
}

TMP116::TMP116(Config const& cfg)
    : mConfig(cfg)
{
}

float TMP116::getTempCelcius()
{
    uint8_t rawData[2];
    es::platform::readBytesI2C(mConfig.i2cAddr, 0, (uint8_t*)&rawData, 2);

    uint16_t rawValue = rawData[0] << 8 | rawData[1];
    int16_t intVal = convertToNativeInt16(rawValue);

    return (float)intVal * .0078125f;
}