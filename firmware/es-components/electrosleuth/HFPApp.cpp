//
//  HFPApp.cpp
//
//  Created by Jay Coggin on 12/14/21.
//  SPDX-FileCopyrightText: 2021 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "bluetooth/HFPApp.h"
#include "esp_bt_main.h"
#include "esp_bt_device.h"
#include "esp_hf_client_api.h"
#include "esp_hf_ag_api.h"
#include "esp_gap_bt_api.h"
#include "freertos/ringbuf.h"
#include "sause/Server.h"
#include "sause/SampleRateConverter.h"
#include "utility/BufferedWAVFile.h"
#include "utility/Timer.h"
#include "electrosleuth/utility/CircularBuffer.h"
#include "electrosleuth/dsp/VoiceProcessing.h"
#include "electrosleuth/platform/Platform.h"
#include "electrosleuth/utility/PersistentStore.h"
#include "platform/CRLog.h"
#include "bluetooth/BLEServer.h"
#include "utility/HistoricalAudioBuffer.h"

#include "electrosleuth/utility/WAVFile.h"

#include <memory>
#include <vector>

#if CONFIG_BT_HFP_ENABLE

using namespace std;

#define LOGTAG                  "HFP"

namespace es {
namespace hfp {

static constexpr float kFloatToInt16Factor = 32767.f;
static constexpr float kInt16ToFloatFactor = 1.f / kFloatToInt16Factor;

class HFPApp;

std::unique_ptr<HFPApp> sHFPApp = nullptr;

class HFPApp
{
public:

    static constexpr size_t kHFPDataBufferSize = 4 * 512;

    struct HFPEvent
    {
        esp_hf_client_cb_event_t eventId;
        esp_hf_client_cb_param_t param;
    };

    struct BTHFPState
    {
        esp_hf_client_connection_state_t connectionState;
        esp_hf_client_audio_state_t audioState;
        esp_hf_vr_state_t vaState;
        esp_hf_call_setup_status_t setupState;

        BTHFPState()
            : connectionState(ESP_HF_CLIENT_CONNECTION_STATE_DISCONNECTED)
            , audioState(ESP_HF_CLIENT_AUDIO_STATE_DISCONNECTED)
            , vaState(ESP_HF_VR_STATE_DISABLED)
            , setupState(ESP_HF_CALL_SETUP_STATUS_IDLE) {}

        bool operator==(BTHFPState const& o) const
        {
            return connectionState == o.connectionState &&
                   audioState == o.audioState &&
                   vaState == o.vaState &&
                   setupState == o.setupState;
        }
    };

