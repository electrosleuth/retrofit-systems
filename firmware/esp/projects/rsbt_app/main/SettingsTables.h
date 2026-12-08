//
//  Created by Jay Coggin on 8/26/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "electrosleuth/platform/Settings.h"

namespace rsbt {

using namespace es::settings;

#define SETTINGSSECTION_GENERAL \
    Nav("General"),\
        NumSetting<bool>("med.uisnden", "Enable Status Sounds", 0, 1, 1),\
    Pop()

#define SETTINGSSECTION_EQ \
    Nav("EQ"),\
        NumSetting<bool>("aud.eq.en", "Enable 5-Band EQ", 0, 1, 1),\
        Nav("Bass"),\
            NumSetting<float>("aud.eq.0.gain", "Bass Gain", -20.f, 20.f, 0.f, nullptr, 0.5f, 1, 1, "dB"),\
            NumSetting<float>("aud.eq.0.freq", "Bass Frequency", 20.f, 300.f, 140.f, nullptr, 10.f, 1, 0, "Hz"),\
        Pop(),\
        Nav("Low-Mid"),\
            NumSetting<float>("aud.eq.1.gain", "Low-Mid Gain", -20.f, 20.f, 0.f, nullptr, 0.5f, 1, 1, "dB"),\
            NumSetting<float>("aud.eq.1.freq", "Low-Mid Frequency", 200.f, 800.f, 400.f, nullptr, 10.f, 1, 0, "Hz"),\
        Pop(),\
        Nav("Mid"),\
            NumSetting<float>("aud.eq.2.gain", "Mid Gain", -20.f, 20.f, 0.f, nullptr, 0.5f, 1, 1, "dB"),\
            NumSetting<float>("aud.eq.2.freq", "Mid Frequency", 800.f, 3000.f, 1400.f, nullptr, 10.f, 1, 0, "Hz"),\
        Pop(),\
        Nav("Mid-High"),\
            NumSetting<float>("aud.eq.3.gain", "High-Mid Gain", -20.f, 20.f, 0.f, nullptr, 0.5f, 1, 1, "dB"),\
            NumSetting<float>("aud.eq.3.freq", "High-Mid Frequency", 3000.f, 8000.f, 4000.f, nullptr, 10.f, 1, 0, "Hz"),\
        Pop(),\
        Nav("High"),\
            NumSetting<float>("aud.eq.4.gain", "Treble Gain", -20.f, 20.f, 0.f, nullptr, 0.5f, 1, 1, "dB"),\
            NumSetting<float>("aud.eq.4.freq", "Treble Frequency", 6000.f, 12000.f, 8000.f, nullptr, 10.f, 1, 0, "Hz"),\
        Pop(),\
    Pop()


static const Entry SETTINGS_TABLE_BASE[] = {
    SETTINGSSECTION_GENERAL,
    Sentinnel()
};

static const Entry SETTINGS_TABLE_WITH_DSP[] = {
    SETTINGSSECTION_GENERAL,
    Nav("Audio"),
        SETTINGSSECTION_EQ,
        Pop(),
    Pop(),
    Sentinnel()
};

}