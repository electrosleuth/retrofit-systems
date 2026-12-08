//
//  Server.cpp
//
//  Created by Jay Coggin on 5/9/22.
//  SPDX-FileCopyrightText: 2021 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

// platform includes
#include "driver/i2s_std.h"
#include "esp_timer.h"

// local includes
#include "Sause.h"
#include "Server.h"
#include "Client.h"
#include "GainSmoother.h"
#include "PrivTypes.h"
#include "SSLog.h"
#include "ESP32Allocators.h"

// stl/libc
#include <math.h>
#include <vector>
#include <memory>

namespace sause {
namespace server {

using namespace std;

#define SVRLOGTAG "SAUSVR"

// set true to enable NaN check at various points in the server render call
#define SAUSE_NANS_CHECK    1

class TimingMetrics
{
public:
    struct Config {
        uint32_t renderPeriod_us;
        uint16_t averagePeriod;
    };

    TimingMetrics(Config conf)
        : mConfig(conf)
    {

    }

    void markServerRenderStart()
    {
        mServerRenderStart = esp_timer_get_time();
    }

    bool markServerRenderEnd()
    {
        auto now = esp_timer_get_time();
        int64_t thisRenderTime = now - mServerRenderStart;
        if (thisRenderTime > mMaxRenderTime) {
            mMaxRenderTime = thisRenderTime;
        }
        if (thisRenderTime < mMinRenderTime) {
            mMinRenderTime = thisRenderTime;
        }

        mServerRenderSum += thisRenderTime;
        if (++mServerRenderCnt == mConfig.averagePeriod) {
            mServerRenderDutyPct = (float)(mServerRenderSum / mConfig.averagePeriod) / (float)mConfig.renderPeriod_us;
            mMaxRenderDutyPct = (float)mMaxRenderTime / (float)mConfig.renderPeriod_us;
            mMinRenderDutyPct = (float)mMinRenderTime / (float)mConfig.renderPeriod_us;
            mServerRenderSum = 0;
            mServerRenderCnt = 0;
            mMaxRenderTime = 0;
            mMinRenderTime = INT64_MAX;
            return true;
        }
        return false;
    }

    float getAverageCPULoad()
    {
        return mServerRenderDutyPct;
    }

    float getMaxCPULoad()
    {
        return mMaxRenderDutyPct;
    }
    float getMinCPULoad()
    {
        return mMinRenderDutyPct;
    }

private:
    Config const mConfig;
    int64_t mServerRenderStart = 0;
    int64_t mServerRenderSum = 0;
    float mServerRenderDutyPct = 0.f;
    uint32_t mServerRenderCnt = 0;
    int64_t mMaxRenderTime = 0;
    float mMaxRenderDutyPct = 0.f;
    int64_t mMinRenderTime = 0;
    float mMinRenderDutyPct = 0.f;
};

class Server
{
public:

    struct IRQEvent {
        enum class Type : uint8_t {
            recvComplete,
            sendComplete,
            recvOverrun,
            sendUnderrun,
        };
        Type type;
        i2s_chan_handle_t handle;
    };

    Server(Config const& conf, Format const& fmt, CodecDriver* codecDriver) :
        mConfig(conf),
        mFormat(fmt),
        mCodecDriver(codecDriver),
        mTimingMetrics(TimingMetrics::Config({
            .renderPeriod_us = (uint32_t)((float)1e6 * ((float)mFormat.bufferSize / (float)mFormat.sampleRate)),
            .averagePeriod = 100,
        }))
    {
        mNumDriverInputs = mFormat.numInChannels;
        mNumDriverOutputs = mFormat.numOutChannels;

        for (int i = 0; i < kMaxNumClients; i++) {
            mClientCtxs.emplace_back(fmt.sampleRate);
        }
    }

    QueueHandle_t getMessageQueue()         { return mMessageQueue; }
    QueueHandle_t getRealtimeQueue()        { return mMainToRTQueue; }

    ServerInfo getServerInfo()
    {
        ServerInfo svrInfo = {
            .codecId = "TODO",
            .sampleRate = mFormat.sampleRate,
            .bufferSize = mFormat.bufferSize,
            .bitDepth = mFormat.bitDepth,
            .inputLatencyFrames = mFormat.bufferSize,    // regardless of number of DMA buffers, we always _capture_ with only 1 buffer of latency
            .outputLatencyFrames = 0,
            .outputRefLatencyFrames = 0
        };
        // get the output plugin latency if we have one
        uint32_t outputPluginLatencyFrames = mOutputPlugin ? mOutputPlugin->getLatencyFrames() : 0;

        // if we're double-buffered, we have 1 buffer of output latency, etc.
        uint32_t dmaBufferingLatencyFrames = ( (kNumDMABuffers - 1) * mFormat.bufferSize);

        // output presentation latency that a client producing audio would experience
        svrInfo.outputLatencyFrames = outputPluginLatencyFrames + dmaBufferingLatencyFrames;

        // output presentation latency of the mono system output reference available to clients
        // NOTE: We're assuming here that the output ref is generated after any output plugin processing, so it doesn't incur
        // the output plugin latency. Instead, it's just the DMA buffering latency - one buffer size since it's available one
        // render cycle _after_ it was sent to the driver
        // TODO should add another function to plugins to separately report their reference's latency
        svrInfo.outputRefLatencyFrames = dmaBufferingLatencyFrames - mFormat.bufferSize;

        return svrInfo;
    }

    gpio_num_t getClientProfilingGPIO()     { return mConfig.clientProfile; }
    CodecDriver* getCodecDriver()           { return mCodecDriver; }
    OutputPlugin* getOutputPlugin()         { return mOutputPlugin; }

    void registerOutputPlugin(OutputPlugin* plugin)
    {
        mOutputPlugin = plugin;
        if (mOutputPlugin) {
            mNumDriverOutputs = mOutputPlugin->getNumOutChannels();
        }
    }

