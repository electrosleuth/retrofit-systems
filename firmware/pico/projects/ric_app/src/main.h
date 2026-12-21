//
//  Created by Jay Coggin on 11/22/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "app_statics.h"
#include "electrosleuth/platform/static_rtos.h"
#include "NVSOnboard.h"
#include "barbi_interface.h"
#include "electrosleuth/bluetooth/barbi.h"

#include <memory>

void main_task_run(void *arg);
void barbi_async_rx_callback(es::Framer_Error error, uint8_t const* data, uint16_t len);
void temp_sensor_timer_cb(void* arg);

struct Main_Task_Event {
    enum class Type : uint8_t {
        barbi_async_rx,
        temp_sensor_timer_fired
    } type;

    union {
        struct {
            uint16_t size;
            uint8_t payload[BT_UART_MAX_ASYNC_RX_MSG_SIZE];
        } barbi_async_rx;
    };
};

struct App_Context {

    NVSOnboard* nvs;

    rhid::Id host_id;

    SQueue <
        MAIN_TASK_QUEUE_DEPTH,
        sizeof(Main_Task_Event)
    > main_queue;

    STask <
        MAIN_TASK_NAME,
        MAIN_TASK_STACK_SIZE_WORDS,
        MAIN_TASK_PRIORITY,
        main_task_run
    > main_task;

    epp::GPIO_Server<
        0 // core 0
    > gpio;

    barbi::Interface <
        BT_UART_IDX,
        BT_UART_BAUD_RATE,
        BT_UART_TX_PIN,
        BT_UART_RX_PIN,
        BT_UART_MAX_TX_MSG_SIZE,
        BT_UART_MAX_RX_MSG_SIZE,
        barbi_async_rx_callback
    > bt;

    STimer <
        READ_TEMPS_TIMER_NAME,
        500, // poll interval in milliseconds
        true, // repeat
        temp_sensor_timer_cb
    > read_temps_timer;

    uint8_t barb_version_major;
    uint8_t barb_version_minor;
    uint16_t barb_version_patch;
};