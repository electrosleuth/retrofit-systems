//
//  Created by Jay Coggin on 3/1/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "Platform.h"
#include <stdint.h>

namespace es {
namespace crash {

struct Config {
    bool saveCrashReports;
    uint8_t crashLoopThreshhold;
    uint8_t signatureGenAESKey[16];
    platform::DeviceInfo deviceInfo;
};

bool didCrashReset();

void initAndRunEarlyStartup(Config const& conf);

void saveDiagnostics();

void saveDiagnosticsSync();

void runLateInit();

void registerBLEService();

struct State {
    uint8_t panicResetCount;
    bool crashLoopDetected;
    uint16_t totalCrashes;
    uint16_t newCrashes;
    uint32_t lifetimeCrashes;
    uint32_t lifetimeDiags;
};

State getState();

void printCPUStats();

}
}