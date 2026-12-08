//
//  StatusLED.h
//
//  Created by Jay Coggin on 10/28/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "esp_timer.h"
#include "../ui/RGBLED.h"

#include <stdint.h>
#include <memory>
#include <variant>
#include <mutex>

namespace es {

struct LEDKeyFrame {
    float red;
    float green;
    float blue;
    uint16_t durationMS;
};

struct LEDKeyframeAnimation {
    LEDKeyFrame const* keyFrames;
    uint8_t numKeyFrames;
    bool repeat;
    bool interpolate;

    uint32_t getDurationMS() const
    {
        uint32_t duration = 0;
        for (int i = 0; i < numKeyFrames; i++) {
            duration += keyFrames[i].durationMS;
        }
        return duration;
    }

    void getFrame(uint32_t timeMS, float& red, float& green, float& blue) const
    {
        uint32_t animDuration = getDurationMS();

        if (timeMS >= animDuration && !repeat) {
            red = keyFrames[numKeyFrames - 1].red;
            green = keyFrames[numKeyFrames - 1].green;
            blue = keyFrames[numKeyFrames - 1].blue;
            return;
        }

        uint32_t currSequenceTime = timeMS % animDuration;

        // find the 2 keyframes we are between
        uint8_t keyFrameIndexLower = 0;
        uint8_t keyFrameIndexUpper = 0;
        uint32_t frameTimeStart = 0;
        float interFramePct = 0.0f;

        for (uint8_t f = 0; f < numKeyFrames; f++) {
            if (currSequenceTime >= frameTimeStart && currSequenceTime < frameTimeStart + keyFrames[f].durationMS) {
                keyFrameIndexLower = f;
                keyFrameIndexUpper = f < numKeyFrames - 1 ? f + 1 : 0;
                interFramePct = (float)(currSequenceTime - frameTimeStart) / (float)keyFrames[f].durationMS;
                break;
            }
            frameTimeStart += keyFrames[f].durationMS;
        }

        if (interpolate) {
            red = keyFrames[keyFrameIndexLower].red + (keyFrames[keyFrameIndexUpper].red - keyFrames[keyFrameIndexLower].red) * interFramePct;
            green = keyFrames[keyFrameIndexLower].green + (keyFrames[keyFrameIndexUpper].green - keyFrames[keyFrameIndexLower].green) * interFramePct;
            blue = keyFrames[keyFrameIndexLower].blue + (keyFrames[keyFrameIndexUpper].blue - keyFrames[keyFrameIndexLower].blue) * interFramePct;
        } else {
            red = keyFrames[keyFrameIndexLower].red;
            green = keyFrames[keyFrameIndexLower].green;
            blue = keyFrames[keyFrameIndexLower].blue;
        }
    }
};

namespace sled {

struct StaticColor {
    float red = 0.f;
    float green = 0.f;
    float blue = 0.f;
    uint32_t fadeTimeMS = 0;

    StaticColor() = default;
};

struct BreathingColor {
    float red = 0.f;
    float green = 0.f;
    float blue = 0.f;
    uint32_t periodMS = 0;

    BreathingColor() = default;
};

using Context = std::variant<StaticColor, BreathingColor>;

}

struct Status_LED_Animation {
    enum class Type {
        static_level,
        sine_breathing
    };
    Type type;

    struct Static_Level {
        float level;
    };
    struct Sine_Breathing {
        float min_level;
        float max_level;
        uint16_t period_ms;
    };
    union {
        Static_Level static_level;
        Sine_Breathing sine_breathing;
    };
};

template<
    ledc_channel_t PWM_CHANNEL,
    gpio_num_t PIN,
    uint16_t FRAME_RATE_HZ
>
class StatusLED
{
public:

    void init()
    {
        _led.init();
    }

    void set_animation(Status_LED_Animation const& anim)
    {
        _queued_anim = anim;
    }

    // assume that this called once every 1/FRAME_RATE_HZ seconds - update the LED PWM output according to the current animation
    void process()
    {
        bool pending_anim = false;
        if (_queued_anim.has_value()) {
            // if transitioning sine breathting to another sine breathing, we wait until a completer period has finished
            if (_queued_anim->type == Status_LED_Animation::Type::sine_breathing && _anim.type == Status_LED_Animation::Type::sine_breathing) {
                pending_anim = true;
            } else {
                _anim = _queued_anim.value();
                _queued_anim = std::nullopt;
                _process_call_count = 0;
            }
        }

        switch (_anim.type) {
            case Status_LED_Animation::Type::static_level:
                // printf("Set static level: %f\n", _anim.static_level.level);
                _led.set_level(perceptual_to_pwm(_anim.static_level.level));
                break;
            case Status_LED_Animation::Type::sine_breathing:
            {
                float anim_period_ms = (float)_anim.sine_breathing.period_ms;

                // calculate our current phase in the 0 to 1.0 range, then add 0.5 so that we are between 0.5 and 1.5
                // this makes the cosine function below start at a trough (at pi)
                float phase = 0.5f + fmodf((float)_process_call_count * FRAME_RATE_PERIOD_MS / anim_period_ms, 1.0f);

                // wait until a wrap of phase to start the next pattern
                if (pending_anim && phase < _prev_phase) {
                    pending_anim = false;
                    _anim = _queued_anim.value();
                    _queued_anim = std::nullopt;
                    _process_call_count = 0;
                    phase = 0.5f + fmodf((float)_process_call_count * FRAME_RATE_PERIOD_MS / (float)_anim.sine_breathing.period_ms, 1.0f);
                }
                _prev_phase = phase;

                float level = _anim.sine_breathing.min_level + (_anim.sine_breathing.max_level - _anim.sine_breathing.min_level) *
                    (0.5f * (1.0f + cosf(2.0f * M_PI * phase)));
                assert (level <= _anim.sine_breathing.max_level);
                assert(level >= 0.0f && level <= 1.0f);
                _led.set_level(perceptual_to_pwm(level));
                break;
            }
            default:
                break;
        }
        _process_call_count++;
    }

private:

    static float perceptual_to_pwm(float brightness) {
        const float gamma = 2.2f;
        if (brightness < 0.0f) brightness = 0.0f;
        if (brightness > 1.0f) brightness = 1.0f;
        return powf(brightness, gamma);
    }

    static constexpr float FRAME_RATE_PERIOD_MS = 1000.0f / (float)FRAME_RATE_HZ;

    sled::Context _ctx;
    PWMLED<PWM_CHANNEL, PIN, false> _led;
    Status_LED_Animation _anim;
    std::optional<Status_LED_Animation> _queued_anim = std::nullopt;
    uint32_t _process_call_count = 0;
    float _prev_phase = 0.0f;
};

class StatusLEDServer
{
public:
    struct Config {
        uint16_t frameRateHz;
        gpio_num_t pinRed;
        gpio_num_t pinGreen;
        gpio_num_t pinBlue;
    };

    StatusLEDServer(Config const& conf)
    {
        mStatusLED = std::make_unique<RGBLED>(RGBLED::Config{
            .pinRed = conf.pinRed,
            .pinGreen = conf.pinGreen,
            .pinBlue = conf.pinBlue,
            .activeLow = false
        });

        // create our event queue to deliver section updates to the render callback
        mRenderEvtQueue = xQueueCreate(10, sizeof(sled::Context));

        // init animation to blank
        mCurrCtx = sled::StaticColor{0, 0, 0, 0};

        // setup a hardware timer to wake up at our frame rate cadence and render
        esp_timer_create_args_t timerArgs = {
            .callback = sUpdateDisplayTimerFired,
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "led-render",
            .skip_unhandled_events = true
        };
        ESP_ERROR_CHECK(esp_timer_create(&timerArgs, &mRenderTimer));
        ESP_ERROR_CHECK(esp_timer_start_periodic(mRenderTimer, 1.0/(double)conf.frameRateHz * (double)1e6));
    }

    void showAnimation(LEDKeyframeAnimation const* anim)
    {
        std::lock_guard<std::mutex> guard(mAnimationChangeMutex);
        mCurrentAnimation = anim;
        mAnimationChanged = true;
    }

    void updateLED(sled::Context const& ctx)
    {
        xQueueSend(mRenderEvtQueue, &ctx, 0);
    }

private:

    void updateDisplay()
    {
        std::lock_guard<std::mutex> guard(mAnimationChangeMutex);

        auto now = esp_timer_get_time();

        sled::Context ctx;
    
        while (pdTRUE == xQueueReceive(mRenderEvtQueue, &ctx, 0)) {

            // pull out any update context events in our queue and apply them first
            if (std::holds_alternative<sled::StaticColor>(ctx)) {
                mFadeStartTime_us = now;
                mFadeStartColor = mCurrColor;
            } else if (std::holds_alternative<sled::BreathingColor>(ctx)) {
                // mDevice.setContrast(std::get<SetContrast>(evt).contrast);
                // mDisplaySettingChanged = true;
            }
            mCurrCtx = ctx;
        }

        if (std::holds_alternative<sled::StaticColor>(mCurrCtx)) {
            auto const& staticColor = std::get<sled::StaticColor>(mCurrCtx);
            if (staticColor.fadeTimeMS > 0) {
                float fadePct = (float)(now - mFadeStartTime_us) / (float)(staticColor.fadeTimeMS * 1000);
                if (fadePct >= 1.0f) {
                    mCurrColor = Color(staticColor.red, staticColor.green, staticColor.blue);
                } else {
                    mCurrColor.red = mFadeStartColor.red + (staticColor.red - mFadeStartColor.red) * fadePct;
                    mCurrColor.green = mFadeStartColor.green + (staticColor.green - mFadeStartColor.green) * fadePct;
                    mCurrColor.blue = mFadeStartColor.blue + (staticColor.blue - mFadeStartColor.blue) * fadePct;
                }
            } else {
                mCurrColor = Color(staticColor.red, staticColor.green, staticColor.blue);
            }
        } else if (std::holds_alternative<sled::BreathingColor>(mCurrCtx)) {
            // mDevice.setContrast(std::get<SetContrast>(evt).contrast);
            // mDisplaySettingChanged = true;
        }

        // float red, green, blue;
        // mCurrentAnimation->getFrame((uint32_t)((esp_timer_get_time() - mAnimationStartTime_us) / 1000), red, green, blue);

        mStatusLED->setColor(mCurrColor.red, mCurrColor.green, mCurrColor.blue);
    }

    static void sUpdateDisplayTimerFired(void* arg)
    {
        ((StatusLEDServer*)arg)->updateDisplay();
    }

    std::unique_ptr<RGBLED> mStatusLED;

    std::mutex mAnimationChangeMutex;
    esp_timer_handle_t mRenderTimer = nullptr;
    bool mAnimationChanged = false;
    LEDKeyframeAnimation const* mCurrentAnimation = nullptr;

    int64_t mAnimationStartTime_us = 0;

    QueueHandle_t mRenderEvtQueue;

    sled::Context mCurrCtx;

    struct Color {
        float red = 0;
        float green = 0;
        float blue = 0;

        Color() = default;
        Color(float r, float g, float b) : red(r), green(g), blue(b) {}

        // assign from another
        Color& operator=(Color const& other)
        {
            red = other.red;
            green = other.green;
            blue = other.blue;
            return *this;
        }
    };
    Color mCurrColor;
    Color mFadeStartColor;
    int64_t mFadeStartTime_us = 0;
};

}