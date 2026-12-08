//
//  CircularBuffer.h
//
//  Created by Jay Coggin on 2/6/20.
//  SPDX-FileCopyrightText: 2020 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <vector>
#include <algorithm>
#include <cassert>
#include <atomic>

#include <utility>
#include <array>

#pragma GCC push_options
#pragma GCC optimize("Ofast")

// lock-free circular buffer using only static memory
template <
    typename T,
    uint32_t NUM_ELEMENTS>
class Peakable_Ring_Buffer
{
public:

    void write_nonblocking(T const* data, uint32_t num_elements)
    {
        auto read_pos  = _read_pos;
        auto write_pos = _write_pos;
        auto spaceToWrite = spaceAvailable(read_pos, write_pos);

        if (num_elements > spaceToWrite) {
            read_pos += num_elements - spaceToWrite;
            _read_pos = read_pos;
        }

        auto numWritten = write(read_pos, write_pos, num_elements, data, true);

        assert(numWritten == num_elements);
        (void) numWritten;
    }

    void stage_write_noblock(T const* data, uint32_t num_elements)
    {
        auto read_pos  = _read_pos;
        auto write_pos = _write_pos;
        auto spaceToWrite = spaceAvailable(read_pos, write_pos);

        if (num_elements > spaceToWrite) {
            read_pos += num_elements - spaceToWrite;
            _read_pos = read_pos;
        }

        auto numWritten = write(read_pos, write_pos, num_elements, data, false);

        assert(numWritten == num_elements);
        (void) numWritten;
    }

    void commit_write(uint32_t num_elements)
    {
        _write_pos += num_elements;
    }

    uint32_t read(T* const* outData, uint32_t num_elements) noexcept
    {
        auto readPos = _read_pos;
        auto writePos = _write_pos;
        auto n = std::min(num_elements, numReady(readPos, writePos));

        if (n == 0) {
            return 0;
        }

        auto readPosInBuffer = readPos % NUM_ELEMENTS;
        auto max = std::min(n, NUM_ELEMENTS - readPosInBuffer);

        std::copy(_buffer.data() + readPosInBuffer, _buffer.data() + (readPosInBuffer + max), outData);

        if (n > max) {
            std::copy(_buffer.data(), _buffer.data() + (n - max), outData + max);
        }

        _read_pos = readPos + n;
        return n;
    }

    std::pair<T const*, uint32_t> peak()
    {
        auto readPos = _read_pos;
        auto writePos = _write_pos;
        auto n = numReady(readPos, writePos);

        if (n == 0) {
            return {nullptr, 0};
        }

        auto readPosInBuffer = readPos % NUM_ELEMENTS;
        auto max = std::min(n, NUM_ELEMENTS - readPosInBuffer);

        return {&_buffer[readPosInBuffer], max};
    }

    void commit_read(uint32_t num_elements)
    {
        auto readPos = _read_pos;
        _read_pos = readPos + num_elements;
    }

    void discard_all()
    {
        _read_pos = _write_pos;
    }

    uint32_t get_space_available() const noexcept  { return spaceAvailable(_read_pos, _write_pos); }
    uint32_t get_num_ready() const noexcept   { return numReady(_read_pos, _write_pos); }

    void reset() noexcept
    {
        _read_pos = 0;
        _write_pos = 0;
    }

    void clear() noexcept
    {
        std::fill(_buffer.begin(), _buffer.end(), static_cast<T>(0));
    }

    uint32_t capacity() const noexcept { return NUM_ELEMENTS; }

    uint32_t getReadPos() const noexcept  { return _read_pos;  }
    uint32_t getWritePos() const noexcept { return _write_pos; }

    void setReadPos(uint32_t newReadPos) noexcept     { _read_pos = newReadPos; }
    void setWritePos(uint32_t newWritePos) noexcept   { _write_pos = newWritePos; }

    void setPositions(uint32_t newReadPos, uint32_t newWritePos) noexcept
    {
        assert((newWritePos - newReadPos) < NUM_ELEMENTS && newReadPos <= newWritePos);

        setReadPos(newReadPos);
        setWritePos(newWritePos);
    }

private:
    uint32_t spaceAvailable(uint32_t readPos, uint32_t writePos) const noexcept
    {
        auto readPosInBuffer = readPos % NUM_ELEMENTS;
        auto writePosInBuffer = writePos % NUM_ELEMENTS;

        return (readPosInBuffer > writePosInBuffer ? readPosInBuffer - writePosInBuffer 
                                                   : (NUM_ELEMENTS - writePosInBuffer) + readPosInBuffer) - 1;
    }

