//
//  Created by Jay Coggin on 8/15/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "Endpoint.h"

#include <functional>
#include <string>
#include <variant>
#include <optional>
#include <array>

namespace es {
namespace media {

enum class ScrubDirection {
    none,
    forward,
    backward,
    seekForward,
    seekBackward,
};

struct State {
    Source currentSource = Source::none;
    std::optional<a2dp::State> a2dp;
#if CONFIG_BT_HFP_ENABLE
    std::optional<hfp::State> hfp;
#endif
    std::optional<aux::State> aux;
    std::optional<oe::State> oe;
};

struct Config {
    Source defaultSource;
    std::function<void(State const&)> onStateChange;
    bool forceToneGenerationOnStart;
};

void init(Config const& conf);

void registerEndpoint(Endpoint const& ep);

void selectLastSource();

void start();

void selectSource(Source source);

void execute(Command const& cmd);

Source currentForegroundSource();

State getState();

// syncrhonously and irreversibly stops the media app. This will deactivate any foreground source
// useful when preparing for non-audio CPU intensive task such as OTA
void stop();

}
}