//
//  Testing.h
//
//  Created by Jay Coggin on 1/23/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

// grab bag of stuff used in testing code

#include "esp_log.h"

#ifdef ELECTROSLEUTH_TESTING
#define CRLogTest(format, ... ) ESP_LOGI( "__CRTEST__", format, ##__VA_ARGS__ )
#else
#define CRLogTest(format, ... )
#endif