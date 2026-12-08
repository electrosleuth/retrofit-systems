//
//  RSBTOutputPlugin.h
//
//  Created by Jay Coggin on 4/8/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "sause/Server.h"
#include "sause/Types.h"

#include "electrosleuth/utility/FifoQueue.h"
#include "electrosleuth/dsp/Biquad.h"
#include "electrosleuth/dsp/Limiter.h"

#include <utility>
#include <variant>
#include <array>
#include <array>
#include <map>
#include <memory>

namespace es {

template<   uint32_t SAMPLE_RATE,
            uint32_t BLOCK_SIZE>
class RSBTOutputPlugin : public sause::server::OutputPlugin
{
    using BQCoeffs = std::array<float, 5>;
    using BQState = std::array<float, 2>;

    enum class RTParameter : uint8_t {
        eqEnable,
        eqCoeffsBand0,
        eqCoeffsBand1,
        eqCoeffsBand2,
        eqCoeffsBand3,
        eqCoeffsBand4,
    };

    using RTParamValue = std::variant<bool, float, BQCoeffs, int>;
    using ParamValuePair = std::pair<RTParameter, RTParamValue>;

public:

    static constexpr uint8_t NUM_EQ_BANDS = 5;

    void init()
    {
        // zero all the EQ states
        for (auto& ch : mEQBQs) {
            for (auto& band : ch) {
                band.fill(0.f);
            }
        }

        // create our 5-band EQ
        Biquad::Spec spec = {
            .type = Biquad::Type::lowshelf,
            .sampleRate = SAMPLE_RATE,
            .frequency = 300,
            .q = Biquad::kSqrt2Over2,
            .gain = 0
        };

        BQCoeffs coeffs;
        Biquad::designFilter(spec, coeffs.data());
        mEQCoeffs[0] = coeffs;

        spec.type = Biquad::Type::parametric;
        spec.frequency = 600;
        Biquad::designFilter(spec, coeffs.data());
        mEQCoeffs[1] = coeffs;

        spec.frequency = 2000;
        Biquad::designFilter(spec, coeffs.data());
        mEQCoeffs[2] = coeffs;

        spec.frequency = 4000;
        Biquad::designFilter(spec, coeffs.data());
        mEQCoeffs[3] = coeffs;

        spec.type = Biquad::Type::highshelf;
        spec.frequency = 5000;
        Biquad::designFilter(spec, coeffs.data());
        mEQCoeffs[4] = coeffs;

        StereoLimiter::Config limConf = {
            .sampleRateHz = SAMPLE_RATE,
            .blockSize = BLOCK_SIZE,
            .thresholddB = -0.01f,
            .attackTimeMs = 5.f,
            .holdTimeMs = 10.f,
            .releaseTimeMs = 20.f,
        };
        mOutputLimiter = intram_make_unique<StereoLimiter>(limConf);
        assert(mOutputLimiter.get());
    }

    uint32_t getNumOutChannels() override
    {
        return 2;
    }

    void setParameter(sause::DSPParameter param, sause::DSPParameterValue value) override
    {
        using DSPParameter = sause::DSPParameter;

        mParamValues[param] = value;
        switch (param) {
            case DSPParameter::eqEnable:
                mParamChangeQueue.enqueue(ParamValuePair(RTParameter::eqEnable, std::get<bool>(value)));
                break;
            case DSPParameter::eqFrequencyBand0:
            case DSPParameter::eqFrequencyBand1:
            case DSPParameter::eqFrequencyBand2:
            case DSPParameter::eqFrequencyBand3:
            case DSPParameter::eqFrequencyBand4:
            {
                uint8_t band = (uint8_t)param - (uint8_t)DSPParameter::eqFrequencyBand0;
                auto corresGainParam = (DSPParameter)((uint8_t)DSPParameter::eqGainBand0 + band);
                if (mParamValues.find(corresGainParam) == mParamValues.end()) {
                    mParamValues[corresGainParam] = float(0.f);
                }
                Biquad::Spec spec = {
                    .type = band == 0 ? Biquad::Type::lowshelf : (band == NUM_EQ_BANDS - 1 ? Biquad::Type::highshelf : Biquad::Type::parametric),
                    .sampleRate = SAMPLE_RATE,
                    .frequency = std::get<float>(value),
                    .q = Biquad::kSqrt2Over2,
                    .gain = std::get<float>(mParamValues[(DSPParameter)((uint8_t)DSPParameter::eqGainBand0 + band)])
                };
                BQCoeffs coeffs;
                Biquad::designFilter(spec, coeffs.data());
                mParamChangeQueue.enqueue(ParamValuePair((RTParameter)((uint8_t)RTParameter::eqCoeffsBand0 + band), coeffs));
                break;
            }
            case DSPParameter::eqGainBand0:
            case DSPParameter::eqGainBand1:
            case DSPParameter::eqGainBand2:
            case DSPParameter::eqGainBand3:
            case DSPParameter::eqGainBand4:
            {
                uint8_t band = (uint8_t)param - (uint8_t)DSPParameter::eqGainBand0;
                auto corresFreqParam = (DSPParameter)((uint8_t)DSPParameter::eqFrequencyBand0 + band);
                if (mParamValues.find(corresFreqParam) == mParamValues.end()) {
                    mParamValues[corresFreqParam] = 1000.f;
                }
                Biquad::Spec spec = {
                    .type = band == 0 ? Biquad::Type::lowshelf : (band == NUM_EQ_BANDS - 1 ? Biquad::Type::highshelf : Biquad::Type::parametric),
                    .sampleRate = SAMPLE_RATE,
                    .frequency =  std::get<float>(mParamValues[(DSPParameter)((uint8_t)DSPParameter::eqFrequencyBand0 + band)]),
                    .q = Biquad::kSqrt2Over2,
                    .gain = std::get<float>(value)
                };
                BQCoeffs coeffs;
                Biquad::designFilter(spec, coeffs.data());
                mParamChangeQueue.enqueue(ParamValuePair((RTParameter)((uint8_t)RTParameter::eqCoeffsBand0 + band), coeffs));
                break;
            }
            default:
                break;
        };
    }

