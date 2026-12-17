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
class RS_Driver_BMW_C43 : public RS_Driver
{
public:

    using CRSV_Type = crsv_bmw_c43_t;
    static constexpr uint32_t RADIO_ID = CR_RADIO_ID_BMW_C43;
    static constexpr uint16_t STATE_VECTOR_LEN = sizeof(CRSV_Type);
    static constexpr uint8_t ASP_I2C_ADDR = 0x44;

    RS_Driver_BMW_C43()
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
                rlogd("C43 button bitfield changed: 0x%08x", buttonBitfield);
                place_button_frame(buttonBitfield);
            }
        };
        _button_sniffer = make_unique<BMWC33StyleButtonSniffer>(btn_conf);

        xTaskCreate([](void* arg) {
            ((RS_Driver_BMW_C43*)arg)->runTask();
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
        uint8_t aspRegMapLen = ASP_REG_MAP_SIZE_TDA7342;

        uint8_t* aspRegMapStart = nullptr;
        aspRegMapStart = _state_vector.asp_reg_map;
        assert(aspRegMapStart);

        uint8_t const startAddr = data[0] & 0xF;
        bool autoIncrement = (data[0] >> 4) & 1;

        // copy in the new payload
        uint8_t payloadIdx = 1;
        uint8_t addr = startAddr;
        while (payloadIdx < size) {

            aspRegMapStart[addr] = data[payloadIdx];

            if (autoIncrement) {
                addr++;
            }
            payloadIdx++;
        }

        if (size == aspRegMapLen + 1) {
            if (!_state_vector.asp_reg_map_synced) {
                rlogd("TDA7342 reg map synced");
            }
            _state_vector.asp_reg_map_synced = true;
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
    CRSV_Type _state_vector = {0};
    std::unique_ptr<I2CSlaveSniffer> _i2c_sniffer;
    std::unique_ptr<BMWC33StyleButtonSniffer> _button_sniffer;
};