    HFPApp(Config const& conf)
        : mConfig(conf)
    {
        mEventQueue = xQueueCreate(10, sizeof(HFPEvent));
        xTaskCreatePinnedToCore([](void* arg) {
            ((HFPApp*)arg)->runAppTask();
        }, "HFP", 4608, this, configMAX_PRIORITIES - 3, &mBTEventTask, 0);

        StaticRingbuffer_t *downlinkBuffer = (StaticRingbuffer_t *)heap_caps_malloc(sizeof(StaticRingbuffer_t), MALLOC_CAP_SPIRAM);
        uint8_t *downlinkStorage = (uint8_t *)heap_caps_malloc(sizeof(uint8_t) * kHFPDataBufferSize, MALLOC_CAP_SPIRAM);
        mHFPRxDataBuffer = xRingbufferCreateStatic(kHFPDataBufferSize, RINGBUF_TYPE_BYTEBUF, downlinkStorage, downlinkBuffer);

        StaticRingbuffer_t *uplinkBuffer = (StaticRingbuffer_t *)heap_caps_malloc(sizeof(StaticRingbuffer_t), MALLOC_CAP_SPIRAM);
        uint8_t *uplinkStorage = (uint8_t *)heap_caps_malloc(sizeof(uint8_t) * kHFPDataBufferSize, MALLOC_CAP_SPIRAM);
        mHFPTxDataBuffer = xRingbufferCreateStatic(kHFPDataBufferSize, RINGBUF_TYPE_BYTEBUF, uplinkStorage, uplinkBuffer);

        if (mConfig.tapECInputs) {
            mECHAB = make_unique<HistoricalAudioBuffer<int16_t>>(HistoricalAudioBuffer<int16_t>::Config({
                .sampleRate = 16000,
                .numChannels = 3,
                .blockSize = 128,
                .historyBufferSecs = 30
            }));
        }

        // if this timer fires that means our voice assist session ended and another HFP session did not start
        // we leave our post-VA wait state and return to idle. The reason for this delay in returning to idle is
        // because if our VA command was to make a phone call, we'll get an end to the VA session then a start again after
        // a short (~400ms) delay. This timer keeps us from thrashing back to A2DP then back to phone
        mPostVAWaitTimer = make_unique<Timer>(1.5f, false, [this]() {
            CRTLogDebug("Post VA wait timer fired");
            mState.callState = CallState::idle;
            notifyStateChange();
        });

        // initialize HFP
        ESP_ERROR_CHECK(esp_hf_client_register_callback([](esp_hf_client_cb_event_t event, esp_hf_client_cb_param_t* param) {
            assert(sHFPApp);

            HFPEvent evt {
                .eventId = event,
                .param = param ? *param : esp_hf_client_cb_param_t()
            };
            xQueueSend(sHFPApp->mEventQueue, &evt, 10 / portTICK_PERIOD_MS);
        }));

        esp_hf_client_register_data_callback(sDownlinkDataCallback,
                                             sUplinkDataCallback);

        ESP_ERROR_CHECK(esp_hf_client_init());
    }

    void runAppTask()
    {
        HFPEvent evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(mEventQueue, &evt, portMAX_DELAY)) {
                processEvent(evt.eventId, evt.param);
            }
        }
    }

    media::Endpoint getMediaEndpoint()
    {
        media::Endpoint ep;
        ep.source = media::Source::hfp;
        ep.coexType = media::CoexType::momentary;
        ep.onSetStateChangeCallback = [this](media::StateChangedCallback callback) {
            mStateChangeCB = callback;
        };
        ep.executeCommand = [this](media::Command const& cmd) {
            execute(cmd);
        };
        ep.getState = [this]() {
            return media::Endpoint::State(mState);
        };
        return ep;
    }

    void notifyStateChange()
    {
        if (mStateChangeCB) {
            mStateChangeCB();
        }
    }

    void updateBTHFPState(BTHFPState const& newState)
    {
        // ignore repeat states
        if (newState == mBTHFPState) {
            return;
        }

        bool hfpConnected = newState.connectionState == ESP_HF_CLIENT_CONNECTION_STATE_SLC_CONNECTED;
        bool prevAudioConnected = mBTHFPState.audioState >= ESP_HF_CLIENT_AUDIO_STATE_CONNECTED;
        bool audioConnected = newState.audioState >= ESP_HF_CLIENT_AUDIO_STATE_CONNECTED;
        bool callInProgress = newState.setupState > ESP_HF_CALL_SETUP_STATUS_IDLE;
        bool vaInProgress = (mNextAudioSetupIsVoiceAssist && audioConnected) || newState.vaState == ESP_HF_VR_STATE_ENABLED;
        bool prevVAInProgress = mNextAudioSetupIsVoiceAssist || mBTHFPState.vaState == ESP_HF_VR_STATE_ENABLED;

        CRTLogDebug("BTHFP State Connect={} Audio={} VA={} Setup={}",
            (int)newState.connectionState, (int)newState.audioState, (int)newState.vaState, (int)newState.setupState);

        // if the BLE server is being used, we need to disconnect BLE and stop advertising while HFP audio is active, otherwise
        // we get garbled HFP audio data. This will be a noop if the BLE server isn't being used
        if (audioConnected != prevAudioConnected) {
            ble::setDisabled(audioConnected);
        }

        if (!hfpConnected) {
            mState.callState = CallState::idle;
            mState.callerName.clear();
        } else if (audioConnected && callInProgress) {
            mState.callState = CallState::active;
        } else if (audioConnected && vaInProgress) {
            mState.callState = CallState::voiceAssist;
        } else if (prevVAInProgress && !vaInProgress) {
            CRTLogDebug("VA session ended, starting wait timer...");
            mState.callState = CallState::postVoiceAssistWait;
            mPostVAWaitTimer->start();
            notifyStateChange();
        } else if (audioConnected && mBTHFPState.setupState == ESP_HF_CALL_SETUP_STATUS_IDLE) {
            mState.callState = CallState::outgoingRing;
        } else if (!callInProgress) {
            mState.callState = CallState::idle;
            mState.callerName.clear();
        }

        // reset when audio disconnects
        if (!audioConnected) {
            mNextAudioSetupIsVoiceAssist = false;
        }
        if (audioConnected && !prevAudioConnected) {
            CRTLogDebug("Stopping VA wait timer");
            mPostVAWaitTimer->stop();
        }

        // save new value to member for future
        mBTHFPState = newState;
        mState.connected = hfpConnected;

        notifyStateChange();
    }