    void debugPrintBQState()
    {
        for (uint8_t b = 0; b < NUM_EQ_BANDS; b++) {
            printf("EQ COEFFS %d: %.2f %.2f %.2f %.2f %.2f\n", b,
                mEQCoeffs[b][0], mEQCoeffs[b][1], mEQCoeffs[b][2], mEQCoeffs[b][3], mEQCoeffs[b][4]);
            for (uint8_t c = 0; c < kNumInChannels; c++) {
                printf("    EQ ST %d %d: %.2f %.2f\n", b, c, mEQBQs[c][b][0], mEQBQs[c][b][1]);
            }
        }
    }

    void applyParameter(ParamValuePair const& p)
    {
        switch (p.first) {
            case RTParameter::eqEnable:
                mEQEnabled = std::get<bool>(p.second);
                break;
            case RTParameter::eqCoeffsBand0:
            case RTParameter::eqCoeffsBand1:
            case RTParameter::eqCoeffsBand2:
            case RTParameter::eqCoeffsBand3:
            case RTParameter::eqCoeffsBand4:
                std::copy(std::get<BQCoeffs>(p.second).data(), std::get<BQCoeffs>(p.second).data() + 5, mEQCoeffs[(uint8_t)p.first - (uint8_t)RTParameter::eqCoeffsBand0].data());
                break;
            default:
                break;
        }
    }

    /*

        Stereo In-Out system-wide plugin applied to all output audio on the RS-1 platform.

        ioBuffers is expected to have 2 channels of numFrames samples each. Processing happens in-place.
        We also generate a mono system reference signal in outMonoRef.

        We apply a 5-band EQ, then a stereo limiter that kicks in when the EQ is adding positive gain and the signal goes outside [-1, 1].
    */

    void process(float** ioBuffers, float* outMonoRef, uint16_t numFrames, sause::Timestamp const& ts) override
    {
        // apply any pending parameter changes
        while (auto p = mParamChangeQueue.dequeue()) {
            applyParameter(*p);
        }

        // stereo 5-band EQ, if enabled. Limiter only needs to run if EQ is enabled, otherwise there are no sources of positive gain on the signal to take it above 0 dBFS
        if (mEQEnabled) {
            for (uint8_t c = 0; c < kNumInChannels; c++) {
                for (uint8_t b = 0; b < NUM_EQ_BANDS; b++) {
                    dsps_biquad_f32(ioBuffers[c], ioBuffers[c], numFrames, mEQCoeffs[b].data(), mEQBQs[c][b].data());
                }
            }

            // apply the stereo limiter in-place
            mOutputLimiter->process(ioBuffers, numFrames, mScratchBuffer, mScratchBufferSize);
        }

        // sum full-range stereo to mono and normalize to create our mono reference output
        dsps_add_f32(ioBuffers[0], ioBuffers[1], outMonoRef, numFrames, 1, 1, 1);
        dsps_mulc_f32(outMonoRef, outMonoRef, numFrames, 0.5f, 1, 1);
    }

    virtual void setScratchBuffer(float* buffer, uint32_t size) override
    {
        mScratchBuffer = buffer;
        mScratchBufferSize = size;
    }

    virtual uint16_t getLatencyFrames() override
    {
        return mOutputLimiter->getLatencyFrames();
    }

private:

    static constexpr uint8_t kNumInChannels = 2;

    std::map<sause::DSPParameter, sause::DSPParameterValue> mParamValues;

    FifoQueue<ParamValuePair, 20> mParamChangeQueue;
    std::array<std::array<BQState, NUM_EQ_BANDS>, kNumInChannels> mEQBQs;
    std::array<BQCoeffs, NUM_EQ_BANDS> mEQCoeffs;
    std::unique_ptr<StereoLimiter> mOutputLimiter;
    float* mScratchBuffer = nullptr;
    uint32_t mScratchBufferSize = 0;

    // variables below are used only during the process() call
    bool mEQEnabled = false;
    bool sNanOccured = false;
};

}