    uint32_t numReady(uint32_t readPos, uint32_t writePos) const noexcept
    {
        auto writePosInBuffer = writePos % NUM_ELEMENTS;
        auto readPosInBuffer = readPos % NUM_ELEMENTS;

        return writePosInBuffer >= readPosInBuffer ? writePosInBuffer - readPosInBuffer 
                                                  : (NUM_ELEMENTS - readPosInBuffer) + writePosInBuffer;
    }

    uint32_t write(uint32_t readPos, uint32_t writePos, uint32_t num_elements, T const* inData, bool inc_write_pos) noexcept
    {
        auto n = std::min(num_elements, spaceAvailable(readPos, writePos));

        if (n == 0)
            return 0;

        auto writePosInBuffer = writePos % NUM_ELEMENTS;
        auto max = std::min(n, NUM_ELEMENTS - writePosInBuffer);

        std::copy(inData, inData + max, _buffer.data() + writePosInBuffer);

        if (n > max)
        {
            std::copy(inData + max, inData + n, _buffer.data());
        }

        if (inc_write_pos) {
            _write_pos = writePos + n;
        }
        return n;
    }

    std::array<T, NUM_ELEMENTS> _buffer;
    uint32_t _read_pos = 0;
    uint32_t _write_pos = 0;
};






// lock-free circular buffer using only static memory
template <
    typename T,
    uint32_t NUM_ELEMENTS>
class Peakable_Ring_Buffer_Ext_Mem
{
public:

    void set_mem(std::array<T, NUM_ELEMENTS>* buffer)
    {
        _buffer = buffer;
    }

    void write_nonblocking(T const* data, uint32_t num_elements)
    {
        // if (num_elements % 2 != 0) {
        //     printf("LOC8: num_elements %lu is not even\n", num_elements);
        // }
        auto read_pos  = _read_pos;
        auto write_pos = _write_pos;
        auto spaceToWrite = spaceAvailable(read_pos, write_pos);

        // if (spaceToWrite % 2 != 0) {
        //     printf("LOC9: spaceToWrite %lu is not even\n", spaceToWrite);
        // }

        if (num_elements > spaceToWrite) {
            read_pos += num_elements - spaceToWrite;
            _read_pos = read_pos;
        }

        auto numWritten = write(read_pos, write_pos, num_elements, data, true);

        assert(numWritten == num_elements);
        (void) numWritten;
    }

    void stage_write_noblock(T const* data, uint32_t num_elements)
    {
        auto read_pos  = _read_pos;
        auto write_pos = _write_pos;
        auto spaceToWrite = spaceAvailable(read_pos, write_pos);

        if (num_elements > spaceToWrite) {
            read_pos += num_elements - spaceToWrite;
            _read_pos = read_pos;
        }

        auto numWritten = write(read_pos, write_pos, num_elements, data, false);

        assert(numWritten == num_elements);
        (void) numWritten;
    }

    void commit_write(uint32_t num_elements)
    {
        _write_pos += num_elements;
    }

    uint32_t read(T* const* outData, uint32_t num_elements) noexcept
    {
        auto readPos = _read_pos;
        auto writePos = _write_pos;
        auto n = std::min(num_elements, numReady(readPos, writePos));

        if (n == 0) {
            return 0;
        }

        auto readPosInBuffer = readPos % NUM_ELEMENTS;
        auto max = std::min(n, NUM_ELEMENTS - readPosInBuffer);

        std::copy(_buffer->data() + readPosInBuffer, _buffer->data() + (readPosInBuffer + max), outData);

        if (n > max) {
            std::copy(_buffer->data(), _buffer->data() + (n - max), outData + max);
        }

        _read_pos = readPos + n;
        return n;
    }

    std::pair<T const*, uint32_t> peak()
    {
        auto readPos = _read_pos;
        auto writePos = _write_pos;
        auto n = numReady(readPos, writePos);

        if (n == 0) {
            return {nullptr, 0};
        }

        auto readPosInBuffer = readPos % NUM_ELEMENTS;
        auto max = std::min(n, NUM_ELEMENTS - readPosInBuffer);

        // if (max % 2 != 0) {
        //     printf("LOC4: max %lu is not even, read_pos=%lu, write_pos=%lu\n", max, readPos, writePos);
        // }

        return {&((*_buffer)[readPosInBuffer]), max};
    }

