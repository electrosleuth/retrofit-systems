//
//  Created by Jay Coggin on 8/1/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <optional>
#include <array>
#include <atomic>

namespace es {

template <typename T, size_t NUM_ELEMENTS>
class FifoQueue {
public:
    FifoQueue()
        : mReadPos(0)
        , mWritePos(0)
    {
    }

    void enqueue(T const& value)
    {
        auto readPos = mReadPos.load();
        auto writePos = mWritePos.load();
        auto spaceToWrite = spaceAvailable(readPos, writePos);

        if (!spaceToWrite) {
            mReadPos.store(readPos + 1);
        }

        mStorage[writePos] = value;
        mWritePos.store((writePos + 1) % mStorage.size());
    }

    std::optional<T> dequeue()
    {
        auto readPos = mReadPos.load();
        auto writePos = mWritePos.load();

        if (!numReady(readPos, writePos)) {
            return std::nullopt;
        }

        T outValue = mStorage[readPos];
        mReadPos.store((readPos + 1) % mStorage.size());

        return outValue;
    }

private:
    uint16_t spaceAvailable(uint16_t readPos, uint16_t writePos)
    {
        return (readPos > writePos ? readPos - writePos : (mStorage.size() - writePos) + readPos) - 1;
    }

    uint16_t numReady(uint16_t readPos, uint16_t writePos)
    {
        return writePos >= readPos ? writePos - readPos : (mStorage.size() - readPos) + writePos;
    }

    std::array<T, NUM_ELEMENTS> mStorage;
    std::atomic<uint16_t> mReadPos;
    std::atomic<uint16_t> mWritePos;
};

}