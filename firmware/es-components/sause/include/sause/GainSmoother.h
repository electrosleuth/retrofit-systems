//
//  GainSmoother.h
//
//  Created by Jay Coggin on 5/15/22.
//  SPDX-FileCopyrightText: 2021 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "ESP32Allocators.h"

#include <stdint.h>
#include <vector>

namespace sause {

class GainSmoother
{
public:
    GainSmoother(uint32_t sampleRate, float dBPerSec = 250.f, float initialGaindB = -80.f);
    void setRampSpeed(float dbPerSec);
    void setTargetdB(float targetGaindB);

    bool isSettled() const        { return mSettled; }

    float process();

private:

    uint32_t const mSampleRate;
    float mTargetdB;
    float mRampeddB;
    bool mSettled = false;
    float mGainStepdB = 0.f;
};

class LevelDetector
{
public:
    enum class Algorithm : uint8_t {
        rms,
        abs
    };

    struct Config {
        Algorithm algorithm;
        uint16_t numChannels;
        float attackTC;
        float releaseTC;
        float* scratchBuffer;
    };

    LevelDetector(Config const conf);

    void process(float** inputs, uint16_t numFrames);

    float getLeveldB(uint16_t channel);

private:
    Config const mConfig;
    intram_vector<float> mLevels;
};

}   // namespace sause