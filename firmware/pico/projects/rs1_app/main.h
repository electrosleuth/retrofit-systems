//
//  Created by Jay Coggin on 11/22/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "app_statics.h"
#include "electrosleuth/platform/static_rtos.h"
#include "NVSOnboard.h"
#include "rbci_interface.h"
#include "electrosleuth/bluetooth/rbci.h"

#include <memory>

void main_task_run(void *arg);
void rbci_async_rx_callback(es::Framer_Error error, uint8_t const* data, uint16_t len);
void temp_sensor_timer_cb(void* arg);

struct Main_Task_Event {
    enum class Type : uint8_t {
        rbci_async_rx
    } type;

    union {
        struct {
            uint16_t size;
            uint8_t payload[BT_UART_MAX_ASYNC_RX_MSG_SIZE];
        } rbci_async_rx;
    };
};

struct App_Context {

    NVSOnboard* nvs;

    RadioID radio_id;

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

    rbci::Interface <
        BT_UART_IDX,
        BT_UART_BAUD_RATE,
        BT_UART_TX_PIN,
        BT_UART_RX_PIN,
        BT_UART_MAX_TX_MSG_SIZE,
        BT_UART_MAX_RX_MSG_SIZE,
        rbci_async_rx_callback
    > bt;

    STimer <
        TEMP_SENSOR_POLL_TIMER_NAME,
        1000, // poll interval in milliseconds
        true, // repeat
        temp_sensor_timer_cb
    > internal_temp_timer;

    uint8_t btm_version_major;
    uint8_t btm_version_minor;
    uint16_t btm_version_patch;
};