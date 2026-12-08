//
//  A2DPApp.h
//
//  Created by Jay Coggin on 5/11/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "../media/Endpoint.h"

#include <variant>
#include <functional>
#include <string>
#include <array>

#include "esp_bt_device.h"

namespace es {
namespace a2dp {

struct Config {

    // deletes saved BT addrs of devices before potentially starting autoconnect
    bool eraseSavedDevices;

    // set true to attempt auto reconnection to the last connected device
    bool autoReconnect;

    // A2DP communicates volume as a 0-127 number. 0 is mute and 127 is full-scale. We implement the
    // range 1-127 as a a linear range in decibels between this variable's value (dB level at volume 1)
    // and 0 dB, level 127
    int8_t dBLevelAtVol1;

    bool tapInputToWAV;
};

// start the A2DP sink with a given configuration and with an event handler to be called on async events
void start(Config const& conf);

media::Endpoint getMediaEndpoint();

// execute a command async after the sink has been started
void execute(media::Command const& cmd);


}   // namespace a2dp
}   // namespace es