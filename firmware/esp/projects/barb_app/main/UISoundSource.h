//
//  Created by Jay Coggin on 12/6/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "electrosleuth/media/MediaCenter.h"
#include "electrosleuth/platform/GPIO.h"

#include "sause/Client.h"
#include "sause/Types.h"
#include "sause/Server.h"
#include "UISounds.h"

#include <memory>
#include <functional>
#include <math.h>

namespace es {

void uisound_init();

enum ui_sound_id_t {
    UISOUND_BT_CONNECTED,
    UISOUND_BT_DISCONNECTED,
    UISOUND_SOURCE_FM,
    UISOUND_SOURCE_AM,
    UISOUND_SOURCE_WB,
    UISOUND_SOURCE_BT
};
void uisound_trigger(ui_sound_id_t sound, float level_db);

}