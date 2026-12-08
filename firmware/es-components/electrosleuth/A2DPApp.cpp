//
//  A2DPApp.cpp
//
//  Created by Jay Coggin on 5/11/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "esp_log.h"
#include "esp_bt_main.h"
#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"
#include "esp_gap_bt_api.h"
#include "driver/gpio.h"

#include "bluetooth/A2DPApp.h"
#include "media/MediaCenter.h"
#include "platform/FactoryReset.h"
#include "platform/Platform.h"
#include "utility/PersistentStore.h"
#include "utility/Timer.h"
#include "utility/BufferedWAVFile.h"
#include "utility/CircularBuffer.h"
#include "sause/Sause.h"
#include "sause/Client.h"
#include "platform/CRLog.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"

#include <memory>
#include <vector>
#include <limits>

// AVRCP used transaction label
#define APP_RC_CT_TL_GET_CAPS            (0)
#define APP_RC_CT_TL_GET_META_DATA       (1)
#define APP_RC_CT_TL_RN_TRACK_CHANGE     (2)
#define APP_RC_CT_TL_RN_PLAYBACK_CHANGE  (3)
#define APP_RC_CT_TL_RN_PLAY_POS_CHANGE  (4)
#define APP_RC_CT_TL_GET_PLAY_STATUS     (5)

namespace es {
namespace a2dp {

using namespace std;

class A2DPApp;

std::unique_ptr<A2DPApp> sA2DPApp = nullptr;

/// A2DP state callback parameters
typedef union {
    esp_avrc_ct_cb_param_t avrc_ct;
    esp_avrc_tg_cb_param_t avrc_tg;
    esp_a2d_cb_param_t a2dp;
    uint32_t dummy;

} BTEventParam;

#define A2DPAPPTAG  "A2DP"
#define LOGTAG      "A2DP"

class AutoConnector
{
public:

    static constexpr size_t kMaxReconnectPasses = 1;
    static constexpr size_t kMaxSavedBDAddrs = 5;

    AutoConnector()
    {
    }