    void start()
    {
        uint8_t bitsPerSample = byteWidthForDepth(mFormat.bitDepth) * 8;
        SSLogInfo(SVRLOGTAG, "Starting sause audio server with HW format: {}-in {}-out {}Hz {}-bit {} frame period",
            mNumDriverInputs, mNumDriverOutputs, mFormat.sampleRate, bitsPerSample, mFormat.bufferSize);

        if (mNumDriverInputs != mFormat.numInChannels || mNumDriverOutputs != mFormat.numOutChannels) {
            SSLogInfo(SVRLOGTAG, "Client channel presentation: {}-in {}-out", mFormat.numInChannels, mFormat.numOutChannels);
        }
        
        // create our incoming message queue and start a task to service it
        mMessageQueue = xQueueCreate(20, sizeof(msg::ToServer));
        mMainToRTQueue = xQueueCreate(10, sizeof(msg::ToServer));

        xTaskCreatePinnedToCore([](void* arg) {
            ((Server*)arg)->runMessageTask();
        }, "SauseMsg", 4096, this, configMAX_PRIORITIES - 3, &mMessageServicingTask, 0);

        if (mConfig.serverProfile != GPIO_NUM_NC) {
            ESP_ERROR_CHECK(gpio_set_level(mConfig.serverProfile, 0));
            gpio_config_t debugConf = {};
            debugConf.mode = GPIO_MODE_OUTPUT;
            debugConf.pin_bit_mask = 1ULL << mConfig.serverProfile;
            ESP_ERROR_CHECK(gpio_config(&debugConf));
        }

        if (mConfig.clientProfile != GPIO_NUM_NC) {
            ESP_ERROR_CHECK(gpio_set_level(mConfig.clientProfile, 0));
            gpio_config_t debugConf = {};
            debugConf.mode = GPIO_MODE_OUTPUT;
            debugConf.pin_bit_mask = 1ULL << mConfig.clientProfile;
            ESP_ERROR_CHECK(gpio_config(&debugConf));
        }

        Format lowerFmt = mFormat;
        lowerFmt.numInChannels = mNumDriverInputs;
        lowerFmt.numOutChannels = mNumDriverOutputs;

        allocateBuffers(lowerFmt);

        LevelDetector::Config lvlConf = {
            .algorithm = LevelDetector::Algorithm::rms,
            .numChannels = mFormat.numInChannels,
            .attackTC = 0.1,
            .releaseTC = 0.9999,
            .scratchBuffer = mScratchBufferStorage.data()
        };

        // create our input and/or output signal level monitor if enabled
        if (mConfig.enableInputLevelMetering) {
            lvlConf.numChannels = mFormat.numInChannels;
            mInputLvlDetector = intram_make_unique<LevelDetector>(lvlConf);
        }
        if (mConfig.enableOutputLevelMetering) {
            lvlConf.numChannels = mFormat.numOutChannels;
            mOutputLvlDetector = intram_make_unique<LevelDetector>(lvlConf);
        }

        // check if the codec driver supports a digital volume control, and if not, create our gain smoother object to apply it ourselves
        if (mCodecDriver && mCodecDriver->supportsDigitalVolumeControl()) {
            mOutputVolSmoother = nullptr;
        } else {
            mOutputVolSmoother = intram_make_unique<GainSmoother>(mFormat.sampleRate, 250.f, 0.f);
            SSLogInfo(SVRLOGTAG, "Using software volume control");
        }

        startHWForFormat(lowerFmt);

        // fill out everything we already know now for our shared context
        mSharedClientRenderCtx.completionNotifyTask = mRenderTask;
        mSharedClientRenderCtx.numFrames = mFormat.bufferSize;
        mSharedClientRenderCtx.scratchBuffer = (uint8_t*)mScratchBufferStorage.data();
        mSharedClientRenderCtx.scratchBufferSize = mScratchBufferStorage.size();
        mSharedClientRenderCtx.prevOutputRefBuffer = mOutputRefBuffer.data();
    }

    void stop()
    {
        SSLogInfo(SVRLOGTAG, "Stopping server...");

        mStopTriggered = true;

        while (!mStopAcked) {
            vTaskDelay(20 / portTICK_PERIOD_MS);
        }

        stopI2S();
        SSLogInfo(SVRLOGTAG, "Server stopped");
    }

    float getOutputSignalLevel(uint16_t channel)
    {
        return mOutputLvlDetector ? mOutputLvlDetector->getLeveldB(channel) : -120.f;
    }

    float getInputSignalLevel(uint16_t channel)
    {
        return mInputLvlDetector ? mInputLvlDetector->getLeveldB(channel) : -120.f;
    }

    Error setOutputVolume(float voldB)
    {
        msg::ToServer msg;
        msg.type = msg::ToServer::Type::volumeChangeRequest;
        msg.volumeChange.volumedB = voldB;

        // send to the message task to handle
        xQueueSend(mMessageQueue, &msg, 0);

        return Error::none;
    }

    Error setOutputMute(bool mute)
    {
        msg::ToServer msg;
        msg.type = msg::ToServer::Type::muteChangeRequest;
        msg.mute.mute = mute;

        // send to the message task to handle
        xQueueSend(mMessageQueue, &msg, 0);

        return Error::none;
    }

private:

    void allocateBuffers(Format const& lowerFormat)
    {
        uint16_t inputBufChannels = std::max(mFormat.numInChannels, lowerFormat.numInChannels);
        uint16_t outputBufChannels = std::max(mFormat.numOutChannels, lowerFormat.numOutChannels);
        uint16_t maxIOChannels = std::max(inputBufChannels, outputBufChannels);

        // we need both to be large enough to hold the largest number of channels since these are repurposed for scratch
        mInputBufferStorage.resize(maxIOChannels * mFormat.bufferSize);
        mOutputBufferStorage.resize(maxIOChannels * mFormat.bufferSize);
        
        mInputBufferPtrs.resize(inputBufChannels);
        for (uint8_t i = 0; i < inputBufChannels; i++) {
            mInputBufferPtrs[i] = mInputBufferStorage.data() + (i * mFormat.bufferSize);
        }

        mOutputBufferPtrs.resize(outputBufChannels);
        for (uint8_t i = 0; i < outputBufChannels; i++) {
            mOutputBufferPtrs[i] = mOutputBufferStorage.data() + (i * mFormat.bufferSize);
        }

        mOutputTmpBuffers = intram_vector<intram_vector<float>>(mFormat.numOutChannels, intram_vector<float>(mFormat.bufferSize));

        mOutputTmpBufferPtrs.resize(mFormat.numOutChannels);
        for (uint8_t i = 0; i < mFormat.numOutChannels; i++) {
            mOutputTmpBufferPtrs[i] = mOutputTmpBuffers[i].data();
        }

        mClientInBufferPtrs.resize(mFormat.numInChannels);
        mClientOutBufferPtrs.resize(mFormat.numOutChannels);

        uint8_t bytesPerSample = byteWidthForDepth(mFormat.bitDepth);

        mScratchBufferStorage.resize(2 * maxIOChannels * mFormat.bufferSize);

        if (mOutputPlugin) {
            mOutputPlugin->setScratchBuffer(mScratchBufferStorage.data(), mScratchBufferStorage.size());
        }

        // limit the rw buffer to 2 channels, since if we have more, they'll be on different periphs and we don't R/W them together
        uint32_t rwBufferNumChannels = std::min(uint16_t(2), maxIOChannels);
        mDriverRWByteSize = rwBufferNumChannels * mFormat.bufferSize * bytesPerSample;
        assert(mOutputBufferStorage.size() * sizeof(float) >= mDriverRWByteSize);

        // allocate our buffer to store our mono output reference for anything that wants it for a reference, like an echo canceller
        mOutputRefBuffer.resize(mFormat.bufferSize);
    }

