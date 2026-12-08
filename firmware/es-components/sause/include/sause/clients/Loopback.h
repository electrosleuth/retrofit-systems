//
//  Loopback.h
//
//  Created by Jay Coggin on 5/27/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "sause/Client.h"
#include "sause/Types.h"
#include "sause/Server.h"

#include <functional>

namespace sause {

class LoopbackClient
{
public:

    struct Config {
        std::string name;
        sause::Format format;
        sause::server::CodecDriver::ADCSource adcSource;
        float adcGaindB;
        std::function<void(void)> onActivation;
        std::function<void(void)> onDeactivation;
    };
    LoopbackClient(Config conf);

private:
    Config const mConfig;
    std::unique_ptr<sause::Client> mAudioClient;
};

}   // namespace sause