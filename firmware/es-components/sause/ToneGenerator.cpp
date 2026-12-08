//
//  ToneGenerator.cpp
//
//  Created by Jay Coggin on 5/27/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "clients/ToneGenerator.h"
#include <math.h>

namespace sause {

using namespace std;

ToneGeneratorClient::ToneGeneratorClient(Config conf)
{
    uint32_t sampleRate = conf.format.sampleRate;
    uint8_t numOutChannels = conf.format.numOutChannels;

    float idealFreqPeriod = (float)sampleRate / conf.sineFreq;
    uint32_t closestIntegerPeriod = roundf(idealFreqPeriod);
    float trueFreq = (float)sampleRate / (float)closestIntegerPeriod;

    printf("Tone Client: Ideal sine freq: %0.2f, true freq: %0.2f period = %lu\n", conf.sineFreq, trueFreq, closestIntegerPeriod);

    uint32_t sineInd = 0;
    mSineTable.resize(closestIntegerPeriod);
    float sineFactor = 2.f * M_PI / (float)closestIntegerPeriod;
    float gainLin = pow10f(conf.gaindB / 20.f);
    for (uint32_t s = 0; s < closestIntegerPeriod; s++) {
        mSineTable[s] = gainLin * sinf(sineFactor * (float)sineInd);
        sineInd++;
    }

    sause::Client::Config clientConf = {
        .name = "ToneGenerator",
        .renderCallbackStackSize = 3072
    };

    sause::Client::Callbacks callbacks = {
        .allocate = [](Error error, uint32_t serverSampleRate, uint16_t serverBufferSize){

        },
        .process = [this, numOutChannels, conf](float** inputs, float** outputs, uint16_t numSamples, sause::Timestamp const& ts) {

            assert(outputs);

            for (uint16_t i = 0; i < numSamples; i++) {

                bool incrementSineInd = false;

                for (uint16_t c = 0; c < numOutChannels; c++) {

                    if (mInterSilenceFrameInd < 0 && (!conf.doInterPeriodRoundRobin || c == mInterPeriodRoundRobinChInd)) {
                        outputs[c][i] = mSineTable[mSineInd];
                        incrementSineInd = true;
                    } else {
                        outputs[c][i] = 0;
                    }
                }
                if (incrementSineInd) {
                    mSineInd++;
                }

                // if we're in a period of silence, increment the silence frame counter
                if (mInterSilenceFrameInd >= 0){
                    mInterSilenceFrameInd++;
                }
                if(mSineInd == mSineTable.size()) {
                    mSineInd = 0;

                    // when we wrap to the start of the sine buffer, we potentially start a period of silence if one was specified
                    if (mInterSilenceFrameInd < 0 && conf.interPeriodSilenceFrames > 0) {
                        mInterSilenceFrameInd = 0;

                        if (conf.doInterPeriodRoundRobin) {
                            mInterPeriodRoundRobinChInd++;
                            if (mInterPeriodRoundRobinChInd == numOutChannels) {
                                mInterPeriodRoundRobinChInd = 0;
                            }
                        }
                    }
                }

                // when we've inserted enough silence frames, reset to fill with a period of sine
                if (conf.interPeriodSilenceFrames > 0 && mInterSilenceFrameInd == conf.interPeriodSilenceFrames) {
                    mInterSilenceFrameInd = -1;
                }
            }
        },
        .deallocate = [this]() {
        }
    };

    mAudioClient = make_unique<sause::Client>(clientConf, callbacks, conf.format);
}

}   // namespace sause