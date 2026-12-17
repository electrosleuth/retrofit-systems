//
//  Created by Jay Coggin on 7/14/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "integration_app_base.h"


class MB_CM1910_Button_Sniffer
{
public:
    struct Config {
        PIO pio;
        int8_t debugPin;
        std::function<void(uint32_t word)> on_frame_rx_irq;
        std::function<void(uint32_t buttonBitfield)> on_button_change;
    };

    MB_CM1910_Button_Sniffer(Config const& config)
        : _config(config)
    {
        _instance = this;
        setup_start_pio();
    }

    void processFrame(uint32_t word)
    {
        for (uint8_t i = 0; i < 2; i++) {

            // get the first (top) or second (bottom) 10-bit segment from the word
            uint16_t seg = (word >> (10 - i * 10)) & 0x3FF;

            // start of frame is indicated by top bit (bit 9) being low
            bool sof = !((seg >> 9) & 1);

            // if we are waiting to sync and found a SOF, start running
            if (_state == State::sync && sof) {
                _state = State::run;
                _seg_idx = 0;
                _frame_bitfield = 0;
                _prev_frame_bitfield = IDLE_FRAME_BITFIELD;
            }
            if (_state == State::run) {

                if (_seg_idx == 0 && !sof) {
                    rlogw("CM1910 segment 0 is not a SOF, re-syncing");
                    _state = State::sync;
                    _seg_idx = -1;
                    continue;
                }

                // shift the frame bitfield left by 9 and store the low 9 bits of the segment, which is the actual data
                _frame_bitfield <<= 9;
                _frame_bitfield |= (seg & 0x1FF);

                _seg_idx++;

                // once we reach the end of the frame, call the client callback with the processed button bitfield if it changed
                if (_seg_idx == 4) {
                    if (_frame_bitfield != _prev_frame_bitfield) {

                        rlogd("CM1910 button frame changed: %016llx", _frame_bitfield);

                        uint32_t btn_bf = 0;

                        // active-low frame bitfield
                        if (!(_frame_bitfield & (uint64_t)Button_Frame_Position::num8)) {
                            btn_bf |= crsv_mercedes_cm1910_t::BTNMASK_NUM_8;
                        }
                        if (!(_frame_bitfield & (uint64_t)Button_Frame_Position::num0)) {
                            btn_bf |= crsv_mercedes_cm1910_t::BTNMASK_NUM_0;
                        }
                        if (!(_frame_bitfield & (uint64_t)Button_Frame_Position::star)) {
                            btn_bf |= crsv_mercedes_cm1910_t::BTNMASK_STAR;
                        }
                        if (!(_frame_bitfield & (uint64_t)Button_Frame_Position::pound)) {
                            btn_bf |= crsv_mercedes_cm1910_t::BTNMASK_POUND;
                        }
                        _config.on_button_change(btn_bf);
                        _prev_frame_bitfield = _frame_bitfield;
                    }
                    _seg_idx = 0;
                    _frame_bitfield = 0;
                }
            }
        }
    }

private:

    // position of each button in the frame bitfield created by concatenating 9 bits each from 4 segments,
    // starting at the one where the DATA line is low when SYNC goes high. First clocked bit after this is
    // the MSB, bit 35
    enum class Button_Frame_Position : uint64_t {
        num8 = (1 << 29),
        num0 = (1 << 28),
        star = (1 << 19),
        pound = (1 << 10)
    };

    static inline MB_CM1910_Button_Sniffer* _instance = nullptr;

    // the frame bitfield has 36 bits of data. When idle, all are 1's except for the lowest bit, which is 0.
    static constexpr uint64_t IDLE_FRAME_BITFIELD = (1ULL << 36) - 2;

    void setup_start_pio();
    static void _data_rx_irq();

    Config const _config;
    uint8_t _pio_sm;

    enum class State {
        sync,
        run
    } _state = State::sync;

    int8_t _seg_idx = -1;
    uint64_t _frame_bitfield = 0;
    uint64_t _prev_frame_bitfield = IDLE_FRAME_BITFIELD;
};

/*
    Driver for the Mercedes Benz CM1910 radio, made by Alpine.

    - AM and FM are decoded inside the ASP (TEA6880), so those are off limits for audio MIM. WB comes in on a standard stereo input A though.
    - B+ WB Detection
    - Custom button sniffer using PIO and tapping 3 front panel digital lines
*/

template<
    void (*on_state_change)(uint8_t* state_vector, uint16_t len)
>
class RS_Driver_Mercedes_CM1910 : public RS_Driver
{
public:

    using CRSV_Type = crsv_mercedes_cm1910_t;
    static constexpr uint32_t RADIO_ID = CR_RADIO_ID_MB_CM1910;
    static constexpr uint16_t STATE_VECTOR_LEN = sizeof(CRSV_Type);
    static constexpr uint8_t ASP_I2C_ADDR = 0x18;

    // clock line (labeled "CLK" on PCB)
    static constexpr uint8_t PIN_CLK        = PLATPIN_OETAP_D2;