    void attemptReconnection()
    {
        if (mPendingAutoReconnect) {
            CRTLogInfo("Reconnect triggered while reconnection attempt already active, ignoring");
            return;
        }

        PersistentStore ps("a2dp");

        // build our list of device addresses from NVS
        for (uint8_t i = 0; i <= kMaxSavedBDAddrs; i++) {
            auto p = ps.getBytes("lbdaddr" + to_string(i));
            if (p.first == ESP_OK) {
                std::array<uint8_t, 6> bda;
                std::copy(p.second.data(), p.second.data() + 6, bda.data());
                CRLogDebug(A2DPAPPTAG, "Reading address {} from NVM: [{:X}:{:X}:{:X}:{:X}:{:X}:{:X}]", i, bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
                mReconnAddrs.push_back(bda);
            } else {
                break;
            }
        }

        mAutoReconnectPass = 0;
        mNextReconnAddr = mReconnAddrs.begin();

        if (mNextReconnAddr == mReconnAddrs.end()) {
            CRLogInfo(A2DPAPPTAG, "No saved BT device addresses to reconnect");
        } else {
            reconnectNext();
        }
    }

    // returns true if this is the first connection to this device
    bool setConnected(uint8_t const* bda)
    {
        bool isFirstConnection = false;

        if (mReconnectPassTimer) {
            mReconnectPassTimer->stop();
        }

        mPendingAutoReconnect = false;
        std::array<uint8_t, 6> bdaArr;
        std::copy(bda, bda + 6, bdaArr.data());
        auto bdaIt = mReconnAddrs.end();
        for (auto it = mReconnAddrs.begin(); it != mReconnAddrs.end(); it++) {
            if (*it == bdaArr) {
                bdaIt = it;
                break;
            }
        }
        if (bdaIt == mReconnAddrs.end()) {
            CRLogInfo(A2DPAPPTAG, "New device connected, saving to NVS");
            isFirstConnection = true;

            // insert this at the top of the list
            mReconnAddrs.insert(mReconnAddrs.begin(), bdaArr);

            // limit growth of known address list
            if (mReconnAddrs.size() > kMaxSavedBDAddrs) {
                CRLogInfo(A2DPAPPTAG, "Max BDA list length reached, deleting oldest");
                mReconnAddrs.erase(mReconnAddrs.end() - 1);
            }
            syncBDASetToNVS();
        } else {
            CRLogInfo(A2DPAPPTAG, "Connected to known device");

            // if it's not at the start of the list already make it now
            if (bdaIt != mReconnAddrs.begin()) {
                CRLogInfo(A2DPAPPTAG, "Moving device to top of list");
                mReconnAddrs.erase(bdaIt);
                mReconnAddrs.insert(mReconnAddrs.begin(), bdaArr);
                syncBDASetToNVS();
            }
        }
        return isFirstConnection;
    }

    void setDisconnected()
    {
        if (mPendingAutoReconnect) {
            mPendingAutoReconnect = false;
            mNextReconnAddr++;
            if (mNextReconnAddr == mReconnAddrs.end()) {

                // do multiple "passes" at the device list, separated by a few seconds
                if (mAutoReconnectPass < kMaxReconnectPasses - 1) {
                    CRLogDebug(A2DPAPPTAG, "Delaying another autoreconnect pass");

                    if (!mReconnectPassTimer) {
                        mReconnectPassTimer = make_unique<Timer>(3.f, false, [this]() {
                            mAutoReconnectPass++;
                            CRLogDebug(A2DPAPPTAG, "Starting reconnect pass {}", mAutoReconnectPass);
                            mNextReconnAddr = mReconnAddrs.begin();
                            reconnectNext();
                        });
                    }
                    mReconnectPassTimer->start();
                } else {
                    CRLogDebug(A2DPAPPTAG, "Ending autoreconnection attempt");
                }
            } else {
                reconnectNext();
            }
        }
    }

private:

    void reconnectNext()
    {
        assert(mNextReconnAddr != mReconnAddrs.end());

        uint8_t const* bda = mNextReconnAddr->data();
        CRLogInfo(A2DPAPPTAG, "Attempting reconnect to device [{:X}:{:X}:{:X}:{:X}:{:X}:{:X}]", bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
        esp_bd_addr_t espBDA;
        std::copy(bda, bda + 6, espBDA);

        // this should succeed regardless of whether the connection eventually succeeds, which isn't captured here
        mPendingAutoReconnect = true;
        ESP_ERROR_CHECK(esp_a2d_sink_connect(espBDA));
    }

    void syncBDASetToNVS()
    {
        PersistentStore ps("a2dp");
        uint8_t i = 0;
        for (auto const& bda : mReconnAddrs) {
            CRLogInfo(A2DPAPPTAG, "Saving BDA idx {} : [{:X}:{:X}:{:X}:{:X}:{:X}:{:X}]", i, bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
            ps.setBytes("lbdaddr" + to_string(i++), bda.data(), bda.size());
        }
    }

    unique_ptr<Timer> mReconnectPassTimer;
    vector<array<uint8_t, 6>> mReconnAddrs;
    vector<array<uint8_t, 6>>::iterator mNextReconnAddr;
    bool mPendingAutoReconnect = false;
    uint8_t mAutoReconnectPass = 0;
};

class A2DPApp
{
public:

    enum class EventDomain : uint8_t {
        avrc_ct,
        avrc_tg,
        a2dp,
    };

    struct StackEvent
    {
        EventDomain domain;
        uint16_t eventId;
        BTEventParam param;
    };

    static constexpr size_t kCompleteA2DPBuffers = 8;
    static constexpr size_t kRxBufferNumFrames = kCompleteA2DPBuffers * 1024;

    A2DPApp(Config const& conf)
        : mConfig(conf)
    {
        mRawDataBuffer = make_unique<CircularBuffer<int16_t>>(1, 2 /* stereo, interleaved */ * kRxBufferNumFrames);

        mEventQueue = xQueueCreate(10, sizeof(StackEvent));
        xTaskCreatePinnedToCore([](void* arg) {
            ((A2DPApp*)arg)->runAppTask();
        }, "A2DP", 5120, this, configMAX_PRIORITIES - 4, &mEventTask, 0);
    }

    void start()
    {
        /* initialize AVRCP controller */
        ESP_ERROR_CHECK(esp_avrc_ct_init());
        ESP_ERROR_CHECK(esp_avrc_ct_register_callback([](esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *param) {
            BTEventParam uparam;
            uparam.avrc_ct = *param;
            sA2DPApp->enqueueBTStackEvent(EventDomain::avrc_ct, event, uparam);
        }));

        /* initialize AVRCP target */
        ESP_ERROR_CHECK(esp_avrc_tg_init());
        ESP_ERROR_CHECK(esp_avrc_tg_register_callback([](esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *param) {
            BTEventParam uparam;
            uparam.avrc_tg = *param;
            sA2DPApp->enqueueBTStackEvent(EventDomain::avrc_tg, event, uparam);
        }));

        esp_avrc_rn_evt_cap_mask_t evt_set = {0};
        esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &evt_set, ESP_AVRC_RN_VOLUME_CHANGE);
        ESP_ERROR_CHECK(esp_avrc_tg_set_rn_evt_cap(&evt_set));

        /* initialize A2DP sink */
        ESP_ERROR_CHECK(esp_a2d_register_callback([](esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param) {
            BTEventParam uparam;
            uparam.a2dp = *param;
            assert(sA2DPApp);
            sA2DPApp->enqueueBTStackEvent(EventDomain::a2dp, event, uparam);
        }));

        // register a callback where PCM data will be delivered after arrival and decode
        ESP_ERROR_CHECK(esp_a2d_sink_register_data_callback([](const uint8_t *data, uint32_t size) {
            assert(sA2DPApp);

            // write to our ring buffer
            if (sA2DPApp->mActivated) {
                int16_t* pData[1];
                pData[0] = (int16_t*)data;
                sA2DPApp->mRawDataBuffer->writeWithNonBlockingPolicy(size / 2, pData);
            }
        }));
        ESP_ERROR_CHECK(esp_a2d_sink_init());

        // add our factory reset handler
        factoryReset::registerHandler([this]() {
            PersistentStore ps("a2dp");
            ps.eraseAll();
        });

        PersistentStore ps("a2dp");

        // clear our device list if requested
        if (mConfig.eraseSavedDevices) {
            CRLogInfo(A2DPAPPTAG, "Clearing saved A2DP remote devices");
            ps.eraseAll();
        }

        if (mConfig.autoReconnect) {

            mReconnector.attemptReconnection();
        }

        // play/pause commands are sent dependent on our current playback status (send play if we're paused, etc.)
        // if our playback status gets out of sync, then our playback commands will be no-ops though
        // this timer kicks us to re-sync our playback status if we don't get the expected transport ack in reasonable time
        mTransportAckTimer = make_unique<Timer>(2.f, false, [this]() {
            CRTLogWarn("Didn't receive expected transport ack, requesting playback status update...");
            requestPlaybackStatus();
        });
    }

    std::string getString(esp_a2d_connection_state_t state)
    {
        switch (state) {
            case ESP_A2D_CONNECTION_STATE_DISCONNECTED: return "disconnected";
            case ESP_A2D_CONNECTION_STATE_CONNECTING: return "connecting";
            case ESP_A2D_CONNECTION_STATE_CONNECTED: return "connected";
            case ESP_A2D_CONNECTION_STATE_DISCONNECTING: return "disconnecting";
            default: return "UNKNOWN";
        }
    }

    std::string getString(esp_a2d_audio_state_t state)
    {
        switch (state) {
            case ESP_A2D_AUDIO_STATE_STARTED: return "started";
            case ESP_A2D_AUDIO_STATE_STOPPED: return "stopped";
            default: return "UNKNOWN";
        }
    }

    void notifyStateChange()
    {
        if (mStateChangeCB) {
            mStateChangeCB();
        }
    }

    void handleConnectionStateChange(uint8_t const* bda, esp_a2d_connection_state_t state)
    {
        CRLogInfo(A2DPAPPTAG, "Connection state: {}, [{:X}:{:X}:{:X}:{:X}:{:X}:{:X}]",
            getString(state), bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);

        if (state == ESP_A2D_CONNECTION_STATE_CONNECTED) {

            std::copy(bda, bda + 6, mCurrRemoteAddr.data());

            platform::setBluetoothDiscoverable(false);

            mFirstConnectionToNewDevice = mReconnector.setConnected(bda);

            std::copy(bda, bda + 6, mState.connectedDeviceAddr.data());
            mState.connected = true;
            notifyStateChange();
        }
        else if (state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {

            platform::setBluetoothDiscoverable(true);

            // reset volume to max on disconnection in case the next device doesn't support AVRC volume
            mRemoteVol0to127 = 127;
            setLocalVolume(mRemoteVol0to127);

            mFirstConnectionToNewDevice = false;
            mState.connected = false;
            notifyStateChange();

            mReconnector.setDisconnected();
        }

        mConnState = state;
    }

    media::Endpoint getMediaEndpoint()
    {
        mMediaEP.source = media::Source::a2dp;
        mMediaEP.coexType = media::CoexType::foreground;
        mMediaEP.onSetStateChangeCallback = [this](media::StateChangedCallback callback) {
            mStateChangeCB = callback;
        };
        mMediaEP.executeCommand = [this](media::Command const& cmd) {
            execute(cmd);
        };
        mMediaEP.getState = [this]() -> media::Endpoint::State {
            return mState;
        };
        return mMediaEP;
    }

    void execute(media::Command const& cmd)
    {
        if (holds_alternative<media::cmd::Activate>(cmd)) {
            mActivateCompletion = std::get<media::cmd::Activate>(cmd).onCompletion;
            startAudioClient(44100);
        } else if (holds_alternative<media::cmd::Deactivate>(cmd)) {
            mDeactivateCompletion = std::get<media::cmd::Deactivate>(cmd).onCompletion;
            stopAudioClient();
        } else if (holds_alternative<media::cmd::Play>(cmd)) {
            endAnyScrubs();
            mExpectedTransportAck = State::Transport::playing;
            sendAVRCCommand(ESP_AVRC_PT_CMD_PLAY);
            mTransportAckTimer->start();
        } else if (holds_alternative<media::cmd::Pause>(cmd)) {
            endAnyScrubs();
            mExpectedTransportAck = State::Transport::paused;
            sendAVRCCommand(ESP_AVRC_PT_CMD_PAUSE);
            mTransportAckTimer->start();
        } else if (holds_alternative<media::cmd::Next>(cmd)) {
            endAnyScrubs();
            sendAVRCCommand(ESP_AVRC_PT_CMD_FORWARD);
        } else if (holds_alternative<media::cmd::Previous>(cmd)) {
            endAnyScrubs();
            sendAVRCCommand(ESP_AVRC_PT_CMD_BACKWARD);
        } else if (holds_alternative<media::cmd::RewindBegin>(cmd)) {
            mRWDPressing = true;
            sendAVRCCommandWithPress(ESP_AVRC_PT_CMD_REWIND, true);
        } else if (holds_alternative<media::cmd::RewindEnd>(cmd)) {
            endAnyScrubs();
        } else if (holds_alternative<media::cmd::FastForwardBegin>(cmd)) {
            mFFPressing = true;
            sendAVRCCommandWithPress(ESP_AVRC_PT_CMD_FAST_FORWARD, true);
        } else if (holds_alternative<media::cmd::FastForwardEnd>(cmd)) {
            endAnyScrubs();
        } else if (holds_alternative<media::cmd::Disconnect>(cmd)) {
            if (mConnState == ESP_A2D_CONNECTION_STATE_CONNECTED) {
                ESP_ERROR_CHECK(esp_a2d_sink_disconnect(mCurrRemoteAddr.data()));
            }
        } else if (holds_alternative<media::cmd::Connect>(cmd)) {
            mReconnector.attemptReconnection();
        }
    }

    void endAnyScrubs()
    {
        if (mFFPressing) {
            mFFPressing = false;
            sendAVRCCommandWithPress(ESP_AVRC_PT_CMD_FAST_FORWARD, false);
        }
        if (mRWDPressing) {
            mRWDPressing = false;
            sendAVRCCommandWithPress(ESP_AVRC_PT_CMD_REWIND, false);
        }
    }

    State getState()
    {
        return mState;
    }

    void sendAVRCCommand(esp_avrc_pt_cmd_t cmd)
    {
        esp_avrc_ct_send_passthrough_cmd(0, cmd, ESP_AVRC_PT_CMD_STATE_PRESSED);
        esp_avrc_ct_send_passthrough_cmd(0, cmd, ESP_AVRC_PT_CMD_STATE_RELEASED);
    }

    void sendAVRCCommandWithPress(esp_avrc_pt_cmd_t cmd, bool pressed)
    {
        esp_avrc_ct_send_passthrough_cmd(0, cmd, pressed ? ESP_AVRC_PT_CMD_STATE_PRESSED : ESP_AVRC_PT_CMD_STATE_RELEASED);
    }

private:

    void runAppTask()
    {
        StackEvent evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(mEventQueue, &evt, portMAX_DELAY)) {

                switch (evt.domain) {
                    case EventDomain::a2dp:
                        processA2DPEvent((esp_a2d_cb_event_t)evt.eventId, evt.param.a2dp);
                        break;
                    case EventDomain::avrc_tg:
                        processAVRCTargetEvent((esp_avrc_tg_cb_event_t)evt.eventId, evt.param.avrc_tg);
                        break;
                    case EventDomain::avrc_ct:
                        processAVRCControllerEvent((esp_avrc_ct_cb_event_t)evt.eventId, evt.param.avrc_ct);
                        break;
                    default:
                        break;
                }
            }
        }
    }

    void stopAudioClient()
    {
        mAudioClient = nullptr;
    }

    void startAudioClient(uint32_t sampleRate)
    {
        if (!mAudioClient || mAudioClient->isDeallocated()) {

            stopAudioClient();

            sause::Client::Config clientConf = {
                .name = "A2DP",
                .renderCallbackStackSize = 4608,
                .srcNumTaps = 32,
                .davidBryantMode = false,
                .forceInternalSRCRAM = false
            };

            sause::Client::Callbacks callbacks = {
                .allocate = [this, sampleRate](sause::Error err, uint32_t serverSR, uint16_t bufferSize) {

                    mScratchBuffer = mAudioClient->getScratchBuffer().first;
                    mScratchBufferSize = mAudioClient->getScratchBuffer().second;

                    if (mConfig.tapInputToWAV) {
                        wav::Format wavFmt = {
                            .sampleType = wav::SampleType::_float,
                            .sampleRate = sampleRate,
                            .numChannels = 1,
                        };

                        wav::BufferedWriter<float>::Config wrConf = {
                            .path = emio::format("/sd0/A2DP.wav"),
                            .format = wavFmt,
                            .bufferSizeFrames = uint16_t(bufferSize * 4),
                            .maxWriteSizeFrames = bufferSize
                        };
                        mCaptureFile = make_unique<wav::BufferedWriter<float>>(wrConf);
                    }

                    mActivated = true;
                    if (mActivateCompletion) {
                        mActivateCompletion();
                        mActivateCompletion = nullptr;
                    }

                    // apply either our default or previously-cached remote volume when activating
                    setLocalVolume(mRemoteVol0to127);
                },
                .process = [this](float** inputs, float** outputs, uint16_t numSamples, sause::Timestamp const& ts) {
                    renderOutput(outputs, numSamples);
                },
                .deallocate = [this]() {

                    // pause playback when we deactivate
                    if (mState.transport != State::Transport::paused) {
                        execute(media::cmd::Pause());
                    }
                    mActivated = false;
                    mCaptureFile = nullptr;
                    clearRxDataBuffer();
                    if (mDeactivateCompletion) {
                        mDeactivateCompletion();
                        mDeactivateCompletion = nullptr;
                    }
                }
            };

            sause::Format fmt = {
                .numInChannels = 0,
                .numOutChannels = 2,
                .sampleRate = sampleRate,
                .outputType = sause::OutputType::foreground
            };
            mAudioClient = make_unique<sause::Client>(clientConf, callbacks, fmt);
        }
    }

    void clearRxDataBuffer()
    {
        mRawDataBuffer->clear();
    }

    void processA2DPEvent(esp_a2d_cb_event_t event, esp_a2d_cb_param_t const& param)
    {
        esp_a2d_cb_param_t const* a2d = &param;

        switch (event) {
        case ESP_A2D_CONNECTION_STATE_EVT: {
            uint8_t const* bda = a2d->conn_stat.remote_bda;
            handleConnectionStateChange(bda, a2d->conn_stat.state);
            break;
        }
        case ESP_A2D_AUDIO_STATE_EVT: {
            CRLogDebug(A2DPAPPTAG, "Audio state = {}", getString(a2d->audio_stat.state));
            mAudioState = a2d->audio_stat.state;
            updatePlaybackState();
            break;
        }
        case ESP_A2D_AUDIO_CFG_EVT: {
            CRLogDebug(A2DPAPPTAG, "Audio stream configuration, codec type = {}", (int)a2d->audio_cfg.mcc.type);
            // for now only SBC stream is supported
            if (a2d->audio_cfg.mcc.type == ESP_A2D_MCT_SBC) {

                // uint32_t sampleRate = 16000;
                // char oct0 = a2d->audio_cfg.mcc.cie.sbc[0];
                // if (oct0 & (0x01 << 6)) {
                //     sampleRate = 32000;
                // } else if (oct0 & (0x01 << 5)) {
                //     sampleRate = 44100;
                // } else if (oct0 & (0x01 << 4)) {
                //     sampleRate = 48000;
                // }
            }
            break;
        }
        case ESP_A2D_PROF_STATE_EVT: {
            if (ESP_A2D_INIT_SUCCESS == a2d->a2d_prof_stat.init_state) {
                CRLogTrace(A2DPAPPTAG,"PROF STATE: Init Compl");
            } else {
                CRLogTrace(A2DPAPPTAG,"PROF STATE: Deinit Compl");
            }
            break;
        }
        default:
            CRLogDebug(A2DPAPPTAG, "Unhandled A2DP Event: {}", (int)event);
            break;
        }
    }

    void updatePlaybackState()
    {
        auto const prevTransport = mState.transport;

        if (mAudioState != ESP_A2D_AUDIO_STATE_STARTED) {
            mState.transport = State::Transport::paused;
        } else {
            switch (mPlaybackState) {
                case ESP_AVRC_PLAYBACK_STOPPED:
                case ESP_AVRC_PLAYBACK_PAUSED:
                    if (mExpectedTransportAck == State::Transport::paused) {
                        mTransportAckTimer->stop();
                        mExpectedTransportAck = State::Transport::unknown;
                    }
                    mState.transport = State::Transport::paused;
                    break;
                case ESP_AVRC_PLAYBACK_PLAYING:
                    if (mExpectedTransportAck == State::Transport::playing) {
                        mTransportAckTimer->stop();
                        mExpectedTransportAck = State::Transport::unknown;
                    }
                    mState.transport = State::Transport::playing;
                    break;
                case ESP_AVRC_PLAYBACK_FWD_SEEK:
                    mState.transport = State::Transport::fastForwarding;
                    break;
                case ESP_AVRC_PLAYBACK_REV_SEEK:
                    mState.transport = State::Transport::rewinding;
                    break;
                default:
                    break;
            }
        }

        if (prevTransport != mState.transport) {
            notifyStateChange();
        }
    }

    float getdBVol(uint8_t vol0to127)
    {
        int dBVol127 = 0;
        int dBVol1 = mConfig.dBLevelAtVol1;

        if (vol0to127 == 0) {
            return -120;
        } else {
            return (float)dBVol1 + ((float)(dBVol127 - dBVol1) * (float)(vol0to127 - 1) / 126.f);
        }
    }

    void processAVRCTargetEvent(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t const& param)
    {
        switch (event) {
            case ESP_AVRC_TG_CONNECTION_STATE_EVT:          /*!< connection state changed event */
                if (param.conn_stat.connected) {

                    if (!mInitialVolDelayTimer) {
                        mInitialVolDelayTimer = make_unique<Timer>(1.5f, false, [this]() {
                            if (mFirstConnectionToNewDevice && mActivated) {
                                CRTLogDebug("Sending initial max vol update for new device");
                                setRemoteVolumeToMax();
                            }
                        });
                    }
                    mInitialVolDelayTimer->start();
                }
                break;
            case ESP_AVRC_TG_REMOTE_FEATURES_EVT:           /*!< feature of remote device indication event */
                break;
            case ESP_AVRC_TG_PASSTHROUGH_CMD_EVT:           /*!< passthrough command event */
                break;
            case ESP_AVRC_TG_SET_ABSOLUTE_VOLUME_CMD_EVT:   /*!< set absolute volume command from remote device */
            {
                mRemoteVol0to127 = param.set_abs_vol.volume;
                setLocalVolume(mRemoteVol0to127);
                break;
            }
            case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:     /*!< register notification event */
                // CRTLogDebug("Reg notif evt. ID={} param={}", param.reg_ntf.event_id, param.reg_ntf.event_parameter);
                break;
            case ESP_AVRC_TG_SET_PLAYER_APP_VALUE_EVT:
                break;
            default:
                CRLogWarn(A2DPAPPTAG, "Unhandled AVRC TG Event: {}", (int)event);
                break;
        }
    }

    void setLocalVolume(uint8_t vol0to127)
    {
        // only apply the volume if we're the active source
        if (mAudioClient && mActivated) {

            float voldB = getdBVol(vol0to127);
            CRLogDebug(A2DPAPPTAG, "Set volume: {} ({:.1f} dB)", vol0to127, voldB);

            mAudioClient->setVolume(voldB);
        }
    }

    void requestMetadata()
    {
        uint8_t attr_mask = ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST | ESP_AVRC_MD_ATTR_ALBUM;
        esp_avrc_ct_send_metadata_cmd(APP_RC_CT_TL_GET_META_DATA, attr_mask);
    }

    void requestPlaybackStatus()
    {
        esp_avrc_ct_send_get_play_status_cmd(APP_RC_CT_TL_GET_PLAY_STATUS);
    }

    void registerForPlaybackStatusNotifications()
    {
        if (esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST, &mRemoteCaps,
                                            ESP_AVRC_RN_PLAY_STATUS_CHANGE)) {
            esp_err_t err = esp_avrc_ct_send_register_notification_cmd(APP_RC_CT_TL_RN_PLAYBACK_CHANGE, ESP_AVRC_RN_PLAY_STATUS_CHANGE, 0);
            if (err != ESP_OK) {
                CRTLogError("Failed to register notification for playback status change: {}", esp_err_to_name(err));
            }
        } else {
            CRTLogWarn("Remote device doesn't support playback status change notifications");
        }
    }

