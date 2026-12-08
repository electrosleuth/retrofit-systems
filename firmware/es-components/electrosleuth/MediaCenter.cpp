//
//  Created by Jay Coggin on 3/18/22.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "media/MediaCenter.h"
#include "utility/PersistentStore.h"
#include "platform/FactoryReset.h"
#include "sause/clients/ToneGenerator.h"
#include "platform/CRLog.h"
#include "bluetooth/A2DPApp.h"
#include "bluetooth/HFPApp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include <memory>
#include <map>
#include <variant>
#include <optional>

namespace es {
namespace media {

using namespace std;

#define LOGTAG "MEDIAC"

namespace evt {

struct ActivationComplete {
    media::Source source;
};
struct DeactivationComplete {
    media::Source source;
};
struct StateChange {
    media::Source source;
    media::Endpoint::State* state;
};
struct ExecuteCommand {
    media::Command command;
};
struct SelectSource {
    media::Source source;
};
struct Stop {
};

}

using Event = variant<evt::ActivationComplete,
                      evt::DeactivationComplete,
                      evt::StateChange,
                      evt::ExecuteCommand,
                      evt::SelectSource,
                      evt::Stop>;

class Center
{
public:

    static constexpr char kLastSourceIdentifier[] = "lastsrcid";
    static constexpr char kHasBootedIdentifier[] = "hasbooted";

    Center(Config const& conf)
        : mConfig(conf)
    {
        mEventQueue = xQueueCreate(10, sizeof(Event));
        mStore = make_unique<PersistentStore>("media");
        mState.currentSource = Source::none;

        // add our factory reset handler
        factoryReset::registerHandler([this]() {

            // erase all NVS entries except our first-boot production flag
            mStore->iterateEntries([this](string key) {
                if (key != kHasBootedIdentifier) {
                    mStore->eraseKey(key);
                }
            });
        });

        // check if we have booted before - on first boot, play a tone for production testing
        auto hasPreviouslyBooted = mStore->get<uint8_t>(kHasBootedIdentifier);

        if (hasPreviouslyBooted.first != ESP_OK) {
            // flag that we should play tones on start
            mActivateTestToneOnStart = true;

            // save that we've booted before
            mStore->set<bool>(kHasBootedIdentifier, true);
        }
        if (mConfig.forceToneGenerationOnStart) {
            mActivateTestToneOnStart = true;
        }
    }

    void registerEndpoint(Endpoint const& ep)
    {
        assert(mEndpoints.find(ep.source) == mEndpoints.end());
        ep.onSetStateChangeCallback([this, ep]() {
            Event evt(evt::StateChange({
                .source = ep.source,
                // the reason we use `new` here is because we (potentially) need a deep-copy of this object (with members such as std::string types).
                // FreeRTOS queues do shallow copies of structs so these dynamically-allocated types go out of scope immediately unless we do otherwise
                // we will `delete` these states in the handler once they are copied into our on-queue state
                .state = new media::Endpoint::State(ep.getState())
            }));
            xQueueSend(mEventQueue, &evt, 10 / portTICK_PERIOD_MS);
        });
        EndpointContext epCtx = {
            .endpoint = ep,
            .state = EndpointState::deactivated
        };
        mEndpoints[ep.source] = epCtx;

        // cache its initial state into our state
        auto initState = ep.getState();
        State newState = mState;
        if (holds_alternative<a2dp::State>(initState)) {
            newState.a2dp = std::get<a2dp::State>(initState);
        }
#if CONFIG_BT_HFP_ENABLE
        else if (holds_alternative<hfp::State>(initState)) {
            newState.hfp = std::get<hfp::State>(initState);
        }
#endif
        else if (holds_alternative<aux::State>(initState)) {
            newState.aux = std::get<aux::State>(initState);
        } else if (holds_alternative<oe::State>(initState)) {
            newState.oe = std::get<oe::State>(initState);
        }
        mState = newState;
    }

