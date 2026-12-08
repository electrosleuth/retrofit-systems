//
//  PersistentStore.h
//
//  Created by Jay Coggin on 3/15/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "utility/PersistentStore.h"
#include <utility>
#include <functional>

namespace es {

using namespace std;

PersistentStore::PersistentStore(string domain)
    : mDomain(domain)
{
    ESP_ERROR_CHECK(nvs_open(domain.c_str(), NVS_READWRITE, &mNVSHandle));
}

PersistentStore::~PersistentStore()
{
    nvs_close(mNVSHandle);
}

void PersistentStore::eraseKey(std::string key)
{
    ESP_ERROR_CHECK(nvs_erase_key(mNVSHandle, key.c_str()));
}

void PersistentStore::eraseAll()
{
    ESP_ERROR_CHECK(nvs_erase_all(mNVSHandle));
}

esp_err_t PersistentStore::setBytes(std::string key, uint8_t const* data, uint16_t len)
{
    esp_err_t err = nvs_set_blob(mNVSHandle, key.c_str(), data, len);
    if (err == ESP_OK) {
        err = nvs_commit(mNVSHandle);
    }
    return err;
}

std::pair<esp_err_t, std::vector<uint8_t>> PersistentStore::getBytes(std::string key)
{
    size_t reqSize;
    std::vector<uint8_t> data;
    esp_err_t err = nvs_get_blob(mNVSHandle, key.c_str(), NULL, &reqSize);
    if (err == ESP_OK) {
        data.resize(reqSize);
        err = nvs_get_blob(mNVSHandle, key.c_str(), data.data(), &reqSize);
    }
    return std::make_pair(err, data);
}

}   // namespace electrosleuth