    void registerForTrackChangeNotifications()
    {
        if (esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST, &mRemoteCaps,
                                            ESP_AVRC_RN_PLAY_STATUS_CHANGE)) {
            esp_err_t err = esp_avrc_ct_send_register_notification_cmd(APP_RC_CT_TL_RN_TRACK_CHANGE, ESP_AVRC_RN_TRACK_CHANGE, 0);
            if (err != ESP_OK) {
                CRTLogError("Failed to register notification for track change: {}", esp_err_to_name(err));
            }
        } else {
            CRTLogWarn("Remote device doesn't support track change notifications");
        }
    }

    void handleAVRCPControllerChange(esp_avrc_rn_event_ids_t evt, esp_avrc_rn_param_t const* param)
    {
        switch (evt) {
            case ESP_AVRC_RN_TRACK_CHANGE:
                registerForTrackChangeNotifications();
                requestMetadata();
                break;
            case ESP_AVRC_RN_PLAY_STATUS_CHANGE:
                registerForPlaybackStatusNotifications();

                // due to the fact that we have to re-arm the notification after each fire, if playback status quickly changes then changes again,
                // we can miss that second change if it happens before we can re-register, ugh. After we are re-registered, query for the state _now_
                // The Apple Music app for example has a short pause->play transition every time you select a new song in the UI, and we miss
                // the final ->play transition if we only go off the notification
                requestPlaybackStatus();
                break;
            default:
                CRLogDebug(A2DPAPPTAG, "Unhandled AVRCP Controller change: {}", (int)evt);
                break;
        }
    }

