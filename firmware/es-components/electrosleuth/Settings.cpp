//
//  Created by Jay Coggin on 8/26/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/Settings.h"
#include "electrosleuth/LogTags.h"
#include "utility/PersistentStore.h"
#include "bluetooth/BLEServer.h"
#include "platform/FactoryReset.h"

#include <assert.h>
#include <unordered_set>

using namespace std;

namespace es {
namespace settings {


static bool isSetting(Entry const& e)
{
    return holds_alternative<Setting>(e);
}

class SettingsCore
{
public:
    SettingsCore(Config const& conf)
        : mNVSStorage("usrset")
        , mEntriesStart(conf.settingsStart)
    {
        if (conf.eraseAll) {
            eraseAll();
        }

        factoryReset::registerHandler([this]() {
            eraseAll();
        });
    }

    void addListener(SettingsChangedHandler changeHandler)
    {
        mChangeHandlers.push_back(changeHandler);
    }

    std::optional<SettingsValue> getSettingValue(string const& key)
    {
        Setting const* setting = getSetting(key);
        std::optional<SettingsValue> sv = std::nullopt;
        if (setting) {
            visit([this, key, &sv](auto&& v) {
                auto value = mNVSStorage.get<decltype(v.minVal)>(key);
                if (value.first == ESP_OK) {
                    sv = value.second;
                } else {
                    sv = v.defaultVal;
                }
            }, *setting);
        }
        return sv;
    }

    void setSetting(string key, SettingsValue value)
    {
        Setting const* setting = getSetting(key);
        if (setting) {
            visit([this, key, value](auto&& v) {
                auto typedValue = get<decltype(v.minVal)>(value);
                auto err = mNVSStorage.set<decltype(v.minVal)>(v.nvsKey, typedValue);
                if (err != ESP_OK) {
                    eloge(kSettingsLogTag, "Failed to persist setting {}: {}", key, esp_err_to_name(err));
                    return;
                }
                elogi(kSettingsLogTag, "Applied setting {} = {}", key, typedValue);

                for (auto const& handler : mChangeHandlers) {
                    handler(key.c_str(), value);
                }
            }, *setting);
        } else {
            elogw(kSettingsLogTag, "Unknown settings key: {}", key);
        }
    }

    void applyFromNVS()
    {
        unordered_set<string> nonDefaultKeys;

        // iterate through our NVS domain entries and gather the keys with non-default values
        mNVSStorage.iterateEntries([this, &nonDefaultKeys](string key) {
            nonDefaultKeys.insert(key);
        });

        // do an initial iteration pass through the static table and set default values if we don't have a non-default value in NVS
        Entry const* e = mEntriesStart;
        while (!holds_alternative<Sentinnel>(*e)) {
            if (isSetting(*e)) {
                auto set = get<Setting>(*e);
                visit([this, nonDefaultKeys](auto&& v) {
                    if (nonDefaultKeys.find(v.nvsKey) == nonDefaultKeys.end()) {
                        for (auto const& handler : mChangeHandlers) {
                            handler(v.nvsKey, v.defaultVal);
                        }
                    }
                }, set);
            }
            e++;
        }

        // iterate through our NVS domain entries and apply any user changes on top
        mNVSStorage.iterateEntries([this](string key) {

            // lookup the setting for this key we found so we know how to read it
            Setting const* setting = getSetting(key);
            if (setting) {
                visit([this, key](auto&& v) {
                    auto value = mNVSStorage.get<decltype(v.minVal)>(key);
                    assert(value.first == ESP_OK);
                    for (auto const& handler : mChangeHandlers) {
                        handler(key.c_str(), value.second);
                    }
                }, *setting);
            }
        });
    }

    void eraseAll()
    {
        mNVSStorage.eraseAll();
    }

    void registerBLEService()
    {
        ble::addJSONRPCHandler("settings", [this](string method, nlohmann::json const& params, nlohmann::json& result) -> optional<ble::Error> {
            return handleJSONRPC(method, params, result);
        });
    }

    Entry const* getSettingsTable()
    {
        return mEntriesStart;
    }

