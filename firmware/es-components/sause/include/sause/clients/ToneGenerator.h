//
//  ToneGenerator.h
//
//  Created by Jay Coggin on 5/27/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "sause/Client.h"
#include "sause/Types.h"
#include "sause/Server.h"

#include <vector>

namespace sause {

class ToneGeneratorClient
{
public:
    struct Config {
        sause::Format format;
        float sineFreq = 440;
        float gaindB = 0;

        // play 1 period of the sine wave followed by this many periods of silence (0 for regular, continuous tone).
        // Useful for latency/delay measurements
        uint16_t interPeriodSilenceFrames = 0;

        bool doInterPeriodRoundRobin = false;
    };
    ToneGeneratorClient(Config conf);

private:
    std::unique_ptr<sause::Client> mAudioClient;

    std::vector<float> mSineTable;
    uint32_t mSineInd = 0;
    int32_t mInterSilenceFrameInd = -1;
    uint8_t mInterPeriodRoundRobinChInd = 0;
};

}   // namespace sause