    void handleMetadataChange(esp_avrc_ct_cb_param_t const& param)
    {
        std::string attrStr((const char*)param.meta_rsp.attr_text, (size_t)param.meta_rsp.attr_length);
        switch (param.meta_rsp.attr_id) {
            case ESP_AVRC_MD_ATTR_TITLE:
                mState.title = attrStr;
                break;
            case ESP_AVRC_MD_ATTR_ARTIST:
                mState.artist = attrStr;
                break;
            case ESP_AVRC_MD_ATTR_ALBUM:
                mState.album = attrStr;
                break;
            default:
                break;
        }
        // TODO this param was removed from the struct in the 4.3.1 to 5.3.1 update, so we now notify on every metadata change
        // if (param.meta_rsp.final_attr) {
            notifyStateChange();
        // }
    }

    void processAVRCControllerEvent(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t const& param)
    {
        switch (event) {
            case ESP_AVRC_CT_CONNECTION_STATE_EVT:
                if (param.conn_stat.connected) {
                    // get remote supported event_ids of peer AVRCP Target
                    esp_avrc_ct_send_get_rn_capabilities_cmd(APP_RC_CT_TL_GET_CAPS);
                } else {
                    // clear peer notification capability record
                    mRemoteCaps.bits = 0;
                }
                break;
            case ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT:
                mRemoteCaps.bits = param.get_rn_caps_rsp.evt_set.bits;
                registerForPlaybackStatusNotifications();
                registerForTrackChangeNotifications();
                requestPlaybackStatus();
                requestMetadata();
                break;
            case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
                handleAVRCPControllerChange((esp_avrc_rn_event_ids_t)param.change_ntf.event_id, &param.change_ntf.event_parameter);
                break;
            case ESP_AVRC_CT_METADATA_RSP_EVT:
                handleMetadataChange(param);
                break;
            case ESP_AVRC_CT_PLAY_STATUS_RSP_EVT:
                mPlaybackState = param.playst_rsp.playback;
                updatePlaybackState();
                break;
            case ESP_AVRC_CT_PASSTHROUGH_RSP_EVT:
                break;
            default:
                CRLogDebug(A2DPAPPTAG, "Unhandled AVRC CT Event: {}", (int)event);
                break;
        }
    }

