////////////////////////////////////////////////////////////////////////////
//                          **** RESAMPLE ****                            //
//                      Sinc-based Audio Resampler                        //
//                Copyright (c) 2006 - 2021 David Bryant.                 //
//                          All Rights Reserved.                          //
//      Distributed under the BSD Software License (see license.txt)      //
////////////////////////////////////////////////////////////////////////////

// resample.h

#pragma once

#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdbool.h>

#define SUBSAMPLE_INTERPOLATE   0x1
#define BLACKMAN_HARRIS         0x2


#ifdef __cplusplus
extern "C" {
#endif

struct ResampleContext {
    int numChannels, numSamples, numFilters, numTaps, inputIndex, flags;
    float **buffers, **filters;
    double outputOffset;
    double outputOffsetInc;
};

struct ResampleResult {
    unsigned int input_used, output_generated;
};

struct ResampleContext *resampleInit (int numChannels, int numTaps, int numFilters, int flags, bool forceInternalRAM);
struct ResampleResult resampleProcess (struct ResampleContext *cxt, const float *const *input, int numInputFrames, float *const *output, int numOutputFrames, double ratio);
unsigned int resampleGetRequiredSamples (struct ResampleContext *cxt, int numOutputFrames, double ratio);
unsigned int resampleGetExpectedOutput (struct ResampleContext *cxt, int numInputFrames, double ratio);
double resampleGetPosition (struct ResampleContext *cxt);
void resampleReset (struct ResampleContext *cxt);
void resampleFree (struct ResampleContext *cxt);

#ifdef __cplusplus
}
#endif