    void start()
    {
        xTaskCreatePinnedToCore([](void* arg) {
            ((Center*)arg)->runAppTask();
        }, "MedCntr", 6144, this, configMAX_PRIORITIES - 3, nullptr, 0);

        mStarted = true;

        if (mActivateTestToneOnStart) {

            CRTLogInfo("Starting tone generator test output");
            sause::Format fmt = {
                .numInChannels = 0,
                .numOutChannels = 1,
                .sampleRate = 48000,
                .outputType = sause::OutputType::foreground
            };
            sause::ToneGeneratorClient::Config toneConf = {
                .format = fmt,
                .sineFreq = 440,
                .gaindB = 0,
                .interPeriodSilenceFrames = 0
            };
            mToneGen = make_unique<sause::ToneGeneratorClient>(toneConf);

        } else if (mState.currentSource == Source::none || mState.currentSource == Source::unknown) {
            CRTLogInfo("No initial media source selected, sitting idle");
        } else if (mEndpoints.find(mState.currentSource) == mEndpoints.end()) {
            CRTLogWarn("Previous source {} not found in endpoints, will use first available", (int)mState.currentSource);
            if (mEndpoints.size()) {
                selectSource(mEndpoints.begin()->first);
            }
        } else {
            CRTLogInfo("Activating initial media source: {}", getString(mState.currentSource));
            selectSource(mState.currentSource);
        }
    }