    void processEvent(esp_hf_client_cb_event_t event, esp_hf_client_cb_param_t const& param)
    {
        switch (event) {
            case ESP_HF_CLIENT_CONNECTION_STATE_EVT:
            {
                if (param.conn_stat.state == ESP_HF_CLIENT_CONNECTION_STATE_SLC_CONNECTED) {

                    // copy the address
                    for (uint8_t i = 0; i < ESP_BD_ADDR_LEN; i++) {
                        mConnectedAG[i] = param.conn_stat.remote_bda[i];
                    }

                    // turn off echo cancellation on the AG since we'll do it locally
                    esp_hf_client_send_nrec();
                }

                BTHFPState newState = mBTHFPState;
                newState.connectionState = param.conn_stat.state;
                updateBTHFPState(newState);
                break;
            }
            case ESP_HF_CLIENT_AUDIO_STATE_EVT:
            {
                BTHFPState newState = mBTHFPState;
                newState.audioState = param.audio_stat.state;
                updateBTHFPState(newState);
                break;
            }
            case ESP_HF_CLIENT_BVRA_EVT:                    /*!< voice recognition state change event */
            {
                BTHFPState newState = mBTHFPState;
                newState.vaState = param.bvra.value;
                updateBTHFPState(newState);
                break;
            }
            case ESP_HF_CLIENT_CIND_CALL_SETUP_EVT:
            {
                BTHFPState newState = mBTHFPState;
                newState.setupState = param.call_setup.status;
                updateBTHFPState(newState);
                break;
            }
            case ESP_HF_CLIENT_VOLUME_CONTROL_EVT:          /*!< audio volume control command from AG, provided by +VGM or +VGS message */
            {
                float dbVol = getdBVol(param.volume_control.volume);
                CRLogDebug(LOGTAG, "{} volume set to {} ({:.1f} dB)", param.volume_control.type == ESP_HF_VOLUME_CONTROL_TARGET_SPK ? "speaker" : "mic", param.volume_control.volume, dbVol);
                if (mAudioClient) mAudioClient->setVolume(dbVol);
                break;
            }
            case ESP_HF_CLIENT_RING_IND_EVT:
                CRLogDebug(LOGTAG, "Incoming phone call ringing!");
                break;
            case ESP_HF_CLIENT_CLIP_EVT:
                CRLogDebug(LOGTAG, "Incoming phone number: {}", param.clip.number);
                mState.callState = CallState::incomingRing;
                mState.callerName = param.clip.number;
                notifyStateChange();
                break;
            case ESP_HF_CLIENT_CIND_CALL_EVT:
                CRLogDebug(LOGTAG, "Call status: {}", param.call.status == ESP_HF_CALL_STATUS_CALL_IN_PROGRESS ? "IN PROGRESS" : "NONE");
                break;
            case ESP_HF_CLIENT_CIND_SERVICE_AVAILABILITY_EVT:
                CRLogDebug(LOGTAG, "Service availability: {}AVAILABLE", param.service_availability.status == ESP_HF_NETWORK_STATE_AVAILABLE ? "" : "UN");
                break;
            case ESP_HF_CLIENT_CIND_BATTERY_LEVEL_EVT:
                // CRLogDebug(LOGTAG, "Battery level: {}", (int)param.battery_level.value);
                break;
            case ESP_HF_CLIENT_BSIR_EVT:
                CRLogDebug(LOGTAG, "In-band ringtone: {}PROVIDED", param.bsir.state == ESP_HF_CLIENT_IN_BAND_RINGTONE_PROVIDED ? "" : "NOT ");
                break;
            case ESP_HF_CLIENT_CIND_SIGNAL_STRENGTH_EVT:
                // CRLogDebug(LOGTAG, "Signal strength: {}", param.signal_strength.value);
                break;
            case ESP_HF_CLIENT_CIND_ROAMING_STATUS_EVT:
                // CRLogDebug(LOGTAG, "Roaming: {}", (int)param.roaming.status);
                break;
            case ESP_HF_CLIENT_CIND_CALL_HELD_EVT:
                // CRLogDebug(LOGTAG, "Call hold status: {}", (int)param.call_held.status);
                break;
            case ESP_HF_CLIENT_AT_RESPONSE_EVT:
                // CRLogDebug(LOGTAG, "AT response code: {} error: {}", (int)param.at_response.code, (int)param.at_response.cme);
                break;
            default:
                CRLogWarn(LOGTAG, "Unhandled HFP event: {}", (int)event);
                break;
        }
    }

