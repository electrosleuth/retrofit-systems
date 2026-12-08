//
//  RGBLED.h
//
//  Created by Jay Coggin on 4/18/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "driver/ledc.h"

namespace es {

class RGBLED
{
public:
    struct Config {
        gpio_num_t pinRed;
        gpio_num_t pinGreen;
        gpio_num_t pinBlue;

        // if true, then the LED is on when the pin is low
        bool activeLow;
    };

    RGBLED(Config const conf);

    void setColor(float red, float green, float blue);

private:

    void configureChannel(ledc_channel_t ch, gpio_num_t pin);

    Config const mConfig;
};

template<
    ledc_channel_t CHANNEL,
    gpio_num_t PIN,
    bool ACTIVE_LOW
>
class PWMLED
{
public:

    void init()
    {
        ledc_timer_config_t timerConf = {
            .speed_mode = LEDC_LOW_SPEED_MODE,
            .duty_resolution = LEDC_TIMER_12_BIT,
            .timer_num = LEDC_TIMER_0,
            .freq_hz = 5000,
            .clk_cfg = LEDC_AUTO_CLK,
            .deconfigure = false
        };
        ESP_ERROR_CHECK(ledc_timer_config(&timerConf));

        ledc_channel_config_t chConf;
        chConf.gpio_num = (int)PIN;
        chConf.speed_mode = LEDC_LOW_SPEED_MODE;
        chConf.channel = CHANNEL;
        chConf.intr_type = LEDC_INTR_DISABLE;
        chConf.timer_sel = LEDC_TIMER_0;
        chConf.duty = 0;
        chConf.hpoint = 0;
        chConf.flags.output_invert = ACTIVE_LOW;
        ESP_ERROR_CHECK(ledc_channel_config(&chConf));
    }

    void set_level(float level)
    {
        // assume 12-bit resolution
        uint32_t multiplier = 4095;

        uint32_t dutyRed = (uint32_t)(level * (float)multiplier);

        ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, CHANNEL, dutyRed));
        ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, CHANNEL));
    }

private:

    void configureChannel(ledc_channel_t ch, gpio_num_t pin);
};


}