    void runAppTask()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(mEventQueue, &evt, portMAX_DELAY)) {
                processEvent(evt);
            }
        }
    }

    void processEvent(Event& evt)
    {
         if (holds_alternative<evt::SelectSource>(evt)) {
            if (foregroundSourceActivating()) {
                CRTLogWarn("Ignoring SelectSource event while current foreground source is activating");
            } else {
                _selectSource(std::get<evt::SelectSource>(evt).source, true);
            }
        } else if (holds_alternative<evt::ActivationComplete>(evt)) {

            Source src = std::get<evt::ActivationComplete>(evt).source;
            mEndpoints[src].state = EndpointState::activated;
            State newState = mState;
            CoexType ct = mEndpoints[src].endpoint.coexType;

            CRTLogDebug("Activation of {} complete", media::getString(src));

            if (ct == CoexType::foreground || ct == CoexType::momentary) {
                if (ct == CoexType::foreground) {
                    mStore->set<uint8_t>(kLastSourceIdentifier, (uint8_t)src);
                }
                newState.currentSource = src;
                stateChanged(newState);
            }
        } else if (holds_alternative<evt::DeactivationComplete>(evt)) {

            Source src = std::get<evt::DeactivationComplete>(evt).source;
            mEndpoints[src].state = EndpointState::deactivated;
            CRTLogDebug("Deactivation of {} complete", media::getString(src));

            if (mStopState == StopState::triggered) {
                mStopState = StopState::executed;
            } else if (pendingSource()) {
                Source nextSource = *pendingSource();
                _activateSource(nextSource);
            }
        } else if (holds_alternative<evt::ExecuteCommand>(evt)) {
            media::Command cmd = std::get<evt::ExecuteCommand>(evt).command;
            if (holds_alternative<cmd::AcceptCall>(cmd) ||
                holds_alternative<cmd::EndCall>(cmd) ||
                holds_alternative<cmd::RejectCall>(cmd) ||
                holds_alternative<cmd::StartVoiceAssist>(cmd) ||
                holds_alternative<cmd::EndVoiceAssist>(cmd)) {
#if CONFIG_BT_HFP_ENABLE
                hfp::execute(cmd);
#endif
            } else if (holds_alternative<cmd::Connect>(cmd)) {
                a2dp::execute(cmd);
            } else if (holds_alternative<cmd::Disconnect>(cmd)) {
#if CONFIG_BT_HFP_ENABLE
                hfp::execute(cmd);
#endif
                a2dp::execute(cmd);
            } else if (activeForegroundSource()){
                mEndpoints[*activeForegroundSource()].endpoint.executeCommand(cmd);
            }
        } else if (holds_alternative<evt::StateChange>(evt)) {
            evt::StateChange st = std::get<evt::StateChange>(evt);
            State newState = mState;
            if (holds_alternative<a2dp::State>(*st.state)) {
                newState.a2dp = std::get<a2dp::State>(*st.state);
            }
#if CONFIG_BT_HFP_ENABLE
            else if (holds_alternative<hfp::State>(*st.state)) {
                newState.hfp = std::get<hfp::State>(*st.state);
            }
#endif
            else if (holds_alternative<aux::State>(*st.state)) {
                newState.aux = std::get<aux::State>(*st.state);
            } else if (holds_alternative<oe::State>(*st.state)) {
                newState.oe = std::get<oe::State>(*st.state);
            }
            stateChanged(newState);

            // now that we've had a chance to copy it to wherever, delete the raw-dogged state pointer
            if (st.state) {
                delete st.state;
                st.state = nullptr;
            }
        } else if (holds_alternative<evt::Stop>(evt)) {
            mStopState = StopState::triggered;

            CRTLogDebug("Stop triggered, deactivating source...");

            // TODO this would need more effort to work with background sources
            if (activeForegroundSource()) {
                auto currSource = *activeForegroundSource();
                _deactivateSource(currSource);
            } else {
                mStopState = StopState::executed;
            }
        }
    }

    std::optional<Source> pendingSource()
    {
        for (auto const& ep : mEndpoints) {
            if (ep.second.state == EndpointState::pendingActivation)
                return ep.first;
        }
        return std::nullopt;
    }

    std::optional<Source> activeForegroundSource()
    {
        for (auto const& ep : mEndpoints) {
            if ((ep.second.endpoint.coexType == CoexType::foreground || ep.second.endpoint.coexType == CoexType::momentary)
                && (ep.second.state == EndpointState::activated || ep.second.state == EndpointState::pendingDeactivation))
                return ep.first;
        }
        return std::nullopt;
    }

    bool foregroundSourceActivating()
    {
        for (auto const& ep : mEndpoints) {
            if ((ep.second.endpoint.coexType == CoexType::foreground || ep.second.endpoint.coexType == CoexType::momentary)
                && ep.second.state == EndpointState::pendingActivation) {
                return true;
            }
        }
        return false;
    }

    void _selectSource(Source nextSource, bool initiatedByUser)
    {
        if (!mStarted) {
            CRTLogDebug("MediaCenter not started, caching source selection of {}", media::getString(nextSource));
            mState.currentSource = nextSource;
        } else if (!activeForegroundSource()) {
            _activateSource(nextSource);
        } else {

            // if there is anything else pending activation, it shouldn't be now
            for (auto& ep : mEndpoints) {
                if (ep.second.state == EndpointState::pendingActivation) {
                    CRTLogWarn("Source {} was pending activation but that's being cancelled due to more recent source change", getString(ep.second.endpoint.source));
                    ep.second.state = EndpointState::deactivated;
                }
            }

            auto currSource = *activeForegroundSource();
            CRLogInfo(LOGTAG, "Initiating source switch from {} to {}", getString(currSource), getString(nextSource));

            if (nextSource != Source::none) {
                assert(mEndpoints.find(nextSource) != mEndpoints.end());
                mEndpoints[nextSource].state = EndpointState::pendingActivation;
            }

#if CONFIG_BT_HFP_ENABLE
            // if the user intentionally switched away from HFP, don't allow it to auto-activate itself when active, until the next session
            if (currSource == Source::hfp && nextSource != Source::hfp && initiatedByUser) {
                CRTLogDebug("User switching away from HFP, disallowing auto-activate");
                mSuppressHFPAutoActivation = true;
            }
#endif
            _deactivateSource(currSource);
        }
    }

    void _activateSource(Source source)
    {
        if (source == Source::none) {
            return;
        }

        EndpointContext& epCtx = mEndpoints[source];
        epCtx.state = EndpointState::pendingActivation;

        CRTLogDebug("Activating source {}", media::getString(source));

        mEndpoints[source].endpoint.executeCommand(media::cmd::Activate({
            .onCompletion = [this, source]() {
                enqueueActivationCompletion(source);
            }
        }));
    }

    void _deactivateSource(Source source)
    {
        EndpointContext& epCtx = mEndpoints[source];
        if (epCtx.state != EndpointState::pendingDeactivation) {
            epCtx.state = EndpointState::pendingDeactivation;

            CRTLogDebug("Deactivating source {}", media::getString(source));

            epCtx.endpoint.executeCommand(media::cmd::Deactivate({
                .onCompletion = [this, source]() {
                    enqueueDeactivationCompletion(source);
                }
            }));
        }
    }

    void stateChanged(State newState)
    {
        if (newState.currentSource != mState.currentSource) {
            CRTLogInfo("Current source changed to {}", media::getString(newState.currentSource));
        }

        if (mEndpoints.find(Source::a2dp) != mEndpoints.end() && newState.a2dp) {

            a2dp::State state = *newState.a2dp;

            if (!(state == mState.a2dp)) {
                CRLogInfo(LOGTAG, "A2DP state: Connected={} Transport={} Title={}", state.connected, a2dp::State::getString(state.transport), state.title);
            }

#if CONFIG_BT_HFP_ENABLE
            // when A2DP connects, attempt to connect HFP. This _should_ happen automatically but sometimes it takes several seconds if you just wait
            if (mEndpoints.find(Source::hfp) != mEndpoints.end()) {
                if (state.connected && !mPrevA2DPConnected) {
                    media::cmd::Connect connCmd;
                    std::copy(state.connectedDeviceAddr.data(), state.connectedDeviceAddr.data() + 6, connCmd.deviceAddr.data());
                    hfp::execute(connCmd);
                    mPrevA2DPConnected = true;
                } else if (!state.connected) {
                    mPrevA2DPConnected = false;
                }

                // We allow A2DP to overtake HFP if HFP is only in its wait period after a VA session and A2DP playback starts up again
                if (newState.hfp &&
                    newState.currentSource == Source::hfp &&
                    newState.hfp->callState == hfp::CallState::postVoiceAssistWait &&
                    state.transport == a2dp::State::Transport::playing) {

                    CRTLogDebug("A2DP playback started after VA session, reactivating A2DP");
                    _selectSource(Source::a2dp, false);
                }
            }
#endif
        }
#if CONFIG_BT_HFP_ENABLE
        if (mEndpoints.find(Source::hfp) != mEndpoints.end() && newState.hfp) {

            hfp::State state = *newState.hfp;

            if (!(state == mState.hfp)) {
                CRLogInfo(LOGTAG, "HFP state: Connected={} State={} Caller={}", state.connected, hfp::getString(state.callState), state.callerName);
            }

            if (!mSuppressHFPAutoActivation &&
                 mEndpoints[Source::hfp].state == EndpointState::deactivated &&
                   (state.callState == hfp::CallState::outgoingRing ||
                    state.callState == hfp::CallState::voiceAssist ||
                    state.callState == hfp::CallState::active)) {

                auto currentFGSource = newState.currentSource;
                if (currentFGSource != media::Source::hfp) {
                    mPrevHFPSource = currentFGSource;
                    CRTLogDebug("Saving prev-HFP source: {}", media::getString(mPrevHFPSource));
                } else {
                    CRTLogWarn("Current FG source is reportedly HFP already, leaving existing pre-HFP source: {}", media::getString(mPrevHFPSource));
                    assert(mPrevHFPSource != media::Source::unknown);
                }
                _selectSource(Source::hfp, false);
            } else if (!mSuppressHFPAutoActivation && state.callState == hfp::CallState::idle && mEndpoints[Source::hfp].state == EndpointState::activated) {
                CRTLogDebug("Returning to pre-HFP source {}", media::getString(mPrevHFPSource));
                _selectSource(mPrevHFPSource, false);
            } else if (mSuppressHFPAutoActivation && state.callState == hfp::CallState::idle) {
                CRTLogDebug("Re-allowing auto-activate");
                mSuppressHFPAutoActivation = false;
            }
        }
#endif

        mState = newState;
        mConfig.onStateChange(newState);
    }

    void selectLastSource()
    {
        assert(!mStarted);

        // read our last source in from NVS and set as our current source
        auto lastSourceIdPair = mStore->get<uint8_t>(kLastSourceIdentifier);
        mState.currentSource = lastSourceIdPair.first != ESP_OK ? mConfig.defaultSource : (Source)lastSourceIdPair.second;
    }

    void selectSource(Source nextSource)
    {
        Event evt(evt::SelectSource({
            .source = nextSource
        }));
        xQueueSend(mEventQueue, &evt, 10 / portTICK_PERIOD_MS);
    }

    void enqueueActivationCompletion(Source src)
    {
        Event evt(evt::ActivationComplete({
            .source = src
        }));
        xQueueSend(mEventQueue, &evt, 10 / portTICK_PERIOD_MS);
    }

    void enqueueDeactivationCompletion(Source src)
    {
        Event evt(evt::DeactivationComplete({
            .source = src
        }));
        xQueueSend(mEventQueue, &evt, 10 / portTICK_PERIOD_MS);
    }

    Source currentForegroundSource()
    {
        return mState.currentSource;
    }

    void execute(Command const& cmd)
    {
        Event evt(evt::ExecuteCommand({
            .command = cmd
        }));
        xQueueSend(mEventQueue, &evt, 10 / portTICK_PERIOD_MS);
    }

    void stop()
    {
        Event evt(evt::Stop({}));
        xQueueSend(mEventQueue, &evt, 1000 / portTICK_PERIOD_MS);

        while (mStopState != StopState::executed) {
            vTaskDelay(50 / portTICK_PERIOD_MS);
        };
    }

    State getState()
    {
        return mState;
    }