    void execute(media::Command const& cmd)
    {
        if (holds_alternative<media::cmd::Activate>(cmd)) {
            mActivateCompletion = std::get<media::cmd::Activate>(cmd).onCompletion;
            startAudioClient();
        } else if (holds_alternative<media::cmd::Deactivate>(cmd)) {
            mDeactivateCompletion = std::get<media::cmd::Deactivate>(cmd).onCompletion;
            stopAudioClient();
        } else if (std::holds_alternative<media::cmd::Connect>(cmd)) {

            // input arg doesn't like a const value, so make a stack copy
            esp_bd_addr_t bdAddr;
            std::copy(std::get<media::cmd::Connect>(cmd).deviceAddr.data(), std::get<media::cmd::Connect>(cmd).deviceAddr.data() + ESP_BD_ADDR_LEN, bdAddr);
            esp_hf_client_connect(bdAddr);
        } else if (std::holds_alternative<media::cmd::Disconnect>(cmd)) {
            if (mState.connected) {
                esp_hf_client_disconnect_audio(mConnectedAG);
                mState.callState = CallState::idle;
                esp_hf_client_disconnect(mConnectedAG);
            }
        } else if (std::holds_alternative<media::cmd::AcceptCall>(cmd)) {
            esp_hf_client_answer_call();
        } else if (std::holds_alternative<media::cmd::RejectCall>(cmd)) {
            esp_hf_client_reject_call();
        } else if (std::holds_alternative<media::cmd::EndCall>(cmd)) {
            esp_hf_client_reject_call();    // no function for end, reject does the correct thing
        } else if (std::holds_alternative<media::cmd::StartVoiceAssist>(cmd)) {
            CRTLogDebug("Sending voice assist START command");
            mNextAudioSetupIsVoiceAssist = true;

            // ignore triggers to end VA until we get (emperically tested) GAP confirmation that mode is ACTIVE, after which
            // point it seems we can cancel VA without ending up in a weird state where BT says it's connected yet audio is
            // not routable to the DUT. This confirmation comes roughly when the audible confirmation of listening comes
            mIgnoreVAEndCommands = true;
            esp_hf_client_start_voice_recognition();
        } else if (std::holds_alternative<media::cmd::EndVoiceAssist>(cmd)) {
            if (!mIgnoreVAEndCommands) {
                CRTLogDebug("Sending voice assist STOP command");

                // signal an immediate stop of uplink processing since the issuing of the end VA command chews up resources
                // stopping the uplink DSP saves us from having downlink underruns
                mShouldSkipUplinkDSP = true;
                esp_hf_client_stop_voice_recognition();
            } else {
                CRTLogWarn("Ignoring VA end command when not safe to issue");
            }
        } else if (std::holds_alternative<media::cmd::DumpTapPoints>(cmd)) {
            dumpECTapPoints();
        }
    }

