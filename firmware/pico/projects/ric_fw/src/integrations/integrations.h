//
//  Created by Jay Coggin on 3/27/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <array>
#include <memory>

#include "mercedes_cm2191/mercedes_cm2191.h"
#include "mercedes_be780/mercedes_be780.h"

using Integration_App_Factory = std::unique_ptr<Integration_App> (*)(App_Context*);
struct Integration_Registration {
    rhid::Id host_id;
    Integration_App_Factory create;
};
template <typename App>
std::unique_ptr<Integration_App> create_integration_app(App_Context* ctx) {
    return std::make_unique<App>(ctx);
}

// Add supported integrations here
inline constexpr std::array<Integration_Registration, 3> INTEGRATION_REGISTRATIONS{{
    {rhid::Id(rhid::Special_Model::none), nullptr},
    {rhid::Id(rhid::Becker_Model::be780), &create_integration_app<be780::App>},
    {rhid::Id(rhid::Mercedes_Model::cm2191), &create_integration_app<cm2191::App>},
}};

inline Integration_Registration const* find_integration_registration(rhid::Id host_id) {
    auto const encoded_id = host_id.as_uint32();
    for (auto const& integration : INTEGRATION_REGISTRATIONS) {
        if (integration.host_id.as_uint32() == encoded_id)
            return &integration;
    }

    return nullptr;
}

inline std::unique_ptr<Integration_App> create_integration_app(rhid::Id host_id, App_Context* ctx) {
    auto const* registration = find_integration_registration(host_id);
    if (registration == nullptr || registration->create == nullptr)
        return nullptr;

    return registration->create(ctx);
}