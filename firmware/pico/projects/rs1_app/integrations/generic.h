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
class RS_Driver_Generic : public RS_Driver
{
public:

    static constexpr uint32_t RADIO_ID = CR_RADIO_ID_GENERIC;
    static constexpr uint16_t STATE_VECTOR_LEN = sizeof(crsv_generic_t);

    RS_Driver_Generic()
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

        xTaskCreate([](void* arg) {
            ((RS_Driver_Generic*)arg)->runTask();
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
            am_det_change
        };
        Type type;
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
                }
            }
        }
    }

    void notify_state_update()
    {
        rlogd_buf((uint8_t*)&_state_vector, STATE_VECTOR_LEN, "RS UPDATE: ");
        on_state_change((uint8_t*)&_state_vector, STATE_VECTOR_LEN);
    }

    QueueHandle_t _queue;
    crsv_generic_t _state_vector = {0};
};