    void setRemoteVolumeToMax()
    {
        esp_avrc_rn_param_t param;
        param.volume = 127;
        esp_err_t err = esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_VOLUME_CHANGE, ESP_AVRC_RN_RSP_INTERIM, &param);

        if (err == ESP_OK) {
            mRemoteVol0to127 = param.volume;
            setLocalVolume(mRemoteVol0to127);
        } else {
            CRTLogWarn("Failed to set volume to max: {} ({})", esp_err_to_name(err), err);
        }
    }

    void renderOutput(float** outputs, uint16_t numFrames)
    {
        // calculate the total number of frames available in our ring buffer
        uint16_t framesAvail = (uint16_t)mRawDataBuffer->getNumReady() / 2;

        if (!mRunning && framesAvail >= (kSafetyOffsetFrames)) {
            mRunning = true;
            CRLogDebug(A2DPAPPTAG, "Transition to RUNNING, avail={}", framesAvail);
        }

        if (mRunning) {

            if (framesAvail < numFrames) {
                mRunning = false;
                CRLogDebug(A2DPAPPTAG, "Transition to PRIMING, avail={}", framesAvail);
            } else {

                uint16_t framesLeft = numFrames;
                uint16_t offset = 0;
                float* ilOuts[2];

                while (framesLeft) {

                    uint16_t framesThisTime = std::min<uint16_t>(framesLeft, mScratchBufferSize / 4);

                    int16_t* pData[1];
                    pData[0] = (int16_t*)mScratchBuffer;
                    mRawDataBuffer->read(framesThisTime * 2, pData);

                    ilOuts[0] = outputs[0] + offset;
                    ilOuts[1] = outputs[1] + offset;

                    // de-interleave into buffers
                    sause::util::convertILNativeToDLFloat(pData[0], ilOuts, 2, framesThisTime, sause::kInt16ToFloatScalar);

                    framesLeft -= framesThisTime;
                    offset += framesThisTime;
                }

                if (mCaptureFile) {
                    mCaptureFile->write(outputs, numFrames);
                }
            }
        }

        if (!mRunning) {
            std::fill(outputs[0], outputs[0] + numFrames, 0);
            std::fill(outputs[1], outputs[1] + numFrames, 0);
        }
    }

