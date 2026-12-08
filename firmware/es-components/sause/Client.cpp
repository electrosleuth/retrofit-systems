//
//  Client.cpp
//
//  Created by Jay Coggin on 5/19/22.
//  SPDX-FileCopyrightText: 2021 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

// platform includes

// local includes
#include "Client.h"
#include "Server.h"
#include "GainSmoother.h"
#include "PrivTypes.h"
#include "FractionalSRC.h"
#include "SampleRateConverter.h"
#include "SSLog.h"
#include "ESP32Allocators.h"
#include <assert.h>
#include "esp_timer.h"

// stl/libc
#include <math.h>
#include <vector>
#include <map>
#include <variant>

#if CONFIG_IDF_TARGET_ESP32
#include "esp_dsp.h"
#endif

namespace sause {

using namespace std;

#define SCLOGTAG    "SAUCLI"

class ClientImpl
{
public:

    static constexpr uint16_t kSRCNumFilters = 32;
    static constexpr uint16_t kSRCNumTaps = 16;

    struct VolumeChangeRequest {
        float volumedB;
    };
    using RTMessage = std::variant<VolumeChangeRequest>;

    ClientImpl(Client::Config const& conf, Client::Callbacks& callbacks, Format const& fmt)
        : mConfig(conf), mCallbacks(callbacks), mFormat(fmt)
    {
        mProfilingGPIO = server::getClientProfilingGPIO();

        // create our queue for message we receive back from the server
        mMessageQueue = xQueueCreate(5, sizeof(msg::ToClient));
        mRTMessageQueue = xQueueCreate(5, sizeof(RTMessage));

        // create our message servicing task to handle server messages from here
        std::string msgSvcTaskName = mConfig.name + "_msg";
        xTaskCreatePinnedToCore([](void* arg) {
            ((ClientImpl*)arg)->runMessageTask();
        }, msgSvcTaskName.c_str(), 5120, this, configMAX_PRIORITIES - 3, &mMessageTask, 0);

        activate();
    }

    ~ClientImpl()
    {
        if (mState < State::deactivating) {
            // call to deactivate ourselves
            deactivate();
        }

        // wait til we're deallocated
        while (mState != State::deallocated) {
            vTaskDelay(20 / portTICK_PERIOD_MS);
        }

        // it's safe to return now that we are deallocated and won't be called to render anymore

        // cleanup anything else
        vQueueDelete(mMessageQueue);
        vQueueDelete(mRTMessageQueue);
    }

    pair<uint8_t*, uint16_t> getScratchBuffer()
    {
        return make_pair(mSharedCtx->scratchBuffer, mSharedCtx->scratchBufferSize);
    }

    float const* getMonoSystemOutputReference()
    {
        return mSharedCtx->prevOutputRefBuffer;
    }

    void activate()
    {
        // put together our method call parameters to activate audio and send
        msg::ToServer msg;
        msg.type = msg::ToServer::Type::activate;

        sprintf(msg.activate.name, "%s", mConfig.name.substr(0, sizeof(msg.activate.name) - 1).c_str());
        msg.activate.format = mFormat;
        msg.activate.renderCallback = sRenderCallback;
        msg.activate.renderUserArg = this;
        msg.activate.returnMsgQueue = mMessageQueue;

        mState = State::activating;

        if (xQueueSend(server::getRealtimeQueue(), &msg, 10 / portTICK_PERIOD_MS) != pdTRUE) {
            SSLogError(SCLOGTAG, "activationRequest() send failed");
        }
    }

    void deactivate()
    {
        if (mSessionId) {
            mState = State::deactivating;
            msg::ToServer msg;
            msg.type = msg::ToServer::Type::deactivate;

            sprintf(msg.activate.name, "%s", mConfig.name.substr(0, sizeof(msg.activate.name) - 1).c_str());
            msg.deactivate.sessionId = mSessionId;

            if (xQueueSend(server::getRealtimeQueue(), &msg, 10 / portTICK_PERIOD_MS) != pdTRUE) {
                SSLogError(SCLOGTAG, "deactivationRequest() send failed");
            }
        }
    }

