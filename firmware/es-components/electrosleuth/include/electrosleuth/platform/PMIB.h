//
//  PMIB.h
//
//  Created by Jay Coggin on 10/29/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "Platform.h"
#include "../driver/M24C02.h"
#include "driver/i2c_master.h"

namespace es {

// PMIB = Platform Module Integation Board
struct PMIBInfo
{
    uint8_t version;
    platform::ProductId productId;
    uint32_t productFlags;
    std::string serialNumber;

    bool operator==(PMIBInfo const& rhs) const
    {
        return version == rhs.version &&
            productId == rhs.productId &&
            productFlags == rhs.productFlags &&
            serialNumber == rhs.serialNumber;
    }
};

class PMIBReader
{
public:

    struct Config {
        i2c_port_num_t i2cPort;

        uint8_t i2cAddress;

        // referred to as !WC in datasheet
        std::optional<es::gpio::Location> writeProtectPin;
    };

    PMIBReader(Config const conf)
        : mEEPROM(M24C02::Config{conf.i2cPort, conf.i2cAddress, conf.writeProtectPin})
    {
        
    }

    PMIBInfo readInfo()
    {
        PMIBRawData rawData;
        mEEPROM.readBytes(0, (uint8_t*)&rawData, sizeof(rawData));
        PMIBInfo info = {
            .version = rawData.version,
            .productId = (platform::ProductId)rawData.productId,
            .productFlags = rawData.productFlags,
            .serialNumber = rawData.serialNumber
        };
        return info;
    }

    void writeInfo(PMIBInfo info)
    {
        PMIBRawData rawData = {
            .version = info.version,
            .productId = (uint32_t)info.productId,
            .productFlags = info.productFlags,
            .serialNumber = {0}
        };

        // copy the serial over
        for (uint8_t i = 0; i < sizeof(rawData.serialNumber); i++) {
            rawData.serialNumber[i] = info.serialNumber[i];
        }
        if (info.serialNumber.size() < sizeof(rawData.serialNumber)) {
            rawData.serialNumber[info.serialNumber.size()] = '\0';
        }
        for (uint8_t i = 0; i < sizeof(PMIBRawData); i++) {
            mEEPROM.writeByte(i, ((uint8_t*)&rawData)[i]);
        }
    }

private:

    struct PMIBRawData
    {
        uint8_t version;
        uint32_t productId;
        uint32_t productFlags;
        char serialNumber[16];
    };
    M24C02 mEEPROM;
};

}   // namespace es