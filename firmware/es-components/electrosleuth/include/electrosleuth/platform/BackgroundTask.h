//
//  Created by Jay Coggin on 12/16/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <functional>

namespace es {

struct background_task_conf_t {
    uint16_t stack_size;
    uint8_t priority;
};

void background_task_init(background_task_conf_t const& conf);

void background_task_run(std::function<void()> work);

}