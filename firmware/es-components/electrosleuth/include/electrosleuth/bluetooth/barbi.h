//
//  barbi.h
//
//  Created by Jay Coggin on 12/3/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#pragma once

#include <stdint.h>
#include <array>
#include "electrosleuth/platform/host_id.h"
#include "electrosleuth/media/MediaCenter.h"

// Bluetooth Audio Retrofit Bridge Interface (BARBI)
// Defines the messages sent between the RIC (RP2040) and BARB (ESP32)
namespace barbi {

enum class Error : uint8_t {
    none,
    timeout,
    insufficient_args_len,
    invalid_reqrsp_flag,
    invalid_domain,
    invalid_method,
    invalid_args,
};

enum class Domain : uint8_t {
    system,
    integration,
    connection,
    media,
};

enum class System_Method : uint8_t {
    barb_booted,
    checkin,
    power_down,
    report_telemetry,
    factory_reset,
    reboot
};

enum class Integration_Method : uint8_t {
    report_supported_hosts,
    set_host
};

enum class Media_Method : uint8_t {
    transport_ctl,
    a2dp_state_change,
    play_ui_sound,
    select_source
};

// An opcode byte is composed of: [ 4 bit domain | 3 bit method | 1 bit request/response ]
struct Opcode {
    Domain domain;
    uint8_t method;
    bool is_response;

    Opcode(uint8_t opcode) {
        domain = static_cast<Domain>((opcode >> 4) & 0x0F);
        method = (opcode >> 1) & 0x07;
        is_response = (opcode & 0x01) != 0;
    }

    Opcode(Domain domain, uint8_t method, bool is_response)
        : domain(domain), method(method), is_response(is_response) {}

    uint8_t encode() const {
        return (((static_cast<uint8_t>(domain) & 0x0F) << 4) | ((method & 0x07) << 1) | (is_response ? 1 : 0));
    }
};

namespace system {

    struct Checkin_Req_Args {
        uint8_t ric_version_major;
        uint8_t ric_version_minor;
        uint16_t ric_version_patch;
        uint32_t host_id;
        char host_name[48];
        char bt_name[48];
    } __attribute__((packed));

    struct Checkin_Rsp_Args {
        uint8_t barb_version_major;
        uint8_t barb_version_minor;
        uint16_t barb_version_patch;
    } __attribute__((packed));

    struct Power_Down_Req_Args {
        uint8_t reserved;
    } __attribute__((packed));

    struct Report_Telemetry_Req_Args {
        int16_t ric_internal_temp_cc;
        int16_t ntc_temp_cc;
    } __attribute__((packed));
}

namespace integration {

    struct Host_Info {
        uint32_t host_id;
        uint8_t name_length;
        char name[1];
    } __attribute__((packed));

    struct Report_Supported_Hosts_Req_Args {
        uint16_t num_hosts;
        Host_Info hosts[1];
    } __attribute__((packed));

    struct Set_Host_Req_Args {
        uint32_t host_id;
    } __attribute__((packed));

}

namespace media {

    enum class Transport_Ctl : uint8_t {
        none,
        play,
        pause,
        next_track,
        previous_track
    };

    struct Transport_Ctl_Req_Args {
        Transport_Ctl action;

        // Pre-delay before executing the transport control action, in milliseconds
        uint16_t pre_delay_ms;
        uint8_t arg;
    } __attribute__((packed));

    enum class Transport_State : uint8_t {
        unknown,
        playing,
        paused,
        fastForwarding,
        rewinding
    };

    struct A2DP_State_Change_Notification_Args {
        bool connected;
        Transport_State transport;
        uint8_t connected_dev_addr[6];
        uint16_t artist_str_len;
        uint16_t album_str_len;
        uint16_t track_str_len;
        // followed by artist, album, and track strings of the specified lengths
        char strings[1];

    } __attribute__((packed));

    struct Play_UI_Sound_Req_Args {
        es::UI_Sound sound_id;
        uint16_t pre_delay_ms;
        int16_t gain_tenth_db;
    } __attribute__((packed));

    struct Select_Source_Req_Args {
        es::media::Source source;
    } __attribute__((packed));
}

}