//
//  Created by Jay Coggin on 8/15/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <functional>
#include <string>
#include <variant>
#include <optional>
#include <array>

namespace es {

namespace aux {
struct State {
    bool cablePluggedIn;
};
}   // namespace aux

namespace oe {
enum class Source {
    unknown,
    am,
    fm,
    wb,
    tape,
    cd,
};
struct State {
    Source source = Source::unknown;
    struct AM {
        uint16_t freqkHz;
    };
    struct FM {
        uint8_t freqIntMHz;
        uint8_t freqDecimalMHz;
        bool stereo;
    };
    struct WB {
        uint8_t channel;
    };
    struct Tape {
        bool clean;
    };
    struct CD {
        uint8_t disc;
        uint8_t track;
    };
    std::variant<AM, FM, WB, Tape, CD> state;
};
}   // namespace oe

namespace a2dp {
struct State {

    enum class Transport {
        unknown,
        playing,
        paused,
        fastForwarding,
        rewinding
    };
    static inline std::string getString(Transport trans)
    {
        switch (trans) {
            case Transport::playing: return "Playing";
            case Transport::paused: return "Paused";
            case Transport::fastForwarding: return "Fast-forwarding";
            case Transport::rewinding: return "Rewinding";
            default: return "UNKNOWN";
        }
    }

    bool connected = false;
    std::array<uint8_t, 6> connectedDeviceAddr;
    Transport transport = Transport::paused;
    std::string artist;
    std::string album;
    std::string title;

    State() : connected(false), transport(Transport::paused) {};

    bool operator==(State const& o) const
    {
        return connected == o.connected &&
               connectedDeviceAddr == o.connectedDeviceAddr &&
               transport == o.transport &&
               artist == o.artist &&
               album == o.album &&
               title == o.title;
    }
};
}   // namespace a2dp

namespace hfp {

enum class CallState {
    idle,
    outgoingRing,
    incomingRing,
    active,
    voiceAssist,
    postVoiceAssistWait
};
inline std::string getString(CallState cs)
{
    switch (cs) {
        case CallState::idle: return "idle";
        case CallState::outgoingRing: return "outgoingRing";
        case CallState::incomingRing: return "incomingRing";
        case CallState::active: return "active";
        case CallState::voiceAssist: return "voiceAssist";
        case CallState::postVoiceAssistWait: return "postVoiceAssistWait";
        default: return "UNKNOWN";
    };
}
struct State {
    bool connected;
    CallState callState;
    std::string callerName;

    State() : connected(false), callState(CallState::idle) {};

    bool operator==(State const& o) const
    {
        return connected == o.connected &&
               callState == o.callState &&
               callerName == o.callerName;
    }
};
}   // namespace hfp

namespace media {
namespace cmd {

struct Activate {
    std::function<void(void)> onCompletion;
};
struct Deactivate {
    std::function<void(void)> onCompletion;
};
struct Play {};
struct Pause {};
struct Next {};
struct Previous {};
struct FastForwardBegin {};
struct FastForwardEnd {};
struct RewindBegin {};
struct RewindEnd {};
struct Disconnect {};
struct Connect {
    std::array<uint8_t, 6> deviceAddr;
};
struct AcceptCall {};
struct RejectCall {};
struct EndCall {};
struct StartVoiceAssist{};
struct EndVoiceAssist{};
struct DumpTapPoints{};

}   // namespace cmd

using Command = std::variant<cmd::Activate,
                             cmd::Deactivate,
                             cmd::Play,
                             cmd::Pause,
                             cmd::Next,
                             cmd::Previous,
                             cmd::FastForwardBegin,
                             cmd::FastForwardEnd,
                             cmd::RewindBegin,
                             cmd::RewindEnd,
                             cmd::Disconnect,
                             cmd::Connect,
                             cmd::AcceptCall,
                             cmd::RejectCall,
                             cmd::EndCall,
                             cmd::StartVoiceAssist,
                             cmd::EndVoiceAssist,
                             cmd::DumpTapPoints>;

using StateChangedCallback = std::function<void()>;

enum class Source : uint8_t {
    unknown,
    a2dp,
    hfp,
    aux,
    oe,
    none
};

static inline std::string getString(Source src)
{
    switch (src) {
        case Source::a2dp: return "a2dp";
        case Source::hfp: return "hfp";
        case Source::aux: return "aux";
        case Source::oe: return "oe";
        case Source::none: return "none";
        default: return "unknown";
    }
}

enum class CoexType : uint8_t {
    foreground,
    background,
    momentary,
};

struct Endpoint
{
    using State = std::variant<a2dp::State, hfp::State, aux::State, oe::State>;

    Source source;
    CoexType coexType;
    std::function<void(StateChangedCallback)> onSetStateChangeCallback;
    std::function<void(Command const& cmd)> executeCommand;
    std::function<State()> getState;
};

}   // namespace media
}   // namespace es