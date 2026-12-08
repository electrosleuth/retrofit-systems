//
//  Loopback.cpp
//
//  Created by Jay Coggin on 5/27/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "clients/Loopback.h"

namespace sause {

using namespace std;

LoopbackClient::LoopbackClient(Config conf)
    : mConfig(conf)
{
    sause::Client::Config clientConf = {
        .name = mConfig.name,
        .renderCallbackStackSize = 2048
    };

    sause::Client::Callbacks callbacks = {
        .allocate = [this](sause::Error err, uint32_t sampleRate, uint16_t bufferSize) {
            if (sause::server::getCodecDriver()) {
                sause::server::getCodecDriver()->setADCSource(mConfig.adcSource, mConfig.adcGaindB);
            }
            if (mConfig.onActivation) {
                mConfig.onActivation();
            }
        },
        .process = [this](float** inputs, float** outputs, uint16_t numSamples, sause::Timestamp const& ts) {

            // copy all inputs directly to outputs
            // in the case of a mismatch, input channels are truncated or looped to fill all output channels
            uint8_t numInChannels = mConfig.format.numInChannels;
            for (int i = 0; i < mConfig.format.numOutChannels; i++) {
                std::copy(inputs[i % numInChannels], inputs[i % numInChannels] + numSamples, outputs[i]);
            }
        },
        .deallocate = [this]() {
            if (mConfig.onDeactivation) {
                mConfig.onDeactivation();
            }
        }
    };

    mAudioClient = make_unique<sause::Client>(clientConf, callbacks, mConfig.format);
}

}   // namespace sause