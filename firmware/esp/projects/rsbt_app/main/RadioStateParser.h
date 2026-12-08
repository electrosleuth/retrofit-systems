//
//  Created by Jay Coggin on 5/1/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>
#include <vector>
#include <string>
#include <memory>

enum SharedSource {
    SHARED_SOURCE_AM,
    SHARED_SOURCE_FM,
    SHARED_SOURCE_WB,
};

struct RadioProperties {
    uint16_t playPauseMuteTimeMs = 0;
    uint16_t prePlayCmdDelayMs = 0;
    uint16_t prevNextMuteTimeMs = 0;
    uint16_t prePrevCmdDelayMs = 0;
    uint16_t preNextCmdDelayMs = 0;
    uint16_t sharedSrcToggleMuteTimeMs = 0;
    uint16_t preSrcAnnounceDelayMs = 330;
    uint16_t startupSrcIndicationTimeoutMs = 700;

    SharedSource sharedSource = SHARED_SOURCE_AM;
    bool audio_tap_is_mono_left = false;
    bool shared_source_disabled = false;
};

enum class RadioSource {
    unknown,
    none,
    fm,
    wb,
    tape,
    cd,
    other,
    shared,
    notShared,
};
static inline std::string getRadioSourceString(RadioSource src) {
    switch (src) {
        case RadioSource::unknown: return "Unknown";
        case RadioSource::none: return "None (mute)";
        case RadioSource::shared: return "Shared";
        case RadioSource::notShared: return "NOT Shared";
        case RadioSource::fm: return "FM";
        case RadioSource::wb: return "WB";
        case RadioSource::tape: return "Tape";
        case RadioSource::cd: return "CD";
        default: return "INVALID";
    }
}

struct RadioState {
    RadioSource source = RadioSource::unknown;
    float voldB = 0.f;
    float attenLF = 0.f;
    float attenRF = 0.f;
    float attenLR = 0.f;
    float attenRR = 0.f;
    float bassdB = 0.f;
    float trebledB = 0.f;

    // button on/off states
    bool btn_sharedSrcToggle = false;
    bool btn_playPause = false;
    bool btn_prev = false;
    bool btn_next = false;
    bool btn_rwd = false;
    bool btn_ff = false;
    bool btn_conn = false;

    // define equality operator
    bool operator==(RadioState const& other) const {
        return source == other.source &&
            voldB == other.voldB &&
            attenLF == other.attenLF &&
            attenRF == other.attenRF &&
            attenLR == other.attenLR &&
            attenRR == other.attenRR &&
            bassdB == other.bassdB &&
            trebledB == other.trebledB &&
            btn_sharedSrcToggle == other.btn_sharedSrcToggle &&
            btn_playPause == other.btn_playPause &&
            btn_prev == other.btn_prev &&
            btn_next == other.btn_next &&
            btn_rwd == other.btn_rwd &&
            btn_ff == other.btn_ff &&
            btn_conn == other.btn_conn;
    }
};

// base class for radio state parser implementations
class RadioStateParser
{
public:

    // static properties of the radio
    virtual RadioProperties getProperties() { return RadioProperties(); }

    // parse the radio state blob delivered from the coprocessor into our standardized RadioState struct
    virtual RadioState parseStateVector(uint8_t* data, uint16_t len) = 0;

    virtual void print() {}
};

// // factory function to create a parser for a given radio
// std::unique_ptr<RadioStateParser> createRadioStateParser(cr_radio_id_t radioId);

// void get_supported_radio_ids(std::vector<cr_radio_id_t>& out_radio_ids);
