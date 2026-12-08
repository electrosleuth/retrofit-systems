//
//  BufferedWAVFile.cpp
//
//  Created by Jay Coggin on 5/4/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "utility/BufferedWAVFile.h"
#include "sause/ESP32Allocators.h"

#include <assert.h>
#include <memory>
#include <variant>
#include <vector>

using namespace std;

namespace es {
namespace wav {

namespace evt {
struct FlushWriter {
    BufferedWriter2* writer;
};
struct CloseWriter {
    BufferedWriter2* writer;
};
}

using Event = variant<evt::FlushWriter,
                      evt::CloseWriter>;

class IOService
{
public:
    IOService()
        : mScratchBuffer(512)
    {
        mEventQueue = xQueueCreate(30, sizeof(Event));
        xTaskCreatePinnedToCore([](void* arg) {
            ((IOService*)arg)->runTask();
        }, "WAVIO", 3072, this, configMAX_PRIORITIES - 3, &mTask, 1);
    }

    void runTask()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(mEventQueue, &evt, portMAX_DELAY)) {

                if(std::holds_alternative<evt::FlushWriter>(evt)) {
                    std::get<evt::FlushWriter>(evt).writer->flush(mScratchBuffer.data(), mScratchBuffer.size());
                }
            }
        }
    }

    void registerWriter(BufferedWriter2* writer)
    {
        writer->mIOService = this;
    }

    void enqueueEvent(Event const& event)
    {
        xQueueSend(mEventQueue, &event, 0);
    }

private:
    TaskHandle_t mTask;
    QueueHandle_t mEventQueue;
    intram_vector<uint8_t> mScratchBuffer;
};

void BufferedWriter2::write(float** inputs, uint16_t numFrames)
{
    if (numFramesFree() < numFrames) {
        printf("Not enough room!\n");
        return;
    }

    // interleave and convert to int16 and write into buffer
    int16_t intSample = 0;
    for (uint16_t f = 0; f < numFrames; f++) {
        for (uint16_t c = 0; c < mConfig.numChannels; c++) {
            intSample = inputs[c][f] * INT16_MAX;
            xRingbufferSend(mBuffer, &intSample, sizeof(int16_t), 0);
        }
    }

    assert(mIOService);
    mIOService->enqueueEvent(Event(evt::FlushWriter({
        .writer = this
    })));
}

unique_ptr<IOService> sIOService = nullptr;

void startIOService()
{
    if (!sIOService) {
        sIOService = intram_make_unique<IOService>();
    }
}

void registerWriter(BufferedWriter2* writer)
{
    assert(sIOService);
    sIOService->registerWriter(writer);
}


}
}