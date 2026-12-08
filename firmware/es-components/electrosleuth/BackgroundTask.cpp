//
//  Created by Jay Coggin on 12/16/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/BackgroundTask.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "utility/Dispatch.h"

#include <memory>
#include <assert.h>

namespace es {

class BackgroundTask
{
public:

    struct Event {
        enum class Type : uint16_t {
            lambdaInvoke,
        };
        Type type;

        // actual type for lambdas is a CallableEvent defined in Dispatch.h, but we need to ensure our Event struct here at least has enough
        // room to fit that event type
        struct LambdaInvoke {
            void (*invoke)(void* ref);
            void* helper;
        };
        union {
            LambdaInvoke lambdaInvoke;
        };
    };

    BackgroundTask(background_task_conf_t const& conf)
        : mConf(conf)
    {
        mQueue = xQueueCreate(5, sizeof(Event));
        xTaskCreatePinnedToCore([](void* arg) {
            ((BackgroundTask*)arg)->runTask();
        }, "BGTask", conf.stack_size, this, conf.priority, &mTask, 0);
    }

    ~BackgroundTask()
    {
        vTaskDelete(mTask);
        vQueueDelete(mQueue);
    }

    void run(std::function<void()> work)
    {
        dispatch_async(mQueue, [this, work]() {
            work();
        });
    }

private:

    void runTask()
    {
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(mQueue, &evt, (TickType_t)portMAX_DELAY)) {
                switch (evt.type) {
                    case Event::Type::lambdaInvoke:
                        evt.lambdaInvoke.invoke(evt.lambdaInvoke.helper);
                        break;
                    default:
                        break;
                }
            }
        }
    }

    background_task_conf_t mConf;
    QueueHandle_t mQueue;
    TaskHandle_t mTask;
};

std::unique_ptr<BackgroundTask> sBackgroundTask = nullptr;

void background_task_init(background_task_conf_t const& conf)
{
    sBackgroundTask = std::make_unique<BackgroundTask>(conf);
}
void background_task_run(std::function<void()> work)
{
    assert(sBackgroundTask);
    sBackgroundTask->run(work);
}

}