    void commit_read(uint32_t num_elements)
    {
        // if (num_elements % 2 != 0) {
        //     printf("LOC5: num_elements %lu is not even, read_pos=%lu, write_pos=%lu\n", num_elements, _read_pos, _write_pos);
        // }
        auto readPos = _read_pos;
        _read_pos = readPos + num_elements;
        // if (_read_pos % 2 != 0) {
        //     printf("LOC6: _read_pos %lu is not even\n", _read_pos);
        // }
    }

    void discard_all()
    {
        _read_pos = _write_pos;
        // if (_read_pos % 2 != 0) {
        //     printf("LOC7: _read_pos %lu is not even\n", _read_pos);
        // }
    }

    uint32_t get_space_available() const noexcept  { return spaceAvailable(_read_pos, _write_pos); }
    uint32_t get_num_ready() const noexcept   { return numReady(_read_pos, _write_pos); }

    void reset() noexcept
    {
        _read_pos = 0;
        _write_pos = 0;
    }

    void clear() noexcept
    {
        std::fill(_buffer->begin(), _buffer->end(), static_cast<T>(0));
    }

    uint32_t capacity() const noexcept { return NUM_ELEMENTS; }

    uint32_t getReadPos() const noexcept  { return _read_pos;  }
    uint32_t getWritePos() const noexcept { return _write_pos; }

    void setReadPos(uint32_t newReadPos) noexcept     { _read_pos = newReadPos; }
    void setWritePos(uint32_t newWritePos) noexcept   { _write_pos = newWritePos; }

    void setPositions(uint32_t newReadPos, uint32_t newWritePos) noexcept
    {
        assert((newWritePos - newReadPos) < NUM_ELEMENTS && newReadPos <= newWritePos);

        setReadPos(newReadPos);
        setWritePos(newWritePos);
    }

private:
    uint32_t spaceAvailable(uint32_t readPos, uint32_t writePos) const noexcept
    {
        auto readPosInBuffer = readPos % NUM_ELEMENTS;
        auto writePosInBuffer = writePos % NUM_ELEMENTS;

        return (readPosInBuffer > writePosInBuffer ? readPosInBuffer - writePosInBuffer 
                                                   : (NUM_ELEMENTS - writePosInBuffer) + readPosInBuffer) - 2;
    }

    uint32_t numReady(uint32_t readPos, uint32_t writePos) const noexcept
    {
        auto writePosInBuffer = writePos % NUM_ELEMENTS;
        auto readPosInBuffer = readPos % NUM_ELEMENTS;

        return writePosInBuffer >= readPosInBuffer ? writePosInBuffer - readPosInBuffer 
                                                  : (NUM_ELEMENTS - readPosInBuffer) + writePosInBuffer;
    }

    uint32_t write(uint32_t readPos, uint32_t writePos, uint32_t num_elements, T const* inData, bool inc_write_pos) noexcept
    {
        auto n = std::min(num_elements, spaceAvailable(readPos, writePos));

        if (n == 0)
            return 0;

        auto writePosInBuffer = writePos % NUM_ELEMENTS;
        auto max = std::min(n, NUM_ELEMENTS - writePosInBuffer);

        std::copy(inData, inData + max, _buffer->data() + writePosInBuffer);

        if (n > max)
        {
            std::copy(inData + max, inData + n, _buffer->data());
        }

        if (inc_write_pos) {
            _write_pos = writePos + n;
        }
        return n;
    }

    std::array<T, NUM_ELEMENTS>* _buffer;
    uint32_t _read_pos = 0;
    uint32_t _write_pos = 0;
};






















// lock-free circular buffer with multiple lanes (channels) of storage
template <typename T, typename Allocator = std::allocator<T>>
class CircularBuffer
{
public:
    CircularBuffer(size_t numLanes, size_t numElements) :
        mLanes(numLanes), mElements(numElements),
        mReadPos(0), mWritePos(0),
        mStorage(mLanes * mElements, static_cast<T>(0)),
        mBuffer(mLanes)
    {
        for (std::size_t lane = 0; lane < mLanes; ++lane)
            mBuffer[lane] = mStorage.data() + (mElements * lane);
    }

    size_t writeWithBlockingPolicy (size_t numElements, T const* const* inData) noexcept
    {
        return write(mReadPos.load(), mWritePos.load(), numElements, inData);
    }

