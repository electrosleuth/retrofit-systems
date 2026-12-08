//
//  Created by Jay Coggin on 9/29/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/Status.h"
#include "bluetooth/BLEServer.h"

#include <map>

using namespace std;

namespace es {
namespace status {

std::vector<ProviderFunc> sProviders;
std::vector<Attribute> sAttributes;

void registerProvider(std::vector<Attribute> attributes, ProviderFunc provider)
{
    sProviders.push_back(provider);

    // add the entries from this provider to our list of attributes
    sAttributes.insert(sAttributes.end(), attributes.begin(), attributes.end());
}

ValueMap getAll()
{
    ValueMap vm;
    for (auto& provider : sProviders) {
        provider(vm);
    }
    return vm;
}

nlohmann::json getJSONRepresentation()
{
    auto vm = getAll();

    // iterate through our settings struct adding entries
    nlohmann::json statusCollection;
    for (auto& [key, value] : vm) {
        nlohmann::json statusJSON;

        std::string typeStr;
        if (holds_alternative<bool>(value)) {
            typeStr = "b";
        } else if (holds_alternative<int>(value)) {
            typeStr = "i";
        } else if (holds_alternative<float>(value)) {
            typeStr = "f";
        } else if (holds_alternative<string>(value)) {
            typeStr = "s";
        }
        statusJSON["tp"] = typeStr;

        visit([&statusJSON](auto&& v) {
            statusJSON["val"] = v;
        }, value);

        statusCollection[key] = statusJSON;
    }
    return statusCollection;
}

nlohmann::json getJSONAttributesRepresentation()
{
    // iterate through our settings struct adding entries
    nlohmann::json attributesCollection;
    for (auto& att : sAttributes) {
        nlohmann::json attJSON;
        attJSON["name"] = att.name;
        attributesCollection[att.key] = attJSON;
    }
    return attributesCollection;
}

optional<ble::Error> handleJSONRPC(string method, nlohmann::json const& params, nlohmann::json& result)
{
    if (method == "getAll") {
        result["status"] = getJSONRepresentation();
        return std::nullopt;
    }
    if (method == "getAttributes") {
        result["attributes"] = getJSONAttributesRepresentation();
        return std::nullopt;
    }
    return nullopt;
}

void registerBLEService()
{
    ble::addJSONRPCHandler("status", [](string method, nlohmann::json const& params, nlohmann::json& result) -> optional<ble::Error> {
        return handleJSONRPC(method, params, result);
    });
}

}   // namespace status
}   // namespace es