    optional<ble::Error> handleJSONRPC(string method, nlohmann::json const& params, nlohmann::json& result)
    {
        if (method == "getAll") {
            result["settings"] = getJSONSettingsRepresentation();
            return std::nullopt;
        } else if (method == "set") {
            if (!params.contains("key") || !params["key"].is_string()){
                return make_pair(-1, "Missing or non-string \"key\" field");
            }
            string key = params["key"].get<string>();
            Setting const* setting = getSetting(key);
            if (!setting) {
                return make_pair(-1, "Unknown settings key");
            }
            if (!params.contains("value") || (!params["value"].is_boolean() && !params["value"].is_number())) {
                return make_pair(-1, "Missing or invalid \"value\" field");
            }
            visit([this, key, params](auto&& v) {
                setSetting(key, SettingsValue(params["value"].get<decltype(v.minVal)>()));
            }, *setting);
        }
        return nullopt;
    }

    nlohmann::json getJSONSettingsRepresentation()
    {
        // iterate through our settings struct adding entries
        nlohmann::json settingsCollection;

        Entry const* e = mEntriesStart;
        while (!holds_alternative<Sentinnel>(*e)) {
            if (!isSetting(*e)) {
                e++;
                continue;
            }

            auto& set = get<Setting>(*e);
            string typeStr = "unknown";
            if (holds_alternative<NumSetting<bool>>(set)) {
                typeStr = "bool";
            } else if (holds_alternative<NumSetting<int>>(set)) {
                typeStr = "int";
            } else if (holds_alternative<NumSetting<float>>(set)) {
                typeStr = "float";
            }

            visit([this, &settingsCollection, typeStr](auto&& v) {
                nlohmann::json settingJSON;

                settingJSON["type"] = typeStr;
                settingJSON["name"] = v.name;
                settingJSON["min"] = v.minVal;
                settingJSON["max"] = v.maxVal;
                settingJSON["step"] = v.stepSize;
                if (strlen(v.unitName)) {
                    settingJSON["unit"] = v.unitName;
                }
                if (v.numDecPlaces) {
                    settingJSON["numdec"] = v.numDecPlaces;
                }
                if (v.getEnumName) {
                    vector<string> enumNames;
                    for (int i = v.minVal; i <= v.maxVal; i++) {
                        enumNames.push_back(v.getEnumName(i));
                    }
                    settingJSON["enums"]  = enumNames;
                }
                auto sv = getSettingValue(v.nvsKey);
                if (sv) {
                    visit([this, &settingJSON](auto&& v) {
                        settingJSON["value"] = v;
                    }, *sv);
                } else {
                    settingJSON["value"] = v.defaultVal;
                }

                settingsCollection[v.nvsKey] = settingJSON;
            }, set);
            e++;
        }
        return settingsCollection;
    }

    Setting const* getSetting(string const& nvsKey)
    {
        Entry const* e = mEntriesStart;
        Setting const* setting = nullptr;
        while (!holds_alternative<Sentinnel>(*e) && !setting) {
            if (isSetting(*e)) {
                auto& set = get<Setting>(*e);
                visit([this, nvsKey, &setting, e](auto&& v) {
                    if (string(v.nvsKey) == nvsKey) {
                        setting = &get<Setting>(*e);
                        return;
                    }
                }, set);
            }
            e++;
        }
        return setting;
    }

private:

    std::vector<SettingsChangedHandler> mChangeHandlers;
    es::PersistentStore mNVSStorage;
    Entry const* mEntriesStart;
};

static unique_ptr<SettingsCore> sSettingsCore = nullptr;

void init(Config const& conf)
{
    sSettingsCore = make_unique<SettingsCore>(conf);
}

void addListener(SettingsChangedHandler changeHandler)
{
    assert(sSettingsCore);
    sSettingsCore->addListener(changeHandler);
}

Setting const* getSettingEntry(std::string key)
{
    assert(sSettingsCore);
    return sSettingsCore->getSetting(key);
}

std::optional<SettingsValue> getSettingValue(std::string key)
{
    assert(sSettingsCore);
    return sSettingsCore->getSettingValue(key);
}

void setSetting(std::string key, SettingsValue value)
{
    assert(sSettingsCore);
    sSettingsCore->setSetting(key, value);
}

void applyFromNVS()
{
    assert(sSettingsCore);
    sSettingsCore->applyFromNVS();
}

void registerBLEService()
{
    assert(sSettingsCore);
    sSettingsCore->registerBLEService();
}

Entry const* getSettingsTable()
{
    assert(sSettingsCore);
    return sSettingsCore->getSettingsTable();
}

}
}