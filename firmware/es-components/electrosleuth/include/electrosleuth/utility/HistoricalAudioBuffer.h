//
//  Created by Jay Coggin on 3/22/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#define HAB_USE_TINYWAV 1

#if HAB_USE_TINYWAV
#include "tinywav.h"
#endif

#include "esp_timer.h"
#include "esp_task_wdt.h"

#include "CircularBuffer.h"
#include "sause/Sause.h"

#include <stdio.h>
#include <vector>

namespace es {

// returns the factor by which samples should be scaled when converting from one sample type to another
template <typename FromType, typename ToType>
float getConversionFactor()
{
    return 1.f;
}
template <>
inline float getConversionFactor<float, int16_t>()
{
    return (float)INT16_MAX;
}
template <>
inline float getConversionFactor<float, int32_t>()
{
    return (float)INT32_MAX;
}
template <>
inline float getConversionFactor<int16_t, float>()
{
    return 1.f / (float)INT16_MAX;
}
template <>
inline float getConversionFactor<int32_t, float>()
{
    return 1.f / (float)INT32_MAX;
}

template <typename SampleType>
SampleType getMaxAllowedValue()
{
    return std::numeric_limits<SampleType>::max();
}
template <>
inline float getMaxAllowedValue<float>()
{
    return 1.f;
}

template <typename SampleType>
SampleType getMinAllowedValue()
{
    return std::numeric_limits<SampleType>::min();
}
template <>
inline float getMinAllowedValue<float>()
{
    return -1.f;
}

#if HAB_USE_TINYWAV
template <typename FileSampleType>
TinyWavSampleFormat getTWSampleType()
{
    printf("### generic getTWSampleType() called - defaulting to int16!\n");
    return TW_INT16;
}
template <>
inline TinyWavSampleFormat getTWSampleType<int16_t>()
{
    return TW_INT16;
}
template <>
inline TinyWavSampleFormat getTWSampleType<float>()
{
    return TW_FLOAT32;
}
#endif

// maintains a circular buffer of the last X seconds of audio in a given stream, and
// can write it to a WAV file when dump() is called
template <typename FileSampleType>
class HistoricalAudioBuffer
{
public:
    struct Config {
        uint32_t sampleRate;
        uint32_t numChannels;
        uint32_t blockSize;
        float historyBufferSecs;
    };

    HistoricalAudioBuffer(Config const& conf)
    : mConfig(conf)
    , mSampleRate(conf.sampleRate)
    , mBuffer(1, conf.numChannels * conf.sampleRate * (uint32_t)conf.historyBufferSecs)   // circular buffer is interleaved int16
    , mHBTransferBuffer(conf.numChannels * conf.blockSize)
    , mWAVTransferBuffer(conf.numChannels * 8192)
    {
    }

    // de-interleaved write
    template <typename ClientSampleType>
    void write(ClientSampleType const* const* data, uint32_t numFrames)
    {
        if (mPauseWrite) {
            return;
        }

        // convert to int16 and interleave into intermediate mHBTransfrBuffer buffer, then write to circular buffer
        uint32_t framesLeft = numFrames;
        uint32_t offset = 0;
        float connvFactor = getConversionFactor<ClientSampleType, FileSampleType>();
        ClientSampleType maxAllowed = getMaxAllowedValue<ClientSampleType>();
        ClientSampleType minAllowed = getMinAllowedValue<ClientSampleType>();

        while (framesLeft) {
            uint32_t framesThisTime = std::min(mConfig.blockSize, framesLeft);

            for (uint32_t f = 0; f < framesThisTime; f++) {
                for (uint32_t c = 0; c < mConfig.numChannels; c++) {

                    ClientSampleType sampVal = data[c][offset + f];
                    FileSampleType* pDest = &mHBTransferBuffer[mConfig.numChannels * f + c];

                    if (sampVal >= minAllowed && sampVal <= maxAllowed) {
                        *pDest = (FileSampleType)(sampVal * connvFactor);
                    }
                    // hard clip
                    else if (sampVal < minAllowed) {
                        *pDest = getMinAllowedValue<FileSampleType>();
                        mNumClippedSamples++;
                    } else {
                        *pDest = getMaxAllowedValue<FileSampleType>();
                        mNumClippedSamples++;
                    }
                }
            }
            offset += framesThisTime;
            framesLeft -= framesThisTime;
            FileSampleType* pData[1];
            pData[0] = mHBTransferBuffer.data();
            mBuffer.writeWithNonBlockingPolicy(framesThisTime * mConfig.numChannels, pData);
        }
    }

