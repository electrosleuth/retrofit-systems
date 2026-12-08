//
//  RAMHistoricalBuffer.h
//
//  Created by Jay Coggin on 12/8/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <vector>
#include <assert.h>

class RAMHistoricalBuffer
{
public:

    struct Config {
        uint32_t sampleRate;
        uint16_t length_ms;
    };

    RAMHistoricalBuffer(Config const& conf)
        : mConfig(conf)
        , mHistoricalBuffer(conf.sampleRate * conf.length_ms / 1000)
    {

    }

    void write(float* buffer, uint16_t numFrames)
    {
        if (mReading) {
            return;
        }

        for (uint16_t i = 0; i < numFrames; i++) {
            // convert float to int16 and store
            int16_t val = (int16_t)(buffer[i] * 32767.f);
            mHistoricalBuffer[mWriteIndex] = val;
            mWriteIndex++;
            if (mWriteIndex == mHistoricalBuffer.size()) {
                mWriteIndex = 0;
            }
        }
    }

    void startRead()
    {
        mReading = true;
        mLastWriteIndex = mWriteIndex;
        mReadIndex = 0;
    }

    uint16_t readHistoricalBuffer(int16_t* buffer, uint16_t numFrames)
    {
        // return 0 once we read up to our last write index
        if (mReadIndex == mLastWriteIndex) {
            return 0;
        }

        assert(mReading);
        uint16_t samplesRead = 0;

        for (uint16_t i = 0; i < numFrames; i++) {
            buffer[i] = mHistoricalBuffer[mReadIndex];
            mReadIndex++;
            samplesRead++;
            if (mReadIndex == mHistoricalBuffer.size()) {
                mReadIndex = 0;
            }
            // stop once we get back to the last write index
            if (mReadIndex == mLastWriteIndex) {
                break;
            }
        }
        return samplesRead;
    }

    void endRead()
    {
        mReading = false;
    }

private:
    Config const mConfig;
    std::vector<int16_t> mHistoricalBuffer;
    uint32_t mWriteIndex = 0;
    bool mReading = false;

    uint32_t mLastWriteIndex = 0;
    uint32_t mReadIndex = 0;
};