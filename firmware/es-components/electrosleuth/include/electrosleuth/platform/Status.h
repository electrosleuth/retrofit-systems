//
//  Created by Jay Coggin on 9/29/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <optional>
#include <vector>
#include <map>
#include "nlohmann/json.hpp"

namespace es {
namespace status {

using Value = std::variant<int, float, bool, std::string>;

struct Attribute {

    Attribute(std::string k, std::string n) : key(k), name(n) {}

    std::string key;
    std::string name;
};

using ValueMap = std::map<std::string, Value>;

using ProviderFunc = std::function<void(ValueMap&)>;

void registerProvider(std::vector<Attribute> attributes, ProviderFunc provider);

// std::optional<Value> get(std::string key);

nlohmann::json getJSONRepresentation();

ValueMap getAll();

void registerBLEService();

}   // namespace status
}   // namespace es