    int startHWForFormat(Format const& fmt)
    {
        if (mCodecDriver) mCodecDriver->configure(fmt);

        configureI2S(fmt);
        createRenderTask();

        startI2S();

        if (mCodecDriver) mCodecDriver->start();
        // mCodecDriver.setVolumedB(0, 0);

        return 0;
    }

    static bool IRAM_ATTR s_irq_on_recv(i2s_chan_handle_t handle, i2s_event_data_t *, void *user_ctx)
    {
        IRQEvent irqEvt = {
            .type = IRQEvent::Type::recvComplete,
            .handle = handle
        };
        xQueueSendFromISR(((Server*)user_ctx)->mIRQEventQueue, &irqEvt, nullptr);
        return false;
    }
    static bool IRAM_ATTR s_irq_on_recv_ovf(i2s_chan_handle_t handle, i2s_event_data_t *event, void *user_ctx)
    {
        IRQEvent irqEvt = {
            .type = IRQEvent::Type::recvOverrun,
            .handle = handle
        };
        xQueueSendFromISR(((Server*)user_ctx)->mIRQEventQueue, &irqEvt, nullptr);
        return false;
    }
    static bool IRAM_ATTR s_irq_on_send(i2s_chan_handle_t handle, i2s_event_data_t *event, void *user_ctx)
    {
        IRQEvent irqEvt = {
            .type = IRQEvent::Type::sendComplete,
            .handle = handle
        };
        xQueueSendFromISR(((Server*)user_ctx)->mIRQEventQueue, &irqEvt, nullptr);
        return false;
    }
    static bool IRAM_ATTR s_irq_on_send_ovf(i2s_chan_handle_t handle, i2s_event_data_t *event, void *user_ctx)
    {
        IRQEvent irqEvt = {
            .type = IRQEvent::Type::sendUnderrun,
            .handle = handle
        };
        xQueueSendFromISR(((Server*)user_ctx)->mIRQEventQueue, &irqEvt, nullptr);
        return false;
    }

    void configureI2S(Format const& fmt)
    {
        assert(fmt.numInChannels <= 4);
        assert(fmt.numOutChannels <= 4);

        // uint8_t bitsPerSample = byteWidthForDepth(fmt.bitDepth) * 8;
        bool useLinkedPeriphs = fmt.numInChannels > 2 || fmt.numOutChannels > 2;

        i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);

        // double-buffered
        chan_cfg.dma_desc_num = kNumDMABuffers;

        // set number of frames per DMA buffer
        chan_cfg.dma_frame_num = fmt.bufferSize;

        // allocate channel(s)
        ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, fmt.numOutChannels ? &mI2STx0Handle : nullptr, fmt.numInChannels ? &mI2SRx0Handle : nullptr));

        i2s_data_bit_width_t dataWidth = I2S_DATA_BIT_WIDTH_16BIT;
        switch (fmt.bitDepth) {
            case BitDepth::_16bit:
                dataWidth = I2S_DATA_BIT_WIDTH_16BIT;
                break;
            case BitDepth::_24bit:
                dataWidth = I2S_DATA_BIT_WIDTH_24BIT;
                break;
            case BitDepth::_32bit:
                dataWidth = I2S_DATA_BIT_WIDTH_32BIT;
                break;
            default:
                assert(0);
        }

        i2s_std_config_t std_cfg = {
            .clk_cfg  = {
                .sample_rate_hz = fmt.sampleRate,
                .clk_src = I2S_CLK_SRC_DEFAULT,
                .mclk_multiple = (i2s_mclk_multiple_t)mConfig.mclkMultiple,
            },
            .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(dataWidth, I2S_SLOT_MODE_STEREO), // TODO verify PHILLIPS here
            .gpio_cfg = {
                .mclk = mConfig.mclk,
                .bclk = mConfig.bclk,
                .ws   = mConfig.lrclk,
                .dout = mConfig.dout1,
                .din  = mConfig.din1,
                .invert_flags = {
                    .mclk_inv = false,
                    .bclk_inv = false,
                    .ws_inv   = false,
                },
                .link_ports = useLinkedPeriphs,
            },
        };

        /* Initialize the channels */
        if (fmt.numOutChannels) {
            ESP_ERROR_CHECK(i2s_channel_init_std_mode(mI2STx0Handle, &std_cfg));
        }
        if (fmt.numInChannels) {
            ESP_ERROR_CHECK(i2s_channel_init_std_mode(mI2SRx0Handle, &std_cfg));
        }

        mIRQEventQueue = xQueueCreate(10, sizeof(IRQEvent));

        // register event callbacks
        i2s_event_callbacks_t callbacks = {
            .on_recv = s_irq_on_recv,
            .on_recv_q_ovf = s_irq_on_recv_ovf,
            .on_sent = s_irq_on_send,
            .on_send_q_ovf = s_irq_on_send_ovf,
        };
        if (fmt.numOutChannels) {
            ESP_ERROR_CHECK(i2s_channel_register_event_callback(mI2STx0Handle, &callbacks, this));
        }
        if (fmt.numInChannels) {
            ESP_ERROR_CHECK(i2s_channel_register_event_callback(mI2SRx0Handle, &callbacks, this));
        }

