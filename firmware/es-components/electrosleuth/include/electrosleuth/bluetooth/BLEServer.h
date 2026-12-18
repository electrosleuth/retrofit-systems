//
//  Created by Jay Coggin on 11/3/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "esp_bt_defs.h"

#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <fstream>
#include <array>
#include <string>
#include <optional>

namespace es {
namespace ble {

using UUID = std::array<uint8_t, 16>;
using Error = std::pair<int, std::string>;
using JSONRPCHandler = std::function<std::optional<Error>(std::string method, nlohmann::json const& params, nlohmann::json& result)>;
using BinaryDataHandler = std::function<void(uint8_t const* data, uint16_t len)>;

struct Config {

    std::string deviceName;
    uint8_t serviceUUID[ESP_UUID_LEN_128];
    uint8_t characteristicUUID_JSONRPC[ESP_UUID_LEN_128];
    uint8_t characteristicUUID_Binary[ESP_UUID_LEN_128];
};

void startServer(Config const&);

struct State {
    uint32_t maxMessageSize;
};

State getState();

void addJSONRPCHandler(std::string domain, JSONRPCHandler handler);

void addBinaryDataHandler(uint8_t domain, BinaryDataHandler handler);

void send(nlohmann::json const& msg);

void sendFile(uint8_t domain, std::shared_ptr<std::ifstream> binaryFile);

void setDisabled(bool disabled);

}   // namespace ble
}   // namespace es