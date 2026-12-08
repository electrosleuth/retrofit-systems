//
//  SampleRateConverter.h
//
//  Created by Jay Coggin on 5/20/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "../resample.h"
#include <memory>

struct ResampleContext;

struct _FIR_Filter;
typedef _FIR_Filter FIR_Filter;

template<
    uint16_t NUM_CHANNELS,
    uint32_t NUM_TAPS,
    bool FORCE_INTERNAL_RAM_ALLOCATION
>
class ASRC
{
public:

    void init()
    {
        bool sampleInterpolate = false;
        bool useBlackmanHarris = false;
        _asrc_ctx = resampleInit(NUM_CHANNELS, NUM_TAPS, 256,
            (sampleInterpolate ? SUBSAMPLE_INTERPOLATE : 0) | (useBlackmanHarris ? BLACKMAN_HARRIS : 0), FORCE_INTERNAL_RAM_ALLOCATION);
    }

    ~ASRC()
    {
        if (_asrc_ctx) {
            resampleFree(_asrc_ctx);
        }
    }

    void reset()
    {
        if (_asrc_ctx) {
            resampleReset(_asrc_ctx);
        }
    }

    uint32_t get_required_frames(uint16_t num_out_frames, double ratio) const
    {
        return resampleGetRequiredSamples(_asrc_ctx, num_out_frames, ratio);
    }

    struct Process_Result {
        uint16_t frames_consumed = 0;
        uint16_t frames_generated = 0;
    };

    Process_Result process(float const* const* input, uint16_t numInputFrames, float* const* output, uint16_t numOutputFrames, double ratio)
    {
        Process_Result res;
        auto result = resampleProcess(_asrc_ctx, input, numInputFrames, output, numOutputFrames, ratio);
        res.frames_consumed = result.input_used;
        res.frames_generated = result.output_generated;
        return res;
    }

private:
    ResampleContext* _asrc_ctx = nullptr;
};

class SampleRateConverter
{
public:
    enum class Algorithm : uint8_t {

        // polyphase FIR implementation, most efficient when doing fractional, constant conversions like 44.1k -> 48k
        polyphaseSRC,

        // asynchronous sinc-based converter, required when doing non-constant, irrational conversions such as with drift correction
        davidBryantSincASRC
    };

    struct Config {
        Algorithm algo;

        uint16_t numChannels;
        uint32_t inputSampleRate;
        uint32_t outputSampleRate;

        uint16_t numTaps = 24;

        bool forceInternalRAMAllocation = false;

        // input gain in dB
        float padding_dB = 0.f;
    };

    SampleRateConverter(Config conf);
    ~SampleRateConverter();

    void reset();

    struct ProcessResult {
        uint16_t numSamplesConsumed = 0;
        uint16_t numSamplesGenerated = 0;
    };

    ProcessResult process(float const* const* input, uint16_t numInputFrames, float* const* output, uint16_t numOutputFrames);

    uint16_t getRequiredSamples(uint16_t numberOfFramesToGenerate) const;

    static uint32_t getGCD(uint32_t n1, uint32_t n2);

private:

    ResampleContext* mDBASRCCtx = nullptr;
    FIR_Filter* mPolySRCCtx = nullptr;
    double const mRatio;
};
