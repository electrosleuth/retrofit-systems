//
//  Created by Jay Coggin on 11/18/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "WAVFile.h"
#include "CircularBuffer.h"
#include "AudioBuffer.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/ringbuf.h"

#include <variant>

namespace es {
namespace wav {

class IOService;

struct PerformIOEvent {};
struct ExitEvent {};

class BufferedWriter2
{
public:
    struct Config {
        std::string path;
        uint32_t sampleRate;
        uint16_t numChannels;
        uint16_t bufferSizeFrames;
        uint16_t maxWriteSizeFrames;
    };

    BufferedWriter2(Config conf)
        : mConfig(conf)
        , mWAVWriter({
            .path = conf.path,
            .format = wav::Format({
                .sampleType = SampleType::_int16,
                .sampleRate = conf.sampleRate,
                .numChannels = conf.numChannels
            }),
            .maxWriteFrames = conf.maxWriteSizeFrames,
            .deinterleavedWrite = false
        })
    {
        size_t storageSize = conf.numChannels * conf.bufferSizeFrames * sizeof(int16_t);
        mStaticRingBuf = (StaticRingbuffer_t *)heap_caps_malloc(sizeof(StaticRingbuffer_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        mBufferStorage = (uint8_t *)heap_caps_malloc(storageSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        mBuffer = xRingbufferCreateStatic(conf.numChannels * conf.bufferSizeFrames * sizeof(int16_t), RINGBUF_TYPE_BYTEBUF, mBufferStorage, mStaticRingBuf);
        assert(mBuffer);
    }

    ~BufferedWriter2()
    {
        free(mStaticRingBuf);
        free(mBufferStorage);
    }

    void write(float** inputs, uint16_t numFrames);

private:

    void flush(uint8_t* scratchBuffer, uint32_t scratchBufferSize)
    {
        auto start = esp_timer_get_time();

        size_t framesAvail = numFramesAvail();
        size_t totalFramesWritten = 0;

        while (framesAvail) {
            size_t bytesToRead = std::min(scratchBufferSize, (uint32_t)(framesAvail * mConfig.numChannels * sizeof(int16_t)));
            size_t bytesRead = 0;
            int16_t* pData = (int16_t*)xRingbufferReceiveUpTo(mBuffer, &bytesRead, 0, bytesToRead);
            assert(bytesRead);
            uint16_t framesRead = bytesRead / (mConfig.numChannels * sizeof(int16_t));

            std::copy(pData, pData + bytesRead, scratchBuffer);
            auto writeStart = esp_timer_get_time();
            int framesWritten = mWAVWriter.write(pData, framesRead);
            auto writeEnd = esp_timer_get_time();
            if (framesWritten != framesRead) {
                printf("Only wrote %d frames\n", framesWritten);
            }
            if (writeEnd - writeStart > (float)1e6 * (float)framesWritten / (float)mConfig.sampleRate) {
                printf("Write %d took %llu\n", framesWritten, writeEnd - writeStart);
            }
            totalFramesWritten += framesWritten;

            vRingbufferReturnItem(mBuffer, (void*)pData);
            framesAvail = numFramesAvail();
        }
        auto end = esp_timer_get_time();
        auto diff = end - start;

        if (totalFramesWritten && diff > (float)1e6 * (float)totalFramesWritten / (float)mConfig.sampleRate) {
            printf("Flushed %d in %lld\n", (int)totalFramesWritten, diff);
        }
    }

    size_t numFramesFree()
    {
        return xRingbufferGetCurFreeSize(mBuffer) / (sizeof(int16_t) * mConfig.numChannels);
    }

    size_t numFramesAvail()
    {
        return mConfig.bufferSizeFrames - numFramesFree();
    }

    friend class IOService;
    Config const mConfig;
    Writer mWAVWriter;
    RingbufHandle_t mBuffer;
    StaticRingbuffer_t* mStaticRingBuf;
    uint8_t* mBufferStorage;
    IOService* mIOService = nullptr;
};

void startIOService();

void registerWriter(BufferedWriter2* writer);

template <typename T>
class BufferedWriter
{
public:

    struct Config {
        std::string path;
        Format format;
        uint16_t bufferSizeFrames;
        uint16_t maxWriteSizeFrames;
    };

    BufferedWriter(Config const& conf)
        : mConfig(conf)
        , mWAVWriter({
            .path = conf.path,
            .format = conf.format,
            .maxWriteFrames = conf.maxWriteSizeFrames,
            .deinterleavedWrite = false
        })
        , mBuffer(1, conf.format.numChannels * conf.bufferSizeFrames)
        , mScratchBuffer(1, conf.format.numChannels * conf.maxWriteSizeFrames)
    {
        mEventQueue = xQueueCreate(30, sizeof(Event));
        xTaskCreatePinnedToCore([](void* arg) {
            ((BufferedWriter*)arg)->runIOTask();
        }, "WAVWrite", 8192, this, configMAX_PRIORITIES - 3, &mIOTask, 1);
    }

    ~BufferedWriter()
    {
        printf("BufferedWriter dtor start\n");
        Event evt = ExitEvent();
        xQueueSend(mEventQueue, &evt, 0);
        while (!mIOTaskExited) {
            vTaskDelay(20 / portTICK_PERIOD_MS);
        }

        flushToDisk();
        vQueueDelete(mEventQueue);
        printf("BufferedWriter dtor end\n");
    }

    // to be called from a realtime context where no blocking should occur
    // deinterleaved writing
    void write(T** inBuffer, uint16_t numFrames)
    {
        T inVal;
        T* pIns[1];
        pIns[0] = &inVal;
        if (mBuffer.getSpaceAvailable() < numFrames * mConfig.format.numChannels) {
            printf("Out-of-room!\n");
        } else {
            // printf("Queue: %d\n", numFrames);
        }
        for (int f = 0; f < numFrames; f++) {
            for (int c = 0; c < mConfig.format.numChannels; c++) {
                inVal = inBuffer[c][f];
                mBuffer.writeWithNonBlockingPolicy(1, pIns);
            }
        }

        // enqueue a message to tell the low-priority task to flush it to disk
        Event evt = PerformIOEvent();
        xQueueSend(mEventQueue, &evt, 0);
    }

    // interleaved writing
    void write(T* inBuffer, uint16_t numFrames)
    {
        T* pIns[1];
        pIns[0] = inBuffer;

        mBuffer.writeWithNonBlockingPolicy(numFrames * mConfig.format.numChannels, pIns);
        // printf("Write\n");

        // enqueue a message to tell the low-priority task to flush it to disk
        Event evt = PerformIOEvent();
        xQueueSend(mEventQueue, &evt, 0);
    }

private:

    void runIOTask()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(mEventQueue, &evt, portMAX_DELAY)) {

                if(std::holds_alternative<PerformIOEvent>(evt)) {
                    // printf("Flush\n");
                    flushToDisk();
                }
                if(std::holds_alternative<ExitEvent>(evt)) {
                    mIOTaskExited = true;
                    vTaskDelete(NULL);
                    break;
                }
            }
        }
    }

