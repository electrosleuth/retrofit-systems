//
//  serial_framer.h
//
//  Created by Jay Coggin on 12/3/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <assert.h>
#include <stdint.h>
#include <array>

namespace es {

// ========================= FRAMER DEFINITIONS =========================

inline uint16_t generic_crc16(uint8_t const* data, uint32_t len) {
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
}

inline uint32_t generic_crc32(uint8_t const* data, uint32_t len)
{
    // TI CRC peripheral settings:
    // - DL_CRC_32_POLYNOMIAL (0x04C11DB7)
    // - DL_CRC_BIT_NOT_REVERSED (standard CRC32)
    // - DL_CRC_INPUT_ENDIANESS_LITTLE_ENDIAN
    // - DL_CRC_OUTPUT_BYTESWAP_DISABLED
    // - Seed: 0xFFFFFFFF (BOOTLOADER_CRC_SEED)

    uint32_t seed = 0xFFFFFFFF;
    uint32_t crc = seed;
    const uint32_t poly = 0x04C11DB7;

    for (uint64_t i = 0; i < len; i++) {
        crc ^= (static_cast<uint32_t>(data[i]) << 24);

        for (int bit = 0; bit < 8; bit++) {
            if (crc & 0x80000000) {
                crc = (crc << 1) ^ poly;
            } else {
                crc = crc << 1;
            }
        }
    }

    return crc;
}

// Header at start of each RS1 message
struct Header {
    uint16_t payload_len;   // 15-bit length of the payload, excluding the header and CRC
    bool crc_is_32bit;      // true if CRC is 32-bit, false if CRC is 16-bit

    Header() : payload_len(0), crc_is_32bit(false) {}
    Header(uint16_t len, bool crc32) : payload_len(len), crc_is_32bit(crc32) {}

    uint16_t encode() const
    {
        return (payload_len & 0x7FFF) | (crc_is_32bit ? 0x8000 : 0);
    }

    void from(uint16_t header_bytes)
    {
        payload_len = header_bytes & 0x7FFF;
        crc_is_32bit = (header_bytes & 0x8000) != 0;
    }
};

enum class Framer_Error : uint8_t {
    none,
    message_too_large,
    corrupt_message,
    tx_timeout
};

template<uint32_t MAX_RX_PAYLOAD_LEN,
         uint32_t MAX_TX_PAYLOAD_LEN,
         uint16_t (*calc_crc16)(uint8_t const* data, uint32_t len),
         uint32_t (*calc_crc32)(uint8_t const* data, uint32_t len),
         uint64_t (*get_time_ms)(void)>
class Framer_Interface
{
public:

    void handle_received_bytes(uint8_t const* data, uint16_t len)
    {
        uint64_t now_ms = get_time_ms();
        if (len && _state != State::preamble && now_ms - _last_rx_time_ms > RX_MSG_TIMEOUT_MS) {
            // timeout waiting for rest of message, reset state
            // elogw("Framer Rx timeout");
            reset();
        }
        _last_rx_time_ms = now_ms;

        uint16_t consumed = 0;
        while (consumed < len) {
            // elogd("Framer state: {}, consumed: {}, len: {}", static_cast<int>(_state), consumed, len);
            switch (_state) {
                case State::preamble:
                    _preamble_scratch <<= 8;
                    _preamble_scratch |= data[consumed];
                    // elogd("Preamble scratch: 0x{:04X}", _preamble_scratch);
                    consumed++;
                    if (_preamble_scratch == PREAMBLE) {
                        _state = State::header;
                        _rx_idx_within_state = 0;
                        break;
                    }
                    break;
                case State::header:
                    _header_bytes <<= 8;
                    _header_bytes |= data[consumed];
                    _rx_buffer[_rx_idx_within_state] = data[consumed];
                    consumed++;
                    _rx_idx_within_state++;
                    if (_rx_idx_within_state == sizeof(HeaderType)) {
                        _curr_header.from(_header_bytes);
                        // elogd("HDR Rx, payload_len: {}, crc_is_32bit: {}", _curr_header.payload_len, _curr_header.crc_is_32bit);
                        if (_curr_header.payload_len <= MAX_RX_PAYLOAD_LEN) {
                            _rx_idx_within_state = 0;
                            _state = State::payload;
                        }
                        // message is too large, reset
                        else {
                            message_received(Framer_Error::message_too_large, nullptr, 0);
                            _state = State::preamble;
                            _preamble_scratch = 0;
                        }
                    }
                    break;
                case State::payload:
                    _rx_buffer[sizeof(HeaderType) + _rx_idx_within_state] = data[consumed];
                    consumed++;
                    _rx_idx_within_state++;
                    if (_rx_idx_within_state == _curr_header.payload_len) {
                        _rx_idx_within_state = 0;
                        _state = State::crc;
                        break;
                    }
                    break;
                case State::crc:
                    _crc_bytes <<= 8;
                    _crc_bytes |= data[consumed];
                    consumed++;
                    _rx_idx_within_state++;
                    if (_rx_idx_within_state == sizeof(uint16_t) && !_curr_header.crc_is_32bit) {
                        if (_crc_bytes == (uint32_t)calc_crc16(_rx_buffer.data(), sizeof(HeaderType) + _curr_header.payload_len)) {
                            message_received(Framer_Error::none, _rx_buffer.data() + sizeof(HeaderType), _curr_header.payload_len);
                        } else {
                            message_received(Framer_Error::corrupt_message, nullptr, 0);
                        }
                        reset();
                        break;
                    } else if (_rx_idx_within_state == sizeof(uint32_t) && _curr_header.crc_is_32bit) {
                        uint32_t calc_crc = calc_crc32(_rx_buffer.data(), sizeof(HeaderType) + _curr_header.payload_len);
                        if (_crc_bytes == calc_crc) {
                            message_received(Framer_Error::none, _rx_buffer.data() + sizeof(HeaderType), _curr_header.payload_len);
                        } else {
                            // eloge("Framer CRC32 mismatch: received 0x{:08x}, expected 0x{:08x}", _crc_bytes, calc_crc);
                            message_received(Framer_Error::corrupt_message, nullptr, 0);
                        }
                        reset();
                        break;
                    }
                    break;
            }
        }
    }

