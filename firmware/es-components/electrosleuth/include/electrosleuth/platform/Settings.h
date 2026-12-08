//
//  Created by Jay Coggin on 8/26/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <array>
#include <optional>

#include "emio/emio.hpp"

namespace es {
namespace settings {

static constexpr uint16_t kMaxFriendyNameLen = 31;
static constexpr uint8_t kMaxNVSKeyLen = 15;

struct SettingBase {
    SettingBase(std::string key, std::string friendlyName)
    {
        assert(key.size() <= kMaxNVSKeyLen);
        assert(friendlyName.size() <= kMaxFriendyNameLen);

        std::copy(key.begin(), key.end(), nvsKey);
        std::copy(friendlyName.begin(), friendlyName.end(), name);
        nvsKey[key.size()] = '\0';
        name[friendlyName.size()] = '\0';
    }

    char nvsKey[kMaxNVSKeyLen + 1];
    char name[kMaxFriendyNameLen + 1];
};

struct Nav {

    Nav(std::string n)
    {
        assert(n.size() <= kMaxFriendyNameLen);
        std::copy(n.begin(), n.end(), name);
        name[n.size()] = '\0';
    }
    std::string getDisplayString(int v) { return "NAV";}
    char name[kMaxFriendyNameLen + 1];
};

template<typename T>
struct NumSetting : public SettingBase {

    NumSetting(std::string key, std::string n, T min = 0, T max = 1, T def = 0, char const* (*gen)(T index) = nullptr, T step = T(1), T dm = T(1), uint8_t ndp = 0, std::string u = "")
        : SettingBase(key, n), minVal(min), maxVal(max), defaultVal(def), getEnumName(gen), stepSize(step), displayMultiplier(dm), numDecPlaces(ndp)
    {
        assert(u.size() < sizeof(unitName));
        std::copy(u.begin(), u.end(), unitName);
        unitName[u.size()] = '\0';
    }

    std::string getDisplayString(T value) const;

    T minVal;
    T maxVal;
    T defaultVal;
    char const* (*getEnumName)(T index);
    T stepSize;
    T displayMultiplier;
    uint8_t numDecPlaces;
    char unitName[4];
};

template<>
inline std::string NumSetting<float>::getDisplayString(float value) const
{
    float dispVal = value * displayMultiplier;
    emio::format_spec const spec{.precision = numDecPlaces};
    std::string dispStr;
    if (strlen(unitName)) {
        dispStr = emio::format("{:f} {}", spec.with(dispVal), unitName);
        dispStr = emio::format("{:>7}", dispStr);        // align right with units
    } else {
        dispStr = emio::format("{:f}", spec.with(dispVal));
        dispStr = emio::format("{:>6} ", dispStr);       // align right with single char space with no units
    }
    return dispStr;
}

template<>
inline std::string NumSetting<bool>::getDisplayString(bool value) const
{
    return emio::format("{:>7}", value ? "Yes" : "No");
}

template<>
inline std::string NumSetting<int>::getDisplayString(int value) const
{
    int dispVal = value * displayMultiplier;
    std::string dispStr;
    if (getEnumName) {
        dispStr = getEnumName(value);
        dispStr = emio::format("{:>7}", dispStr);    // align right
    } else if (strlen(unitName)) {
        dispStr = emio::format("{} {}", dispVal, unitName);
        dispStr = emio::format("{:>7}", dispStr);    // align right with units
    } else {
        dispStr = emio::format("{}", dispVal);
        dispStr = emio::format("{:>6} ", dispStr);    // align right with single char space with no units
    }
    return dispStr;
}

struct Pop {};
struct Sentinnel {};

using Setting = std::variant<NumSetting<float>, NumSetting<int>, NumSetting<bool>>;
using Entry = std::variant<Nav, Pop, Setting, Sentinnel>;

using SettingsValue = std::variant<float, int, bool>;
using SettingsChangedHandler = std::function<void(const char* key, SettingsValue value)>;

struct Config {
    bool eraseAll;
    Entry const* settingsStart;
};

void init(Config const& conf);

void addListener(SettingsChangedHandler onSettingChange);

Setting const* getSettingEntry(std::string key);
std::optional<SettingsValue> getSettingValue(std::string key);
void setSetting(std::string key, SettingsValue value);

void applyFromNVS();

void registerBLEService();

// get the start of the settings table
Entry const* getSettingsTable();

}
}