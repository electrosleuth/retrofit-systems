//
//  Biquad.h
//
//  Created by Jay Coggin on 4/27/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "esp_dsp.h"
#include <vector>
#include <math.h>

namespace es
{

class Biquad
{
public:

    static constexpr float kSqrt2Over2 = sqrt(2.0) / 2.0;
    static constexpr float kSqrt2= sqrt(2.0);

    enum class Type : uint8_t {
        lowpass,
        highpass,
        lowshelf,
        highshelf,
        parametric,
        butter2LPF,
        butter2HPF,
        linkwitzRileyLPF,
        linkwitzRileyHPF,
    };

    struct Spec {
        Type type;
        uint32_t sampleRate;
        float frequency;
        float q;
        float gain;
    };

    Biquad(Spec const& spec);

    static void designFilter(Spec spec, float* outCoeffs);

    inline void updateCoeffs(float const* coeffs)
    {
        std::copy(coeffs, coeffs + 5, mCoeffs);
    }

    inline void process(float* in, float* out, uint32_t numSamples)
    {
        dsps_biquad_f32(in, out, numSamples, mCoeffs, mYz);
    }

    inline void reset()
    {
        std::fill(mYz, mYz + 1, 0);
    }

private:
    float mCoeffs[5];
    float mYz[2] = {0,0};
};

class MultiBandEQ
{
public:

    struct Config {
        uint8_t numBands;
    };

    MultiBandEQ(Config const& conf);

    void process(float const* in, float* out, uint16_t numFrames);

private:
    Config const mConfig;
    std::vector<Biquad> mBiquads;
    std::vector<Biquad::Spec> mSpecs;
};

};