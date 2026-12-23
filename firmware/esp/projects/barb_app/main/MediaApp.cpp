//
//  Created by Jay Coggin on 3/20/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "MediaApp.h"
#include "app_statics.h"
#include "electrosleuth/bluetooth/A2DPApp.h"
#include "electrosleuth/platform/GPIO.h"
#include "electrosleuth/platform/Settings.h"
#include "sause/Server.h"
#include "main.h"

using namespace std;
using namespace es;

namespace es {


#define NVS_KEY_HIJACK_SHARED_SRC        "hijakshsrc"

BARBMediaApp::BARBMediaApp(Config const& conf)
    : mConfig(conf)
{
    media::init({
        .defaultSource = media::Source::none,
        .onStateChange = [this](media::State const& state) {
            handleMediaStateChange(state);
            if (mStateChangeCb) {
                mStateChangeCb(state);
            }
        },
        .forceToneGenerationOnStart = false
    });

    mOESource = make_unique<OESource>(OESource::Config({

    }));

    mCurrState.currentSource = media::currentForegroundSource();

    // initialize caches of settings
    mEnableUISounds = std::get<bool>(*settings::getSettingValue("med.uisnden"));

    mNVS = make_unique<PersistentStore>("sqdmedia");
    auto hijackSharedSourcePair = mNVS->get<bool>(NVS_KEY_HIJACK_SHARED_SRC);

    // recall whether RS-1 or the oe source was active last time the shared source was active. Default to hijacking on first boot
    mHijackSharedSource = hijackSharedSourcePair.first != ESP_OK ? true : hijackSharedSourcePair.second;
}

void BARBMediaApp::setRadioProperties(RadioProperties const* radioProps)
{
    if (radioProps) {
        mRadioProps = *radioProps;
        mOESource->setInputIsMono(mRadioProps.audio_tap_is_mono_left);

        // if the shared source (eg. AM) has been permanently disabled for audio fidelity reasons,
        // we don't need to share the source with Bluetooth, Bluetooth _always_ hijacks the shared source
        if (mRadioProps.shared_source_disabled) {
            mHijackSharedSource = true;
        }
    }
}

void BARBMediaApp::runLateInit(State_Change_Callback cb)
{
    mStateChangeCb = cb;

    using ScrubDirection = media::ScrubDirection;
    mScrubExpectTimer = make_unique<Timer>(0.7f, false, [this]{
        if ((mA2DPScrubDir == ScrubDirection::forward && mCurrState.a2dp->transport != a2dp::State::Transport::fastForwarding) ||
            (mA2DPScrubDir == ScrubDirection::backward && mCurrState.a2dp->transport != a2dp::State::Transport::rewinding)) {
                elogw(MEDIA_LOG_TAG, "Continuous scrubbing not implemented by current now-playing app");

                // in case of any funny business, still send an end-scrub command
                if (mA2DPScrubDir == ScrubDirection::forward) {
                    media::execute(media::cmd::FastForwardEnd());
                } else {
                    media::execute(media::cmd::RewindEnd());
                }
                mA2DPScrubDir = ScrubDirection::none;
        }
    });

    settings::addListener([this](const char* k, settings::SettingsValue value) {
        string key = string(k);
        if (key == "med.uisnden") {
            mEnableUISounds = std::get<bool>(value);
            elogi(MEDIA_LOG_TAG, "UI Sounds {}", mEnableUISounds ? "ENABLED" : "DISABLED");
        }
    });

    a2dp::start({
        .eraseSavedDevices = false,
        .autoReconnect = true,
        .dBLevelAtVol1 = -40,
        .tapInputToWAV = false
    });
    media::registerEndpoint(a2dp::getMediaEndpoint());

    media::registerEndpoint(mOESource->getMediaEndpoint());

    media::start();
}

void BARBMediaApp::onRadioStateChange(RadioState const& rs)
{
    bool sharedSourceToggled = false;

    // only react to button presses when the radio is set to the shared source
    if (rs.source == RadioSource::shared) {

        // always react to the shared source toggle button when the shared source is selected
        if (rs.btn_sharedSrcToggle && !mPrevState.btn_sharedSrcToggle) {
            onSharedSourceTogglePress();
            sharedSourceToggled = true;
        }

        // only react to other buttons when we're hijacking the shared source
        else if (mHijackSharedSource) {

            // handle new button presses
            if (rs.btn_playPause && !mPrevState.btn_playPause) {
                onPlayPauseButtonPress();
            }
            if (rs.btn_prev && !mPrevState.btn_prev) {
                onPrevButtonPress();
            }
            if (rs.btn_next && !mPrevState.btn_next) {
                onNextButtonPress();
            }
            if (rs.btn_rwd && !mPrevState.btn_rwd) {
                onRwdButtonPress();
            }
            if (rs.btn_ff && !mPrevState.btn_ff) {
                onFfButtonPress();
            }
        }
    }

    using Source = media::Source;

    // if the source changed, select the new source
    Source src;
    switch (rs.source) {

        case RadioSource::none:
            src = Source::none;
            break;
        // in some cases where I2C sniffing is used to determine source, we may not know the source yet,
        // so we don't change the source
        case RadioSource::unknown:
            src = Source::unknown;
            break;
        case RadioSource::shared:
            src = mHijackSharedSource ? Source::a2dp : Source::oe;
            break;
        case RadioSource::notShared:
        case RadioSource::fm:
        case RadioSource::wb:
        case RadioSource::tape:
        case RadioSource::cd:
            src = media::Source::oe;
            break;
        default:
            assert(0);
    }

    // changing sources
    if (src != Source::unknown && mCurrState.currentSource != src) {

        selectSource(src);

        // if we toggled the shared source, mute the output, delay and trigger the appropriate UI sound to announce the new source
        if (sharedSourceToggled) {

            muteCodecWithDelayedUnmute(mRadioProps.sharedSrcToggleMuteTimeMs);

            if (mEnableUISounds) {
                UI_Sound oe_snd = UI_Sound::source_am;
                switch (mRadioProps.sharedSource) {
                    case SHARED_SOURCE_AM: oe_snd = UI_Sound::source_am; break;
                    case SHARED_SOURCE_FM: oe_snd = UI_Sound::source_fm; break;
                    case SHARED_SOURCE_WB: oe_snd = UI_Sound::source_wb; break;
                    default: break;
                }
                UI_Sound nextSrcAnnounceSound = src == Source::a2dp ? UI_Sound::source_bt : oe_snd;

                float srcAnnounceDelay_secs = (float)mRadioProps.preSrcAnnounceDelayMs / 1000.f;

                mSrcAnnounceDelayTimer = nullptr;
                mSrcAnnounceDelayTimer = make_unique<Timer>(srcAnnounceDelay_secs, false, [this, nextSrcAnnounceSound]() {
                    uisound_trigger(nextSrcAnnounceSound, -3);
                });
                mSrcAnnounceDelayTimer->start();
            }
        }
    }
    mCurrState.currentSource = src;

    mPrevState = rs;
}

void BARBMediaApp::handleMediaStateChange(media::State const& state)
{
    using Transport = a2dp::State::Transport;
    using ScrubDirection = media::ScrubDirection;

    if (state.a2dp) {

        // if our transport state changes from scrubbing to not, update our scrub dir to reflect
        if ((state.a2dp->transport == Transport::playing || state.a2dp->transport == Transport::paused) &&
            mCurrState.a2dp && (mCurrState.a2dp->transport == Transport::fastForwarding || mCurrState.a2dp->transport == Transport::rewinding)) {
                mA2DPScrubDir = ScrubDirection::none;
        }
        // if A2DP connects, trigger the BT connected ui sound
        if (mEnableUISounds && state.currentSource == media::Source::a2dp && state.a2dp->connected &&
            (!mCurrState.a2dp || !mCurrState.a2dp->connected)) {
            uisound_trigger((UI_Sound::bt_connected), -6);
        }
        // if it disconnects, trigger the BT disconnected ui sound
        if (mEnableUISounds && state.currentSource == media::Source::a2dp && mCurrState.a2dp &&
            mCurrState.a2dp->connected && !state.a2dp->connected) {
            uisound_trigger((UI_Sound::bt_disconnected), -6);
        }
    }
    mCurrState = state;
}

void BARBMediaApp::startUnmuteTimer(uint16_t period_ms)
{
    float period_secs = (float)period_ms / 1000.f;
    if (!mUnmuteTimer) {
        mUnmuteTimer = make_unique<Timer>(period_secs, false, [this]() {
            elogd(MEDIA_LOG_TAG, "UNMUTING codec output");
            sause::server::setOutputMute(false);
        });
        mUnmuteTimer->start();
    } else {
        mUnmuteTimer->setPeriodAndRestart(period_secs);
    }
}

void BARBMediaApp::muteCodecWithDelayedUnmute(uint16_t delay_ms)
{
    // do nothing for a zero delay
    if (delay_ms > 0) {
        elogd(MEDIA_LOG_TAG, "MUTING codec output for {} ms", delay_ms);
        sause::server::setOutputMute(true);
        startUnmuteTimer(delay_ms);
    }
}

void BARBMediaApp::issuePlayCommand()
{
    elogd(MEDIA_LOG_TAG, "Issuing A2DP transport command: PLAY");
    media::execute(media::Command(media::cmd::Play()));
    mPendingA2DPPlaying = 1;
}

void BARBMediaApp::onPlayPauseButtonPress()
{
    if (mCurrState.a2dp->transport == a2dp::State::Transport::playing || mPendingA2DPPlaying == 1) {
        elogd(MEDIA_LOG_TAG, "Issuing A2DP transport command: PAUSE");
        media::execute(media::Command(media::cmd::Pause()));
        mPendingA2DPPlaying = 0;
        muteCodecWithDelayedUnmute(mRadioProps.playPauseMuteTimeMs);
    } else {
        if (!mRadioProps.prePlayCmdDelayMs) {
            issuePlayCommand();
            if (!mPlayPauseExpectTimer) {
                mPlayPauseExpectTimer = make_unique<Timer>(1.f, false, [this]() {
                    mPendingA2DPPlaying = -1;
                });
            }
            mPlayPauseExpectTimer->start();
        } else {
            if (!mPlayDelayTimer) {
                mPlayDelayTimer = make_unique<Timer>((uint32_t)(mRadioProps.prePlayCmdDelayMs), false, [this]() {
                    issuePlayCommand();
                    if (!mPlayPauseExpectTimer) {
                        mPlayPauseExpectTimer = make_unique<Timer>(1.f, false, [this]() {
                            mPendingA2DPPlaying = -1;
                        });
                    }
                    mPlayPauseExpectTimer->start();
                });
            }
            mPlayDelayTimer->start();
        }
        muteCodecWithDelayedUnmute(mRadioProps.playPauseMuteTimeMs);
    }
}
void BARBMediaApp::onPrevButtonPress()
{
    if (!mRadioProps.prePrevCmdDelayMs) {
        elogd(MEDIA_LOG_TAG, "Issuing A2DP transport command: PREVIOUS");
        media::execute(media::cmd::Previous());
    }
    else {
        if (!mPrevDelayTimer) {
            mPrevDelayTimer = make_unique<Timer>((uint32_t)mRadioProps.prePrevCmdDelayMs, false, [this]() {
                elogd(MEDIA_LOG_TAG, "Issuing A2DP transport command: PREVIOUS");
                media::execute(media::cmd::Previous());
            });
        }
        mPrevDelayTimer->start();
    }
    muteCodecWithDelayedUnmute(mRadioProps.prevNextMuteTimeMs);
}
void BARBMediaApp::onNextButtonPress()
{
    if (!mRadioProps.preNextCmdDelayMs) {
        elogd(MEDIA_LOG_TAG, "Issuing A2DP transport command: NEXT");
        media::execute(media::cmd::Next());
    }
    else {
        if (!mNextDelayTimer) {
            mNextDelayTimer = make_unique<Timer>((uint32_t)mRadioProps.preNextCmdDelayMs, false, [this]() {
                elogd(MEDIA_LOG_TAG, "Issuing A2DP transport command: NEXT");
                media::execute(media::cmd::Next());
            });
        }
        mNextDelayTimer->start();
    }
    muteCodecWithDelayedUnmute(mRadioProps.prevNextMuteTimeMs);
}
void BARBMediaApp::onRwdButtonPress()
{
    using ScrubDirection = media::ScrubDirection;
    switch (mA2DPScrubDir) {
        case ScrubDirection::none:
            media::execute(media::cmd::RewindBegin());
            mA2DPScrubDir = ScrubDirection::backward;
            break;
        case ScrubDirection::backward:
            media::execute(media::cmd::RewindEnd());
            mA2DPScrubDir = ScrubDirection::none;
            break;
        case ScrubDirection::forward:
            media::execute(media::cmd::FastForwardEnd());
            media::execute(media::cmd::RewindBegin());
            mA2DPScrubDir = ScrubDirection::backward;
            break;
        default:
            break;
    }
    if (mA2DPScrubDir != ScrubDirection::none && mScrubExpectTimer) {
        mScrubExpectTimer->start();
    }
}
void BARBMediaApp::onFfButtonPress()
{
    using ScrubDirection = media::ScrubDirection;
    switch (mA2DPScrubDir) {
        case ScrubDirection::none:
            media::execute(media::cmd::FastForwardBegin());
            mA2DPScrubDir = ScrubDirection::forward;
            break;
        case ScrubDirection::forward:
            media::execute(media::cmd::FastForwardEnd());
            mA2DPScrubDir = ScrubDirection::none;
            break;
        case ScrubDirection::backward:
            media::execute(media::cmd::RewindEnd());
            media::execute(media::cmd::FastForwardBegin());
            mA2DPScrubDir = ScrubDirection::forward;
            break;
        default:
            break;
    }
    if (mA2DPScrubDir != ScrubDirection::none && mScrubExpectTimer) {
        mScrubExpectTimer->start();
    }
}
void BARBMediaApp::onSharedSourceTogglePress()
{
    if (mRadioProps.shared_source_disabled) {
        elogw(MEDIA_LOG_TAG, "Shared source toggle pressed, but shared source is disabled");
        return;
    }

    // toggle OE shared source vs. RS-1 source when the toggle button is pressed, enacted below
    mHijackSharedSource = !mHijackSharedSource;

    // update whether we hijack the shared source in NVS for next boot
    mNVS->set(NVS_KEY_HIJACK_SHARED_SRC, mHijackSharedSource);
}

void BARBMediaApp::selectSource(es::media::Source source)
{
    media::selectSource(source);
}

}   // namespace es