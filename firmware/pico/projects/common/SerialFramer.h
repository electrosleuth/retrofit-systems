//
//  SerialFramer.h
//
//  Created by Jay Coggin on 3/4/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>
#include <assert.h>
#include <array>

// plain C implementation of CRC16-CCITT that can be used
static uint16_t SerialFramer_GenericCRC16(uint8_t const* data, uint16_t len) {
    // calculate CRC16-CCITT
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < len; i++) {
        crc = (crc >> 8) | (crc << 8);
        crc ^= data[i];
        crc ^= (crc & 0xFF) >> 4;
        crc ^= crc << 12;
        crc ^= (crc & 0xFF) << 5;
    }
    return crc;
};

enum class SerialFramerError : uint8_t {
    none,
    messageTooLarge,
    corruptMessage,
    other
};

// Takes care of packing and unpacking a binary message from/to a serial stream such as a UART
// Implements packing and unpacking logic to form messages that look like:
//  PREAMBLE | SIZE | PAYLOAD | CRC
//  PREAMBLE is a fixed value that indicates the start of a message
//  SIZE is the size of the remaining frame in bytes (includes PAYLOAD and CRC size)
//  PAYLOAD is the actual message data, we are agnostic to the contents
//  CRC is calculated on the SIZE and PAYLOAD fields
template<typename PREAMBLE_TYPE,
         typename SIZE_TYPE,
         typename CRC_TYPE,
         PREAMBLE_TYPE PREAMBLE,
         SIZE_TYPE MAX_PAYLOAD_SIZE,
         void (*MSG_RX_CALLBACK)(SerialFramerError error, uint8_t const* data, uint16_t len),
         void (*SEND_BYTES_CALLBACK)(uint8_t const* data, uint16_t len),
         CRC_TYPE (*CALC_CRC)(uint8_t const* data, uint16_t len)>
class SerialFramer
{
    static_assert(MSG_RX_CALLBACK != nullptr, "MSG_RX_CALLBACK must be defined");
public:

    void handleReceivedBytes(uint8_t const* data, uint16_t len)
    {
        uint16_t consumed = 0;
        while (consumed < len) {
            switch (mState) {
                case State::preamble:
                    mPreambleScratch <<= 8;
                    mPreambleScratch |= data[consumed];
                    consumed++;
                    if (mPreambleScratch == PREAMBLE) {
                        mState = State::size;
                        mStateRxIdx = 0;
                        break;
                    }
                    break;
                case State::size:
                    mFrameSize <<= 8;
                    mFrameSize |= data[consumed];
                    mRxBuffer[mStateRxIdx] = data[consumed];
                    consumed++;
                    mStateRxIdx++;
                    if (mStateRxIdx == sizeof(SIZE_TYPE)) {
                        if (mFrameSize <= MAX_PAYLOAD_SIZE + sizeof(CRC_TYPE)) {
                            mStateRxIdx = 0;
                            mState = State::payload;
                        }
                        // message is too large, reset
                        else {
                            MSG_RX_CALLBACK(SerialFramerError::messageTooLarge, nullptr, 0);
                            mState = State::preamble;
                            mPreambleScratch = 0;
                        }
                    }
                    break;
                case State::payload:
                    mRxBuffer[sizeof(SIZE_TYPE) + mStateRxIdx] = data[consumed];
                    consumed++;
                    mStateRxIdx++;
                    if (mStateRxIdx == mFrameSize - sizeof(CRC_TYPE)) {
                        mStateRxIdx = 0;
                        mState = State::crc;
                        break;
                    }
                    break;
                case State::crc:
                    mFrameCRC <<= 8;
                    mFrameCRC |= data[consumed];
                    consumed++;
                    mStateRxIdx++;
                    if (mStateRxIdx == sizeof(CRC_TYPE)) {
                        if (mFrameCRC == CALC_CRC(mRxBuffer.data(), mFrameSize)) {
                            MSG_RX_CALLBACK(SerialFramerError::none, mRxBuffer.data() + sizeof(SIZE_TYPE), mFrameSize - sizeof(CRC_TYPE));
                        } else {
                            MSG_RX_CALLBACK(SerialFramerError::corruptMessage, nullptr, 0);
                        }
                        mState = State::preamble;
                        mPreambleScratch = 0;
                        break;
                    }
                    break;
            }
        }
    }

    void reset()
    {
        mState = State::preamble;
        mPreambleScratch = 0;
        mFrameSize = 0;
        mFrameCRC = 0;
        mStateRxIdx = 0;
    }

    void sendPayload(uint8_t const* data, uint16_t len)
    {
        // assert() alone isn't a safe bound here since NDEBUG (e.g. Release builds)
        // compiles it out entirely, which would let an oversized len overflow
        // txBuffer below. Bail out instead so the bound always holds.
        assert(len <= MAX_PAYLOAD_SIZE);
        if (len > MAX_PAYLOAD_SIZE) {
            return;
        }

        std::array<uint8_t, sizeof(PREAMBLE_TYPE) + sizeof(SIZE_TYPE) + MAX_PAYLOAD_SIZE + sizeof(CRC_TYPE)> txBuffer;

        SIZE_TYPE frameSize = len + sizeof(CRC_TYPE);

        // write the preamble to the buffer, MSB first
        for (size_t i = 0; i < sizeof(PREAMBLE_TYPE); i++) {
            txBuffer[i] = (PREAMBLE >> (8 * (sizeof(PREAMBLE_TYPE) - i - 1))) & 0xFF;
        }

        // write the size to the buffer, MSB first
        for (size_t i = 0; i < sizeof(SIZE_TYPE); i++) {
            txBuffer[sizeof(PREAMBLE_TYPE) + i] = (frameSize >> (8 * (sizeof(SIZE_TYPE) - i - 1))) & 0xFF;
        }

        // copy the payload into the buffer
        std::copy(data, data + len, txBuffer.data() + sizeof(PREAMBLE_TYPE) + sizeof(SIZE_TYPE));

        // calculate the CRC on the size and payload portion
        CRC_TYPE crc = CALC_CRC(txBuffer.data() + sizeof(PREAMBLE_TYPE), sizeof(SIZE_TYPE) + len);

        // write the CRC to the buffer, MSB first
        for (size_t i = 0; i < sizeof(CRC_TYPE); i++) {
            txBuffer[sizeof(PREAMBLE_TYPE) + sizeof(SIZE_TYPE) + len + i] = (crc >> (8 * (sizeof(CRC_TYPE) - i - 1)) & 0xFF);
        }

        // call out to send the packed
        SEND_BYTES_CALLBACK(txBuffer.data(), sizeof(PREAMBLE_TYPE) + sizeof(SIZE_TYPE) + len + sizeof(CRC_TYPE));
    }

private:
    std::array<uint8_t, sizeof(SIZE_TYPE) + MAX_PAYLOAD_SIZE> mRxBuffer;
    PREAMBLE_TYPE mPreambleScratch = 0;
    SIZE_TYPE mFrameSize = 0;
    CRC_TYPE mFrameCRC = 0;

    enum class State : uint8_t {
        preamble,
        size,
        payload,
        crc
    } mState = State::preamble;

    SIZE_TYPE mStateRxIdx = 0;
};
