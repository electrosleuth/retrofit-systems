//
//  Created by Jay Coggin on 9/29/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "electrosleuth/platform/Platform.h"
#include "driver/i2c_master.h"

class TMP116
{
public:
    struct Config
    {
        i2c_port_num_t i2cPort;
        uint8_t i2cAddr;
    };

    TMP116(Config const& cfg);

    float getTempCelcius();

private:
    Config const mConfig;
};