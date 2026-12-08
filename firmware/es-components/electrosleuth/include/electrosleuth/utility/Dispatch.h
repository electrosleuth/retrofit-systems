//
//  Dispatch.h
//
//  Created by Jay Coggin on 2/28/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include <memory>

// utilities for enqueuing blocks of code to execute on a particular FreeRTOS queue
struct CallableEvent {
    uint16_t type;      // should always be 0 for a callable event
    void (*invoke)(void* ref);
    void* helper;
};

// the all-important 0-valued dispatch event
enum class DispatchEvent : uint16_t {
    lambdaInvoke = 0
};

// allows you to enqueue arbitrary lambdas of code to run serially on a FreeRTOS event queue
// to integrate support for this in a particular QueueHandle_t process loop, allocate the first event field as a uint16_t event type with "0" reserved for this function
// if the first uint16_t is 0, cast the event to a CallableEvent* cevt, then invoke: cevt->invoke(cevt->helper);
template <typename Callable>
void dispatch_async(QueueHandle_t queue, Callable && callable)
{
    struct Helper
    {
        Helper(Callable && callable) : mCallable(std::move(callable)) {}
        Callable mCallable; 
        void invoke()
        {
            mCallable();
            delete this;
        }
        static void staticInvoke(void* ref)
        {
            static_cast<Helper*>(ref)->invoke();
        }
    };

    CallableEvent evt;
    evt.type = (uint16_t)DispatchEvent::lambdaInvoke;
    evt.helper = (void*)new Helper(std::move(callable));
    evt.invoke = Helper::staticInvoke;
    BaseType_t ret = xQueueSend(queue, &evt, 0);
    assert(ret == pdTRUE);
}