    void setVolume(float voldB)
    {
        VolumeChangeRequest volReq = {
            .volumedB = voldB
        };
        RTMessage msg = volReq;
        if (xQueueSend(mRTMessageQueue, &msg, 10 / portTICK_PERIOD_MS) != pdTRUE) {
            SSLogError(SCLOGTAG, "setVolume() send failed");
        }
    }

    void runMessageTask()
    {
        msg::ToClient msg;
        while (1) {
            if (pdTRUE == xQueueReceive(mMessageQueue, &msg, (TickType_t)portMAX_DELAY)) {
                if (msg.type == msg::ToClient::Type::allocate) {
                    handleAllocateRequest(msg.allocate);
                } else if (msg.type == msg::ToClient::Type::deallocate) {
                    handleDeallocateRequest(msg.deallocate);

                    // once we are deallocated, delete the task and exit the message thread
                    vTaskDelete(mMessageTask);
                    break;
                }
            }
        }
    }

    void handleAllocateRequest(msg::ToClient::Allocate const& allocMsg)
    {
        if (allocMsg.error != Error::none) {
            SSLogError(SCLOGTAG, "Error activating sause client: {}", getString(allocMsg.error).c_str());
            if (mCallbacks.allocate) {
                mCallbacks.allocate(allocMsg.error, 0, 0);
                mCallbacks.allocate = nullptr;
            } else {
                assert(0);
            }
            mState = State::error;
            return;
        }

        mSharedCtx = allocMsg.sharedCtx;
        mSessionId = allocMsg.sessionId;

        if (mCallbacks.allocate) {

            // allocate our internal resources
            allocateInternal(allocMsg.serverFormat);

            mCallbacks.allocate(allocMsg.error, allocMsg.serverFormat.sampleRate, allocMsg.serverFormat.bufferSize);
            mCallbacks.allocate = nullptr;

            std::array<char, 48> strBuf;
            snprintf(strBuf.data(), strBuf.size(), "Client %s alloc finish", mConfig.name.c_str());
            printRAMUsage(strBuf.data());

            // send a message to the server rt thread to tell it we've finished allocation
            msg::ToServer finishedMsg;
            finishedMsg.type = msg::ToServer::Type::allocated;
            finishedMsg.allocated.sessionId = mSessionId;

            // once we tell the server we are allocated, we are effectively running
            mState = State::running;
            
            if (xQueueSend(server::getRealtimeQueue(), &finishedMsg, 10 / portTICK_PERIOD_MS) != pdTRUE) {
                SSLogError(SCLOGTAG, "allocated() send failed");
            }

        } else {
            assert(0);
        }
    }

    void printRAMUsage(std::string checkpoint)
    {
        SSLogDebug(SCLOGTAG, "Checkpoint: {}. Free RAM Internal: {:.1f} kB, External: {:.1f} kB", checkpoint, (float)esp_get_free_internal_heap_size() / 1000.f,
            (float)heap_caps_get_free_size( MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM ) / 1000.f);
    }

    void handleDeallocateRequest(msg::ToClient::Deallocate const& msg)
    {
        // call the client's dealloc handler
        mCallbacks.deallocate();

        // dispose of everything, we're not being rendered anymore
        mInFracRateConverter = nullptr;
        mOutFracRateConverter = nullptr;
        mGainSmoother = nullptr;

        mInputSROutBuffers.clear();
        mInputSROutBufferPtrs.clear();
        mOutputSRInBuffers.clear();
        mOutputSRInBufferPtrs.clear();
        mSROffsetClientOutBufferPtrs.clear();

        std::array<char, 48> strBuf;
        snprintf(strBuf.data(), strBuf.size(), "Client %s dealloc finish", mConfig.name.c_str());
        printRAMUsage(strBuf.data());

        // SSLogDebug(SCLOGTAG, "Client dealloc finished free bytes {}", esp_get_free_heap_size());

        // send a message back saying we've finished deallocation
        msg::ToServer finishedMsg;
        finishedMsg.type = msg::ToServer::Type::deallocated;
        finishedMsg.deallocated.sessionId = mSessionId;

        if (xQueueSend(server::getRealtimeQueue(), &finishedMsg, 10 / portTICK_PERIOD_MS) != pdTRUE) {
            SSLogError(SCLOGTAG, "deallocated() send failed");
        }

        // mark that we are now deallocated
        mState = State::deallocated;
    }

