//
//  Created by Jay Coggin on 4/16/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>


enum {
    // *********** sent from the bare metal TWAC core ***********

    // TWAC clocks are stable and we are starting in normal operation. Begin monitoring for clock changes
    TWAC_TASK_EVENT_CLOCKS_STABLE,

    // audio stream format has been determined, initialize codec(s)
    TWAC_TASK_EVENT_AUDIO_FORMAT_DETERMINED,

    // No central device detected, entering passthrough mode. Monitor for central device connection
    TWAC_TASK_EVENT_PASSTHROUGH_MODE_STARTED,

    // Valid audio has started flowing to the SAI. Codecs can be started/unmuted
    TWAC_TASK_EVENT_AUDIO_FLOW_STARTED,

    // TWAC control message received from central
    TWAC_TASK_EVENT_TWAC_RX,

    // *********** sent from within the RTOS core ***********
    TWAC_TASK_EVENT_UART_RX,
    TWAC_TASK_EVENT_GPIO_IRQ,
    TWAC_TASK_EVENT_CLOCKS_ACQUIRED,
    TWAC_TASK_EVENT_CENTRAL_CONN_DETECTED,
    TWAC_TASK_EVENT_LAST
};

struct TWACMainTaskEvent {

    uint32_t type;

    struct UARTRx {
        uint8_t bytes[16];
        uint8_t count;
    };
    struct GPIOIrq {
        uint8_t pin;
        uint32_t events;
    };
    struct I2CSniffRx {
        uint32_t word;
    };
    struct ShiftRegSniffRx {
        uint32_t word;
    };
    struct TWACRx {
        uint8_t payload[16];
        uint8_t size;
    };
    struct VendorEvent {
        uint8_t size;
        uint8_t payload[32];
    };
    struct ClocksStableEvent {
        uint32_t mclkFreq;
        uint32_t bclkFreq;
        uint32_t lrclkFreq;
        int8_t mclkPin;
        int8_t bclkPin;
        int8_t lrclkPin;
    };
    struct AudioFormatDetermined {
        uint32_t sampleRate;
        uint16_t mclkMultiplier;
        uint8_t bitDepth;
        uint16_t numChannels;
    };

    union {
        UARTRx uartRx;
        GPIOIrq gpioIrq;
        I2CSniffRx i2cSniffRx;
        ShiftRegSniffRx shiftRegSniffRx;
        TWACRx twacRx;
        VendorEvent vendorEvt;
        ClocksStableEvent clocksStable;
        AudioFormatDetermined audioFormat;
    };
};

static constexpr uint16_t kControlMessageMaxSizeBytes = 32;

enum class LogEventCode : uint16_t {
    incompleteControlMessageRx,
    firstValidMsgReceived,
    frameRxHeartbeat,
    i2sStreamStarting,
    i2sRxUnderrun,
    twacControlMessageSent,
    rxDMAOverrun,
    invalidFrameReceived,
    missedDMADeadline,
    pioFIFOError,
    memoryStompDebug
};

struct VendorTaskEvent {
    uint32_t opcode;
    uint8_t payload[64];
};

struct  __attribute__((packed)) TWAC2RTOSEvent {
    enum class Type {
        logEvent,
        mainTaskEvent,
        vendorTaskEvent,
    };
    Type type;

    struct LogEvent {
        LogEventCode evtCode;
        uint32_t arg1;
        uint32_t arg2;
        uint32_t arg3;
        uint32_t arg4;
        uint32_t arg5;
    };

    union {
        LogEvent logEvt;
        TWACMainTaskEvent mainTaskEvent;
        VendorTaskEvent vendorTaskEvent;
    };
};

struct RTOS2TWACEvent {
    enum class Type {
        sendControlMessage,
    };
    Type type;

    struct TxControlMessge {
        uint8_t size;
        uint8_t payload[kControlMessageMaxSizeBytes];
    };

    union {
        TxControlMessge txMsg;
    };
};