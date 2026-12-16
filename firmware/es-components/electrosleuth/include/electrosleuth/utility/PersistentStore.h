//
//  PersistentStore.h
//
//  Created by Jay Coggin on 3/15/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "nvs.h"

#include <string>
#include <utility>
#include <vector>

namespace es
{

static constexpr char kLastSourceKey[] = "lastSrc";

enum class LastSource : uint8_t {
    tuner,
    bluetoothClassic,
    auxRear,
    auxFront,
    usbFront
};

class PersistentStore
{
public:
    PersistentStore(std::string domain);
    ~PersistentStore();

    void eraseKey(std::string key);
    void eraseAll();

    template<typename T>
    std::pair<esp_err_t, T> get(std::string key);

    template<typename T>
    esp_err_t set(std::string key, T value);

    esp_err_t setBytes(std::string key, uint8_t const* data, uint16_t len);
    std::pair<esp_err_t, std::vector<uint8_t>> getBytes(std::string key);

    template<typename Callable>
    void iterateEntries(Callable&& callable)
    {
        nvs_iterator_t it;
        esp_err_t err = nvs_entry_find("nvs", mDomain.c_str(), NVS_TYPE_ANY, &it);
        while(it && err == ESP_OK) {
            nvs_entry_info_t info;
            nvs_entry_info(it, &info); // Can omit error check if parameters are guaranteed to be non-NULL
            callable(info.key);
            err = nvs_entry_next(&it);
        }
        nvs_release_iterator(it);
    }

private:
    std::string mDomain;
    nvs_handle_t mNVSHandle;
};

template<>
inline std::pair<esp_err_t, float> PersistentStore::get<float>(std::string key)
{
    int32_t rawVal = 0;
    esp_err_t err = nvs_get_i32(mNVSHandle, key.c_str(), &rawVal);
    float fVal = (float)rawVal / 1000.f;
    return std::pair<esp_err_t, float>(err, fVal);
}

template<>
inline std::pair<esp_err_t, uint32_t> PersistentStore::get<uint32_t>(std::string key)
{
    uint32_t uintVal = 0;
    esp_err_t err = nvs_get_u32(mNVSHandle, key.c_str(), &uintVal);
    return std::pair<esp_err_t, uint32_t>(err, uintVal);
}

template<>
inline std::pair<esp_err_t, int> PersistentStore::get<int>(std::string key)
{
    int32_t intVal = 0;
    esp_err_t err = nvs_get_i32(mNVSHandle, key.c_str(), &intVal);
    return std::pair<esp_err_t, int>(err, intVal);
}

template<>
inline std::pair<esp_err_t, bool> PersistentStore::get<bool>(std::string key)
{
    uint8_t bVal = 0;
    esp_err_t err = nvs_get_u8(mNVSHandle, key.c_str(), &bVal);
    return std::pair<esp_err_t, bool>(err, (bool)bVal);
}

template<>
inline std::pair<esp_err_t, uint8_t> PersistentStore::get<uint8_t>(std::string key)
{
    uint8_t val = 0;
    esp_err_t err = nvs_get_u8(mNVSHandle, key.c_str(), &val);
    return std::pair<esp_err_t, uint8_t>(err, val);
}

template<>
inline std::pair<esp_err_t, uint64_t> PersistentStore::get<uint64_t>(std::string key)
{
    uint64_t val = 0;
    esp_err_t err = nvs_get_u64(mNVSHandle, key.c_str(), &val);
    return std::pair<esp_err_t, uint64_t>(err, val);
}

template<>
inline std::pair<esp_err_t, std::string> PersistentStore::get<std::string>(std::string key)
{
    size_t len = 0;
    esp_err_t err = nvs_get_str(mNVSHandle, key.c_str(), nullptr, &len);
    std::string str;
    if (err == ESP_OK) {
        std::vector<char> strBuffer(len);
        err = nvs_get_str(mNVSHandle, key.c_str(), strBuffer.data(), &len);
        if (err == ESP_OK) {
            str.assign(strBuffer.data(), len > 0 ? len - 1 : 0);
        }
    }
    return std::pair<esp_err_t, std::string>(err, str);
}

// allows you to 3 decimal places of precision, meaning you can store values between +/- 2.1 million
template<>
inline esp_err_t PersistentStore::set<float>(std::string key, float value)
{
    int32_t rawVal = value * 1000.f;
    auto current = get<int>(key);
    if (current.first == ESP_OK && current.second == rawVal) {
        return ESP_OK;
    }
    esp_err_t err = nvs_set_i32(mNVSHandle, key.c_str(), rawVal);
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

template<>
inline esp_err_t PersistentStore::set<uint8_t>(std::string key, uint8_t value)
{
    auto current = get<uint8_t>(key);
    if (current.first == ESP_OK && current.second == value) {
        return ESP_OK;
    }
    esp_err_t err = nvs_set_u8(mNVSHandle, key.c_str(), value);
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

template<>
inline esp_err_t PersistentStore::set<int>(std::string key, int value)
{
    auto current = get<int>(key);
    if (current.first == ESP_OK && current.second == value) {
        return ESP_OK;
    }
    esp_err_t err = nvs_set_i32(mNVSHandle, key.c_str(), value);
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

template<>
inline esp_err_t PersistentStore::set<uint32_t>(std::string key, uint32_t value)
{
    auto current = get<uint32_t>(key);
    if (current.first == ESP_OK && current.second == value) {
        return ESP_OK;
    }
    esp_err_t err = nvs_set_u32(mNVSHandle, key.c_str(), value);
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

template<>
inline esp_err_t PersistentStore::set<bool>(std::string key, bool value)
{
    auto current = get<bool>(key);
    if (current.first == ESP_OK && current.second == value) {
        return ESP_OK;
    }
    esp_err_t err = nvs_set_u8(mNVSHandle, key.c_str(), value);
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

template<>
inline esp_err_t PersistentStore::set<uint64_t>(std::string key, uint64_t value)
{
    auto current = get<uint64_t>(key);
    if (current.first == ESP_OK && current.second == value) {
        return ESP_OK;
    }
    esp_err_t err = nvs_set_u64(mNVSHandle, key.c_str(), value);
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

template<>
inline esp_err_t PersistentStore::set<std::string>(std::string key, std::string value)
{
    auto current = get<std::string>(key);
    if (current.first == ESP_OK && current.second == value) {
        return ESP_OK;
    }
    esp_err_t err = nvs_set_str(mNVSHandle, key.c_str(), value.c_str());
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

} // namespace electrosleuth
