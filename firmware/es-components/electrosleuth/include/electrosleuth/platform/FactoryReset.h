//
//  FactoryReset.h
//
//  Created by Jay Coggin on 5/30/22.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <string>
#include <functional>
#include <memory>

namespace es {
namespace factoryReset {

using Handler = std::function<void(void)>;

void registerPreStartHook(Handler handler);

void registerHandler(Handler handler);

void triggerReset();

void registerBLEService();


}
}