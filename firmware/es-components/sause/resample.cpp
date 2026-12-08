////////////////////////////////////////////////////////////////////////////
//                          **** RESAMPLE ****                            //
//                      Sinc-based Audio Resampler                        //
//                Copyright (c) 2006 - 2021 David Bryant.                 //
//                          All Rights Reserved.                          //
//      Distributed under the BSD Software License (see license.txt)      //
////////////////////////////////////////////////////////////////////////////

// resample.c

#include "resample.h"

#if CONFIG_IDF_TARGET_ESP32
#include "esp_heap_caps.h"
#include "esp_dsp.h"
#endif

#ifndef M_PI
#define M_PI 3.14159265358979324
#endif

#pragma GCC push_options
#pragma GCC optimize("Ofast")

static void init_filter (float *filter, double fraction, int filter_len, int flags)
{
    const double a0 = 0.35875;
    const double a1 = 0.48829;
    const double a2 = 0.14128;
    const double a3 = 0.01168;
    double filter_sum;
    int i;

    // "dist" is the absolute distance from the sinc maximum to the filter tap to be calculated, in radians
    // "ratio" is that distance divided by half the tap count such that it reaches π at the window extremes

    // Note that with this scaling, the odd terms of the Blackman-Harris calculation appear to be negated
    // with respect to the reference formula version.

    for (i = 0; i < filter_len; ++i) {
        double dist = fabs ((filter_len / 2 - 1) + fraction - i) * M_PI;
        double ratio = dist / (filter_len / 2);
        double value;

        if (dist != 0.0) {
            value = sin (dist) / dist;

            if (flags & BLACKMAN_HARRIS)
                value *= a0 + a1 * cos (ratio) + a2 * cos (2 * ratio) + a3 * cos (3 * ratio);
            else
                value *= 0.5 * (1.0 + cos (ratio));     // Hann window
        }
        else
            value = 1.0;

        filter [i] = value;
    }

    filter_sum = 0.0;

    for (i = 0; i < filter_len; ++i)
        filter_sum += filter [i];

    if (filter_sum != 1.0) {
        double scaler = 1.0 / filter_sum;

        filter_sum = 0.0;

        for (i = 0; i < filter_len; ++i)
            filter_sum += filter [i] *= scaler;
    }
}

static float apply_filter (float *A, float *B, int num_taps)
{
#if CONFIG_IDF_TARGET_ESP32
    float sum;
    dsps_dotprod_f32_ae32(A, B, &sum, num_taps);
    return sum;
#else
    float sum = 0.f;

    while (num_taps--)
        sum += *A++ * *B++;

    return sum;
#endif
}

static float subsample_no_interpolate (struct ResampleContext *cxt, float *source, double offset)
{
    // return 0.f;

    source += (int) floor (offset);
    offset -= floor (offset);

    if (offset == 0.0)
        return *source;

    return apply_filter (
        cxt->filters [(int) floor (offset * cxt->numFilters + 0.5)],
        source - cxt->numTaps / 2 + 1, cxt->numTaps);
}

static float subsample_interpolate (struct ResampleContext *cxt, float *source, double offset)
{
    double sum1, sum2;
    int i;

    source += (int) floor (offset);
    offset -= floor (offset);

     if (offset == 0.0)
        return *source;

    i = (int) floor (offset *= cxt->numFilters);
    sum1 = apply_filter (cxt->filters [i], source - cxt->numTaps / 2 + 1, cxt->numTaps);

    if ((offset -= i) == 0.0)
        return sum1;

    sum2 = apply_filter (cxt->filters [i+1], source - cxt->numTaps / 2 + 1, cxt->numTaps);

    return sum2 * offset + sum1 * (1.0 - offset);
}

float subsample (struct ResampleContext *cxt, float *source, double offset)
{
    if (cxt->flags & SUBSAMPLE_INTERPOLATE)
        return subsample_interpolate (cxt, source, offset);
    else
        return subsample_no_interpolate (cxt, source, offset);
}

