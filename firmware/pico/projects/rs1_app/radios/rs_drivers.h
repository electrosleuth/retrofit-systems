//
//  Created by Jay Coggin on 3/27/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

// #include "generic.h"
// #include "bmw_c33.h"
// #include "bmw_c43.h"
// #include "bmw_cm5903l.h"
// #include "mercedes_cm2191.h"
// #include "mercedes_cm1910.h"
#include "mercedes_be780/mercedes_be780.h"
// #include "porsche_cr210.h"

unique_ptr<RS_Driver> create_radio_app(RadioID radio_id, App_Context* ctx)
{
    switch (radio_id.vid) {
        // case CR_RADIO_ID_GENERIC:
        //     return make_unique<RS_Driver_Generic<on_state_change>>();
        // case CR_RADIO_ID_BMW_C33:
        //     return make_unique<RS_Driver_BMW_C33<on_state_change>>();
        // case CR_RADIO_ID_BMW_C43:
        //     return make_unique<RS_Driver_BMW_C43<on_state_change>>();
        // case CR_RADIO_ID_BMW_CM5903L:
        //     return make_unique<RS_Driver_BMW_CM5903L<on_state_change>>();
        // // case CR_RADIO_ID_MB_CM1910:
        // //     return make_unique<RS_Driver_Mercedes_CM1910<on_state_change>>();
        // case CR_RADIO_ID_MB_CM2191:
        //     return make_unique<RS_Driver_Mercedes_CM2191<on_state_change>>();
        // case CR_RADIO_ID_PORSCHE_CR210:
        //     return make_unique<RS_Driver_Porsche_CR210<on_state_change>>();
        case Radio_Vendor::becker: {
            switch (static_cast<Becker_Model>(radio_id.mid)) {
                case Becker_Model::be780:
                    return make_unique<be780::Driver>(ctx);
                default:
                    return nullptr;
            }
        }
        default:
            return nullptr;
    }
}