        if (useLinkedPeriphs) {

            chan_cfg.id = I2S_NUM_1;
            chan_cfg.role = I2S_ROLE_SLAVE;

            // allocate channel(s)
            ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, fmt.numOutChannels > 2 ? &mI2STx1Handle : nullptr, fmt.numInChannels > 2 ? &mI2SRx1Handle : nullptr));

            // adjust data pins
            std_cfg.gpio_cfg.dout = fmt.numOutChannels > 2 ? mConfig.dout2 : GPIO_NUM_NC;
            std_cfg.gpio_cfg.din = fmt.numInChannels > 2 ? mConfig.din2 : GPIO_NUM_NC;
            std_cfg.gpio_cfg.mclk = GPIO_NUM_NC;

            if (fmt.numOutChannels > 2) {
                ESP_ERROR_CHECK(i2s_channel_init_std_mode(mI2STx1Handle, &std_cfg));
                callbacks.on_sent = nullptr;
                ESP_ERROR_CHECK(i2s_channel_register_event_callback(mI2STx1Handle, &callbacks, this));
            }
            if (fmt.numInChannels > 2) {
                ESP_ERROR_CHECK(i2s_channel_init_std_mode(mI2SRx1Handle, &std_cfg));
                callbacks.on_recv = nullptr;
                ESP_ERROR_CHECK(i2s_channel_register_event_callback(mI2SRx1Handle, &callbacks, this));
            }
        }
    }

    void createRenderTask()
    {
        // create our i2s DMA driver task initially with a low priority to ensure we get a handle to the render task before allowing it to preempt us
        xTaskCreatePinnedToCore([](void* arg) {
            ((Server*)arg)->runAudioIOTask();
        }, "SauseRT", 5120, this, tskIDLE_PRIORITY, &mRenderTask, 1);

        // real priority is max on the system, this probably causes a momentary preemption to start and arm the task handler
        vTaskPrioritySet(mRenderTask, configMAX_PRIORITIES - 1);
    }

    void startI2S()
    {
        mRxComplete = 0;
        mTxComplete = 0;

        if (mFormat.numOutChannels > 2) {
            ESP_ERROR_CHECK(i2s_channel_enable(mI2STx1Handle));
        }
        if (mFormat.numInChannels > 2) {
            ESP_ERROR_CHECK(i2s_channel_enable(mI2SRx1Handle));
        }

        // start the peripheral(s)
        if (mFormat.numOutChannels) {
            ESP_ERROR_CHECK(i2s_channel_enable(mI2STx0Handle));
        }
        if (mFormat.numInChannels) {
            ESP_ERROR_CHECK(i2s_channel_enable(mI2SRx0Handle));
        }
    }

    void stopI2S()
    {
        if (mFormat.numOutChannels > 2) {
            i2s_channel_disable(mI2STx1Handle);
        }
        if (mFormat.numInChannels > 2) {
            i2s_channel_disable(mI2SRx1Handle);
        }
        if (mFormat.numOutChannels) {
            i2s_channel_disable(mI2STx0Handle);
        }
        if (mFormat.numInChannels) {
            i2s_channel_disable(mI2SRx0Handle);
        }
    }

    void restartI2S()
    {
        stopI2S();
        startI2S();
    }

    void runAudioIOTask()
    {
        IRQEvent irqEvt;
        for (;;) {
            assert(mIRQEventQueue);

            if (xQueueReceive(mIRQEventQueue, &irqEvt, portMAX_DELAY)) {
                if (irqEvt.type == IRQEvent::Type::sendComplete) {
                    mTxComplete++;
                    if ((mTxComplete && mRxComplete) || mNumDriverInputs == 0) {
                        renderBlock();
                        mTxComplete = 0;
                        mRxComplete = 0;
                    }
                } else if (irqEvt.type == IRQEvent::Type::recvComplete) {
                    mRxComplete++;
                    if ((mTxComplete && mRxComplete) || mNumDriverInputs == 0) {
                        renderBlock();
                        mTxComplete = 0;
                        mRxComplete = 0;
                    }
                } else if (irqEvt.type == IRQEvent::Type::sendUnderrun) {
                    reportXRun(msg::ToServer::XRunReport::Type::dmaTxUnderrun);

                    mTxComplete++;
                    if ((mTxComplete && mRxComplete) || mNumDriverInputs == 0) {
                        renderBlock();
                        mTxComplete = 0;
                        mRxComplete = 0;
                    }
                } else if (irqEvt.type == IRQEvent::Type::recvOverrun) {
                    reportXRun(msg::ToServer::XRunReport::Type::dmaRxOverrun);

                    mRxComplete++;
                    if ((mTxComplete && mRxComplete) || mNumDriverInputs == 0) {
                        renderBlock();
                        mTxComplete = 0;
                        mRxComplete = 0;
                    }
                }
            }
        }
    }

    void runMessageTask()
    {
        msg::ToServer msg;
        for (;;) {
            if (pdTRUE == xQueueReceive(mMessageQueue, &msg, (TickType_t)portMAX_DELAY)) {
                switch (msg.type) {
                    case msg::ToServer::Type::volumeChangeRequest:
                        handleVolumeChangeRequest(msg.volumeChange.volumedB);
                        break;
                    case msg::ToServer::Type::xrunReport:
                        handleXRunReport(msg.xrun);
                        break;
                    case msg::ToServer::Type::muteChangeRequest:
                        if (mCodecDriver) {
                            mCodecDriver->setMute(msg.mute.mute);
                        }
                        break;
                    default: break;
                }
            }
        }
    }

    void handleXRunReport(msg::ToServer::XRunReport const& msg)
    {
        using Type = msg::ToServer::XRunReport::Type;
        switch (msg.type) {
            case Type::dmaRxOverrun:
                SSLogWarn(SVRLOGTAG, "DMA Rx overrun!");
                break;
            case Type::dmaTxUnderrun:
                SSLogWarn(SVRLOGTAG, "DMA Tx underrun!");
                break;
            case Type::clientMissedDeadline:
                SSLogWarn(SVRLOGTAG, "Client session {} missed deadline", msg.sessionId);
                break;
            default:
                break;
        }
    }

    void reportXRun(msg::ToServer::XRunReport::Type type, uint32_t sessionId = 0)
    {
        msg::ToServer msg;
        msg.type = msg::ToServer::Type::xrunReport;
        msg.xrun.type = type;
        msg.xrun.sessionId = sessionId;

        // send to the message thread to log
        xQueueSend(mMessageQueue, &msg, 0);
    }

    void handleVolumeChangeRequest(float newVoldB)
    {
        if (mCodecDriver && mCodecDriver->supportsDigitalVolumeControl()) {
            mCodecDriver->setDigitalOutputVoldB(newVoldB);
        } else if (mOutputVolSmoother) {
            mOutputVolSmoother->setTargetdB(newVoldB);
        } else {
            assert(0);
        }
    }

    void readFromDriver(i2s_chan_handle_t handle, uint8_t* buffer, uint32_t size, uint8_t numChannels, float** outData)
    {
        // read from the driver
        size_t bytes_read = 0;
        esp_err_t err = i2s_channel_read(handle, buffer, size, &bytes_read, 0);

        // if a read fails, we likely just experienced a DMA overrun
        if (err != ESP_OK) {
            // if we had an error on the read, fill the OUTPUT buffer with 0's (not the input, that was a doozy...)
            if (outData) {
                for (uint8_t i = 0; i < numChannels; i++) {
                    std::fill(outData[i], outData[i] + mFormat.bufferSize, 0.f);
                }
            }
            return;
        }

        if (bytes_read != size)
            SSLogError(SVRLOGTAG, "I2S Read {}", bytes_read);

        if (outData) {
            if (mFormat.bitDepth == BitDepth::_16bit) {
                util::convertILNativeToDLFloat((int16_t*)buffer, outData, numChannels, mFormat.bufferSize, kInt16ToFloatScalar, false);
            } else if (mFormat.bitDepth == BitDepth::_24bit) {
                util::convertILNativeToDLFloat((int32_t*)buffer, outData, numChannels, mFormat.bufferSize, kInt24ToFloatScalar, false);
            } else if (mFormat.bitDepth == BitDepth::_32bit) {
                util::convertILNativeToDLFloat((int32_t*)buffer, outData, numChannels, mFormat.bufferSize, kInt32ToFloatScalar, false);
            }
        }
    }

    void writeToDriver(i2s_chan_handle_t handle, uint8_t* buffer, uint32_t size, uint8_t numChannels, float** inData)
    {
        // re-interleave output and convert back to native
        if (inData) {
            switch (mFormat.bitDepth) {
                case BitDepth::_16bit:
                    util::convertDLFloatToILNative(inData, (int16_t*)buffer, numChannels, mFormat.bufferSize, kFloatToInt16Scalar, false);
                    break;
                case BitDepth::_24bit:
                    util::convertDLFloatToILNative(inData, (int32_t*)buffer, numChannels, mFormat.bufferSize, kFloatToInt24Scalar, false);
                    break;
                case BitDepth::_32bit:
                    util::convertDLFloatToILNative(inData, (int32_t*)buffer, numChannels, mFormat.bufferSize, kFloatToInt32Scalar, false);
                    break;
                default:
                    break;
            }

        } else {
            std::fill(buffer, buffer + size, 0);
        }

        size_t bytes_written = 0;

        esp_err_t err = i2s_channel_write(handle, buffer, size, &bytes_written, 0);

        // if we get an error, we probably just experienced a DMA underrun, just bail and we'll pick up next time
        if (err != ESP_OK) {
            return;
        }
        if (bytes_written != size)
            SSLogError(SVRLOGTAG, "I2S wrote {}", bytes_written);
    }

    uint8_t allocateClientIndex()
    {
        for (uint16_t i = 0; i < kMaxNumClients; i++) {
            if ((mAllocatedTaskValueBits & (1 << i)) == 0) {
                mAllocatedTaskValueBits |= (1 << i);
                return i;
            }
        }
        assert(0);
    }

    void deallocateClientMask(uint32_t mask)
    {
        mAllocatedTaskValueBits &= ~mask;
    }

    void sendAllocateMsg(RTClientCtx* cli, Error err)
    {
        // send it an allocate message
        msg::ToClient allocMsg;
        allocMsg.type = msg::ToClient::Type::allocate;
        allocMsg.allocate.error = err;

        if (err == Error::none) {
            allocMsg.allocate.serverFormat = mFormat;
            allocMsg.allocate.sessionId = cli->sessionId;
            allocMsg.allocate.sharedCtx = &mSharedClientRenderCtx;
        }

        auto ret = xQueueSend(cli->msgQueue, &allocMsg, 0);
        assert(ret == pdTRUE);
    }

    void sendDeallocateMsg(RTClientCtx* cli, msg::ToClient::Deallocate::Reason reason)
    {
        msg::ToClient deallocMsg;
        deallocMsg.type = msg::ToClient::Type::deallocate;
        deallocMsg.deallocate.reason = reason;

        auto ret = xQueueSend(cli->msgQueue, &deallocMsg, 0);
        assert(ret == pdTRUE);
    }

    template<typename F>
    void forEachClient(F && func)
    {
        for (uint16_t i = 0; i < mClientCtxs.size(); i++) {
            if (mAllocatedTaskValueBits & (1 << i)) {
                if (!func(mClientCtxs[i])) {
                    break;
                }
            }
        }
    }

    RTClientCtx& getClientForSession(uint16_t sessionId)
    {
        for (uint16_t i = 0; i < mClientCtxs.size(); i++) {
            if (mAllocatedTaskValueBits & (1 << i)) {
                if (mClientCtxs[i].sessionId == sessionId) {
                    return mClientCtxs[i];
                }
            }
        }

        // don't get here
        assert(0);
    }

    void activateClient(msg::ToServer::Activate const& client)
    {
        // allocate a client bit for this
        uint8_t clientIdx = allocateClientIndex();
        uint32_t mask = 1 << clientIdx;

        // copy over relevant data from client into their slot
        mClientCtxs[clientIdx].clientCtx.completionNotifyMask = mask;
        mClientCtxs[clientIdx].format = client.format;
        mClientCtxs[clientIdx].msgQueue = client.returnMsgQueue;
        mClientCtxs[clientIdx].renderCallback = client.renderCallback;
        mClientCtxs[clientIdx].renderUserArg = client.renderUserArg;
        mClientCtxs[clientIdx].sessionId = mSessionId++;
        mClientCtxs[clientIdx].state = ClientState::deactivated;

        SSLogTrace(SVRLOGTAG, "Client {} activating. Idx={} Session={}", client.name, clientIdx, mClientCtxs[clientIdx].sessionId);

        // bool otherFGClientActive = false;
        RTClientCtx* otherActiveFGClient = nullptr;
        RTClientCtx* otherPendingFGClient = nullptr;
        forEachClient([this, clientIdx, &otherActiveFGClient, &otherPendingFGClient](RTClientCtx& cli) {

            // skip ourselves
            if (cli.sessionId == mClientCtxs[clientIdx].sessionId) {
                return true;
            }

            if (cli.format.outputType == OutputType::foreground) {
                if (cli.state == ClientState::activated || cli.state == ClientState::fadeOutPending) {
                    otherActiveFGClient = &cli;
                } else if (cli.state == ClientState::foregroundPending || cli.state == ClientState::allocationPending) {
                    otherPendingFGClient = &cli;
                }
            }
            return true;
        });

        if ((!otherActiveFGClient && !otherPendingFGClient) || client.format.outputType != OutputType::foreground) {
            mClientCtxs[clientIdx].state = ClientState::allocationPending;
            sendAllocateMsg(&mClientCtxs[clientIdx], Error::none);
        } else if (otherActiveFGClient) {

            mFadeOutPending = true;

            // another FG client is active, this new client is pending
            mClientCtxs[clientIdx].state = ClientState::foregroundPending;

            // set existing FG client to fade out if it isn't already
            if (otherActiveFGClient->state == ClientState::activated) {
                otherActiveFGClient->state = ClientState::fadeOutPending;
                otherActiveFGClient->gainSmoother.setTargetdB(-100);
            }
        } else if (otherPendingFGClient) {
            mClientCtxs[clientIdx].state = ClientState::foregroundPending;
        }

        if (otherPendingFGClient && client.format.outputType == OutputType::foreground) {

            if (otherPendingFGClient->state == ClientState::foregroundPending) {
                // prior to a pending client reaching the allocate() call, if it gets overtaken, we send
                // a message to its allocate handler with an error saying it got overtaken (before it ever went active)

                otherPendingFGClient->state = ClientState::deactivated;

                sendAllocateMsg(otherPendingFGClient, Error::overtaken);

                // because we'll never send the deallocate() msg in this case, we need to clean up our resources here
                deallocateClientMask(otherPendingFGClient->clientCtx.completionNotifyMask);

            } else if (otherPendingFGClient->state == ClientState::allocationPending) {

                // if the pending client reached the allocation call, we need to send them a deallocate message
                sendDeallocateMsg(otherPendingFGClient, msg::ToClient::Deallocate::Reason::foregroundOvertaken);
                otherPendingFGClient->state = ClientState::deallocationPending;
            }
        }
    }

    void deactivateClient(msg::ToServer::Deactivate const& client)
    {
        // initiate a fade out ramp then wait for that to complete
        RTClientCtx& ctx = getClientForSession(client.sessionId);
        ctx.state = ClientState::fadeOutPending;
        ctx.gainSmoother.setTargetdB(-100);
        mFadeOutPending = true;
    }

    void handlePendingFadeOut()
    {
        RTClientCtx* currFGClient = nullptr;

        forEachClient([this, &currFGClient](RTClientCtx& cli) {

            if (cli.format.outputType == OutputType::foreground) {

                assert(cli.state != ClientState::activated);
                if (cli.state == ClientState::fadeOutPending) {
                    currFGClient = &cli;
                    return false;
                }
            }
            return true;
        });

        assert(currFGClient);

        // once gain settles to mute position, we remove it from processing and send it a dealloc message
        if (currFGClient && currFGClient->gainSmoother.isSettled()) {
            mFadeOutPending = false;
            sendDeallocateMsg(currFGClient, msg::ToClient::Deallocate::Reason::foregroundOvertaken);    // TODO, not necessarily due to being overtaken, would need to keep track of how it was initiated
            currFGClient->state = ClientState::deallocationPending;
        }
    }

    void handleClientFinishedAllocation(msg::ToServer::Allocated const& msg)
    {
        RTClientCtx& cli = getClientForSession(msg.sessionId);

        // if a client gets deallocated before it ever finishes allocation, we don't want to update its state to activated here. The allocation
        // completion is irrelevant to us in this case, just wait for the dealloc confirmation shortly after
        if (cli.state != ClientState::allocationPending) {
            SSLogWarn(SVRLOGTAG, "Session={} allocated but state is {}", cli.sessionId, (uint8_t)cli.state);
            return;
        }
        
        cli.state = ClientState::activated;
        cli.gainSmoother.setTargetdB(0.f);

        SSLogTrace(SVRLOGTAG, "Session={} finished allocation, starting", msg.sessionId);
    }

    void handleClientFinishedDeallocation(msg::ToServer::Deallocated const& msg)
    {
        RTClientCtx& outgoingCli = getClientForSession(msg.sessionId);
        outgoingCli.state = ClientState::deactivated;
        deallocateClientMask(outgoingCli.clientCtx.completionNotifyMask);

        RTClientCtx* pendingFGClient = nullptr;

        forEachClient([this, &pendingFGClient](RTClientCtx& cli) {
            if (cli.format.outputType == OutputType::foreground && cli.state == ClientState::foregroundPending) {
                pendingFGClient = &cli;
                return false;
            }
            return true;
        });

        if (pendingFGClient) {
            pendingFGClient->state = ClientState::allocationPending;
            sendAllocateMsg(pendingFGClient, Error::none);
        }
    }

    bool checkForNans(const char* label, float* buffer, uint16_t numFrames)
    {
        if (mNanOccurred) {
            printf(" NAN/INF already occurred, skipping further checks\n");
            return true;
        }
        bool localNanOccured = false;
        for (uint16_t i = 0; i < numFrames; i++) {
            if (*((uint32_t*)&buffer[i]) >> 24 == 0xFF) {
                printf("############### SAUSE SERVER   NAN/INF @ %s, frame %d, value = %.1f (hex=%08lX)\n", label, i, buffer[i], *((uint32_t*)&buffer[i]));
            }
        }
        return localNanOccured;
    }

    bool renderClient(RTClientCtx& ctx)
    {
        // setup the input buffer pointers for this client
        std::fill(mClientInBufferPtrs.begin(), mClientInBufferPtrs.end(), nullptr);
        std::fill(mClientOutBufferPtrs.begin(), mClientOutBufferPtrs.end(), nullptr);
        float** cliBackingOutputBufferPtrs = nullptr;

        if (ctx.format.numInChannels) {
            for (uint8_t i = 0; i < ctx.format.numInChannels; i++) {
                mClientInBufferPtrs[i] = mInputBufferPtrs[i];
            }
            mSharedClientRenderCtx.inputBuffers = mClientInBufferPtrs.data();
        } else {
            mSharedClientRenderCtx.inputBuffers = nullptr;
        }

        if (ctx.format.numOutChannels) {
            cliBackingOutputBufferPtrs = ctx.format.outputType == OutputType::foreground ? mOutputBufferPtrs.data() : mOutputTmpBufferPtrs.data();
            for (uint8_t i = 0; i < ctx.format.numOutChannels; i++) {
                mClientOutBufferPtrs[i] = cliBackingOutputBufferPtrs[i];
            }
            mSharedClientRenderCtx.outputBuffers = mClientOutBufferPtrs.data();
        } else {
            mSharedClientRenderCtx.outputBuffers = nullptr;
        }

        // uint32_t notificationValue = 0;

        ctx.renderCallback(&mSharedClientRenderCtx, ctx.renderUserArg);

        // // signal to the client it's ready to run. Nothing will happen yet since it has a lower priority than us
        // xTaskNotify(ctx.renderTask, (uint32_t)ClientRTTaskNotifyValue::run, eSetBits);

        // // now block for the client's completion signal, SW timeout is max, but we know we'll be set free by the HW timer
        // xTaskNotifyWait(0, ULONG_MAX, &notificationValue, portMAX_DELAY);

        // // in case the HW timer fired between when we unblocked due to the client finishing and us canceling the timer, clear any pending notification we have
        // xTaskNotifyStateClear(mRenderTask);

#if SAUSE_NANS_CHECK
        if (ctx.format.numOutChannels) {
            for (uint8_t c = 0; c < ctx.format.numOutChannels; c++) {
                char strBuf[64];
                snprintf(strBuf, 64, "PostCliRender%d", ctx.sessionId);
                checkForNans(strBuf, mSharedClientRenderCtx.outputBuffers[c], mFormat.bufferSize);
            }
        }
#endif
        // if the HW timer fired due to a client timeout, the value will be 1, otherwise it'll be zero if signaled from the client
        // assert(notificationValue == ctx.clientCtx.completionNotifyMask);

        if (!mSharedClientRenderCtx.outputBuffers)
            return false;

        // apply our gain if we're not settled on unity
        // TODO below will actually lock us out even if the gain is settled on less than unity (like would happen when a momentary client activates)
        if (!ctx.gainSmoother.isSettled()) {
            float gain = 0.f;
            for (int s = 0; s < mFormat.bufferSize; s++) {
                gain = ctx.gainSmoother.process();
                for (uint16_t i = 0; i < ctx.format.numOutChannels; i++) {
                    mSharedClientRenderCtx.outputBuffers[i][s] *= gain;
                }
            }
        }

        // if it's a mono output signal, copy to all channels of its respective buffer (we do this on behalf of the client and because we know the
        // true size of either memory location is mFormat.numOutChannels long, even if the client was "given" less)
        if (ctx.format.numOutChannels == 1 && mFormat.numOutChannels > 1) {
            for (uint16_t i = 1; i < mFormat.numOutChannels; i++) {
                std::copy(mSharedClientRenderCtx.outputBuffers[0], mSharedClientRenderCtx.outputBuffers[0] + mFormat.bufferSize, cliBackingOutputBufferPtrs[i]);
            }
        }

        // if it's a background or momentary output, mix it in with the main output mix buffer
        if (ctx.format.outputType == OutputType::background || ctx.format.outputType == OutputType::momentary) {
            for (uint16_t i = 0; i < mFormat.numOutChannels; i++) {
                dsps_add_f32_ae32(cliBackingOutputBufferPtrs[i], mOutputBufferPtrs[i], mOutputBufferPtrs[i], mFormat.bufferSize, 1, 1, 1);
            }
        }
#if SAUSE_NANS_CHECK
        for (uint8_t c = 0; c < ctx.format.numOutChannels; c++) {
            char strBuf[64];
            snprintf(strBuf, 64, "PostCliMix%d", ctx.sessionId);
            checkForNans(strBuf, mOutputBufferPtrs[c], mFormat.bufferSize);
        }
#endif

        // no timeout occurred
        return false;
    }

    void renderBlock()
    {
        if (mStopTriggered) {
            mStopAcked = true;
            return;
        }
        mTimingMetrics.markServerRenderStart();

        Timestamp ts;

        if (mConfig.serverProfile != GPIO_NUM_NC) {
            gpio_set_level(mConfig.serverProfile, 1);
        }

        if (mFadeOutPending) {
            handlePendingFadeOut();
        }

        msg::ToServer rtMsg;
        while (pdTRUE == xQueueReceive(mMainToRTQueue, &rtMsg, 0)) {
            switch (rtMsg.type) {
                case msg::ToServer::Type::activate:
                    activateClient(rtMsg.activate);
                    break;
                case msg::ToServer::Type::deactivate:
                    deactivateClient(rtMsg.deactivate);
                    break;
                case msg::ToServer::Type::allocated:
                    handleClientFinishedAllocation(rtMsg.allocated);
                    break;
                case msg::ToServer::Type::deallocated:
                    handleClientFinishedDeallocation(rtMsg.deallocated);
                    break;
                default: break;
            }
        }

        // TEMP return if a nan occurred to not blow out the logs
        if (mNanOccurred) {
            return;
        }

        if (mFormat.numInChannels > 0) {
            readFromDriver(mI2SRx0Handle, (uint8_t*)mOutputBufferStorage.data(), mDriverRWByteSize, std::min<uint8_t>(2, mFormat.numInChannels), mInputBufferPtrs.data());
        }
        if (mFormat.numInChannels > 2) {
            readFromDriver(mI2SRx1Handle, (uint8_t*)mOutputBufferStorage.data(), mDriverRWByteSize, std::min<uint8_t>(2, mFormat.numInChannels - 2), mInputBufferPtrs.data() + 2);
        }
#if SAUSE_NANS_CHECK
        for (uint8_t c = 0; c < mFormat.numInChannels; c++) {
            char strBuf[64];
            snprintf(strBuf, 64, "I2SRead%d", c);
            checkForNans(strBuf, mInputBufferPtrs[c], mFormat.bufferSize);
        }
#endif

        // after using for reading, ensure our output buffer is zero'd in case no client renders into it
        std::fill(mOutputBufferStorage.begin(), mOutputBufferStorage.end(), 0.f);

        // process the output data through our output level monitor
        if (mInputLvlDetector) {
            mInputLvlDetector->process(mInputBufferPtrs.data(), mFormat.bufferSize);
        }

        bool outputValid = false;
        bool timeoutOccurred = false;

        // render the FG client, if any, first
        forEachClient([this, &outputValid, &timeoutOccurred](RTClientCtx& cli) {
            if (cli.format.numOutChannels && cli.format.outputType == OutputType::foreground
                && (cli.state == ClientState::activated || cli.state == ClientState::fadeOutPending)) {

                timeoutOccurred = renderClient(cli);
                if (!timeoutOccurred && cli.format.numOutChannels) {
                    outputValid = true;
                }
                return false;
            }
            return true;
        });

        // then render the background clients which mix in
        if (!timeoutOccurred) {
            forEachClient([this, &outputValid, &timeoutOccurred](RTClientCtx& cli) {
                if ( ! (cli.format.numOutChannels && cli.format.outputType == OutputType::foreground) &&
                    (cli.state == ClientState::activated || cli.state == ClientState::fadeOutPending)) {

                    timeoutOccurred = renderClient(cli);
                    if (!timeoutOccurred && cli.format.numOutChannels) {
                        outputValid = true;
                    }
                }
                return !timeoutOccurred;
            });
        }

        if (mOutputPlugin) {
            mOutputPlugin->processPreVolume(mOutputBufferPtrs.data(), mFormat.bufferSize, ts);
        }

        // handle output volume application if we apply it in SW and not the codec
        if (mOutputVolSmoother) {
            if (mOutputVolSmoother->isSettled()) {
                float gain = mOutputVolSmoother->process();
                for (uint16_t i = 0; i < mOutputBufferPtrs.size(); i++) {
                    dsps_mulc_f32(mOutputBufferPtrs[i], mOutputBufferPtrs[i], mFormat.bufferSize, gain, 1, 1);
                }
            }
            else {
                float gain = 0.f;
                for (int s = 0; s < mFormat.bufferSize; s++) {
                    gain = mOutputVolSmoother->process();
                    for (uint16_t i = 0; i < mOutputBufferPtrs.size(); i++) {
                        mOutputBufferPtrs[i][s] *= gain;
                    }
                }
            }
        }
#if SAUSE_NANS_CHECK
        for (uint8_t c = 0; c < mFormat.numOutChannels; c++) {
            char strBuf[64];
            snprintf(strBuf, 64, "PluginInput%d", c);
            checkForNans(strBuf, mOutputBufferPtrs[c], mFormat.bufferSize);
        }
#endif

        // process through output plugin if one if installed
        if (mOutputPlugin) {
            mOutputPlugin->process(mOutputBufferPtrs.data(), mOutputRefBuffer.data(), mFormat.bufferSize, ts);
        } else {
            // without an output plugin, we need to generate the mono output ref signal ourselves, sum all channels and normalize
            if (mFormat.numOutChannels == 1) {
                std::copy(mOutputBufferPtrs[0], mOutputBufferPtrs[0] + mFormat.bufferSize, mOutputRefBuffer.data());
            } else if (mFormat.numOutChannels == 2) {
                dsps_add_f32(mOutputBufferPtrs[0], mOutputBufferPtrs[1], mOutputRefBuffer.data(), mFormat.bufferSize, 1, 1, 1);
                dsps_mulc_f32(mOutputRefBuffer.data(), mOutputRefBuffer.data(), mFormat.bufferSize, 0.5f, 1, 1);
            }
        }

        // process the output data through our output level monitor
        if (mOutputLvlDetector) {
            mOutputLvlDetector->process(mOutputBufferPtrs.data(), mFormat.bufferSize);
        }

        if (mFormat.numOutChannels > 0) {
            writeToDriver(mI2STx0Handle, (uint8_t*)mInputBufferStorage.data(), mDriverRWByteSize, std::min<uint8_t>(2, mFormat.numOutChannels), (!outputValid) ? nullptr : mOutputBufferPtrs.data());
        }
        if (mFormat.numOutChannels > 2) {
            writeToDriver(mI2STx1Handle, (uint8_t*)mInputBufferStorage.data(), mDriverRWByteSize, std::min<uint8_t>(2, mFormat.numOutChannels - 2), (!outputValid) ? nullptr : mOutputBufferPtrs.data() + 2);
        }

        if (mConfig.serverProfile != GPIO_NUM_NC) {
            gpio_set_level(mConfig.serverProfile, 0);
        }

        // returns true if new timing metrics were calculated
        if (mTimingMetrics.markServerRenderEnd() && mConfig.logCPUStats) {
            printf("CPU load: min = %0.1f, average: %0.1f, max: %0.1f\n",
                mTimingMetrics.getMinCPULoad() * 100.f, mTimingMetrics.getAverageCPULoad() * 100.f, mTimingMetrics.getMaxCPULoad() * 100.f);
        }
    }

    Config const mConfig;
    Format const mFormat;
    CodecDriver* mCodecDriver;

    QueueHandle_t mMessageQueue;
    TaskHandle_t mMessageServicingTask;
    TaskHandle_t mRenderTask;
    QueueHandle_t mMainToRTQueue = NULL;
    QueueHandle_t mIRQEventQueue = NULL;

    i2s_chan_handle_t mI2SRx0Handle = nullptr;
    i2s_chan_handle_t mI2STx0Handle = nullptr;
    i2s_chan_handle_t mI2SRx1Handle = nullptr;
    i2s_chan_handle_t mI2STx1Handle = nullptr;

    static constexpr uint16_t kMaxNumClients = 4;
    static constexpr uint32_t kClientTimeoutTaskValueMask = (1 << kMaxNumClients);

    // ideally we would be a double-buffered system. However, our render calls involving BT sources can be a bit inconsistent in render time per block
    // if we're operating near capacity (DSP processing taking close to full allowable time), then this jitter can cause xruns that are maskable by just
    // adding one more buffer to absorb this jitter
    static constexpr uint32_t kNumDMABuffers = 3;

    intram_vector<RTClientCtx> mClientCtxs;

    // RT resources
    RTClientCtx* mRTPendFGClientCtx = nullptr;
    RTClientCtx* mRTCurrFGClientCtx = nullptr;
    uint32_t mAllocatedTaskValueBits = 0;
    uint16_t mSessionId = 1;

    ClientRenderContext mClientRenderCtx;
    SharedClientRenderCtx mSharedClientRenderCtx;

    // audio buffers
    intram_vector<float> mInputBufferStorage;
    intram_vector<float> mOutputBufferStorage;
    intram_vector<float> mScratchBufferStorage;
    intram_vector<float> mOutputRefBuffer;
    intram_vector<intram_vector<float>> mOutputTmpBuffers;

    intram_vector<float*> mInputBufferPtrs;
    intram_vector<float*> mOutputBufferPtrs;
    intram_vector<float*> mOutputTmpBufferPtrs;
    intram_vector<float*> mClientInBufferPtrs;
    intram_vector<float*> mClientOutBufferPtrs;

    uint32_t mDriverRWByteSize = 0;
    OutputPlugin* mOutputPlugin = nullptr;

    unique_ptr<LevelDetector> mInputLvlDetector;
    unique_ptr<LevelDetector> mOutputLvlDetector;

    // this must be a member variable to avoid a compiler error in the ISR callback for "dangerous relocation"
    BaseType_t mHigherPriorityTaskWoken = pdFALSE;

    uint8_t mRxComplete = 0;
    uint8_t mTxComplete = 0;

    uint16_t mNumDriverOutputs = 0;
    uint16_t mNumDriverInputs = 0;
    bool mFadeOutPending = false;
    TimingMetrics mTimingMetrics;
    bool mStopTriggered = false;
    bool mStopAcked= false;

    unique_ptr<GainSmoother> mOutputVolSmoother;
    bool mNanOccurred = false;
};

