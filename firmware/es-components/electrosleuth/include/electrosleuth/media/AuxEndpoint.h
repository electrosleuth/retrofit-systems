//
//  Created by Jay Coggin on 3/19/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "Endpoint.h"
#include "sause/clients/Loopback.h"
#include <memory>
#include <functional>

namespace es {
namespace aux {

class Endpoint
{
public:

    struct Config {

        // ADC input where aux comes in
        sause::server::CodecDriver::ADCSource auxInput;

        uint32_t sampleRate;
    };

    Endpoint(Config const& conf)
        : mConfig(conf)
    {}

    media::Endpoint getMediaEndpoint()
    {
        media::Endpoint ep;
        ep.source = media::Source::aux;
        ep.coexType = media::CoexType::foreground;
        ep.executeCommand = [this](media::Command const& cmd) {
            execute(cmd);
        };
        ep.onSetStateChangeCallback = [](media::StateChangedCallback ) {
            // no state to report
            // TODO add optional aux detect support
        };
        ep.getState = []() {
            aux::State state = {
                .cablePluggedIn = true // TODO
            };
            return media::Endpoint::State(state);
        };
        return ep;
    }

    // execute a command async after the sink has been started
    void execute(es::media::Command const& cmd)
    {
        if (std::holds_alternative<es::media::cmd::Activate>(cmd)) {
            sause::Format fmt = {
                .numInChannels = 2,
                .numOutChannels = 2,
                .sampleRate = mConfig.sampleRate,
                .outputType = sause::OutputType::foreground
            };

            sause::LoopbackClient::Config lbConf = {
                .name = "Aux",
                .format = fmt,
                .adcSource = mConfig.auxInput,
                .adcGaindB = 0,
                .onActivation = [this]() {
                    if (mActivateCompletion) {
                        mActivateCompletion();
                        mActivateCompletion = nullptr;
                    }
                },
                .onDeactivation = [this]() {
                    if (mDeactivateCompletion) {
                        mDeactivateCompletion();
                        mDeactivateCompletion = nullptr;
                    }
                }
            };
            mActivateCompletion = std::get<es::media::cmd::Activate>(cmd).onCompletion;
            mLoopClient = std::make_unique<sause::LoopbackClient>(lbConf);
        } else if (std::holds_alternative<es::media::cmd::Deactivate>(cmd)) {
            mDeactivateCompletion = std::get<es::media::cmd::Deactivate>(cmd).onCompletion;
            mLoopClient = nullptr;
        }
    }

private:
    Config const mConfig;
    std::unique_ptr<sause::LoopbackClient> mLoopClient;
    std::function<void(void)> mActivateCompletion = nullptr;
    std::function<void(void)> mDeactivateCompletion = nullptr;
};

}
}