    void startAudioClient()
    {
        if (!mAudioClient) {

            uint32_t const sampleRate = 16000;

            sause::Client::Config clientConf = {
                .name = "HFP",
                .renderCallbackStackSize = 3584,
                .srcNumTaps = 8
            };

            sause::Client::Callbacks callbacks = {
                .allocate = [this, sampleRate](sause::Error err, uint32_t serverSR, uint16_t serverBufferSize) {

                    assert(serverSR % sampleRate == 0);
                    mServerBufferSize = serverBufferSize;
                    uint16_t bufferSize = serverBufferSize / (serverSR / sampleRate);

                    auto svrInfo = sause::server::getServerInfo();

                    // ref to mic latency is the sum of output and input server latencies minus one server buffer. The ref is already
                    // delayed one buffer-worth because we are always reading the output ref from that last render cycle
                    // uint32_t refToMicDigitalLatencyServerFrames = svrInfo.outputRefLatencyFrames + svrInfo.inputLatencyFrames ;
                    // uint32_t refToMicDigitalLatencyClientFrames = refToMicDigitalLatencyServerFrames / (serverSR / sampleRate);

                    // estimate the number of frames of latency we have from the acoustic path, estimate speed of sound as 343 m/s
                    // uint32_t acousticPathLatencyClientFrames = mConfig.minSpeakerToMicDistance_cm * sampleRate / 34300.f;

                    // create our echo canceller
                    SpeexAEC::Config spxAECConf = {
                        .sampleRate = sampleRate,
                        .blockSize = bufferSize,
                        .filterLen = 768,   // this gives us a 32ms EC window, enough for the the main reverb tail in a small space like a car
                        .systemLatencySamples = 128, // TODO it _shouuld_ be (refToMicDigitalLatencyClientFrames + acousticPathLatencyClientFrames), but empirically it's too high with that (~285 frames) and EC performance is degraded
                        .postProcess = true,
                        .echoSuppressiondB = -60,
                        .echoSuppressionNearendActivedB = -60,
                        .noiseSuppressiondB = -40
                    };
                    mAEC = make_unique<SpeexAEC>(spxAECConf);

                    mRefDownsampler = make_unique<SampleRateConverter>(SampleRateConverter::Config({
                        .algo = SampleRateConverter::Algorithm::polyphaseSRC,
                        .numChannels = 1,
                        .inputSampleRate = serverSR,
                        .outputSampleRate = sampleRate,
                        .numTaps = 8,
                        .forceInternalRAMAllocation = true,
                        .padding_dB = -0.5f
                    }));

                    if (sause::server::getCodecDriver()) {
                        sause::server::getCodecDriver()->setADCSource(sause::server::CodecDriver::ADCSource::microphone, 24.f /* mic analog gain */);

                        if (mConfig.enableAGC) {
                            sause::server::getCodecDriver()->setParameter(sause::server::CodecDriver::Parameter::agcEnable, true);
                        }
                    }

                    mScratchBuffer = mAudioClient->getScratchBuffer().first;
                    assert(mAudioClient->getScratchBuffer().second >= bufferSize * sizeof(int16_t));

                    mDownlinkRef = mAudioClient->getMonoSystemOutputReference();

                    // we clear the uplink buffer on activation to avoid any race with an in-progress uplink HFP callback
                    // contending for consuming the contents if we were to do it in dealloc. We know that at the point here,
                    // HFP shouldn't be calling us back for uplink data - not until we begin telling it to from our RT callback
                    clearUplinkDataBuffer();
                    mRingBuffersValid = true;

                    if (mActivateCompletion) {
                        mActivateCompletion();
                        mActivateCompletion = nullptr;
                    }
                },
                .process = [this](float** inputs, float** outputs, uint16_t numSamples, sause::Timestamp const& ts) {
                    render(inputs, outputs, numSamples);
                },
                .deallocate = [this]() {
                    mRingBuffersValid = false;

                    mShouldSkipUplinkDSP = false;

                    dumpECTapPoints();

                    mAEC = nullptr;

                    esp_hf_client_disconnect_audio(mConnectedAG);

                    // we know our render method won't be called anymore, so it's safe for us to consume and drop the DL contents
                    clearDownlinkDataBuffer();

                    sause::server::getCodecDriver()->setParameter(sause::server::CodecDriver::Parameter::agcEnable, false);

                    if (mDeactivateCompletion) {
                        mDeactivateCompletion();
                        mDeactivateCompletion = nullptr;
                    }
                }
            };

            sause::Format fmt = {
                .numInChannels = 1,
                .numOutChannels = 1,
                .sampleRate = sampleRate,
                .outputType = sause::OutputType::foreground
            };

            mAudioClient = make_unique<sause::Client>(clientConf, callbacks, fmt);
        }
    }