    void enqueueBTStackEvent(EventDomain domain, uint16_t event, BTEventParam const& param)
    {
        StackEvent evt {
            .domain = domain,
            .eventId = event,
            .param = param
        };
        xQueueSend(mEventQueue, &evt, 10 / portTICK_PERIOD_MS);
    }

    static constexpr uint16_t kSafetyOffsetFrames = (kCompleteA2DPBuffers - 4) * 1024;

    Config const mConfig;
    media::StateChangedCallback mStateChangeCB;
    State mState;
    std::unique_ptr<sause::Client> mAudioClient;
    TaskHandle_t mEventTask;
    QueueHandle_t mEventQueue;
    esp_a2d_connection_state_t mConnState = ESP_A2D_CONNECTION_STATE_DISCONNECTED;
    esp_a2d_audio_state_t mAudioState = ESP_A2D_AUDIO_STATE_REMOTE_SUSPEND;
    esp_avrc_playback_stat_t mPlaybackState = ESP_AVRC_PLAYBACK_STOPPED;
    bool mRunning = false;
    bool mActivated = false;
    media::Endpoint mMediaEP;
    esp_avrc_rn_evt_cap_mask_t mRemoteCaps;
    std::array<uint8_t, 6> mCurrRemoteAddr;
    function<void(void)> mActivateCompletion = nullptr;
    function<void(void)> mDeactivateCompletion = nullptr;
    unique_ptr<wav::BufferedWriter<float>> mCaptureFile;
    unique_ptr<Timer> mInitialVolDelayTimer;
    unique_ptr<CircularBuffer<int16_t>> mRawDataBuffer;
    uint8_t* mScratchBuffer = nullptr;
    uint16_t mScratchBufferSize = 0;
    AutoConnector mReconnector;
    bool mFirstConnectionToNewDevice = false;
    unique_ptr<Timer> mTransportAckTimer;
    State::Transport mExpectedTransportAck = State::Transport::unknown;
    uint8_t mRemoteVol0to127 = 127;
    bool mFFPressing = false;
    bool mRWDPressing = false;
};

void start(Config const& conf)
{
    if (!sA2DPApp) {
        sA2DPApp = make_unique<A2DPApp>(conf);

        // call to start should explicitly come after we've set out sA2DPApp variable, which must be used in some static callbacks
        sA2DPApp->start();
    }
}

media::Endpoint getMediaEndpoint()
{
    assert(sA2DPApp);
    return sA2DPApp->getMediaEndpoint();
}

void execute(media::Command const& cmd)
{
    assert(sA2DPApp);
    sA2DPApp->execute(cmd);
}

}   // namespace a2dp
}   // namespace es