    void flushToDisk()
    {
        // auto start = esp_timer_get_time();

        auto framesAvail = mBuffer.getNumReady() / mConfig.format.numChannels;
        // auto framesAvailStart = framesAvail;
        // printf("framesAvail %d\n", framesAvail);
        while (framesAvail > 0) {

            // limit the read size to our scratch buffer size. Move from FIFO -> scratch -> WAV writer until done
            auto framesToFlush = std::min<size_t>(framesAvail, mConfig.maxWriteSizeFrames);
            auto read = mBuffer.read(framesToFlush * mConfig.format.numChannels, mScratchBuffer.getPointers());
            assert(read == framesToFlush * mConfig.format.numChannels);
            if (read != framesToFlush * mConfig.format.numChannels) {
                printf("Tried to read %d but read %d!\n", framesToFlush * mConfig.format.numChannels, read);
            }

            auto framesWritten = mWAVWriter.write(mScratchBuffer.getPointers()[0], framesToFlush);
            if (framesWritten != framesToFlush) {
                printf("Only wrote %d frames!\n", framesWritten);
            } else {
            }

            framesAvail -= framesToFlush;
        }
        // auto end = esp_timer_get_time();
        // printf("wrote %d frames in %lld us\n", framesAvailStart, end - start);
    }

    struct PerformIOEvent {};
    struct ExitEvent {};

    using Event = std::variant<PerformIOEvent, ExitEvent>;

    Config const mConfig;
    Writer mWAVWriter;
    CircularBuffer<T> mBuffer;
    AudioBuffer<T> mScratchBuffer;
    TaskHandle_t mIOTask;
    QueueHandle_t mEventQueue;
    bool mIOTaskExited = false;
};

template <typename T>
class BufferedReader
{
public:

    static constexpr uint16_t kScratchBufferSizeFrames = 64;

    struct Config {
        std::string path;
        uint16_t bufferSizeFrames;
    };

    BufferedReader(Config const& conf)
        : mWAVReader(conf.path, true)
        , mBuffer(mWAVReader.getInfo().numChannels, conf.bufferSizeFrames)
        , mScratchBuffer(mWAVReader.getInfo().numChannels, kScratchBufferSizeFrames)
    {

    }

    // to be called from a realtime context where no blocking should occur
    void read(T** outBuffer, uint16_t numFrames)
    {
        mBuffer.read(numFrames, outBuffer);
    }

    // should be called on a main thread
    void refillBuffer()
    {
        auto framesUnfilled = mBuffer.getSpaceAvailable();
        while (framesUnfilled > 0) {

            // limit the read size to our scratch buffer size. Move from WAV reader -> scratch -> FIFO until done
            auto framesToFill = std::min<size_t>(framesUnfilled, mScratchBuffer.getSize());
            mWAVReader.read(mScratchBuffer.getPointers(), framesToFill);
            mBuffer.writeWithNonBlockingPolicy(framesToFill, mScratchBuffer.getReadPointers());

            framesUnfilled -= framesToFill;
        }
    }

private:
    Reader mWAVReader;
    CircularBuffer<T> mBuffer;
    AudioBuffer<T> mScratchBuffer;
};

}
}