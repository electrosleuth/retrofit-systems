//
//  Created by Jay Coggin on 2/12/23.
//  SPDX-FileCopyrightText: 2023 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include "../platform/Button.h"

#include <functional>

namespace es {
namespace ui {

enum class Request {
    enterForeground,
    exitForeground,
    exitForegroundFromTimeout,
    renderDisplay
};

enum class Event {
    enteringForeground,
    exitedForeground
};

template <typename Display>
class Application
{
public:
    virtual void onButtonEvent(Button button, bool pressed) = 0;

    virtual void onAppEvent(Event event) {};

    virtual void renderDisplay(Display* displayContext) = 0;
};

using RequestInvoker = std::function<void(Request)>;

}
}