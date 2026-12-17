//
//  static_rtos.h
//
//  Created by Jay Coggin on 2/19/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#ifdef RPI_PICO_PLATFORM
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"
#else
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"
#endif

#include <array>

// Utility classes to create FreeRTOS objects statically using template parameters

// TASK
template<const char* NAME,
        std::size_t STACK_DEPTH,
        std::size_t TASK_PRIORITY,
        TaskFunction_t TASK_FUNCTION>
class STask
{
public:
    void init(void* arg = nullptr)
    {
        _task_handle = xTaskCreateStatic(TASK_FUNCTION, NAME, STACK_DEPTH, arg, TASK_PRIORITY, _stack.data(), &_task_buffer);
    }

    TaskHandle_t operator()() const
    {
        return _task_handle;
    }

private:
    StaticTask_t _task_buffer;
    std::array<StackType_t, STACK_DEPTH> _stack __attribute__((aligned(32)));
    TaskHandle_t _task_handle;
};

// ALIGNED TASK
template<const char* NAME,
        std::size_t STACK_DEPTH,
        std::size_t TASK_PRIORITY,
        std::size_t STACK_ALIGNMENT,
        TaskFunction_t TASK_FUNCTION>
class __attribute__((aligned(STACK_ALIGNMENT))) STask_Aligned
{
public:
    void init(void* arg = nullptr)
    {
        _task_handle = xTaskCreateStatic(TASK_FUNCTION, NAME, STACK_DEPTH, arg, TASK_PRIORITY, _stack.data(), &_task_buffer);
    }

    TaskHandle_t operator()() const
    {
        return _task_handle;
    }

private:
    StaticTask_t _task_buffer;
    std::array<StackType_t, STACK_DEPTH> _stack __attribute__((aligned(STACK_ALIGNMENT)));
    TaskHandle_t _task_handle;
};

// QUEUE
template<std::size_t tNumElements,
        std::size_t tElementSize>
class SQueue
{
public:
    void init()
    {
        mQueueHandle = xQueueCreateStatic(tNumElements, tElementSize, mStorage.data(), &mQueueBuffer);
    }

    QueueHandle_t operator()() const
    {
        return mQueueHandle;
    }

private:
    StaticQueue_t mQueueBuffer;
    std::array<uint8_t, tNumElements * tElementSize> mStorage;
    QueueHandle_t mQueueHandle;
};

// TIMER
template<
    const char* NAME,
    std::size_t tPeriod_ms,
    bool tRepeat,
    void (*tCallback)(void* arg)
    >
class STimer
{
public:

    void init(void* arg = nullptr)
    {
        mCallbackArg = arg;
        mTimer = xTimerCreateStatic(NAME, pdMS_TO_TICKS(tPeriod_ms), tRepeat ? pdTRUE : pdFALSE, this, s_timer_callback, &mTimerBuffer);
    }

    void start()
    {
        xTimerStart(mTimer, 0);
    }

    void stop()
    {
        xTimerStop(mTimer, 0);
    }

    bool is_active()
    {
        return xTimerIsTimerActive(mTimer) != pdFALSE;
    }

    void set_period_and_restart(uint32_t period_ms)
    {
        xTimerChangePeriod(mTimer, pdMS_TO_TICKS(period_ms), 100);
    }

private:
    static void s_timer_callback(TimerHandle_t timer)
    {
        STimer* _this = static_cast<STimer*>(pvTimerGetTimerID(timer));
        _this->timer_callback();
    }

    void timer_callback()
    {
        tCallback(mCallbackArg);
    }

    TimerHandle_t mTimer;
    StaticTimer_t mTimerBuffer;
    void* mCallbackArg = nullptr;
};

class SBinary_Semaphore {
public:
    void init() {
        _handle = xSemaphoreCreateBinaryStatic(&_sem_buffer);
    }

    SemaphoreHandle_t operator()() const {
        return _handle;
    }

    void give() {
        xSemaphoreGive(_handle);
    }

    bool take(TickType_t ms_to_wait) {
        return xSemaphoreTake(_handle, pdMS_TO_TICKS(ms_to_wait)) == pdTRUE;
    }

private:
    StaticSemaphore_t _sem_buffer;
    SemaphoreHandle_t _handle;
};

// MUTEX
class SMutex {
public:
    void init() {
        _handle = xSemaphoreCreateMutexStatic(&_sem_buffer);
    }

    SemaphoreHandle_t operator()() const {
        return _handle;
    }

    bool lock(TickType_t ms_to_wait = portMAX_DELAY) {
        return xSemaphoreTake(_handle, pdMS_TO_TICKS(ms_to_wait)) == pdTRUE;
    }

    void unlock() {
        xSemaphoreGive(_handle);
    }

private:
    StaticSemaphore_t _sem_buffer;
    SemaphoreHandle_t _handle;
};

// RAII mutex guard — holds the lock until it goes out of scope
class SMutex_Lock {
public:
    explicit SMutex_Lock(SMutex& mutex, TickType_t ms_to_wait = portMAX_DELAY)
        : _mutex(mutex), _locked(mutex.lock(ms_to_wait)) {}

    ~SMutex_Lock() {
        if (_locked) {
            _mutex.unlock();
        }
    }

    bool acquired() const { return _locked; }

    // non-copyable
    SMutex_Lock(SMutex_Lock const&) = delete;
    SMutex_Lock& operator=(SMutex_Lock const&) = delete;

private:
    SMutex& _mutex;
    bool _locked;
};
