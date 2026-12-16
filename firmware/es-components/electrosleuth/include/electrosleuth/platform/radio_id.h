//
//  radio_id.h
//
//  Created by Jay Coggin on 12/6/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>

enum class Radio_Vendor : uint16_t {
    unknown,
    alpine,
    audi,
    becker,
    bmw,
    chrysler,
    ferrari,
    ford,
    generic,
    gm,
    honda,
    jaguar,
    land_rover,
    lexus,
    mazda,
    mercedes_benz,
    nissan,
    porsche,
    saab,
    toyota,
    volkswagen,
    volvo
};

enum class Becker_Model : uint16_t {
    unknown,
    be780
};

struct RadioID {

    // vendor ID
    Radio_Vendor vid;

    // model ID
    uint16_t mid;

    RadioID(Radio_Vendor v, uint16_t m) : vid(v), mid(m) {}
    RadioID() : vid(Radio_Vendor::unknown), mid(0) {}
    RadioID(uint32_t id) : vid(static_cast<Radio_Vendor>((id >> 16) & 0xFFFF)), mid(id & 0xFFFF) {}

    RadioID& operator=(uint32_t id) {
        vid = static_cast<Radio_Vendor>((id >> 16) & 0xFFFF);
        mid = id & 0xFFFF;
        return *this;
    }

    uint32_t as_uint32() const {
        return (static_cast<uint32_t>(vid) << 16) | mid;
    }

    char const* name() const {
        switch (vid) {
            case Radio_Vendor::becker:
                switch (static_cast<Becker_Model>(mid)) {
                    case Becker_Model::be780:
                        return "Becker BE780";
                    default:
                        return "Becker Unknown Model";
                }
                break;
            default:
                break;
        }
        return "UNKNOWN RADIO";
    }
};