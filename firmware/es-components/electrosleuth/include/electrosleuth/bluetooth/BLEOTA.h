//
//  Created by Jay Coggin on 2/14/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "esp_ota_ops.h"
#include "BLEServer.h"
#include "../utility/Timer.h"
#include <array>
#include <memory>
#include "nlohmann/json.hpp"

namespace es {
namespace ble {
namespace ota {

enum class Step {
    idle,
    initiating,
    receiving,
    finished,
    rebooting,
    rcuOTAReceiving,
    rcuOTAInstalling,
};

struct State {
    Step step = Step::idle;
    float progressPct = 0.f;
};

struct Config {
    uint8_t aesKey[16];
};

enum class RcuInstallPhase {
    idle,
    startingBootloader,
    writing,
    finalizing,
    done,
    error,
};

static inline std::string getString(RcuInstallPhase phase)
{
    switch (phase) {
        case RcuInstallPhase::idle: return "idle";
        case RcuInstallPhase::startingBootloader: return "startingBootloader";
        case RcuInstallPhase::writing: return "writing";
        case RcuInstallPhase::finalizing: return "finalizing";
        case RcuInstallPhase::done: return "done";
        case RcuInstallPhase::error: return "error";
        default: return "UNKNOWN";
    }
}

struct RcuInstallStatus {
    RcuInstallPhase phase = RcuInstallPhase::idle;
    uint32_t bytesWritten = 0;
    std::string error;
};

void init(Config const& conf);

using PreStartHook = std::function<void()>;
void registerPreStartHook(PreStartHook hook);

using StateChangeHandler = std::function<void(State const&)>;
void registerStateChangeHandler(StateChangeHandler handler);

using RcuFWRxHandler = std::function<void(uint8_t const* data, uint32_t len)>;
void registerRcuFWRxHandler(RcuFWRxHandler handler);

using RcuFWInstallStatusHandler = std::function<RcuInstallStatus()>;
void registerRcuFWInstallStatusHandler(RcuFWInstallStatusHandler handler);

State getState();

static inline std::string getString(Step step)
{
    switch (step) {
        case Step::idle: return "idle";
        case Step::initiating: return "initiating";
        case Step::receiving: return "receiving";
        case Step::finished: return "finished";
        case Step::rebooting: return "rebooting";
        case Step::rcuOTAReceiving: return "rcuOTAReceiving";
        case Step::rcuOTAInstalling: return "rcuOTAInstalling";
        default: return "UNKNOWN";
    }
}

}
}
}