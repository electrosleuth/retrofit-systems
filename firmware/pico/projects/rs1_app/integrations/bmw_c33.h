//
//  Created by Jay Coggin on 3/27/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "integration_app_base.h"

template<
    void (*on_state_change)(uint8_t* state_vector, uint16_t len)
>
class RS_Driver_BMW_C33 : public RS_Driver
{
public:

    static constexpr uint32_t RADIO_ID = CR_RADIO_ID_BMW_C33;
    static constexpr uint16_t STATE_VECTOR_LEN = sizeof(crsv_bmw_c33_t);
    static constexpr uint8_t ASP_I2C_ADDR = 0x44;

    RS_Driver_BMW_C33()
    {
        _queue = xQueueCreate(20, sizeof(Event));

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

        BMWC33StyleButtonSniffer::Config btn_conf = {
            .pio = pio1,
            .debugPin = -1,
            .onFrameRxIRQ = [this](uint32_t word) {
                Event evt;
                evt.type = Event::Type::button_frame;
                evt.btn_frame.frame = word;
                xQueueSendFromISR(_queue, &evt, nullptr);
            },
            // called from within the processFrame() method when a button change is detected
            .onButtonChange = [this](uint32_t buttonBitfield) {
                rlogd("C33 button bitfield changed: 0x%08x", buttonBitfield);
                place_button_frame(buttonBitfield);
            }
        };
        _button_sniffer = make_unique<BMWC33StyleButtonSniffer>(btn_conf);

        xTaskCreate([](void* arg) {
            ((RS_Driver_BMW_C33*)arg)->runTask();
        }, "RSNIFF", 4096, this, configMAX_PRIORITIES - 3, NULL);
    }

    virtual std::pair<uint8_t const*, uint16_t> get_state_vector() override
    {
        return { (uint8_t*)&_state_vector, STATE_VECTOR_LEN };
    }

    virtual QueueHandle_t get_queue() override { return _queue; }

private:

    struct Event {

        enum class Type {
            i2c_rx,
            button_frame,
        };
        Type type;

        struct BMWC33ButtonFrame {
            uint32_t frame;
        };
        struct I2CSniffPayload {
            uint8_t size;
            uint8_t payload[33];
        };

        union {
            BMWC33ButtonFrame btn_frame;
            I2CSniffPayload i2c;
        };
    };

    void runTask()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(_queue, &evt, portMAX_DELAY)) {
                switch (evt.type) {
                    case Event::Type::button_frame:
                        _button_sniffer->processFrame(evt.btn_frame.frame);
                        break;
                    case Event::Type::i2c_rx:
                    {
                        uint8_t* data = evt.i2c.payload;
                        uint8_t len = evt.i2c.size;

                        // must contain at least 1 byte of payload
                        if (!data || !len) {
                            return;
                        }
                        if (len > 32) {
                            rloge("I2C SNIFF: Message size (%d) too large to send, dropping\n", len);
                            return;
                        }

                        rlogd_buf(data, len, "I2C Sniff Rx: ");
                        place_i2c_payload(data, len);
                        break;
                    }
                }
            }
        }
    }

    void place_i2c_payload(uint8_t const* data, uint8_t size)
    {
        uint8_t aspRegMapLen = 8;

        uint8_t* aspRegMapStart = nullptr;
        aspRegMapStart = _state_vector.asp_reg_map;
        assert(aspRegMapStart);

        uint8_t i = 0;
        while (i < size) {
            uint8_t dataIdx = 0;

            // map the upper 2-4 bits of the data byte to their address in our state blob
            // upper 2 bits of 0's means volume control, index 0
            if (data[i] >> 6 == 0) {
                dataIdx = 0;
            }
            // otherwise, the index is determined by the upper 3 bits
            else {
                switch (data[i] >> 5) {
                    case 6: dataIdx = 1; break;
                    case 7: dataIdx = 2; break;
                    case 4: dataIdx = 3; break;
                    case 5: dataIdx = 4; break;
                    case 2: dataIdx = 5; break;
                    // If upper 3 bits are 0b011, next lower bit tells us whether it's bass or treble control (index 6 or 7, respectively)
                    case 3: dataIdx = ((data[i] >> 4) & 0x1) ? 7 : 6; break;
                    deafult: break;
                }
            }

            // copy the data byte into the state blob
            aspRegMapStart[dataIdx] = data[i];

            i++;
        }

        // wait until we get a full register map write to consider the reg map synced
        if (size == aspRegMapLen) {
            _state_vector.asp_reg_map_synced = true;
            rlogd("TDA731X reg map synced");
        }
        notify_state_update();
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
    crsv_bmw_c33_t _state_vector = {0};
    std::unique_ptr<I2CSlaveSniffer> _i2c_sniffer;
    std::unique_ptr<BMWC33StyleButtonSniffer> _button_sniffer;
};