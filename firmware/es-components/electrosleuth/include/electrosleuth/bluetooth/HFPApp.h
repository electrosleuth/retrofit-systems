//
//  HFPApp.h
//
//  Created by Jay Coggin on 12/14/21.
//  SPDX-FileCopyrightText: 2021 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "sdkconfig.h"

#if CONFIG_BT_HFP_ENABLE

#include "../media/Endpoint.h"

#include "sause/Sause.h"
#include "sause/Client.h"

#include "esp_bt.h"
#include "esp_gap_bt_api.h"
#include "esp_bt_device.h"

#include <variant>

namespace es {
namespace hfp {

struct Config {

    // HFP communicates volume as a 0-15 number. 0 is the min volume and 15 is full-scale. We implement the
    // range 0-15 as a a linear range in decibels between this variable's value (dB level at volume 0)
    // and 0 dB, level 15
    int8_t dBLevelAtVol0;

    // set true to write the mic and far-end ref signals that would be passed to the EC for offline processing
    // assumes an SDCard is attached and card + FATFS have been configured and drive mounted to /sd0
    bool tapECInputs;

    // enable the AGC on the mic input in the codec - not recommended for echo cancellation
    bool enableAGC;

    // minimum distance expected from nearest speaker to mic in centimeters - reporting accurately helps AEC performance
    uint16_t minSpeakerToMicDistance_cm;
};

void start(Config const& conf);

media::Endpoint getMediaEndpoint();

void informGAPEvent(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param);

// execute a command async after the sink has been started
void execute(media::Command const& cmd);

}   // namespace hfp
}   // namespace es

#endif // CONFIG_BT_HFP_ENABLE