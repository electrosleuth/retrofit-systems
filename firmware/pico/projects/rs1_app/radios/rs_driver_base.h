//
//  Created by Jay Coggin on 3/27/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "hardware/watchdog.h"
#include "RadioStateWidgets.h"
#include "main.h"

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <stdint.h>
#include <utility>

#include <string>

class RS_Driver
{
public:

    struct A2DP_State {
        bool connected;
        rbci::media::Transport_State transport_state;
        uint8_t connected_dev_addr;
        std::string artist;
        std::string album;
        std::string title;
    };

    virtual bool start() { return true; }

    virtual std::pair<uint8_t const*, uint16_t> get_state_vector() = 0;
    virtual QueueHandle_t get_queue() = 0;

    // optional callbacks to implement for async BT notifications
    virtual void bluetooth_boot_complete() {}
    virtual void a2dp_state_changed(A2DP_State const& state) {}

protected:
    void reboot()
    {
        hw_clear_bits(&watchdog_hw->ctrl, WATCHDOG_CTRL_ENABLE_BITS);
        watchdog_hw->scratch[5] = 0;
        watchdog_hw->scratch[6] = 0;
        watchdog_reboot(0, 0, 0);
        while (1) {
            tight_loop_contents();
            asm("");
        }
    }

    void esp32_enable(bool enable) {
        rlogi("Turning ESP32 %s", enable ? "on" : "off");
        if (enable) {
            crp_gpio_input_conf_t esp_en_input_conf = {
                .pin = GPIO_ESP_EN,
                .pull = crp_gpio_pull_t::none,
                .edge = crp_gpio_trigger_edge_t::none
            };
            crp_gpio_register_input(esp_en_input_conf);
        } else {
            crp_gpio_output_conf_t esp_en_conf = {
                .pin = GPIO_ESP_EN,
                .initial_state = false
            };
            crp_gpio_register_output(esp_en_conf);
        }
    }
};