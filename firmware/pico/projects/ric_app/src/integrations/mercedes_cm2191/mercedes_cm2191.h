//
//  Created by Jay Coggin on 6/2/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "integration_app_base.h"

/*
    Driver for the Mercedes Benz CM2191 radio, made by Alpine.

    - B+ AM Detection
    - Custom button matrix sniffer

    Button Matrix Sniffer:

    On the front panel connector, there are 3 consecutive pins labeled KS1 through KS3. There are 6 consecutive
    pins labeled KR0 through KR5. So this seemed like a standard 3x6 button matrix similar to the CM5903.
    
    I probed to find the KRx pins for - and + buttons (no effect during AM), then noted I could also grab number
    3 and number 4 buttons from the same KR2 and KR3 pins. But after tapping and looking with a logic analyzer,
    _all_ of the KRx pulses happen within the KS1 pulse, not within-for-at-at-most-1, with others offset in time, as the
    TSButtonMatrixSniffer handles. However, there are enough differentiating factors to discern the buttons.

    The KS1 pin is blipped high every 10ms, and we call each one of these periods a frame. Within a frame, KR2 and/or KR3
    could go high if one of our buttons is pressed. The length of time the KRx pin is high combined with the time from the
    KRx pin going high to the KS1 pin going low are different by 100-200us depending on which of the 4 buttons is pressed.
    This probably doesn't hold generally for more buttons.

    See the CM2191_ButtonPresses.sal file in Radios/CM2191/Logic Captures/ for a visual of these differences, with buttons
    annotated.
*/
template<
    void (*on_state_change)(uint8_t* state_vector, uint16_t len)
>
class RS_Driver_Mercedes_CM2191 : public RS_Driver
{
public:

    using CRSV_Type = crsv_mercedes_cm2191_t;
    static constexpr uint32_t RADIO_ID = CR_RADIO_ID_MB_CM2191;
    static constexpr uint16_t STATE_VECTOR_LEN = sizeof(CRSV_Type);

    // we tap the key scan 1 column
    static constexpr uint8_t PIN_KS1 = PLATPIN_OETAP_D0;

    // and we tap key read rows 2 and 3, since these give us -/+ buttons (which have no effect during AM) + 2 number buttons
    static constexpr uint8_t PIN_KR2 = PLATPIN_OETAP_D1;
    static constexpr uint8_t PIN_KR3 = PLATPIN_OETAP_D2;
    static constexpr uint8_t PIN_KR4 = PLATPIN_OETAP_D3;

    RS_Driver_Mercedes_CM2191()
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

        // BUTTON SETUP