    void dumpECTapPoints()
    {
        if (mECHAB) {
            auto hfpNVSStore = PersistentStore("hfp");

            uint8_t fileNum = 1;
            auto fileNumPair = hfpNVSStore.get<uint8_t>("capFileCnt");
            if (fileNumPair.first == ESP_OK) {
                fileNum = fileNumPair.second;
            }
            string fname = emio::format("/sd0/HFP_{}.wav", fileNum);
            mShouldSkipUplinkDSP = true;
            CRTLogInfo("Dumping historical audio buffer to {}", fname);
            mECHAB->dump(fname);
            CRTLogInfo("Finished dumping historical audio buffer");
            hfpNVSStore.set<uint8_t>("capFileCnt", fileNum + 1);
            mShouldSkipUplinkDSP = false;
        }
    }

    void stopAudioClient()
    {
        mAudioClient = nullptr;
    }

    void clearDownlinkDataBuffer()
    {
        while (1) {
            size_t bytesRead = 0;
            void* item = xRingbufferReceiveUpTo(mHFPRxDataBuffer, &bytesRead, 0, std::numeric_limits<size_t>::max());
            if (item) {
                vRingbufferReturnItem(mHFPRxDataBuffer, item);
            } else {
                break;
            }
        }
    }

    void clearUplinkDataBuffer()
    {
        while (1) {
            size_t bytesRead = 0;
            void* item = xRingbufferReceiveUpTo(mHFPTxDataBuffer, &bytesRead, 0, std::numeric_limits<size_t>::max());
            if (item) {
                vRingbufferReturnItem(mHFPTxDataBuffer, item);
            } else {
                break;
            }
        }
    }

    static size_t getBytesAvailable(RingbufHandle_t ringBuffer)
    {
        return xRingbufferGetMaxItemSize(ringBuffer) - xRingbufferGetCurFreeSize(ringBuffer);
    }

    // called when downlink PCM audio is available for playback
    static void sDownlinkDataCallback(const uint8_t *inBuffer, uint32_t numBytes)
    {
        if (sHFPApp->mRingBuffersValid) {
            if (xRingbufferSend(sHFPApp->mHFPRxDataBuffer, (void *)inBuffer, numBytes, 0) != pdTRUE) {
                CRTLogWarn("Downlink buffer full!");
            }
        }
    }

