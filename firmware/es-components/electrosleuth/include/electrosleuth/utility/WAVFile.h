//
//  Created by Jay Coggin on 11/18/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "tinywav.h"

#include <assert.h>
#include <string>

namespace es {
namespace wav {

enum class SampleType : uint8_t {
    _float,
    _int16
};

struct Format 
{
    SampleType sampleType;
    uint32_t sampleRate;
    uint16_t numChannels;
};

class Reader
{
public:

    Reader(std::string path, bool deinterleave)
    {
        assert(0 == tinywav_open_read(&mFile,
                          path.c_str(),
                          deinterleave ? TinyWavChannelFormat::TW_SPLIT : TinyWavChannelFormat::TW_INTERLEAVED));
    }

    ~Reader()
    {
        tinywav_close_read(&mFile);
    }

    Format getInfo()
    {
        return {
            .sampleType = mFile.sampFmt == TinyWavSampleFormat::TW_FLOAT32 ? SampleType::_float : SampleType::_int16,
            .sampleRate = mFile.h.SampleRate,
            .numChannels = (uint16_t)mFile.numChannels
        };
    }

    uint32_t getNumFrames()
    {
        return mFile.h.Subchunk2Size / (mFile.numChannels * (mFile.h.BitsPerSample / 8));
    }

    // deinterleaved read. REQUIRES and assumes that file was opened with deinterleave enabled
    void read(float** outBuffers, uint16_t numFrames)
    {
        tinywav_read_f(&mFile, outBuffers, numFrames);
    }

    // interleaved read. REQUIRES and assumes that file was opened with deinterleave disabled
    void read(float* outBuffer, uint16_t numFrames)
    {
        tinywav_read_f(&mFile, outBuffer, numFrames);
    }

    // deinterleaved read. REQUIRES and assumes that file was opened with deinterleave enabled
    void read(int16_t** outBuffers, uint16_t numFrames)
    {
        tinywav_read_i(&mFile, outBuffers, numFrames);
    }

    // interleaved read. REQUIRES and assumes that file was opened with deinterleave disabled
    void read(int16_t* outBuffer, uint16_t numFrames)
    {
        tinywav_read_i(&mFile, outBuffer, numFrames);
    }

private:
    TinyWav mFile;
};

class Writer
{
public:

    struct Config {
        std::string path;
        Format format;
        uint16_t maxWriteFrames;
        bool deinterleavedWrite;
    };

    Writer(Config const& conf)
        : mConfig(conf)
    {
        assert( 0 == tinywav_open_write(&mFile,
                           mConfig.format.numChannels,
                           mConfig.format.sampleRate,
                           mConfig.format.sampleType == SampleType::_float ? TinyWavSampleFormat::TW_FLOAT32 : TinyWavSampleFormat::TW_INT16,
                           mConfig.deinterleavedWrite ? TinyWavChannelFormat::TW_SPLIT : TinyWavChannelFormat::TW_INTERLEAVED,
                           mConfig.path.c_str()));
    }

    ~Writer()
    {
        tinywav_close_write(&mFile);
    }

    // deinterleaved write. REQUIRES that file was opened with deinterleavedWrite enabled
    int write(float** inBuffers, uint16_t numFrames)
    {
        assert(mConfig.deinterleavedWrite);
        assert(mConfig.format.sampleType == SampleType::_float);
        return tinywav_write_f(&mFile, inBuffers, numFrames);
    }

    // interleaved write. REQUIRES that file was opened with deinterleavedWrite disabled
    int write(float* inBuffer, uint16_t numFrames)
    {
        assert(!mConfig.deinterleavedWrite);
        assert(mConfig.format.sampleType == SampleType::_float);
        return tinywav_write_f(&mFile, inBuffer, numFrames);
    }

    // deinterleaved write. REQUIRES that file was opened with deinterleavedWrite enabled
    int write(int16_t** inBuffers, uint16_t numFrames)
    {
        assert(mConfig.deinterleavedWrite);
        assert(mConfig.format.sampleType == SampleType::_int16);
        return tinywav_write_i(&mFile, inBuffers, numFrames);
    }

    // interleaved write. REQUIRES that file was opened with deinterleavedWrite disabled
    int write(int16_t* inBuffer, uint16_t numFrames)
    {
        assert(!mConfig.deinterleavedWrite);
        assert(mConfig.format.sampleType == SampleType::_int16);
        return tinywav_write_i(&mFile, inBuffer, numFrames);
    }

private:
    Config const mConfig;
    TinyWav mFile;
};

}
}