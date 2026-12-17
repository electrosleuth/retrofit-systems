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
class RS_Driver_BMW_CM5903L : public RS_Driver
{
public:

    using CRSV_Type = crsv_bmw_cm5903l_t;
    static constexpr uint32_t RADIO_ID = CR_RADIO_ID_BMW_CM5903L;
    static constexpr uint16_t STATE_VECTOR_LEN = sizeof(CRSV_Type);

    RS_Driver_BMW_CM5903L()
    {
        _queue = xQueueCreate(20, sizeof(Event));

        // setup our AMDET GPIO to trigger on a change
        crp_gpio_input_conf_t amdetConf = {
            .pin = PLATPIN_AMDET,
            .pull = crp_gpio_pull_t::none,
            .edge = crp_gpio_trigger_edge_t::both,
            .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
                Event evt;
                evt.type = Event::Type::am_det_change;
                xQueueSendFromISR(_queue, &evt, nullptr);
            }
        };
        crp_gpio_register_input(amdetConf);

        // do an initial read of the AMDET state
        _state_vector.shsrc_selected = crp_gpio_get(PLATPIN_AMDET);

        TSButtonMatrixSniffer::Config tsBtnMatrixConf = {
            .numDriveRows = 3,
            .numReadCols = 3,
            .row1DrivePin = PLATPIN_OETAP_D0,
            .debouncePeriods = 3,
            .colTriggerMaxError_us = 1000,
            .colReadPins = { PLATPIN_OETAP_D1, PLATPIN_OETAP_D2, PLATPIN_OETAP_D3},
            .onGPIOIrq = [this](uint64_t timestamp, bool isRow1, int8_t col) {
                Event evt = {
                    .type = Event::Type::btn_matrix_ts
                };
                evt.btn_matrix_ts.timestamp = timestamp;
                evt.btn_matrix_ts.is_row_1 = isRow1;
                evt.btn_matrix_ts.col_idx = col;
                xQueueSendFromISR(_queue, &evt, nullptr);
            },
            .onButtonChange = [this](uint32_t buttonBitfield) {
                rlogd("TS Button Matrix button bitfield changed: 0x%08x", buttonBitfield);
                _state_vector.btn_bitfield = buttonBitfield;
                notify_state_update();
            }
        };
        _btn_matrix_sniffer = make_unique<TSButtonMatrixSniffer>(tsBtnMatrixConf);

        xTaskCreate([](void* arg) {
            ((RS_Driver_BMW_CM5903L*)arg)->runTask();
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
            am_det_change,
            btn_matrix_ts
        };
        Type type;

        struct Button_Matrix_Timestamp {
            uint64_t timestamp;
            bool is_row_1;
            int8_t col_idx;
        };

        union {
            Button_Matrix_Timestamp btn_matrix_ts;
        };
    };

    void runTask()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(_queue, &evt, portMAX_DELAY)) {
                switch (evt.type) {
                    case Event::Type::am_det_change:
                    {
                        bool new_val = crp_gpio_get(PLATPIN_AMDET);
                        if (new_val != _state_vector.shsrc_selected) {
                            _state_vector.shsrc_selected = new_val;
                            notify_state_update();
                        }
                        break;
                    }
                    case Event::Type::btn_matrix_ts:
                        _btn_matrix_sniffer->processTimestamp(evt.btn_matrix_ts.timestamp, evt.btn_matrix_ts.is_row_1, evt.btn_matrix_ts.col_idx);
                        break;
                }
            }
        }
    }

    void notify_state_update()
    {
        // rlogd_buf((uint8_t*)&_state_vector, STATE_VECTOR_LEN, "RS UPDATE: ");
        on_state_change((uint8_t*)&_state_vector, STATE_VECTOR_LEN);
    }

    QueueHandle_t _queue;
    CRSV_Type _state_vector = {0};
    std::unique_ptr<TSButtonMatrixSniffer> _btn_matrix_sniffer;
};