unique_ptr<Server> sAudioServer = nullptr;

Error init(Config const& conf, Format const& fmt, CodecDriver* codecDriver)
{
    if (!sAudioServer) {
        sAudioServer = intram_make_unique<Server>(conf, fmt, codecDriver);
    }
    return Error::none;
}

Error registerOutputPlugin(OutputPlugin* plugin)
{
    assert(sAudioServer);
    sAudioServer->registerOutputPlugin(plugin);
    return Error::none;
}

Error start()
{
    assert(sAudioServer);
    sAudioServer->start();
    return Error::none;
}

Error stop()
{
    if (sAudioServer)
        sAudioServer->stop();
    return Error::none;
}

QueueHandle_t getMessageQueue()
{
    assert(sAudioServer);
    return sAudioServer->getMessageQueue();
}

QueueHandle_t getRealtimeQueue()
{
    assert(sAudioServer);
    return sAudioServer->getRealtimeQueue();
}

ServerInfo getServerInfo()
{
    assert(sAudioServer);
    return sAudioServer->getServerInfo();
}

Error setOutputVolume(float voldB)
{
    assert(sAudioServer);
    return sAudioServer->setOutputVolume(voldB);
}

Error setOutputMute(bool mute)
{
    assert(sAudioServer);
    return sAudioServer->setOutputMute(mute);
}

gpio_num_t getClientProfilingGPIO()
{
    assert(sAudioServer);
    return sAudioServer->getClientProfilingGPIO();
}

CodecDriver* getCodecDriver()
{
    assert(sAudioServer);
    return sAudioServer->getCodecDriver();
}

OutputPlugin* getOutputPlugin()
{
    assert(sAudioServer);
    return sAudioServer->getOutputPlugin();
}

float getOutputSignalLevel(uint16_t channel)
{
    assert(sAudioServer);
    return sAudioServer->getOutputSignalLevel(channel);
}

float getInputSignalLevel(uint16_t channel)
{
    assert(sAudioServer);
    return sAudioServer->getInputSignalLevel(channel);
}

}   // namespace server
}   // namespace sause
