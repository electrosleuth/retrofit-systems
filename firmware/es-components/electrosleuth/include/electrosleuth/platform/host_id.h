//
//  host_id.h
//
//  Created by Jay Coggin on 12/6/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>
#include <type_traits>

namespace rhid {

enum class Vendor : uint16_t {
    special,
    alpine,
    audi,
    becker,
    bmw,
    chrysler,
    ferrari,
    ford,
    generic,
    gm,
    honda,
    jaguar,
    land_rover,
    lexus,
    mazda,
    mercedes,
    nissan,
    porsche,
    saab,
    toyota,
    volkswagen,
    volvo
};

enum class Special_Model : uint16_t {
    none
};

enum class Becker_Model : uint16_t {
    unknown,
    be780
};

enum class Mercedes_Model : uint16_t {
    unknown,
    cm2191
};

namespace detail {

template <typename Model, bool = std::is_enum<Model>::value>
struct is_model_id : std::false_type {};

template <typename Model>
struct is_model_id<Model, true>
    : std::is_same<typename std::underlying_type<Model>::type, uint16_t> {};

} // namespace detail

template <typename Model>
struct model_vendor {
    static const bool defined = false;
};

// --------- ADD THIS CODE SNIPPET FOR EACH NEW VENDOR ------------
template <>
struct model_vendor<Becker_Model> {
    static const bool defined = true;
    static constexpr Vendor value() { return Vendor::becker; }
};
// --------- END SNIPPET FOR BECKER ------------

template <>
struct model_vendor<Special_Model> {
    static const bool defined = true;
    static constexpr Vendor value() { return Vendor::special; }
};

template <>
struct model_vendor<Mercedes_Model> {
    static const bool defined = true;
    static constexpr Vendor value() { return Vendor::mercedes; }
};

struct Id {

    // vendor ID
    Vendor vid;

    // model ID
    uint16_t mid;

    template <typename Model,
              typename std::enable_if<detail::is_model_id<Model>::value
                                      && model_vendor<Model>::defined, int>::type = 0>
    constexpr Id(Model m)
        : vid(model_vendor<Model>::value()), mid(static_cast<uint16_t>(m)) {}

    constexpr Id() : vid(Vendor::special), mid(static_cast<uint16_t>(Special_Model::none)) {}
    constexpr Id(uint32_t id)
        : vid(static_cast<Vendor>((id >> 16) & 0xFFFF)), mid(id & 0xFFFF) {}

    Id& operator=(uint32_t id) {
        vid = static_cast<Vendor>((id >> 16) & 0xFFFF);
        mid = id & 0xFFFF;
        return *this;
    }

    constexpr uint32_t as_uint32() const {
        return (static_cast<uint32_t>(vid) << 16) | mid;
    }

    char const* name() const {
        switch (vid) {
            case Vendor::special:
                if (static_cast<Special_Model>(mid) == Special_Model::none)
                    return "None";
                return "Special Unknown Model";
            case Vendor::becker:
                switch (static_cast<Becker_Model>(mid)) {
                    case Becker_Model::be780:
                        return "Becker BE780";
                    default:
                        return "Becker Unknown Model";
                }
                break;
            case Vendor::mercedes:
                switch (static_cast<Mercedes_Model>(mid)) {
                    case Mercedes_Model::cm2191:
                        return "Mercedes CM2191";
                    default:
                        return "Mercedes Unknown Model";
                }
                break;
            default:
                break;
        }
        return "UNKNOWN HOST";
    }
};

} // namespace rhid