//
//  Created by Jay Coggin on 4/29/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "OESource.h"
#include "main.h"
#include "electrosleuth/platform/GPIO.h"
#include "electrosleuth/platform/CRLog.h"

namespace es {

#define LOGTAG "OEAUD"

using namespace es;
using namespace std;

OESource::OESource(Config const& conf)
    : mConfig(conf)
{
}

media::Endpoint OESource::getMediaEndpoint()
{
    media::Endpoint mep;
    mep.source = media::Source::oe;
    mep.onSetStateChangeCallback = [](media::StateChangedCallback ) {
        // we don't get any async updates from the tuner, no need for the callback
    };  
    mep.executeCommand = [this](media::Command const& cmd) {
        executeMediaCommand(cmd);
    };
    mep.getState = []() {

        // dummy return, we don't know what band it is, but also don't care
        oe::State oeState;
        oeState.source = oe::Source::fm;
        return media::Endpoint::State(oeState);
    };
    return mep;
}

void OESource::activate(std::function<void(void)> completion)
{
    mActivateCompletion = completion;

    sause::Format fmt = {
        .numInChannels = (uint16_t)(mIsMonoInput ? 1 : 2),
        .numOutChannels = 2,
        .sampleRate = rsbt::opts.sause_serverSampleRate,
        .outputType = sause::OutputType::foreground
    };
    sause::LoopbackClient::Config lbConf = {
        .name = "OE",
        .format = fmt,
        .adcSource = sause::server::CodecDriver::ADCSource::lineIn1,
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
    mLoopClient = std::make_unique<sause::LoopbackClient>(lbConf);
}

void OESource::deactivate(std::function<void(void)> completion)
{
    mDeactivateCompletion = completion;
    mLoopClient = nullptr;
}

void OESource::executeMediaCommand(media::Command const& cmd)
{
    if (holds_alternative<media::cmd::Activate>(cmd)) {
        activate(std::get<media::cmd::Activate>(cmd).onCompletion);
    } else if (holds_alternative<media::cmd::Deactivate>(cmd)) {
        deactivate(std::get<media::cmd::Deactivate>(cmd).onCompletion);
    }
}

}