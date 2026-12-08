//
//  Created by Jay Coggin on 10/29/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "Timer.h"
#include "../platform/CRLog.h"

#include <memory>
#include <stdint.h>
#include <functional>

namespace es {

class ButtonGestureRecognizer
{
public:

    enum class Gesture {
        pressRelease,
        longPress
    };
    using GestureCallback = std::function<void(Gesture gest, uint8_t numPresses)>;

    static std::string getString(Gesture const& gest)
    {
        switch (gest) {
            case Gesture::pressRelease:     return "pressRelease";
            case Gesture::longPress:        return "longPress";
            default:                        return "unknown";
        }
    }

    struct Config {
        uint16_t interPressThreshMS = 200;
        uint16_t longPressThreshMS = 1000;
        GestureCallback onGesture;
    };

    ButtonGestureRecognizer(Config const& conf)
        : mConfig(conf),
         mTimer((float)(conf.longPressThreshMS / 1000.f), false, [this]() {
            if (mCurrentlyPressed) {
                mConfig.onGesture(Gesture::longPress, mNumPressesInGesture);
            }
            else if (!mCurrentlyPressed) {
                mConfig.onGesture(Gesture::pressRelease, mNumPressesInGesture);
            }
            mNumPressesInGesture = 0;
         })
    {
    }

    void sendButtonPressEvent(bool pressed)
    {
        if (!mCurrentlyPressed && pressed) {
            mTimer.setPeriodAndRestart(mConfig.longPressThreshMS / 1000.f);
            mNumPressesInGesture++;
        } else if (mCurrentlyPressed && !pressed && mTimer.isActive()) {
            mTimer.setPeriodAndRestart(mConfig.interPressThreshMS / 1000.f);
        }
        mCurrentlyPressed = pressed;
    }

private:
    Config const mConfig;
    Timer mTimer;
    bool mCurrentlyPressed = false;
    uint8_t mNumPressesInGesture = 0;
};
}