//
//  Created by Jay Coggin on 7/28/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <vector>

namespace es {

/**
 * @brief Abstraction for audio storage. Encapsulates storage and an array of pointers for use in DSP function arguments
 * 
 * @tparam T The type of a sample
 */
template <typename T>
class AudioBuffer {
public:
    AudioBuffer(uint32_t numChannels, uint32_t numSamples)
        : mStorage(numChannels * numSamples)
        , mPointers(numChannels)
    {
        for (uint32_t i = 0; i < numChannels; i++) {
            mPointers[i] = mStorage.data() + (i * numSamples);
        }
    }

    inline T** getPointers()
    {
        return mPointers.data();
    }

    inline T const** getReadPointers()
    {
        return (T const**)mPointers.data();
    }

    inline T* getRawStorage()
    {
        return mStorage.data();
    }

    inline uint32_t getSize()
    {
        return mStorage.size() / mPointers.size();
    }

    inline uint32_t get_len_frames()
    {
        return mStorage.size() / mPointers.size();
    }

    inline uint32_t getNumChannels()
    {
        return mPointers.size();
    }

private:
    std::vector<T> mStorage;
    std::vector<T*> mPointers;
};
}
