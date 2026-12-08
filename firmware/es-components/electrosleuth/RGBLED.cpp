//
//  RGBLED.cpp
//
//  Created by Jay Coggin on 4/18/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "ui/RGBLED.h"

namespace es {

static const float sLevelToPWMDutyCurve[] = {
    0,
    0.00392156862745098,
    0.00784313725490196,
    0.0117647058823529,
    0.0156862745098039,
    0.0196078431372549,
    0.0274509803921569,
    0.0352941176470588,
    0.0470588235294118,
    0.0588235294117647,
    0.0705882352941176,
    0.0862745098039216,
    0.105882352941176,
    0.125490196078431,
    0.149019607843137,
    0.172549019607843,
    0.2,
    0.227450980392157,
    0.262745098039216,
    0.298039215686275,
    0.337254901960784,
    0.376470588235294,
    0.423529411764706,
    0.470588235294118,
    0.525490196078431,
    0.580392156862745,
    0.63921568627451,
    0.705882352941176,
    0.772549019607843,
    0.847058823529412,
    0.92156862745098,
    1
};

// take in a 0-1 level and return a 0-1 duty cycle
static float levelToPWMDuty(float level)
{
    if (level <= 0) {
        return 0;
    }
    if (level >= 1) {
        return 1;
    }

    // entries in the curve are linearly-spaced 1/32 apart from 0-1. Find which two entries this level falls between
    uint32_t numCurveEntries = sizeof(sLevelToPWMDutyCurve) / sizeof(sLevelToPWMDutyCurve[0]);
    int lowerIdx = (int)(level * numCurveEntries);
    int upperIdx = lowerIdx + 1;

    // interpolate the level between its 2 linearly-spaced X-axis points
    float lower = (float)lowerIdx / (float)numCurveEntries;
    float upper = (float)upperIdx / (float)numCurveEntries;
    float interp = (level - lower) / (upper - lower);
    return sLevelToPWMDutyCurve[lowerIdx] + interp * (sLevelToPWMDutyCurve[upperIdx] - sLevelToPWMDutyCurve[lowerIdx]);
}

#define LEDC_MODE               LEDC_LOW_SPEED_MODE
#define LEDC_RESOLUTION         LEDC_TIMER_12_BIT

RGBLED::RGBLED(Config const conf)
    : mConfig(conf)
{
    ledc_timer_config_t timerConf = {
        .speed_mode = LEDC_MODE,
        .duty_resolution = LEDC_RESOLUTION,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
        .deconfigure = false
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timerConf));

    configureChannel(LEDC_CHANNEL_0, conf.pinRed);
    configureChannel(LEDC_CHANNEL_1, conf.pinGreen);
    configureChannel(LEDC_CHANNEL_2, conf.pinBlue);
}

void RGBLED::configureChannel(ledc_channel_t ch, gpio_num_t pin)
{
    if (pin == GPIO_NUM_NC) {
        return;
    }

    ledc_channel_config_t chConf;
    chConf.gpio_num = (int)pin;
    chConf.speed_mode = LEDC_MODE;
    chConf.channel = ch;
    chConf.intr_type = LEDC_INTR_DISABLE;
    chConf.timer_sel = LEDC_TIMER_0;
    chConf.duty = 0;
    chConf.hpoint = 0;
    chConf.flags.output_invert = mConfig.activeLow;
    ESP_ERROR_CHECK(ledc_channel_config(&chConf));
}

void RGBLED::setColor(float red, float green, float blue)
{
    uint32_t dutyRed, dutyGreen, dutyBlue;
    uint32_t multiplier = 1;

    // assume 12-bit resolution
    multiplier = 4095;

    dutyRed = (uint32_t)(levelToPWMDuty(red) * multiplier);
    dutyGreen = (uint32_t)(levelToPWMDuty(green) * multiplier);
    dutyBlue = (uint32_t)(levelToPWMDuty(blue) * multiplier);

    if (red >= 0) {
        ESP_ERROR_CHECK(ledc_set_duty(LEDC_MODE, LEDC_CHANNEL_0, dutyRed));
        ESP_ERROR_CHECK(ledc_update_duty(LEDC_MODE, LEDC_CHANNEL_0));
    }
    if (green >= 0) {
        ESP_ERROR_CHECK(ledc_set_duty(LEDC_MODE, LEDC_CHANNEL_1, dutyGreen));
        ESP_ERROR_CHECK(ledc_update_duty(LEDC_MODE, LEDC_CHANNEL_1));
    }
    if (blue >= 0) {
        ESP_ERROR_CHECK(ledc_set_duty(LEDC_MODE, LEDC_CHANNEL_2, dutyBlue));
        ESP_ERROR_CHECK(ledc_update_duty(LEDC_MODE, LEDC_CHANNEL_2));
    }

}

}