private:

    enum class EndpointState {
        deactivated,
        pendingActivation,
        activated,
        pendingDeactivation
    };

    struct EndpointContext {
        es::media::Endpoint endpoint;
        EndpointState state;
    };

    Config const mConfig;
    State mState;
    QueueHandle_t mEventQueue;
    unique_ptr<es::PersistentStore> mStore;
    map<Source, EndpointContext> mEndpoints;
    bool mPrevA2DPConnected = false;
    Source mPrevHFPSource = Source::unknown;
    unique_ptr<sause::ToneGeneratorClient> mToneGen;

    enum class StopState : uint8_t {
        untriggered,
        triggered,
        executed
    };
    StopState mStopState = StopState::untriggered;
    bool mSuppressHFPAutoActivation = false;
    bool mActivateTestToneOnStart = false;
    bool mStarted = false;
};

unique_ptr<Center> sMediaCenter = nullptr;

void init(Config const& conf)
{
    assert(!sMediaCenter);
    sMediaCenter = make_unique<Center>(conf);
}
void registerEndpoint(Endpoint const& ep)
{
    assert(sMediaCenter);
    sMediaCenter->registerEndpoint(ep);
}
void start()
{
    assert(sMediaCenter);
    sMediaCenter->start();
}
void selectLastSource()
{
    assert(sMediaCenter);
    sMediaCenter->selectLastSource();
}
void selectSource(Source source)
{
    assert(sMediaCenter);
    sMediaCenter->selectSource(source);
}
Source currentForegroundSource()
{
    assert(sMediaCenter);
    return sMediaCenter->currentForegroundSource();
}
State getState()
{
    assert(sMediaCenter);
    return sMediaCenter->getState();
}
void execute(Command const& cmd)
{
    assert(sMediaCenter);
    return sMediaCenter->execute(cmd);
}
void stop()
{
    if (sMediaCenter)
        sMediaCenter->stop();
}

}
}