//
//  GainSmoother.cpp
//
//  Created by Jay Coggin on 5/15/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "GainSmoother.h"
#include <assert.h>
#include "esp_dsp.h"
#include <math.h>

namespace sause {

// to avoid needing to compute a powf() call for 10^(dB/20) every sample, we use a lookup table and interpolate between
static constexpr float kdBToLinTable[] = {
    -119.9f, 0.f,
    -90.f, 0.00003162277f,
    -60.f, 0.001f,
    -50.f, 0.00316227766f,
    -40.f, 0.01f,
    -35.f, 0.0177827941f,
    -30.f, 0.0316227766f,
    -25.f, 0.05623413251f,
    -21.f, 0.08912509381f,
    -18.f, 0.12589254117f,
    -15.f, 0.177827941f,
    -12.f, 0.25118864315f,
    -9.f, 0.35481338923f,
    -6.f, 0.50118723362f,
    -5.f, 0.56234132519f,
    -4.f, 0.63095734448f,
    -3.f, 0.70794578438f,
    -2.f, 0.79432823472f,
    -1.f, 0.89125093813f,
    -0.5f, 0.94406087628f,
    -0.001f, 1.f,
};

static constexpr uint16_t kNumTableEntries = sizeof(kdBToLinTable) / (2 * sizeof(float));

float linFromdB(float dB)
{
    if (dB <= kdBToLinTable[0]) {
        return kdBToLinTable[1];
    }
    if (dB >= kdBToLinTable[2 * (kNumTableEntries - 1)]) {
        return kdBToLinTable[2 * (kNumTableEntries - 1) + 1];
    }

    // linear interpolation between (2) dB -> lin anchor points from our table
    uint16_t i = 0;
    while (1) {
        if (dB >= kdBToLinTable[i] && dB < kdBToLinTable[i + 2]) {
            float xFrac = (dB - kdBToLinTable[i]) / (kdBToLinTable[i + 2] - kdBToLinTable[i]);
            return kdBToLinTable[i + 1] + xFrac * (kdBToLinTable[i + 3] - kdBToLinTable[i + 1]);
        }
        i += 2;
    }
    return 0.f;
}

GainSmoother::GainSmoother(uint32_t sampleRate, float dBPerSec, float initialGaindB)
    : mSampleRate(sampleRate)
    , mTargetdB(initialGaindB)
    , mRampeddB(initialGaindB)
{
    setRampSpeed(dBPerSec);
}

void GainSmoother::setRampSpeed(float dBPerSec)
{
    mGainStepdB = dBPerSec / mSampleRate;
}

void GainSmoother::setTargetdB(float targetGaindB)
{
    mTargetdB = targetGaindB;
    mSettled = false;
}

float GainSmoother::process()
{
    if (!mSettled) {
        if (mRampeddB < mTargetdB) {
            mRampeddB += mGainStepdB;

            if (mRampeddB >= mTargetdB) {
                mRampeddB = mTargetdB;
                mSettled = true;
            }
        } else {
            mRampeddB -= mGainStepdB;

            if (mRampeddB <= mTargetdB) {
                mRampeddB = mTargetdB;
                mSettled = true;
            }
        }
    }
    return linFromdB(mRampeddB);
}

LevelDetector::LevelDetector(Config const conf)
    : mConfig(conf)
    , mLevels(conf.numChannels, 0)
{
}

void LevelDetector::process(float** inputs, uint16_t numFrames)
{
    for (uint16_t c = 0; c < mConfig.numChannels; c++) {

        if (mConfig.algorithm == Algorithm::rms) {

            // square the input into the scratch
            dsps_mul_f32(inputs[c], inputs[c], mConfig.scratchBuffer, numFrames, 1, 1, 1);
        } else if (mConfig.algorithm == Algorithm::abs) {

            // absolute value the input into scratch
            for (uint16_t f = 0; f < numFrames; f++) {
                mConfig.scratchBuffer[f] = inputs[c][f] >= 0.f ? inputs[c][f] : -1.f * inputs[c][f];
            }
        }

        // apply our one-pole low-pass IIR filter with our attack and release time constants accordingly
        float y_z1 = mLevels[c];
        for (uint16_t f = 0; f < numFrames; f++) {
            float x = mConfig.scratchBuffer[f];
            float tc = x >= y_z1 ? mConfig.attackTC : mConfig.releaseTC;
            y_z1 = tc * y_z1 + (1.f - tc) * x;
        }

        // saved level is the last output
        mLevels[c] = y_z1;
    }
}

// This is a fast approximation to log2()
// Y = C[0]*F*F*F + C[1]*F*F + C[2]*F + C[3] + E;
static float log2f_approx(float X) {
    if (X == 0.f) {
        return -INFINITY;
    }

    float Y, F;
    int E;
    F = frexpf(fabsf(X), &E);
    Y = 1.23149591368684f;
    Y *= F;
    Y += -4.11852516267426f;
    Y *= F;
    Y += 6.02197014179219f;
    Y *= F;
    Y += -3.13396450166353f;
    Y += E;
    return(Y);
}

#define log10f_fast(x)  (log2f_approx(x)*0.3010299956639812f)

float LevelDetector::getLeveldB(uint16_t channel)
{
    assert(channel < mConfig.numChannels);

    static constexpr float kSilenceLeveldB = -120.f;
    if (mLevels[channel] <= 0.f) {
        return kSilenceLeveldB;
    }

    if (mConfig.algorithm == Algorithm::rms) {
        // convert to db and perform square root of mean squared in db domain, which turns it into a divide by 2, so only multiply by 10
        float leveldB = 10.f * log10f_fast(mLevels[channel]);
        return leveldB;
    } else if (mConfig.algorithm == Algorithm::abs) {
        return 20.f * log10f_fast(mLevels[channel]);
    }
    return mLevels[channel];
}

}   // namespace sause