    void writeWithNonBlockingPolicy (size_t numElements, T const* const* inData) noexcept
    {
        auto readPos  = mReadPos.load();
        auto writePos = mWritePos.load();
        auto spaceToWrite = spaceAvailable(readPos, writePos);

        if (numElements > spaceToWrite) {
            readPos += numElements - spaceToWrite;
            mReadPos.store(readPos);
        }

        auto numWritten = write(readPos, writePos, numElements, inData);

        assert(numWritten == numElements);
        (void) numWritten;
    }

    void skip(size_t numElements) noexcept
    {
        mReadPos += std::min(numElements, numReady(mReadPos.load(), mWritePos.load()));
    }

    std::size_t read(size_t numElements, T* const* outData) noexcept
    {
        auto readPos = mReadPos.load();
        auto writePos = mWritePos.load();
        auto n = std::min(numElements, numReady(readPos, writePos));

        if (n == 0)
            return 0;

        auto readPosInBuffer = readPos % mElements;
        auto max = std::min(n, mElements - readPosInBuffer);

        for (std::size_t lane = 0; lane < mLanes; ++lane)
            std::copy(mBuffer[lane] + readPosInBuffer, mBuffer[lane] + (readPosInBuffer + max), outData[lane]);

        if (n > max)
        {
            for (std::size_t lane = 0; lane < mLanes; ++lane)
                std::copy(mBuffer[lane], mBuffer[lane] + (n - max), outData[lane] + max);
        }

        mReadPos.store(readPos + n);
        return n;
    }

    size_t getSpaceAvailable() const noexcept  { return spaceAvailable(mReadPos.load(), mWritePos.load()); }
    size_t getNumReady() const noexcept   { return numReady(mReadPos.load(), mWritePos.load()); }

    void reset() noexcept
    {
        mReadPos.store(0);
        mWritePos.store(0);
    }

    void clear() noexcept
    {
        std::fill(mStorage.begin(), mStorage.end(), static_cast<T>(0));
    }

    size_t capacity() const noexcept { return mElements; }

    size_t getReadPos() const noexcept  { return mReadPos.load();  }
    size_t getWritePos() const noexcept { return mWritePos.load(); }

    void setReadPos(std::size_t newReadPos) noexcept     { mReadPos.store(newReadPos); }
    void setWritePos(std::size_t newWritePos) noexcept   { mWritePos.store(newWritePos); }

    void setPositions(std::size_t newReadPos, std::size_t newWritePos) noexcept
    {
        assert((newWritePos - newReadPos) < mElements && newReadPos <= newWritePos);

        setReadPos(newReadPos);
        setWritePos(newWritePos);
    }

private:
    size_t spaceAvailable(std::size_t readPos, std::size_t writePos) const noexcept
    {
        auto readPosInBuffer = readPos % mElements;
        auto writePosInBuffer = writePos % mElements;

        return (readPosInBuffer > writePosInBuffer ? readPosInBuffer - writePosInBuffer 
                                                   : (mElements - writePosInBuffer) + readPosInBuffer) - 1;
    }

    size_t numReady(std::size_t readPos, std::size_t writePos) const noexcept
    {
        auto writePosInBuffer = writePos % mElements;
        auto readPosInBuffer = readPos % mElements;

        return writePosInBuffer >= readPosInBuffer ? writePosInBuffer - readPosInBuffer 
                                                  : (mElements - readPosInBuffer) + writePosInBuffer;
    }

    size_t write (std::size_t readPos, std::size_t writePos, size_t numElements, T const* const* inData) noexcept
    {
        auto n = std::min(numElements, spaceAvailable(readPos, writePos));

        if (n == 0)
            return 0;

        auto writePosInBuffer = writePos % mElements;
        auto max = std::min(n, mElements - writePosInBuffer);

        for (std::size_t lane = 0; lane < mLanes; ++lane)
            std::copy(inData[lane], inData[lane] + max, mBuffer[lane] + writePosInBuffer);

        if (n > max)
        {
            for (std::size_t lane = 0; lane < mLanes; ++lane)
                std::copy(inData[lane] + max, inData[lane] + n, mBuffer[lane]);
        }

        mWritePos.store(writePos + n);
        return n;
    }

    using PointerAllocator = typename std::allocator_traits<Allocator>::template rebind_alloc<T*>;

    std::size_t const mLanes, mElements;
    std::atomic<std::size_t> mReadPos, mWritePos;
    std::vector<T, Allocator> mStorage;
    std::vector<T*, PointerAllocator> mBuffer;
};

#pragma GCC pop_options