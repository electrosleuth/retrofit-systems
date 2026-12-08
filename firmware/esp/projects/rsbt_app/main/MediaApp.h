//
//  Created by Jay Coggin on 3/20/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "OESource.h"
#include "RadioStateParser.h"
#include "electrosleuth/media/MediaCenter.h"
#include "electrosleuth/utility/Timer.h"
#include "electrosleuth/utility/PersistentStore.h"
#include "UISoundSource.h"
#include <memory>

namespace es {

using State_Change_Callback = void (*)(media::State const&);

class RSBTMediaApp
{
public:

    enum class Button {
        playPause,
        prev,
        next,
        rwd,
        ff,
        sharedSourceToggle,
    };

    struct Config {
    };

    RSBTMediaApp(Config const& conf);

    void setRadioProperties(RadioProperties const* radioProps);

    void runLateInit(State_Change_Callback cb);

    void onRadioStateChange(RadioState const& state);

    void selectSource(es::media::Source source);

private:

    void onPlayPauseButtonPress();
    void onPrevButtonPress();
    void onNextButtonPress();
    void onRwdButtonPress();
    void onFfButtonPress();
    void onSharedSourceTogglePress();

    void handleMediaStateChange(es::media::State const& state);
    void muteCodecWithDelayedUnmute(uint16_t delay_ms);
    void startUnmuteTimer(uint16_t period_ms);

    void issuePlayCommand();

    Config const mConfig;
    std::unique_ptr<OESource> mOESource;
    std::unique_ptr<es::Timer> mPlayDelayTimer;
    std::unique_ptr<es::Timer> mPrevDelayTimer;
    std::unique_ptr<es::Timer> mNextDelayTimer;
    std::unique_ptr<es::Timer> mSrcAnnounceDelayTimer;
    std::unique_ptr<es::Timer> mUnmuteTimer;
    es::media::State mCurrState;

    std::unique_ptr<es::Timer> mScrubExpectTimer;
    std::unique_ptr<es::Timer> mPlayPauseExpectTimer;
    int mPendingA2DPPlaying = -1;
    media::ScrubDirection mC2SeekAckScrubDir = media::ScrubDirection::none;
    media::ScrubDirection mA2DPScrubDir = media::ScrubDirection::none;
    bool mEnableUISounds = false;
    RadioProperties mRadioProps;
    std::unique_ptr<es::PersistentStore> mNVS;
    bool mHijackSharedSource = true;
    RadioState mPrevState;
    State_Change_Callback mStateChangeCb = nullptr;
};

}