    // called to ask us to fill a buffer with uplink audio from our mic
    static uint32_t sUplinkDataCallback(uint8_t *outBuffer, uint32_t numBytes)
    {
        if (!sHFPApp->mRingBuffersValid) {
            std::fill(outBuffer, outBuffer + numBytes, 0);
            return 0;
        }

        size_t bytesLeftToRead = numBytes;
        size_t bytesAvail = getBytesAvailable(sHFPApp->mHFPTxDataBuffer);
        size_t totalBytesRead = 0;

        while (bytesLeftToRead && bytesAvail >= bytesLeftToRead) {
            
            size_t numToTry = std::min(bytesLeftToRead, bytesAvail);

            size_t bytesRead = 0;
            uint8_t* pMicData = (uint8_t*)xRingbufferReceiveUpTo(sHFPApp->mHFPTxDataBuffer, &bytesRead, 0, numToTry);

            // copy into the provided buffer
            std::copy(pMicData, pMicData + bytesRead, outBuffer + totalBytesRead);

            bytesLeftToRead -= bytesRead;
            bytesAvail -= bytesRead;
            totalBytesRead += bytesRead;

            vRingbufferReturnItem(sHFPApp->mHFPTxDataBuffer, (void*)pMicData);
        }
        return totalBytesRead;
    }

#pragma GCC push_options
#pragma GCC optimize("Ofast")

    void render(float** inputs, float** outputs, uint16_t numFrames)
    {
        uint16_t const bytesPerFrame = 2;

        if (!mRingBuffersValid) {
            std::fill(outputs[0], outputs[0] + numFrames, 0);
            return;
        }

        // total frames avail is the number of bytes in the ring buffer over bytes per frame
        uint16_t bytesAvail = getBytesAvailable(mHFPRxDataBuffer);
        uint16_t framesAvail = bytesAvail / bytesPerFrame;

        bool renderedDownlink = false;

        if (framesAvail >= numFrames) {

            if (!mRunning) {
                mRunning = true;
                // CRLogDebug(LOGTAG, "Transitioned to RUNNING");
            }

            renderedDownlink = true;
            uint16_t framesLeft = numFrames;

            float* pOut[1];
            pOut[0] = outputs[0];
            while (framesLeft) {

                // read the interleaved stream for this frame from the buffer
                size_t bytesRead = 0;
                int16_t* pDownlinkPCM = (int16_t*)xRingbufferReceiveUpTo(mHFPRxDataBuffer, &bytesRead, 0, framesLeft * bytesPerFrame);
                assert(pDownlinkPCM);

                uint16_t framesRead = bytesRead / bytesPerFrame;
                assert(framesRead);

                sause::util::convertILNativeToDLFloat(pDownlinkPCM, pOut, 1, framesRead, sause::kInt16ToFloatScalar);

                // increment counters and pointers
                framesLeft -= framesRead;
                pOut[0] += framesRead;

                // indicate we're done with the buffer
                vRingbufferReturnItem(mHFPRxDataBuffer, (void*)pDownlinkPCM);
            }
        } else {

            if (mRunning) {
                mRunning = false;
                // CRLogDebug(LOGTAG, "Transitioned to BUFFERING");
            }
            std::fill(outputs[0], outputs[0] + numFrames, 0);
        }

        // our scratch buffer has plenty for this, esp since we are operating at 1/3 its sample rate
        int16_t* pIntRef = (int16_t*)mScratchBuffer;
        int16_t* pIntMic = (int16_t*)mScratchBuffer + numFrames;
        int16_t* pIntECOut = (int16_t*)mScratchBuffer + 2 * numFrames;

        if (renderedDownlink) {

            if (mAEC && !mShouldSkipUplinkDSP) {

                // get the previous system output mono ref from the audio server for our reference. This ensures we include
                // all system DSP that would be present in the speakers. Process through our downsampler SRC to go from 
                // server sample rate to our rate
                float const* dsIn[1] = { mDownlinkRef };

                // use the scratch buffer starting at the mic location for SRC output so we keep pIntRef free for the float->int conv. next
                float* dsOut[1] = { (float*)pIntMic };
                mRefDownsampler->process(dsIn, mServerBufferSize, dsOut, numFrames);

                // convert ref to int16
                sause::util::convertDLFloatToILNative(dsOut, pIntRef, 1, numFrames, sause::kFloatToInt16Scalar);

                // convert mic to int16
                float const* pMic[1] = {inputs[0]};
                sause::util::convertDLFloatToILNative(pMic, pIntMic, 1, numFrames, sause::kFloatToInt16Scalar);

                // run the echo canceller and other voice DSP
                mAEC->echoCancel(pIntRef, pIntMic, pIntECOut, numFrames);

                // write to our historical audio buffer if it's enabled
                if (mECHAB) {
                    int16_t const* pIns[3];
                    pIns[0] = pIntRef;
                    pIns[1] = pIntMic;
                    pIns[2] = pIntECOut;
                    mECHAB->write((int16_t const* const*)pIns, numFrames);
                }
            } else {
                float const* pMic[1] = {inputs[0]};
                sause::util::convertDLFloatToILNative(pMic, pIntECOut, 1, numFrames, sause::kFloatToInt16Scalar);
            }
        } else {
            std::fill(pIntECOut, pIntECOut + numFrames, 0);
        }

        // write the processed capture data to the ring buffer to be sent to the phone
        if (pdFALSE == xRingbufferSend(mHFPTxDataBuffer, (void *)pIntECOut, numFrames * bytesPerFrame, 0)) {
            // CRLogWarn(LOGTAG, "Uplink intermed queue full");
        }

        esp_hf_client_outgoing_data_ready();
    }

#pragma GCC pop_options