    uint32_t getGCD(uint32_t n1, uint32_t n2)
    {
        uint32_t gcd = 0;
        for(uint32_t i = 1; i <= n1 && i <= n2; i++) {
            // Checks if i is factor of both integers
            if(n1 % i == 0 && n2 % i == 0){
                gcd = i;
            }
        }
        return gcd;
    }

    void allocateInternal(server::Format const& svrFmt)
    {
        // if we have output channels, instantiate a gain smoother to handle client volume, init to 0 dB - the server handles fade-in and fade-out
        // of clients, so this is really just an optional client application volume
        if (mFormat.numOutChannels) {
            mGainSmoother = make_unique<GainSmoother>(mFormat.sampleRate, 250.f, 0.f);
        }

        // nothing else to do in the case we're running at the server rate
        if (svrFmt.sampleRate == mFormat.sampleRate) {
            return;
        }

        uint32_t sampleRateGCD = getGCD(svrFmt.sampleRate, mFormat.sampleRate);

        // As we sample rate convert (SRC) signals down and up, even though the ratios are inverses, converting with non-integer
        // ratios means that for a given render call, the number of SRC'd input frames _generated_ from our constant input buffer
        // size may be different from the number of samples _required_ by the output SRC to produce that constant buffer size
        // The error is maximally off by 1 and will never drift for exact inverse ratios, so we fix this by oversizing our output SRC
        // input buffer a bit and use it like a circular buffer, storing 0 or 1 previous samples to satisfy our SRC
        // the fudging of 2 additional frames below is required for our SRC process functions to always cap based on our desired consumed/generated
        // frames, rather than these buffer sizes
        bool irrationalIORatio = svrFmt.bufferSize * mFormat.sampleRate % svrFmt.sampleRate != 0;
        mSRCPadIOFrame = mFormat.numInChannels && mFormat.numOutChannels && irrationalIORatio;

        uint16_t maxClientFrames = (svrFmt.bufferSize * mFormat.sampleRate / svrFmt.sampleRate) + irrationalIORatio;

        if (mFormat.numInChannels) {

            SSLogInfo(SCLOGTAG, "Configuring input sample rate converter for {}-ch {}->{}Hz. Ratio = {} / {} Max client frames = {}",
            mFormat.numInChannels, svrFmt.sampleRate, mFormat.sampleRate, mFormat.sampleRate / sampleRateGCD, svrFmt.sampleRate / sampleRateGCD, maxClientFrames);

            SampleRateConverter::Config srcConf = {
                .algo = mConfig.davidBryantMode ? SampleRateConverter::Algorithm::davidBryantSincASRC : SampleRateConverter::Algorithm::polyphaseSRC,
                .numChannels = mFormat.numInChannels,
                .inputSampleRate = svrFmt.sampleRate,
                .outputSampleRate = mFormat.sampleRate,
                .numTaps = mConfig.srcNumTaps,
                .forceInternalRAMAllocation = mConfig.forceInternalSRCRAM,
                .padding_dB = -0.5f
            };
            mInFracRateConverter = intram_make_unique<SampleRateConverter>(srcConf);

            mInputSROutBuffers.clear();
            mInputSROutBuffers = intram_vector<intram_vector<float>>(mFormat.numInChannels, intram_vector<float>(maxClientFrames, 0));
            
            mInputSROutBufferPtrs.resize(mFormat.numInChannels);
            for (uint16_t i = 0; i < mFormat.numInChannels; i++) {
                mInputSROutBufferPtrs[i] = mInputSROutBuffers[i].data();
            }
        }
        if (mFormat.numOutChannels) {

            SampleRateConverter::Config srcConf = {
                .algo = mConfig.davidBryantMode ? SampleRateConverter::Algorithm::davidBryantSincASRC : SampleRateConverter::Algorithm::polyphaseSRC,
                .numChannels = mFormat.numOutChannels,
                .inputSampleRate = mFormat.sampleRate,
                .outputSampleRate = svrFmt.sampleRate,
                .numTaps = mConfig.srcNumTaps,
                .forceInternalRAMAllocation = mConfig.forceInternalSRCRAM,
                .padding_dB = -0.5f
            };

            SSLogInfo(SCLOGTAG, "Configuring output fractional sample rate converter for {}-ch {}->{}Hz. Ratio = {} / {} Max client frames = {}",
            mFormat.numOutChannels, mFormat.sampleRate, svrFmt.sampleRate, svrFmt.sampleRate / sampleRateGCD, mFormat.sampleRate / sampleRateGCD, maxClientFrames);

            mOutFracRateConverter = intram_make_unique<SampleRateConverter>(srcConf);

            mOutputSRInBuffers.clear();
            mOutputSRInBuffers = intram_vector<intram_vector<float>>(mFormat.numOutChannels, intram_vector<float>(maxClientFrames, 0));

            mOutputSRInBufferPtrs.resize(mFormat.numOutChannels);
            mSROffsetClientOutBufferPtrs.resize(mFormat.numOutChannels);

            for (uint16_t i = 0; i < mFormat.numOutChannels; i++) {
                mOutputSRInBufferPtrs[i] = mOutputSRInBuffers[i].data();
            }

            mNumOutSRInputSamplesBuffered = kSROutputDelayFrames;
        }
    }

