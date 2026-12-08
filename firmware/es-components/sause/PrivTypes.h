//
//  PrivTypes.h
//
//  Created by Jay Coggin on 5/19/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "GainSmoother.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdint.h>
#include <functional>
#include <string>

namespace sause {

struct ClientRenderContext
{
    uint32_t completionNotifyMask;
};

struct SharedClientRenderCtx
{
    float** inputBuffers;
    float** outputBuffers;
    float* prevOutputRefBuffer;
    uint16_t numFrames;
    Timestamp timestamp; 
    TaskHandle_t completionNotifyTask;
    uint8_t* scratchBuffer;
    uint16_t scratchBufferSize;
};

// C-style function pointer for the client render callback
using ClientRenderCallback = void (*)(SharedClientRenderCtx const* sharedCtx, void* userArg);

enum class ClientRTTaskNotifyValue : uint32_t {

    // issued by the server to trigger the client to run
    run,

    // issued by the client when destructing
    exit
};

namespace server {

QueueHandle_t getMessageQueue();
QueueHandle_t getRealtimeQueue();

enum class ClientState : uint8_t {
    deactivated,            // REMOVE
    foregroundPending,
    allocationPending,
    activated,
    fadeOutPending,
    deallocationPending
};

struct RTClientCtx
{
    RTClientCtx(uint32_t sampleRate)
        : gainSmoother(sampleRate, 1000.f /* dB/sec ramp rate */)
    {
    }
    ClientRenderContext clientCtx;
    sause::Format format;
    ClientRenderCallback renderCallback;
    void* renderUserArg;
    QueueHandle_t msgQueue;
    GainSmoother gainSmoother;
    uint16_t sessionId;
    ClientState state;
};

}   // namespace server

namespace msg {

struct ToServer
{
    enum class Type : uint8_t {
        // sent from client to server msg queue
        volumeChangeRequest,

        // sent from client directly to server rt queue
        activate,
        allocated,
        deactivate,
        deallocated,

        // sent from server rt queue to server msg queue
        xrunReport,

        muteChangeRequest,
    };
    Type type;

    struct VolumeChange {
        float volumedB;
    };

    struct Activate {
        char name[16];
        Format format;
        ClientRenderCallback renderCallback;
        void* renderUserArg;
        QueueHandle_t returnMsgQueue;
    };

    struct Allocated {
        uint16_t sessionId;
    };

    struct Deactivate {
        uint16_t sessionId;
    };

    struct Deallocated {
        uint16_t sessionId;
    };

    struct XRunReport {
        enum class Type : uint8_t {
            dmaRxOverrun,
            dmaTxUnderrun,
            clientMissedDeadline
        };
        Type type;
        uint16_t sessionId;
    };

    struct MuteChange {
        bool mute;
    };

    union {
        Activate activate;
        Allocated allocated;
        Deactivate deactivate;
        Deallocated deallocated;
        VolumeChange volumeChange;
        XRunReport xrun;
        MuteChange mute;
    };
};

struct ToClient
{
    enum class Type : uint8_t {
        allocate,
        deallocate,
    };
    Type type;

    struct Allocate {
        Error error;
        uint16_t sessionId;
        server::Format serverFormat;
        SharedClientRenderCtx const* sharedCtx;
        ClientRenderContext* renderCtx;
    };

    struct Deallocate {

        // reason client was deactivated
        enum class Reason : uint8_t {
            clientInitiated,
            foregroundOvertaken,
        };

        Reason reason;
    };

    union {
        Allocate allocate;
        Deallocate deallocate;
    };
};

}   // namespace msg
}   // namespace sause