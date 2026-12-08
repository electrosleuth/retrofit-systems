//
//  SampleRateConverter.cpp
//
//  Created by Jay Coggin on 5/20/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "src.h"

#include "SampleRateConverter.h"
#include <assert.h>
#include <limits>
#include <algorithm>

SampleRateConverter::SampleRateConverter(Config conf)
    : mRatio ((double)conf.outputSampleRate / (double) conf.inputSampleRate)
{
    

    switch (conf.algo) {
        case Algorithm::polyphaseSRC:
        {
            uint32_t sampleRateGCD = getGCD(conf.inputSampleRate, conf.outputSampleRate);
            uint16_t numerator = (uint16_t)(conf.outputSampleRate / sampleRateGCD);
            uint16_t denominator = (uint16_t)(conf.inputSampleRate / sampleRateGCD);

            // first arg passed below is _total_ number of taps, so multiply by numerator.
            //
            // The FIR filter generated will be a lowpass to take care of anti-aliasing. The 2nd arg here, scale,
            // determines how much we stretch or contract the sinc, setting the cutoff frequency, which should be the larger of the
            // numerator and denominator.
            //
            // A thorough explanation of this is here: https://gist.github.com/dv1/dfeabd20fd2bcb5f702fdd12dc192c97
            // in the comments in function "compute_polyphase_filter_bank()"
            float* coefficients = src_generate_fir_coeffs(conf.numTaps * numerator, numerator, denominator, conf.padding_dB);

            mPolySRCCtx = src_generate_fir_filter(coefficients, conf.numChannels, conf.numTaps * numerator, numerator, denominator, conf.forceInternalRAMAllocation);

            // coefficients are rawdoggin it
            free(coefficients);
            break;
        }
        case Algorithm::davidBryantSincASRC:
        {
            bool sampleInterpolate = false;
            bool useBlackmanHarris = false;
            mDBASRCCtx = resampleInit(conf.numChannels, conf.numTaps, 256,
                (sampleInterpolate ? SUBSAMPLE_INTERPOLATE : 0) | (useBlackmanHarris ? BLACKMAN_HARRIS : 0), conf.forceInternalRAMAllocation);
            break;
        }
        default:
            break;
    }
}

SampleRateConverter::~SampleRateConverter()
{
    if (mDBASRCCtx) {
        resampleFree(mDBASRCCtx);
    } else if (mPolySRCCtx) {
        src_free(mPolySRCCtx);
    }
}

uint32_t SampleRateConverter::getGCD(uint32_t n1, uint32_t n2)
{
    uint32_t gcd = 0;
    for(uint32_t i = 1; i <= n1 && i <= n2; i++) {
        // Checks if i is factor of both integers
        if(n1 % i == 0 && n2 % i == 0){
            gcd = i;
        }
    }
    return gcd;
}

void SampleRateConverter::reset()
{
    if (mDBASRCCtx) {
        resampleReset(mDBASRCCtx);
    }
}

SampleRateConverter::ProcessResult SampleRateConverter::process(float const* const* input, uint16_t numInputFrames, float* const* output, uint16_t numOutputFrames)
{
    ProcessResult procRes;
    if (mDBASRCCtx) {
        auto result = resampleProcess(mDBASRCCtx, input, numInputFrames, output, numOutputFrames, mRatio);
        procRes.numSamplesConsumed = result.input_used;
        procRes.numSamplesGenerated = result.output_generated;
    } else if (mPolySRCCtx) {
        auto framesGenerated = src_filt(mPolySRCCtx, input, numInputFrames, output);
        procRes.numSamplesConsumed = numInputFrames;
        procRes.numSamplesGenerated = framesGenerated;
        assert(numOutputFrames == framesGenerated);
    }
    return procRes;
}

uint16_t SampleRateConverter::getRequiredSamples(uint16_t numOutputFrames) const
{
    if (mDBASRCCtx) {
        return resampleGetRequiredSamples(mDBASRCCtx, numOutputFrames, mRatio);
    } else if (mPolySRCCtx) {
        return src_get_samples_required(mPolySRCCtx, numOutputFrames);
    } else {
        assert(0);
    }
}