    void doClientRender(SharedClientRenderCtx const* ctx)
    {
        // dequeue and handle any RT requests
        {
            RTMessage msg;
            while (pdTRUE == xQueueReceive(mRTMessageQueue, &msg, 0)) {
                if (std::holds_alternative<VolumeChangeRequest>(msg)) {
                    auto& volReq = std::get<VolumeChangeRequest>(msg);
                    if (mGainSmoother) {
                        mGainSmoother->setTargetdB(volReq.volumedB);
                    }
                }
            }
        }

        uint16_t numFrames = ctx->numFrames;
        float** inBuffers = ctx->inputBuffers;
        float** outBuffers = ctx->outputBuffers;

        int64_t conversionTime = 0;
        
        if (mInFracRateConverter) {
            assert(inBuffers);

            auto startT = esp_timer_get_time();

            // if we have an input SRC, our client numFrames will be driven by how many frames this SRC generates
            numFrames = mInFracRateConverter->process(inBuffers, ctx->numFrames, mInputSROutBufferPtrs.data(), mInputSROutBuffers[0].size()).numSamplesGenerated;
            auto endT = esp_timer_get_time();
            conversionTime += (endT - startT);

            inBuffers = mInputSROutBufferPtrs.data();
        }
        if (mOutFracRateConverter) {
            assert(outBuffers);

            // if we don't have an input SRC (output-only), client numFrames is selected to generate the server
            // block size of output
            if (!mInFracRateConverter) {
                numFrames = mOutFracRateConverter->getRequiredSamples(ctx->numFrames);
            }

            // set our client render buffers to not overwrite any SRC input data leftover from the last call if buffered
            for (uint16_t i = 0; i < mFormat.numOutChannels; i++) {
                mSROffsetClientOutBufferPtrs[i] = mOutputSRInBufferPtrs[i] + mSRCIOFrameBuffered;
            }

            outBuffers = mSROffsetClientOutBufferPtrs.data();
        }

        // call out to the client's render function
        mCallbacks.process(inBuffers, outBuffers, numFrames, ctx->timestamp);

        // apply client volume
        if (mGainSmoother && ctx->outputBuffers) {
            if (!mGainSmoother->isSettled()) {
                float gainLin = 0.f;
                for (int s = 0; s < numFrames; s++) {
                    gainLin = mGainSmoother->process();
                    for (uint16_t i = 0; i < mFormat.numOutChannels; i++) {
                        outBuffers[i][s] *= gainLin;
                    }
                }
            } else {
                float gainLin = mGainSmoother->process();
                for (uint16_t c = 0; c < mFormat.numOutChannels; c++) {
                    dsps_mulc_f32_ae32(outBuffers[c], outBuffers[c], numFrames, gainLin, 1, 1);
                }
            }
        }

        if (mOutFracRateConverter && ctx->outputBuffers) {

            auto outSRCInSamples = mOutFracRateConverter->getRequiredSamples(ctx->numFrames);
            assert(outSRCInSamples <= numFrames + mSRCIOFrameBuffered);

            // auto startT = esp_timer_get_time();
            auto generated = mOutFracRateConverter->process(mOutputSRInBufferPtrs.data(), outSRCInSamples, ctx->outputBuffers, ctx->numFrames).numSamplesGenerated;
            // auto endT = esp_timer_get_time();
            // conversionTime += (endT - startT);

            assert(generated == ctx->numFrames);
            auto samplesConsumed = outSRCInSamples;

            if (mSRCPadIOFrame) {

                // if generating our required number of output samples didn't use all of our input samples, move them to the
                // beginning of the buffers for next time
                if (samplesConsumed < numFrames + mSRCIOFrameBuffered) {
                    for (uint16_t i = 0; i < mFormat.numOutChannels; i++) {
                        std::copy(mOutputSRInBuffers[i].data() + samplesConsumed,
                                mOutputSRInBuffers[i].data() + samplesConsumed + 1,
                                mOutputSRInBuffers[i].begin());
                    }
                    mSRCIOFrameBuffered = true;
                } else {
                    mSRCIOFrameBuffered = false;
                }
            }
        }
    }

