/* 
 * Sample Rate Converter
 *
 * Copyright 2019 Wenting Zhang
 * 
 * Redistribution and use in source and binary forms, with or without 
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, 
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice, 
 *    this list of conditions and the following disclaimer in the documentation 
 *    and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its contributors
 *    may be used to endorse or promote products derived from this software 
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE 
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE 
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE 
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR 
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF 
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS 
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN 
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) 
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE 
 * POSSIBILITY OF SUCH DAMAGE. 
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "src.h"
#include <assert.h>

#if CONFIG_IDF_TARGET_ESP32
#include "esp_heap_caps.h"
#endif

#pragma GCC push_options
#pragma GCC optimize("Ofast")

#define sinc(x)  ((x == 0.0) ? (1.0) : (sin(M_PI * x)/(M_PI * x)))
#define sincf(x) ((x == 0.0) ? (1.0) : (sinf(M_PI * x)/(M_PI * x)))

// n/d rounding up
int iceil(int n, int d) {
    int rounding = (n % d != 0) ? 1 : 0;
    return n / d + rounding;
}

// Dot product of two vectors
float dot(float* a, int a_length, float* history, float const* b, int b_last_index) {
    float dotprod = 0.0f;
    int i = 0;
    for (; i < (a_length - b_last_index - 1); i++) {
        dotprod += a[i] * history[b_last_index + i];
    }
    for (; i < a_length; i++) {
        dotprod += a[i] * b[b_last_index - a_length + 1 + i];
    }
    return dotprod;
}

// Shift b into a
void src_shiftin(float* a, int a_length, float const* b, int b_length) {
    if (b_length > a_length) 
        memcpy(a, &b[b_length - a_length], a_length * sizeof(float));
    else {
        for (int i = 0; i < (a_length - b_length); i++) {
            a[i] = a[i + b_length];
        }
        for (int i = 0; i < b_length; i++) {
            a[i + a_length - b_length] = b[i];
        }
    }
}

// Hamming Window
double* src_hamming(int num_taps) {
    double* window = malloc(num_taps * sizeof(double));
    for (int i = 0; i < num_taps; i++) {
        double alpha = 0.54;
        double beta = 0.46;
        window[i] = alpha - 
                beta * cos(2.0 * M_PI * (double)i / (double)(num_taps - 1));
    }
    return window;
}

// Hann Window
double* src_hann(int num_taps) {
    double* window = malloc(num_taps * sizeof(double));
    for (int i = 0; i < num_taps; i++) {
        double alpha = 0.5;
        double beta = 0.5;
        window[i] = alpha - 
                beta * cos(2.0 * M_PI * (double)i / (double)(num_taps - 1));
    }
    return window;
}

double* src_hanning(int num_taps) {
    double* window = malloc(num_taps * sizeof(double));
    assert(window);
    for (int i = 0; i < num_taps; i++) {
        window[i] = 0.5 * (1.0 - cos(2.0 * M_PI * (double)i / (double)(num_taps - 1)));
    }
    return window;
}

// Blackman Window
double* src_blackman(int num_taps) {
    double* window = malloc(num_taps * sizeof(double));
    for (int i = 0; i < num_taps; i++) {
        double alpha = 0.42;
        double beta = 0.5;
        window[i] = alpha - 
                beta * cos(2.0 * M_PI * (double)i / (double)(num_taps - 1)) +
                (beta - alpha) * 
                cos(4.0 * M_PI * (double)i / (double)(num_taps - 1));
    }
    return window;
}

// Generate an FIR prototype
// For LPF and HPF, feed cutoff_low with the cutoff frequency
double* src_fir_prototype(int num_taps, double scale, double cutoff_high,
        FIR_Response response) {
    double* proto = malloc(num_taps * sizeof(double));
    assert(proto);
    switch(response) {
        case FIR_LOWPASS:
            for (int i = 0; i < num_taps; i++) 
                proto[i] = sinc((i - num_taps/2.0) / scale);
            break;
        default:
            free(proto);
            proto = NULL;
            fprintf(stderr, "Invalid response type!\n");
            break;
    }
    return proto;
}

// Design an FIR filter with windowing
float* src_generate_fir_coeffs(int num_taps, uint32_t numerator, uint32_t denominator, float inputGain_dB) {

    // The FIR filter generated will be a lowpass to take care of anti-aliasing. scale, calculated here
    // determines how much we stretch or contract the sinc, setting the cutoff frequency, which should be the larger of the
    // numerator and denominator.
    //
    // A thorough explanation of this is here: https://gist.github.com/dv1/dfeabd20fd2bcb5f702fdd12dc192c97
    // in the comments in function "compute_polyphase_filter_bank()"
    double scale = numerator > denominator ? numerator : denominator;

    double* protoDouble = src_fir_prototype(num_taps, scale, 0, FIR_LOWPASS);
    double* window = src_hanning(num_taps);
    float* proto = malloc(num_taps * sizeof(float));

    for (int i = 0; i < num_taps; i++) {
        proto[i] = protoDouble[i] * window[i];
    }

    // Attenuate when downsampling to compensate for added gain related to ratio
    if (denominator > numerator)
    {
        float dampeningFactor = (float)numerator / (float)denominator;
        for (int i = 0; i < num_taps; i++) {
            proto[i] *= dampeningFactor;
        }
    }

    // apply input signal gain to the filter rather than needing to do on the input signal
    float inputGain_lin = powf(10.f, inputGain_dB / 20.0f);
    for (int i = 0; i < num_taps; i++) {
        proto[i] *= inputGain_lin;
    }

    free(window);
    free(protoDouble);

    return proto;
}

#if CONFIG_IDF_TARGET_ESP32
static inline void *src_malloc(int size, bool forceInternal)
{
    return forceInternal ? heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : malloc(size);
}
#else
static inline void *src_malloc(int size, bool forceInternal)
{
    return malloc(size);
}
#endif

// Generate Polyphase filter bank for interpolator and rational
void src_taps_to_pfb(float* coefficients, int num_taps, int interpolation, 
        float** p_pfb, int* p_num_phases,
        int* p_taps_per_phase, bool forceInternalRAM) {
    int num_phases = interpolation;
    int taps_per_phase = iceil(num_taps, num_phases); // iceil(a/b)
    int pfb_size = taps_per_phase * num_phases;
    float* pfb = src_malloc(pfb_size * sizeof(float), forceInternalRAM);

    for (int phase = 0; phase < num_phases; phase++)
        for (int tap = 0; tap < taps_per_phase; tap++) {
            pfb[phase * taps_per_phase + taps_per_phase - 1 - tap] = 
                    coefficients[tap * num_phases + phase];
        }

    *p_pfb = pfb;
    *p_num_phases = num_phases;
    *p_taps_per_phase = taps_per_phase;
}

// Generate a FIR filter with given coefficients
// It is will make a local copy of coefficients
FIR_Filter* src_generate_fir_filter(float* coefficients, int num_channels, int num_taps,
        int interpolation, int decimation, bool forceUseInternalRAM) {
    FIR_Filter* filter = src_malloc(sizeof(FIR_Filter), forceUseInternalRAM);
    filter->num_channels = num_channels;
    src_taps_to_pfb(coefficients, num_taps, interpolation, 
            &filter->pfb,
            &filter->num_phases,
            &filter->taps_per_phase,
            forceUseInternalRAM);
    filter->interpolation = interpolation;
    filter->decimation = decimation;
    filter->phase_index = 0;
    filter->input_deficit = 0;

    filter->history_length = filter->taps_per_phase - 1;
    filter->history = src_malloc(filter->num_channels * sizeof(float*), forceUseInternalRAM);
    for (int i = 0; i < filter->num_channels; i++) {
        filter->history[i] = src_malloc(filter->history_length * sizeof(float), forceUseInternalRAM);
        memset(filter->history[i], 0, filter->history_length * sizeof(float));
    }

    return filter;
}

void src_free(FIR_Filter* filter)
{
    for (int i = 0; i < filter->num_channels; i++) {
        free(filter->history[i]);
    }
    free(filter->history);
    free(filter->pfb);
    free(filter);
}

// Filt incoming sample block
int src_filt(FIR_Filter* filter, float const* const* samples, int count, 
        float* const* output) {
    int phase_index_step = filter->decimation % filter->interpolation;
    int phase = filter->phase_index;
    int i = filter->input_deficit;
    int j = 0;
    
    while (i < count) {
        for (int c = 0; c < filter->num_channels; c++) {
            output[c][j] = dot(
                &filter->pfb[phase * filter->taps_per_phase],
                filter->taps_per_phase, filter->history[c], samples[c], i);
        }
        j++;
        i += (phase + filter->decimation) / filter->interpolation;
        phase = (phase + phase_index_step) % filter->interpolation;
    }

    filter->input_deficit = i - count;
    filter->phase_index = phase;
    for (i = 0; i < filter->num_channels; i++) {
        src_shiftin(filter->history[i], filter->history_length, samples[i], count);
    }

    return j;
}

int src_get_samples_required(FIR_Filter* filter, int numToGenerate)
{
    int phase_index_step = filter->decimation % filter->interpolation;
    int phase = filter->phase_index;
    int i = filter->input_deficit;
    int j = 0;
    
    while (j < numToGenerate) {
        j++;
        i += (phase + filter->decimation) / filter->interpolation;
        phase = (phase + phase_index_step) % filter->interpolation;
    }

    return i;
}

#pragma GCC pop_options