    float getdBVol(uint8_t vol0to15)
    {
        int dBVol15 = 0;
        int dBVol0 = mConfig.dBLevelAtVol0;
        return (float)dBVol0 + ((float)(dBVol15 - dBVol0) * (float)(vol0to15) / 15.f);
    }

    State getState()
    {
        return mState;
    }

    void informGAPEvent(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
    {
        if (event == ESP_BT_GAP_MODE_CHG_EVT && param->mode_chg.mode == ESP_BT_PM_MD_ACTIVE) {
            CRTLogDebug("VA end commands valid again");
            mIgnoreVAEndCommands = false;
        }
    }

private:

    Config mConfig;
    es::media::StateChangedCallback mStateChangeCB;
    State mState;

    std::unique_ptr<sause::Client> mAudioClient = nullptr;
    TaskHandle_t mBTEventTask;
    QueueHandle_t mEventQueue;
    esp_bd_addr_t mConnectedAG;

    RingbufHandle_t mHFPRxDataBuffer;
    RingbufHandle_t mHFPTxDataBuffer;
    bool mRingBuffersValid = false;
    bool mRunning = false;
    bool mNextAudioSetupIsVoiceAssist = false;
    uint8_t* mScratchBuffer = nullptr;

    unique_ptr<HistoricalAudioBuffer<int16_t>> mECHAB;

    SpeexEchoState* mECState;
    SpeexPreprocessState* mSPXProcessState;

    unique_ptr<SpeexAEC> mAEC;
    unique_ptr<SampleRateConverter> mRefDownsampler;

    function<void(void)> mActivateCompletion = nullptr;
    function<void(void)> mDeactivateCompletion = nullptr;
    bool mShouldSkipUplinkDSP = false;
    bool mIgnoreVAEndCommands = false;
    BTHFPState mBTHFPState;
    unique_ptr<Timer> mPostVAWaitTimer = nullptr;
    uint16_t mServerBufferSize = 0;
    float const* mDownlinkRef = nullptr;
};

void start(Config const& conf)
{
    if (!sHFPApp) {
        sHFPApp = make_unique<HFPApp>(conf);
    }
}

void execute(media::Command const& cmd)
{
    if (sHFPApp) {
        sHFPApp->execute(cmd);
    }
}

media::Endpoint getMediaEndpoint()
{
    assert(sHFPApp);
    return sHFPApp->getMediaEndpoint();
}

State getState()
{
    assert(sHFPApp);
    return sHFPApp->getState();
}


void informGAPEvent(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    if (sHFPApp) {
        sHFPApp->informGAPEvent(event, param);
    }
}

}   // namespace hfp
}   // namespace es

#endif // CONFIG_BT_HFP_ENABLE