        // register interrupt for key scan (column) 1, labeled KS1 on PCB
        crp_gpio_input_conf_t ks1_tap_conf = {
            .pin = PIN_KS1,
            .pull = crp_gpio_pull_t::none,
            .edge = crp_gpio_trigger_edge_t::falling,
            .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
                uint64_t now_us = epp::get_time_us();
                if (_irq_kr2_rise_time_us) {
                    _irq_button_frame.kr2_high_to_ks1_low_us = now_us - _irq_kr2_rise_time_us;

                    // since the falling edge of KS1 and one of the KRx lines can be close together in time, we handle the race where we get an interrupt for KS1
                    // going low before we do for the KRx row. It will be the same as the KRx high to KS1 low time
                    // if (!_irq_button_frame.kr2_high_time_us) {
                    //     _irq_button_frame.kr2_high_time_us = _irq_button_frame.kr2_high_to_ks1_low_us;
                    // }
                }
                if (_irq_kr3_rise_time_us) {
                    _irq_button_frame.kr3_high_to_ks1_low_us = now_us - _irq_kr3_rise_time_us;

                    // since the falling edge of KS1 and one of the KRx lines can be close together in time, we handle the race where we get an interrupt for KS1
                    // going low before we do for the KRx row. It will be the same as the KRx high to KS1 low time
                    // if (!_irq_button_frame.kr3_high_time_us) {
                    //     _irq_button_frame.kr3_high_time_us = _irq_button_frame.kr3_high_to_ks1_low_us;
                    // }
                }
                if (_irq_kr4_rise_time_us) {
                    _irq_button_frame.kr4_high_to_ks1_low_us = now_us - _irq_kr4_rise_time_us;
                }
                Event evt;
                evt.type = Event::Type::button_frame;
                evt.button_frame = _irq_button_frame;
                xQueueSendFromISR(_queue, &evt, nullptr);

                _irq_button_frame = {0};
                _irq_kr2_rise_time_us = 0;
                _irq_kr3_rise_time_us = 0;
                _irq_kr4_rise_time_us = 0;
            }
        };
        crp_gpio_register_input(ks1_tap_conf);

        // register input with interrupt for key read row 2, labeled KR2 on PCB
        crp_gpio_input_conf_t kr2_tap_conf = {
            .pin = PIN_KR2,
            .pull = crp_gpio_pull_t::none,
            .edge = crp_gpio_trigger_edge_t::both,
            .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
                uint64_t now_us = epp::get_time_us();
                if (edge == crp_gpio_trigger_edge_t::rising) {
                    _irq_kr2_rise_time_us = now_us;
                }
                // condition on having a non-zero rise time. If the race conditon discussed in the KS1 interrupt occurs, we will not have a rise time here, ignore it
                else if (edge == crp_gpio_trigger_edge_t::falling && _irq_kr2_rise_time_us) {
                    _irq_button_frame.kr2_high_time_us = now_us - _irq_kr2_rise_time_us;
                }
            }
        };
        crp_gpio_register_input(kr2_tap_conf);

        // register input with interrupt for key read row 3, labeled KR3 on PCB
        crp_gpio_input_conf_t kr3_tap_conf = {
            .pin = PIN_KR3,
            .pull = crp_gpio_pull_t::none,
            .edge = crp_gpio_trigger_edge_t::both,
            .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
                uint64_t now_us = epp::get_time_us();
                if (edge == crp_gpio_trigger_edge_t::rising) {
                    _irq_kr3_rise_time_us = now_us;
                }
                // condition on having a non-zero rise time. If the race conditon discussed in the KS1 interrupt occurs, we will not have a rise time here, ignore it
                else if (edge == crp_gpio_trigger_edge_t::falling && _irq_kr3_rise_time_us) {
                    _irq_button_frame.kr3_high_time_us = now_us - _irq_kr3_rise_time_us;
                }
            }
        };
        crp_gpio_register_input(kr3_tap_conf);

        // register input with interrupt for key read row 4, labeled KR4 on PCB
        crp_gpio_input_conf_t kr4_tap_conf = {
            .pin = PIN_KR4,
            .pull = crp_gpio_pull_t::none,
            .edge = crp_gpio_trigger_edge_t::both,
            .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
                uint64_t now_us = epp::get_time_us();
                if (edge == crp_gpio_trigger_edge_t::rising) {
                    _irq_kr4_rise_time_us = now_us;
                }
                // condition on having a non-zero rise time. If the race conditon discussed in the KS1 interrupt occurs, we will not have a rise time here, ignore it
                else if (edge == crp_gpio_trigger_edge_t::falling && _irq_kr4_rise_time_us) {
                    _irq_button_frame.kr4_high_time_us = now_us - _irq_kr4_rise_time_us;
                }
            }
        };
        crp_gpio_register_input(kr4_tap_conf);

        xTaskCreate([](void* arg) {
            ((RS_Driver_Mercedes_CM2191*)arg)->runTask();
        }, "RSNIFF", 4096, this, configMAX_PRIORITIES - 3, NULL);
    }

    virtual std::pair<uint8_t const*, uint16_t> get_state_vector() override
    {
        return { (uint8_t*)&_state_vector, STATE_VECTOR_LEN };
    }

    virtual QueueHandle_t get_queue() override { return _queue; }

