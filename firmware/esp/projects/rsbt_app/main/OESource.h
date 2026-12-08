//
//  Created by Jay Coggin on 4/29/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "electrosleuth/media/MediaCenter.h"
#include "electrosleuth/platform/GPIO.h"
#include "sause/clients/Loopback.h"

#include <memory>
#include <functional>

namespace es {

class OESource
{
public:

    struct Config {
    };

    OESource(Config const& conf);

    void setInputIsMono(bool isMono) { mIsMonoInput = isMono; }

    es::media::Endpoint getMediaEndpoint();

private:
    void executeMediaCommand(es::media::Command const& cmd);
    void activate(std::function<void(void)> completion);
    void deactivate(std::function<void(void)> completion);

    Config const mConfig;
    std::unique_ptr<sause::LoopbackClient> mLoopClient;
    std::function<void(void)> mActivateCompletion = nullptr;
    std::function<void(void)> mDeactivateCompletion = nullptr;

    bool mIsMonoInput = false;
};

}