    void reset()
    {
        _state = State::preamble;
        _preamble_scratch = 0;
        _header_bytes = 0;
        _crc_bytes = 0;
        _rx_idx_within_state = 0;
    }

    uint8_t* get_tx_payload_buffer()
    {
        return _tx_buffer.data() + sizeof(PreambleType) + sizeof(HeaderType);
    }

    uint16_t get_max_tx_payload_len() const
    {
        return MAX_TX_PAYLOAD_LEN;
    }

    uint8_t* get_rx_payload_buffer()
    {
        return _rx_buffer.data() + sizeof(PreambleType) + sizeof(HeaderType);
    }

    uint16_t get_max_rx_payload_len() const
    {
        return MAX_RX_PAYLOAD_LEN;
    }

    // sends the payload that has been written into the appropriate place in _tx_buffer
    void send_payload(uint16_t payload_len)
    {
        assert(payload_len <= MAX_TX_PAYLOAD_LEN);

        // write the preamble to the buffer, MSB first
        for (size_t i = 0; i < sizeof(PreambleType); i++) {
            _tx_buffer[i] = (PREAMBLE >> (8 * (sizeof(PreambleType) - i - 1))) & 0xFF;
        }

        bool use_crc32 = payload_len >= CRC32_LEN_THRESH;
        Header hdr(payload_len, use_crc32);
        uint16_t header_bytes = hdr.encode();

        // write the size to the buffer, MSB first
        for (size_t i = 0; i < sizeof(HeaderType); i++) {
            _tx_buffer[sizeof(PreambleType) + i] = (header_bytes >> (8 * (sizeof(HeaderType) - i - 1))) & 0xFF;
        }

        // calculate CRC
        uint32_t crc = 0;
        if (use_crc32) {
            crc = calc_crc32(_tx_buffer.data() + sizeof(PreambleType), sizeof(HeaderType) + payload_len);
        } else {
            crc = calc_crc16(_tx_buffer.data() + sizeof(PreambleType), sizeof(HeaderType) + payload_len);
        }
        uint8_t crc_len = use_crc32 ? sizeof(uint32_t) : sizeof(uint16_t);

        // write the CRC to the buffer, MSB first. If CRC is 32-bit, write all 4 bytes, otherwise write the lower 2 bytes
        for (size_t i = 0; i < crc_len; i++) {
            _tx_buffer[sizeof(PreambleType) + sizeof(HeaderType) + payload_len + i] = (crc >> (8 * (crc_len - i - 1)) & 0xFF);
        }

        start_send(_tx_buffer.data(), sizeof(PreambleType) + sizeof(HeaderType) + payload_len + crc_len);
    }

    virtual void start_send(uint8_t const* data, uint16_t len) = 0;
    virtual void message_received(Framer_Error error, uint8_t const* data, uint16_t len) = 0;

protected:
    static constexpr uint16_t PREAMBLE_LEN = 2;
    static constexpr uint16_t HEADER_LEN = 2;
    static constexpr uint16_t MAX_CRC_LEN = 4;
    static constexpr uint16_t TX_CHUNK_PAD_LEN = 3;   // flow-control framers pad to a 4-byte chunk
    static constexpr uint16_t PREAMBLE = 0xDCCF;
    static constexpr uint16_t CRC32_LEN_THRESH = 64;
    static constexpr uint16_t RX_MSG_TIMEOUT_MS = 500;
    std::array<uint8_t, PREAMBLE_LEN + HEADER_LEN + MAX_TX_PAYLOAD_LEN + MAX_CRC_LEN + TX_CHUNK_PAD_LEN> _tx_buffer;

private:
    using PreambleType = uint16_t;
    using HeaderType = uint16_t;

    std::array<uint8_t, HEADER_LEN + MAX_RX_PAYLOAD_LEN + MAX_CRC_LEN> _rx_buffer;
    uint16_t _preamble_scratch = 0;
    uint16_t _header_bytes = 0;
    uint32_t _crc_bytes = 0;
    Header _curr_header;

    enum class State : uint8_t {
        preamble,
        header,
        payload,
        crc
    } _state = State::preamble;

    uint16_t _rx_idx_within_state = 0;
    uint64_t _last_rx_time_ms = 0;
};

template<uint32_t MAX_RX_PAYLOAD_LEN,
         uint32_t MAX_TX_PAYLOAD_LEN,
         void (*msg_rx_callback)(Framer_Error error, uint8_t const* data, uint16_t len),
         void (*send_bytes_callback)(uint8_t const* data, uint16_t len),
         uint16_t (*calc_crc16)(uint8_t const* data, uint32_t len),
         uint32_t (*calc_crc32)(uint8_t const* data, uint32_t len),
         uint64_t (*get_time_ms)(void)>
class Framer : public Framer_Interface<
    MAX_RX_PAYLOAD_LEN,
    MAX_TX_PAYLOAD_LEN,
    calc_crc16,
    calc_crc32,
    get_time_ms
>
{
protected:

    virtual void start_send(uint8_t const* data, uint16_t len) override {
        // call out to send the packet
        send_bytes_callback(data, len);
    }

    virtual void message_received(Framer_Error error, uint8_t const* data, uint16_t len) override {
        msg_rx_callback(error, data, len);
    }
};

}   // namespace es