private:

    struct Button_Frame {
        uint32_t kr2_high_time_us;
        uint32_t kr2_high_to_ks1_low_us;

        uint32_t kr3_high_time_us;
        uint32_t kr3_high_to_ks1_low_us;

        uint32_t kr4_high_time_us;
        uint32_t kr4_high_to_ks1_low_us;
    };

    struct Event {

        enum class Type {
            am_det_change,
            button_frame,
        };
        Type type;

        union {
            Button_Frame button_frame;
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
                    case Event::Type::button_frame:
                        process_button_frame(evt.button_frame);
                        break;
                }
            }
        }
    }

    void process_button_frame(Button_Frame const& frame)
    {
        uint8_t button_bitfield = 0;
        // filter out Seek left and right that have very short KR2 high times (<2us realistically)
        if (frame.kr2_high_time_us > 25) {
            // elogd("CM2191: KR2 high time {} us", frame.kr2_high_time_us);
            if (frame.kr2_high_to_ks1_low_us < 150) {
                // Number 4 - KR2 pulse is about as long as KS1 pulse, ~50us
                button_bitfield |= crsv_mercedes_cm2191_t::BTNMASK_NUM_4;
                // elogd("CM2191: Number 4 button pressed");
            } else {
                // Minus - KS1 pulse is ~300us in total length, with KR2 high time to KS1 low time of ~250us
                button_bitfield |= crsv_mercedes_cm2191_t::BTNMASK_MINUS;
                // elogd("CM2191: Minus button pressed");
            }
        }
        // nothing to filter out specifically, but pulses are about 50us in length, ensure they're at least half that
        if (frame.kr3_high_time_us > 25) {
            if (frame.kr3_high_to_ks1_low_us < 150) {
                // Number 3 - KR3 pulse is about as long as KS1 pulse, ~50us
                button_bitfield |= crsv_mercedes_cm2191_t::BTNMASK_NUM_3;
                // elogd("CM2191: Number 3 button pressed");
            } else {
                // Plus - KS1 pulse is ~300us in total length, with KR3 high time to KS1 low time of ~250us
                button_bitfield |= crsv_mercedes_cm2191_t::BTNMASK_PLUS;
                // elogd("CM2191: Plus button pressed");
            }
        }
        if (frame.kr4_high_time_us > 25) {
            if (frame.kr4_high_to_ks1_low_us < 150) {
                // Number 3 - KR3 pulse is about as long as KS1 pulse, ~50us
                button_bitfield |= crsv_mercedes_cm2191_t::BTNMASK_NUM_2;
                // elogd("CM2191: Number 2 button pressed");
            } else {
                // Plus - KS1 pulse is ~300us in total length, with KR3 high time to KS1 low time of ~250us
                button_bitfield |= crsv_mercedes_cm2191_t::BTNMASK_STAR;
                // elogd("CM2191: Star button pressed");
            }
        }

        // notify if the button state has changed
        if (button_bitfield != _prev_button_bitfield) {
            _state_vector.btn_bitfield = button_bitfield;
            notify_state_update();
            _prev_button_bitfield = button_bitfield;
        }
    }

    void notify_state_update()
    {
        elogd_buf((uint8_t*)&_state_vector, STATE_VECTOR_LEN, "RS UPDATE");
        on_state_change((uint8_t*)&_state_vector, STATE_VECTOR_LEN);
    }

    QueueHandle_t _queue;
    CRSV_Type _state_vector = {0};
    std::unique_ptr<TSButtonMatrixSniffer> _btn_matrix_sniffer;

    uint16_t _prev_button_bitfield = 0;

    Button_Frame _irq_button_frame = {0};
    uint64_t _irq_kr2_rise_time_us = 0;
    uint64_t _irq_kr3_rise_time_us = 0;
    uint64_t _irq_kr4_rise_time_us = 0;
};