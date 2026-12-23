//
//  Created by Jay Coggin on 12/6/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "UISoundSource.h"
#include "main.h"
#include "app_statics.h"
#include "UISounds.h"

#include <vector>

namespace es {


using namespace es;
using namespace std;


// simple tone generator approximates desired frequency by selecting the closest integer period and
// generating a wave table to cycle through
class SimpleToneGenerator
{
public:
    struct Config {
        uint32_t sampleRate = 48000;
        float sineFreq = 440;
        float gaindB = 0;
    };

    SimpleToneGenerator(Config const& conf)
        : mConfig(conf)
    {
        uint32_t sampleRate = conf.sampleRate;

        float idealFreqPeriod = (float)sampleRate / conf.sineFreq;
        uint32_t closestIntegerPeriod = roundf(idealFreqPeriod);
        float trueFreq = (float)sampleRate / (float)closestIntegerPeriod;

        printf("SimpleToneGen: Ideal sine freq: %0.2f, true freq: %0.2f period = %lu\n", conf.sineFreq, trueFreq, closestIntegerPeriod);

        uint32_t sineInd = 0;
        mSineTable.resize(closestIntegerPeriod);
        float sineFactor = 2.f * M_PI / (float)closestIntegerPeriod;
        float gainLin = pow10f(conf.gaindB / 20.f);
        for (uint32_t s = 0; s < closestIntegerPeriod; s++) {
            mSineTable[s] = gainLin * sinf(sineFactor * (float)sineInd);
            sineInd++;
        }
    }

    void genOutput(float* outBuffer, uint16_t numFrames)
    {
        for (uint16_t i = 0; i < numFrames; i++) {
            outBuffer[i] = mSineTable[mSineInd];
            mSineInd++;
            if(mSineInd == mSineTable.size()) {
                mSineInd = 0;
            }
        }
    }

private:
    Config const mConfig;
    std::vector<float> mSineTable;
    uint32_t mSineInd = 0;
};

class UISoundSource
{
public:

    struct Config {

    };

    UISoundSource(Config const& conf)
        : mConfig(conf)
    {
        static uint16_t const kClientSampleRate = 22050;

        sause::Format fmt = {
            .numInChannels = 0,
            .numOutChannels = 2,
            .sampleRate = kClientSampleRate,
            .outputType = sause::OutputType::background
        };

        sause::Client::Config clientConf = {
            .name = "UISD",
            .renderCallbackStackSize = 2048
        };

        // SimpleToneGenerator::Config toneConf = {
        //     .sampleRate = kClientSampleRate,
        //     .sineFreq = 220,
        //     .gaindB = -40
        // };
        // mToneGen = make_unique<SimpleToneGenerator>(toneConf);

        sause::Client::Callbacks callbacks = {
            .allocate = [this](sause::Error err, uint32_t sampleRate, uint16_t bufferSize) {
            },
            .process = [this](float** inputs, float** outputs, uint16_t numFrames, sause::Timestamp const& ts) {

                if (mCurrSampleLen > 0) {
                    for (uint16_t i = 0; i < numFrames; i++) {
                        outputs[0][i] = mSampleGainLin * ( (float)mCurrSampleDataPtr[mCurrSampleIdx] / (float)INT16_MAX );
                        mCurrSampleIdx++;
                        if (mCurrSampleIdx == mCurrSampleLen) {
                            mCurrSampleIdx = 0;
                            mCurrSampleLen = 0;
                            break;
                        }
                    }
                    // copy to other channel
                    std::copy(outputs[0], outputs[0] + numFrames, outputs[1]);
                }
            },
            .deallocate = [this]() {
            }
        };

        mAudioClient = make_unique<sause::Client>(clientConf, callbacks, fmt);
    }

    void triggerSound(UI_Sound sound, float level_db = -40)
    {
        // don't support interrupting already playing sounds
        if (mCurrSampleLen > 0) {
            return;
        }

        // convert dB to linear gain
        mSampleGainLin = pow10f(level_db / 20.f);
        mCurrSampleIdx = 0;

        elogi(UI_SOUND_LOG_TAG, "Triggering UI sound {} at level: {:.1f} dBfs", (int)sound, level_db);

        switch (sound) {
            case UI_Sound::bt_connected:
                mCurrSampleDataPtr = UISND_DATA_CONNECT;
                mCurrSampleLen = sizeof(UISND_DATA_CONNECT) / sizeof(int16_t);
                break;
            case UI_Sound::bt_disconnected:
                mCurrSampleDataPtr = UISND_DATA_DISCONNECT;
                mCurrSampleLen = sizeof(UISND_DATA_DISCONNECT) / sizeof(int16_t);
                break;
            case UI_Sound::source_bt:
                mCurrSampleDataPtr = UISND_DATA_BLUETOOTH;
                mCurrSampleLen = sizeof(UISND_DATA_BLUETOOTH) / sizeof(int16_t);
                break;
            case UI_Sound::source_fm:
                mCurrSampleDataPtr = UISND_DATA_FM;
                mCurrSampleLen = sizeof(UISND_DATA_FM) / sizeof(int16_t);
                break;
            case UI_Sound::source_am:
                mCurrSampleDataPtr = UISND_DATA_AM;
                mCurrSampleLen = sizeof(UISND_DATA_AM) / sizeof(int16_t);
                break;
            case UI_Sound::source_wb:
                mCurrSampleDataPtr = UISND_DATA_WB;
                mCurrSampleLen = sizeof(UISND_DATA_WB) / sizeof(int16_t);
                break;
            default:
                return;
        }
    }

private:

    Config const mConfig;
    std::unique_ptr<sause::Client> mAudioClient;
    // std::unique_ptr<SimpleToneGenerator> mToneGen;
    std::vector<int16_t> mSineToneBuffer;
    uint16_t mSineToneInd = 0;

    uint32_t mCurrSampleIdx = 0;
    uint32_t mCurrSampleLen = 0;
    int16_t const* mCurrSampleDataPtr = nullptr;
    float mSampleGainLin = 1.f;
};

unique_ptr<UISoundSource> sUISoundSource;

void uisound_init()
{
    UISoundSource::Config conf;
    sUISoundSource = make_unique<UISoundSource>(conf);
}

void uisound_trigger(UI_Sound sound, float level_db)
{
    assert(sUISoundSource);
    sUISoundSource->triggerSound(sound, level_db);
}

}