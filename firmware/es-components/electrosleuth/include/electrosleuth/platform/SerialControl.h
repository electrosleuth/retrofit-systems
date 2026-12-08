//
//  Created by Jay Coggin on 9/25/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "esp_ota_ops.h"
#include "nlohmann/json.hpp"
#include "../utility/Timer.h"

#include <array>
#include <memory>

namespace es {

class SerialConntrolServer
{
public:

    // this needs to be a multiple of 6 (for base64) and a multiple of 16 (for flash write alignment with encryption on)
    static constexpr uint16_t kBase64ChunkSize = 1024;

    // this needs to be enough to hold the above payload + other fields in the JSON
    static constexpr uint16_t kMaxRxMsgSize = 1200;

    static_assert(kBase64ChunkSize * 6 % 8 == 0);
    static constexpr uint16_t kRawChunkSize = kBase64ChunkSize * (6 / 8);
    static constexpr uint16_t kUARTRxDriverBufferSize = 256;
    static constexpr uint16_t kUARTTxDriverBufferSize = 256;

    SerialConntrolServer();

    void addHandler(std::string domain, std::function<void(nlohmann::json const&)> cmd);

    nlohmann::json processMessage(nlohmann::json const& input);

private:

    enum class OTAState : uint8_t {
        idle,
        receiving,
        rebooting,
    };

    void runRxTask();
    nlohmann::json handleRxMessage(nlohmann::json const& msg);
    static std::vector<uint8_t> base64_decode(std::string const& encoded_string);

    std::array<uint8_t, kMaxRxMsgSize> mRxBuffer;
    std::array<uint8_t, kBase64ChunkSize> mRawRxBuffer;
    OTAState mOTAState = OTAState::idle;
    esp_ota_handle_t mOTAHandle;
    esp_partition_t const* mOTAWritingPart;
    uint32_t mOTAImageSize;
    uint32_t mOTAWriteOffset;
    std::unique_ptr<Timer> mOTATimeoutTimer;
};

class OTAManager
{
public:

};

}