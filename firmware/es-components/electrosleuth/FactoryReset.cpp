//
//  FactoryReset.cpp
//
//  Created by Jay Coggin on 5/30/22.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "platform/FactoryReset.h"
#include "bluetooth/BLEServer.h"
#include "electrosleuth/LogTags.h"

#include <vector>


namespace es {
namespace factoryReset {

using namespace std;

class Manager
{
public:

    void registerHandler(Handler handler)
    {
        mHandlers.push_back(handler);
    }

    void registerPreStartHook(Handler handler)
    {
        mPreStartHook = handler;
    }

    void triggerReset()
    {
        if (mPreStartHook) {
            mPreStartHook();
        }
        for (auto& handler : mHandlers) {
            handler();
        }
    }

    void registerBLEService()
    {
        ble::addJSONRPCHandler("factoryReset", [this](string method, nlohmann::json const& params, nlohmann::json& result) -> optional<ble::Error> {
            if (method == "trigger") {
                elogi(kFactoryResetLogTag, "Factory reset triggered, initiating...");
                triggerReset();
                elogi(kFactoryResetLogTag, "Factory reset complete, restart to take effect");
                return nullopt;
            }

            return make_pair(-1, emio::format("Unknown method: \"{}\"", method));
        });
    }

private:
    vector<Handler> mHandlers;
    Handler mPreStartHook = nullptr;
};

unique_ptr<Manager> sFRManager = nullptr;

void init()
{
    if (!sFRManager) {
        sFRManager = make_unique<Manager>();
    }
}
void registerHandler(Handler handler)
{
    init();
    sFRManager->registerHandler(handler);
}
void registerPreStartHook(Handler handler)
{
    init();
    sFRManager->registerPreStartHook(handler);
}

void triggerReset()
{
    init();
    sFRManager->triggerReset();
}
void registerBLEService()
{
    init();
    sFRManager->registerBLEService();
}

}
}