#if CONFIG_IDF_TARGET_ESP32
void* resample_calloc(size_t numItems, size_t sizeOfItem, bool forceInternal = false)
{
    return forceInternal ? heap_caps_calloc(numItems, sizeOfItem, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : calloc(numItems, sizeOfItem);
}
#else
void* resample_calloc(size_t numItems, size_t sizeOfItem, bool forceInternal = false)
{
    return calloc(numItems, sizeOfItem);
}
#endif

struct ResampleContext* resampleInit (int numChannels, int numTaps, int numFilters, int flags, bool forceInternalRAM)
{
    struct ResampleContext* cxt = (struct ResampleContext*)resample_calloc(1, sizeof(struct ResampleContext), forceInternalRAM);
    int i;

    if ((numTaps & 1) || numTaps <= 0) {
        fprintf (stderr, "must be a positive even number of taps!\n");
        return NULL;
    }

    if (numFilters < 2) {
        fprintf (stderr, "must be at least 2 filters!\n");
        return NULL;
    }

    cxt->flags = flags;
    cxt->numChannels = numChannels;
    cxt->numSamples = numTaps * 16;
    cxt->numFilters = numFilters;
    cxt->numTaps = numTaps;
    cxt->outputOffsetInc = -1;

    // note that we actually have one more than the specified number of filters

    cxt->filters = (float**)resample_calloc (cxt->numFilters + 1, sizeof (float*), forceInternalRAM);

    for (i = 0; i <= cxt->numFilters; ++i) {
        cxt->filters [i] = (float*)resample_calloc (cxt->numTaps, sizeof (float), forceInternalRAM);
        init_filter (cxt->filters [i], (double) i / cxt->numFilters, cxt->numTaps, cxt->flags);
    }

    cxt->buffers = (float**)resample_calloc (numChannels, sizeof (float*), forceInternalRAM);

    for (i = 0; i < numChannels; ++i)
        cxt->buffers [i] = (float*)resample_calloc (cxt->numSamples, sizeof (float), forceInternalRAM);

    cxt->outputOffset = numTaps / 2;
    cxt->inputIndex = numTaps;

    return cxt;
}

void resampleReset (struct ResampleContext *cxt)
{
    int i;

    for (i = 0; i < cxt->numChannels; ++i)
        memset (cxt->buffers [i], 0,  cxt->numSamples * sizeof (float));

    cxt->outputOffset = cxt->numTaps / 2;
    cxt->inputIndex = cxt->numTaps;
}

struct ResampleResult resampleProcess (struct ResampleContext *cxt, const float *const *input, int numInputFrames, float *const *output, int numOutputFrames, double ratio)
{
    int half_taps = cxt->numTaps / 2, i;
    struct ResampleResult res = { 0, 0 };
    // if (ratio < 0.5) ratio = 0.5;
    // else if (ratio > 16.0) ratio = 16.0;

    if (cxt->outputOffsetInc < 0) {
        cxt->outputOffsetInc = 1.0 / ratio;
    }

    while (numOutputFrames > 0) {
        if (cxt->outputOffset >= cxt->inputIndex - half_taps) {
            if (numInputFrames > 0) {
                if (cxt->inputIndex == cxt->numSamples) {
                    for (i = 0; i < cxt->numChannels; ++i)
                        memmove (cxt->buffers [i], cxt->buffers [i] + cxt->numSamples - cxt->numTaps, cxt->numTaps * sizeof (float));

                    cxt->outputOffset -= cxt->numSamples - cxt->numTaps;
                    cxt->inputIndex -= cxt->numSamples - cxt->numTaps;
                }

                for (i = 0; i < cxt->numChannels; ++i)
                    cxt->buffers [i] [cxt->inputIndex] = input [i] [res.input_used];

                cxt->inputIndex++;
                res.input_used++;
                numInputFrames--;
            }
            else
                break;
        }
        else {
            for (i = 0; i < cxt->numChannels; ++i)
                output [i] [res.output_generated] = subsample (cxt, cxt->buffers [i], cxt->outputOffset);

            cxt->outputOffset += (1.0 / ratio);
            // cxt->outputOffset += cxt->outputOffsetInc;
            res.output_generated++;
            numOutputFrames--;
        }
    }

    return res;
}

unsigned int resampleGetRequiredSamples (struct ResampleContext *cxt, int numOutputFrames, double ratio)
{
    int half_taps = cxt->numTaps / 2;
    int input_index = cxt->inputIndex;
    double offset = cxt->outputOffset;
    struct ResampleResult res = { 0, 0 };

    // if (ratio < 0.5) ratio = 0.5;
    // else if (ratio > 16.0) ratio = 16.0;

    while (numOutputFrames > 0) {
        if (offset >= input_index - half_taps) {
            if (input_index == cxt->numSamples) {
                offset -= cxt->numSamples - cxt->numTaps;
                input_index -= cxt->numSamples - cxt->numTaps;
            }

            input_index++;
            res.input_used++;
        }
        else {
            offset += (1.0 / ratio);
            numOutputFrames--;
        }
    }

    return res.input_used;
}

unsigned int resampleGetExpectedOutput (struct ResampleContext *cxt, int numInputFrames, double ratio)
{
    int half_taps = cxt->numTaps / 2;
    int input_index = cxt->inputIndex;
    double offset = cxt->outputOffset;
    struct ResampleResult res = { 0, 0 };

    // if (ratio < 0.5) ratio = 0.5;
    // else if (ratio > 16.0) ratio = 16.0;

    while (1) {
        if (offset >= input_index - half_taps) {
            if (numInputFrames > 0) {
                if (input_index == cxt->numSamples) {
                    offset -= cxt->numSamples - cxt->numTaps;
                    input_index -= cxt->numSamples - cxt->numTaps;
                }

                input_index++;
                numInputFrames--;
            }
            else
                break;
        }
        else {
            offset += (1.0 / ratio);
            res.output_generated++;
        }
    }

    return res.output_generated;
}

double resampleGetPosition (struct ResampleContext *cxt)
{
    return cxt->outputOffset + (cxt->numTaps / 2.0) - cxt->inputIndex;
}

void resampleFree (struct ResampleContext *cxt)
{
    int i;

    for (i = 0; i <= cxt->numFilters; ++i)
        free (cxt->filters [i]);

    free (cxt->filters);

    for (i = 0; i < cxt->numChannels; ++i)
        free (cxt->buffers [i]);

    free (cxt->buffers);
    free (cxt);
}

#pragma GCC pop_options
