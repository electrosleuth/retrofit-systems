//
//  PeakableRingBuffer.h
//
//  Created by Jay Coggin on 12/2/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <array>
#include <algorithm>
#include <cassert>
#include <utility>

// lock-free circular buffer using only static memory
template <
    typename T,
    uint32_t NUM_ELEMENTS>
class PeakableRingBuffer
{
public:

    static_assert(NUM_ELEMENTS > 0, "NUM_ELEMENTS must be > 0");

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

    uint32_t read(T* outData, uint32_t num_elements) noexcept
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
    volatile uint32_t _read_pos = 0;
    volatile uint32_t _write_pos = 0;
};
