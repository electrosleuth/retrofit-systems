//
//  VoiceProcessing.h
//
//  Created by Jay Coggin on 3/30/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "speex/speex_echo.h"
#include "speex/speex_preprocess.h"
#include "emio/emio.hpp"

#include "../utility/CircularBuffer.h"

#include <vector>
#include <memory>

namespace es {

template <typename T>
class DelayLine
{
public:
    struct Config {
        uint32_t delaySamples;
        uint32_t blockSize;
    };
    DelayLine(Config const& conf)
        : mConfig(conf)
    {
        mBuffer = std::make_unique<CircularBuffer<T>>(1, conf.delaySamples + conf.blockSize);
        reset();
    }

    void reset()
    {
        mBuffer->clear();
        std::vector<T> initialZeros(mConfig.delaySamples, 0);
        T* inData[1];
        inData[0] = initialZeros.data();
        mBuffer->writeWithNonBlockingPolicy(mConfig.delaySamples, inData);
    }

    void process(T const* in, T* out, uint32_t numFrames)
    {
        T* pOut[1];
        pOut[0] = out;
        mBuffer->read(numFrames, pOut);

        T const* pIn[1];
        pIn[0] = in;
        mBuffer->writeWithNonBlockingPolicy(numFrames, pIn);
    }

private:
    Config const mConfig;
    std::unique_ptr<CircularBuffer<T>> mBuffer;
};

class SpeexAEC
{
public:
    struct Config {
        uint32_t sampleRate;
        uint16_t blockSize;
        uint32_t filterLen;
        uint32_t systemLatencySamples;
        bool postProcess;
        int32_t echoSuppressiondB;
        int32_t echoSuppressionNearendActivedB;
        int32_t noiseSuppressiondB;
    };

    SpeexAEC(Config const& conf)
        : mRefDelay({
            .delaySamples = conf.systemLatencySamples,
            .blockSize = conf.blockSize
        })
        , mRefDelayData(conf.blockSize)
    {
        mECState = speex_echo_state_init(conf.blockSize, conf.filterLen);

        int sampleRate = conf.sampleRate;
        speex_echo_ctl(mECState, SPEEX_ECHO_SET_SAMPLING_RATE, &sampleRate);

        if (conf.postProcess) {
            mPPState = speex_preprocess_state_init(conf.blockSize, sampleRate);

            speex_preprocess_ctl(mPPState, SPEEX_PREPROCESS_SET_ECHO_STATE, mECState);

            spx_int32_t echoSuppressdB = conf.echoSuppressiondB;
            speex_preprocess_ctl(mPPState, SPEEX_PREPROCESS_SET_ECHO_SUPPRESS, &echoSuppressdB);

            spx_int32_t echoSuppressActivedB = conf.echoSuppressionNearendActivedB;
            speex_preprocess_ctl(mPPState, SPEEX_PREPROCESS_SET_ECHO_SUPPRESS_ACTIVE, &echoSuppressActivedB);
        }
    }

    void echoCancel(int16_t const* ref, int16_t const* mic, int16_t* outECMic, uint16_t numFrames)
    {
        mRefDelay.process(ref, mRefDelayData.data(), numFrames);

        speex_echo_cancellation(mECState, mic, mRefDelayData.data(), outECMic);

        if (mPPState) {
            speex_preprocess_run(mPPState, outECMic);
        }
    }
    
    ~SpeexAEC()
    {
        speex_echo_state_destroy(mECState);
        if (mPPState) {
            speex_preprocess_state_destroy(mPPState);
        }
    }

private:
    SpeexEchoState* mECState;
    SpeexPreprocessState* mPPState = nullptr;

    DelayLine<int16_t> mRefDelay;

    std::vector<int16_t> mRefDelayData;
};

}   // namespace es