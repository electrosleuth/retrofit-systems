//
//  FractionalSRC.h
//
//  Created by Jay Coggin on 2/25/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "src.h"

#include <stdint.h>
#include <stdlib.h>
#include <vector>

namespace sause {

// A polyphase FIR sample rate converter for efficiently changing sample rates by a constant, fractional rate.
//      output_sr = input_sr * { numerator / denominator }
class FractionalSRC
{
public:
    struct Config {
        uint16_t numChannels;
        uint16_t numerator;
        uint16_t denominator;

        // Number of contributing input samples per each output sample.
        // Total filter length = numTaps * numerator.
        // Runtime cost is proportional to numTaps and output sample rate
        // with a numTaps-length dot-product computed for each output sample.
        uint16_t numTaps = 24;

        bool forceInternalRAM = false;
    };

    FractionalSRC(Config const& conf)
    {
        // first arg passed below is _total_ number of taps, so multiply by numerator.
        //
        // The FIR filter generated will be a lowpass to take care of anti-aliasing. The 2nd arg here, scale,
        // determines how much we stretch or contract the sinc, setting the cutoff frequency, which should be the larger of the
        // numerator and denominator.
        //
        // A thorough explanation of this is here: https://gist.github.com/dv1/dfeabd20fd2bcb5f702fdd12dc192c97
        // in the comments in function "compute_polyphase_filter_bank()"
        float* coefficients = src_generate_fir_coeffs(conf.numTaps * conf.numerator, conf.numerator, conf.denominator, 0.f);

        mFilter = src_generate_fir_filter(coefficients, conf.numChannels, conf.numTaps * conf.numerator, conf.numerator, conf.denominator, conf.forceInternalRAM);

        // coefficients are rawdoggin it
        free(coefficients);
    }

    ~FractionalSRC()
    {
        src_free(mFilter);
    }

    int getInputSamplesRequiredForOutput(uint32_t numFramesToGenerate)
    {
        return src_get_samples_required(mFilter, numFramesToGenerate);
    }

    // this will always consume all input samples, and returns how many were generated into the
    // output buffer. It's assumed output[c] is large enough to hold the max that could be produced
    int process(float const* const* input, std::size_t numInputFrames, float* const* output)
    {
        return src_filt(mFilter, input, numInputFrames, output);
    }

private:
    FIR_Filter* mFilter;
};

}