    // interleaved write
    template <typename ClientSampleType>
    void write(ClientSampleType const* data, uint32_t numFrames)
    {
        if (mPauseWrite) {
            return;
        }

        // convert to int16 and interleave into intermediate mHBTransfrBuffer buffer, then write to circular buffer
        uint32_t framesLeft = numFrames;
        uint32_t offset = 0;
        float connvFactor = getConversionFactor<ClientSampleType, FileSampleType>();
        ClientSampleType maxAllowed = getMaxAllowedValue<ClientSampleType>();
        ClientSampleType minAllowed = getMinAllowedValue<ClientSampleType>();

        while (framesLeft) {
            uint32_t framesThisTime = std::min(mConfig.blockSize, framesLeft);
            for (uint32_t f = 0; f < framesThisTime; f++) {
                for (uint32_t c = 0; c < mConfig.numChannels; c++) {

                    ClientSampleType sampVal = data[(offset + f) * mConfig.numChannels + c];
                    FileSampleType* pDest = &mHBTransferBuffer[mConfig.numChannels * f + c];

                    if (sampVal >= minAllowed && sampVal <= maxAllowed) {
                        *pDest = (FileSampleType)(sampVal * connvFactor);
                    }
                    // hard clip
                    else if (sampVal < minAllowed) {
                        *pDest = getMinAllowedValue<FileSampleType>();
                        mNumClippedSamples++;
                    } else {
                        *pDest = getMaxAllowedValue<FileSampleType>();
                        mNumClippedSamples++;
                    }
                }
            }
            offset += framesThisTime;
            framesLeft -= framesThisTime;
            FileSampleType* pData[1];
            pData[0] = mHBTransferBuffer.data();
            mBuffer.writeWithNonBlockingPolicy(framesThisTime * mConfig.numChannels, pData);
        }
    }

    // dump historical buffer to WAV file
    void dump(std::string filename)
    {
        if (mPauseWrite) {
            printf("Historical buffer dump already in progress, skipping\n");
            return;
        }

        // pause writing while we transfer to disk to avoid losing the oldest data
        mPauseWrite = true;

        // delete any old file
        remove(filename.c_str());

        // open a new file for writing a stereo wav
#if HAB_USE_TINYWAV
        TinyWav wavFile;
        assert( 0 == tinywav_open_write(&wavFile,
                           mConfig.numChannels,
                           mConfig.sampleRate,
                           getTWSampleType<FileSampleType>(),
                           TinyWavChannelFormat::TW_INTERLEAVED,
                           filename.c_str()));
#endif

        auto numFramesAvail = mBuffer.getNumReady() / mConfig.numChannels;
        auto const totalBytesToWrite = numFramesAvail * mConfig.numChannels * sizeof(FileSampleType);
        float const totalSecsToWrite = (float)numFramesAvail / (float)mSampleRate;

        FileSampleType* pData[1];
        pData[0] = mWAVTransferBuffer.data();

        // writing will take 100% of the CPU, so up the timeout before we start
        esp_task_wdt_config_t wdtConfig = {
            .timeout_ms = 15000,    // 15 second timeout
            .idle_core_mask = 1,    // monitor core 0 (main core besides realtime audio)
            .trigger_panic = true
        };
        esp_task_wdt_init(&wdtConfig);

        auto startTS = esp_timer_get_time();

        // transfer from our ring buffer to the file
        while (numFramesAvail) {
            auto framesToRead = std::min(numFramesAvail, mWAVTransferBuffer.size() / mConfig.numChannels);
            mBuffer.read(framesToRead * mConfig.numChannels, pData);

#if HAB_USE_TINYWAV
            // TODO a bit of a kludge, but assume a file sample type size of 4 means float, would need to do work to support int32 here
            if (sizeof(FileSampleType) == sizeof(float)) {
                tinywav_write_f(&wavFile, (float*)mWAVTransferBuffer.data(), framesToRead);
            } else {
                tinywav_write_i(&wavFile, (FileSampleType*)mWAVTransferBuffer.data(), framesToRead);
            }
#endif
            numFramesAvail -= framesToRead;

            esp_task_wdt_reset();
        }

        auto endTS = esp_timer_get_time();

#if HAB_USE_TINYWAV
        tinywav_close_write(&wavFile);
#endif

        wdtConfig.timeout_ms = 5000;    // set watchdog back to 5 seconds
        esp_task_wdt_init(&wdtConfig);

        float writeTimeSecs = (endTS - startTS) / 1000000.f;
        float writeSpeedKBps = (totalBytesToWrite / 1000.f) / writeTimeSecs;
        printf("Dumped %0.1f seconds (%0.1f kB) in %0.3f seconds (%0.1f kB/s)\n", totalSecsToWrite, totalBytesToWrite / 1000.f, writeTimeSecs, writeSpeedKBps);

        // reset our circular buffer and unpause writing to it
        mBuffer.reset();
        mPauseWrite = false;
    }

    uint32_t getNumClippedSamples() const
    {
        return mNumClippedSamples;
    }

private:
    Config const mConfig;
    uint32_t const mSampleRate;
    CircularBuffer<FileSampleType> mBuffer;
    std::vector<FileSampleType> mHBTransferBuffer;
    std::vector<FileSampleType> mWAVTransferBuffer;
    bool mPauseWrite = false;
    uint32_t mNumClippedSamples = 0;
};

}