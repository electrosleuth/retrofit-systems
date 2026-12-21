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

class Integration_App
{
public:

    struct A2DP_State {
        bool connected;
        barbi::media::Transport_State transport_state;
        uint8_t connected_dev_addr;
        std::string artist;
        std::string album;
        std::string title;
    };

    Integration_App(App_Context* ctx)
        : _ctx(ctx)
    {}

    virtual bool start() { return true; }

    // optional callbacks to implement for async BT notifications
    virtual void bluetooth_boot_complete() {}
    virtual void a2dp_state_changed(A2DP_State const& state) {}

    static void reboot() {
        hw_clear_bits(&watchdog_hw->ctrl, WATCHDOG_CTRL_ENABLE_BITS);
        watchdog_hw->scratch[5] = 0;
        watchdog_hw->scratch[6] = 0;
        watchdog_reboot(0, 0, 0);
        while (1) {
            tight_loop_contents();
            asm("");
        }
    }

protected:

    void esp32_enable(bool enable) {
        elogi("Turning ESP32 {}", enable ? "ON" : "OFF");
        if (enable) {
            epp::GPIO_Input esp_en_input_conf = {
                .pin = GPIO_ESP_EN,
                .pull = epp::GPIO_Pull::none,
                .edge = epp::GPIO_Trigger::none
            };
            _ctx->gpio.register_input(esp_en_input_conf);
        } else {
            epp::GPIO_Output esp_en_conf = {
                .pin = GPIO_ESP_EN,
                .initial_state = false
            };
            _ctx->gpio.register_output(esp_en_conf);
        }
    }

    App_Context* _ctx = nullptr;
};