    enum class State {
        activating,
        running,
        deactivating,
        deallocated,
        error
    };

    State getState()
    {
        return mState;
    }

private:

    static void sRenderCallback(sause::SharedClientRenderCtx const* ctx, void* userArg)
    {
        static_cast<ClientImpl*>(userArg)->doClientRender(ctx);
    }

    State mState = State::activating;
    Client::Config const mConfig;
    Client::Callbacks mCallbacks;
    Format const mFormat;

    QueueHandle_t mMessageQueue;
    QueueHandle_t mRTMessageQueue;
    TaskHandle_t mMessageTask;
    SharedClientRenderCtx const* mSharedCtx;
    uint32_t mSessionId = 0;

    unique_ptr<SampleRateConverter> mInFracRateConverter;
    unique_ptr<SampleRateConverter> mOutFracRateConverter;

    static constexpr uint8_t kSROutputDelayFrames = 1;
    uint8_t mNumOutSRInputSamplesBuffered = 0;

    intram_vector<intram_vector<float>> mInputSROutBuffers;
    intram_vector<intram_vector<float>> mOutputSRInBuffers;
    intram_vector<float*> mInputSROutBufferPtrs;
    intram_vector<float*> mOutputSRInBufferPtrs;
    intram_vector<float*> mSROffsetClientOutBufferPtrs;
    bool mSRCPadIOFrame = false;
    bool mSRCIOFrameBuffered = false;

    gpio_num_t mProfilingGPIO;
    unique_ptr<GainSmoother> mGainSmoother;
};

// Implementation forwarding

Client::Client(Config const& conf, Callbacks& callbacks, Format const& fmt)
{
    void* storage = heap_caps_malloc(sizeof(ClientImpl), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    mImpl = new(storage) ClientImpl(conf, callbacks, fmt);
}
Client::~Client()
{
    delete mImpl;
}

void Client::setVolume(float voldB)
{
    mImpl->setVolume(voldB);
}
ServerInfo getServerInfo()
{
    return server::getServerInfo();
}

std::pair<uint8_t*, uint16_t> Client::getScratchBuffer()
{
    return mImpl->getScratchBuffer();
}

float const* Client::getMonoSystemOutputReference()
{
    return mImpl->getMonoSystemOutputReference();
}

bool Client::isDeallocated()
{
    return mImpl->getState() == ClientImpl::State::deallocated;
}

}   // namespace sause
