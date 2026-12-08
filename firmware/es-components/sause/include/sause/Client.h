//
//  Client.h
//
//  Created by Jay Coggin on 5/19/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "Types.h"
#include "ESP32Allocators.h"

#include <stdint.h>
#include <string>
#include <functional>
#include <memory>
#include <utility>

namespace sause {

class ClientImpl;

class Client
{
public:
    struct Config
    {
        std::string name;

        // number of bytes to allocate for the audio render callback stack. Simple loopback callbacks can get away
        // with 3KB or less, but DSP or otherwise stack-intensive callbacks may require more - watch for stack overflows!
        uint32_t renderCallbackStackSize;

        // if a synchronous sample-rate-converter needs to be put in place between the client and server, this sets the number
        // of filter taps used in our polyphase filter bank. The lower, the cheaper it is CPU & RAM-wise, at the expense of quality
        // 24 is reasonably good for Hi-Fi, 8 might be fine for telephony
        uint8_t srcNumTaps = 24;

        // use David Bryant's sinc-based ASRC instead of polyphase FIR SRC
        bool davidBryantMode = false;

        bool forceInternalSRCRAM = false;
    };

    using AllocationHandler = std::function<void(Error error, uint32_t serverSampleRate, uint16_t serverBufferSize)>;
    struct Callbacks
    {
        std::function<void(Error error, uint32_t serverSampleRate, uint16_t serverBufferSize)> allocate;
        std::function<void(float** inputs, float** outputs, uint16_t num_samples, Timestamp const& ts)> process;
        std::function<void(void)> deallocate;
    };

    Client(Config const& conf, Callbacks& callbacks, Format const& fmt);
    ~Client();

    void setVolume(float voldB);

    static ServerInfo getServerInfo();

    // to be used only during the clients render call.
    // This buffer will be at least 2 * C * S * sizeof(float) bytes large, where:
    //                                      C = maximum number of either input or output channels a client can open
    //                                      S = bufferSize of server, available through getServerInfo()
    // NOTE: you should cache this buffer pointer/size as needed to a member variable at the time of your allocation callback - it is not safe to to call this
    // from the realtime thread. It will be constant for an activation session
    std::pair<uint8_t*, uint16_t> getScratchBuffer();

    // NOTE: you should cache this buffer pointer to a member variable at the time of your allocation callback - it is not safe to to call this
    // from the realtime thread. It will be constant for an activation session
    float const* getMonoSystemOutputReference();

    bool isDeallocated();

private:
    ClientImpl* mImpl;
};

}   // namespace sause