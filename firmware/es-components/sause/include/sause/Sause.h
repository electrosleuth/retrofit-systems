//
//  Sause.h
//
//  Created by Jay Coggin on 5/9/22.
//  SPDX-FileCopyrightText: 2021 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

/*
    SAUSE
    System AUdio Server for ESP32

    Core FreeRTOS-based system audio server handling:
    - hardware abstraction
    - multiple audio clients
    - overtaking or mixing of clients
    - simple process() style callback for clients with ins/outs in float
*/

#pragma once

#include "Types.h"

#include <stdint.h>
#include <string>
#include <vector>
#include <functional>
#include <limits>
#include <cmath>

#if CONFIG_IDF_TARGET_ESP32
#include "esp_dsp.h"
#endif

namespace sause {

static constexpr float kFloatToInt16Scalar = 32767.f;
static constexpr float kFloatToInt24Scalar = 8388607.f;
static constexpr float kFloatToInt32Scalar = 2147483647.f;

static constexpr float kInt16ToFloatScalar = 1.f / kFloatToInt16Scalar;
static constexpr float kInt24ToFloatScalar = 1.f / kFloatToInt24Scalar;
static constexpr float kInt32ToFloatScalar = 1.f / kFloatToInt32Scalar;

namespace util {

template <typename T>
void convertDLFloatToILNative(float const* const* input, T* output, uint16_t numChannels, uint16_t numFrames, float scalar, bool reverseOrder = false)
{
// in this direction, the optimized version is actually slower than the naive impl by about 4.3us (at bufferSize 64, 2ch, 48k)
#if CONFIG_IDF_TARGET_ESP32 && 0
    for (size_t c = 0; c < numChannels; c++) {
        dsps_mulc_f32_ae32(input[c], input[c], numFrames, scalar, 1, 1);
    }

    for (size_t f = 0; f < numFrames; f++) {
        for (size_t c = 0; c < numChannels; c++) {
            output[f * numChannels + c] = (T)(input[c][f]);
        }
    }
#else
    if (!reverseOrder) {
        for (size_t f = 0; f < numFrames; f++) {
            for (size_t c = 0; c < numChannels; c++) {

                if (input[c][f] > -1.f && input[c][f] < 1.f) {
                    output[f * numChannels + c] = (T)(input[c][f] * scalar);
                }
                // hard clip on conversion
                else if (input[c][f] <= -1.f) {
                    output[f * numChannels + c] = std::numeric_limits<T>::min();
                } else {
                    output[f * numChannels + c] = std::numeric_limits<T>::max();
                }
            }
        }
    } else {
        float samp = 0.f;
        for (size_t f = 0; f < numFrames; f++) {
            for (size_t c = 0; c < numChannels; c++) {
                samp = input[numChannels - 1 - c][f];
                if (samp > -1.f && samp < 1.f) {
                    output[f * numChannels + c] = (T)(samp * scalar);
                }
                // hard clip on conversion
                else if (samp <= -1.f) {
                    output[f * numChannels + c] = std::numeric_limits<T>::min();
                } else {
                    output[f * numChannels + c] = std::numeric_limits<T>::max();
                }
            }
        }
    }
#endif
}

template <typename T>
void convertILNativeToDLFloat(T const* input, float** output, uint16_t numChannels, uint16_t numFrames, float scalar, bool reverseOrder = false)
{
// use the optimized fmulc function for scalar application to save ~1.3us (at bufferSize 64, 2ch, 48k)
#if CONFIG_IDF_TARGET_ESP32

    if (!reverseOrder) {
        for (size_t f = 0; f < numFrames; f++) {
            for (size_t c = 0; c < numChannels; c++) {
                output[c][f] = (float)input[f * numChannels + c];
            }
        }
    } else {
        for (size_t f = 0; f < numFrames; f++) {
            for (size_t c = 0; c < numChannels; c++) {
                output[numChannels - 1 - c][f] = (float)input[f * numChannels + c];
            }
        }
    }

    for (size_t c = 0; c < numChannels; c++) {
        dsps_mulc_f32_ae32(output[c], output[c], numFrames, scalar, 1, 1);
    }
#else
    for (size_t f = 0; f < numFrames; f++) {
        for (size_t c = 0; c < numChannels; c++) {
            output[c][f] = scalar * (float)input[f * numChannels + c];
        }
    }
#endif
}

}   // namespace util
}   // namespace sause
