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

void uisound_trigger(UI_Sound sound, float level_db);

}