    // sync line (labeled "P/S" on PCB)
    static constexpr uint8_t PIN_SYNC_PS    = PLATPIN_OETAP_D3;

    // data line (labeled "K" on PCB. NOT the one labeled "DATA", which does not in fact carry data)
    static constexpr uint8_t PIN_DATA_K     = PLATPIN_OETAP_D4;

    RS_Driver_Mercedes_CM1910()
    {
        _queue = xQueueCreate(20, sizeof(Event));

        // setup our AMDET GPIO to trigger when the weather band (WB) source
        // is selected
        I2CSlaveSniffer::Config i2c_conf = {
            .i2cInst = i2c1,
            .sclPin = PLATPIN_OETAP_D0,
            .sdaPin = PLATPIN_OETAP_D1,
            .i2cAddr = ASP_I2C_ADDR,
            .onMessageRxIRQ = [this](uint8_t const* data, uint8_t size) {
                Event evt;
                evt.type = Event::Type::i2c_rx;
                evt.i2c.size = size;
                memcpy(evt.i2c.payload, data, size);
                xQueueSendFromISR(_queue, &evt, nullptr);
            }
        };
        _i2c_sniffer = make_unique<I2CSlaveSniffer>(i2c_conf);

        MB_CM1910_Button_Sniffer::Config btn_conf = {
            .pio = pio1,
            .debugPin = -1,
            .on_frame_rx_irq = [this](uint32_t word) {
                Event evt;
                evt.type = Event::Type::button_frame;
                evt.button_frame.frame = word;
                xQueueSendFromISR(_queue, &evt, nullptr);
            },
            // called from within the processFrame() method when a button change is detected
            .on_button_change = [this](uint32_t buttonBitfield) {
                rlogd("CM1910 button bitfield changed: 0x%08x", buttonBitfield);
                place_button_frame(buttonBitfield);
            }
        };
        _button_sniffer = make_unique<MB_CM1910_Button_Sniffer>(btn_conf);

        xTaskCreate([](void* arg) {
            ((RS_Driver_Mercedes_CM1910*)arg)->runTask();
        }, "RSNIFF", 4096, this, configMAX_PRIORITIES - 3, NULL);
    }

    virtual std::pair<uint8_t const*, uint16_t> get_state_vector() override
    {
        return { (uint8_t*)&_state_vector, STATE_VECTOR_LEN };
    }

    virtual QueueHandle_t get_queue() override { return _queue; }

private:

    static constexpr uint8_t TEA6880_REG_ADDR_SSEL = 0x04;

    enum class TEA6880_MSS {
        input_c,
        input_b,
        input_a,
        amfm,
        input_d,
        chime1,
        chime2,
        chime3,
    };

    struct Button_Frame {
        uint32_t frame;
    };

    struct Event {

        enum class Type {
            button_frame,
            i2c_rx
        };
        Type type;

        struct I2C_Payload {
            uint8_t size;
            uint8_t payload[33];
        };

        union {
            Button_Frame button_frame;
            I2C_Payload i2c;
        };
    };

    void runTask()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(_queue, &evt, portMAX_DELAY)) {
                switch (evt.type) {
                    case Event::Type::button_frame:
                        _button_sniffer->processFrame(evt.button_frame.frame);
                        break;
                    case Event::Type::i2c_rx:
                    {
                        uint8_t* data = evt.i2c.payload;
                        uint8_t len = evt.i2c.size;

                        // must contain at least 1 byte of payload
                        if (!data || !len) {
                            break;
                        }
                        if (len > 32) {
                            rloge("I2C SNIFF: Message size (%d) too large to send, dropping\n", len);
                            break;
                        }

                        // rlogd_buf(data, len, "I2C Sniff Rx: ");

                        uint8_t reg_addr = data[0] & 0x7F;
                        if (reg_addr == TEA6880_REG_ADDR_SSEL) {
                            TEA6880_MSS source = (TEA6880_MSS)(data[1] & 0x07);
                            if (source == TEA6880_MSS::input_a) {
                                rlogi("TEA6880 WB source selected");
                                _state_vector.shsrc_selected = true;
                                notify_state_update();
                            } else {
                                rlogi("TEA6880 non-WB source selected: %d", (int)source);
                                _state_vector.shsrc_selected = false;
                                notify_state_update();
                            }
                        }
                        break;
                    }
                }
            }
        }
    }

    void place_button_frame(uint32_t buttonBitfield)
    {
        _state_vector.btn_bitfield = buttonBitfield;
        notify_state_update();
    }

    void notify_state_update()
    {
        rlogd_buf((uint8_t*)&_state_vector, STATE_VECTOR_LEN, "RS UPDATE: ");
        on_state_change((uint8_t*)&_state_vector, STATE_VECTOR_LEN);
    }

    QueueHandle_t _queue;
    CRSV_Type _state_vector = {0};

    std::unique_ptr<I2CSlaveSniffer> _i2c_sniffer;
    std::unique_ptr<MB_CM1910_Button_Sniffer> _button_sniffer;
};