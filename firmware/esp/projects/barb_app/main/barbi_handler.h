//
//  barbi_handler.h
//
//  Created by Jay Coggin on 12/5/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "main.h"
#include "electrosleuth/media/Endpoint.h"
#include "electrosleuth/media/MediaCenter.h"
#include "electrosleuth/platform/Platform.h"
#include "electrosleuth/platform/static_rtos.h"
#include "UISoundSource.h"
#include "magic_enum/magic_enum.hpp"

#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

namespace barbi {

class Request_Handler 
{
public:

    void init(App_Context* ctx) {
        _ctx = ctx;
        _ui_sound_delay_timer.init("ui_snd_dly", this);
    }

    uint16_t handle_message(uint8_t const* payload, uint16_t payload_len, uint8_t* rsp_buffer, uint16_t rsp_buffer_len) {
        Opcode opcode(payload[0]);
        uint8_t const* args_start = payload + 1;
        uint16_t args_len = payload_len - 1;

        assert(rsp_buffer != nullptr);
        assert(rsp_buffer_len >= 2); // at least two bytes for the opcode and error code

        if (opcode.is_response) {
            elogi(BARBI_LOG_TAG, "Received response message, but this handler only processes requests");
            return error_result(Error::invalid_reqrsp_flag);
        }

        // modify opcode for response and place at start of response buffer
        opcode.is_response = true;
        rsp_buffer[0] = opcode.encode();

        // save the pointer and size of the response buffer, sub-handler functions will copy into this buffer on return
        // using the success_result function
        _rsp_args_buffer = rsp_buffer + 1;           // skip the first byte, where the response opcode is stored
        _rsp_args_buffer_len = rsp_buffer_len - 1;

        switch (opcode.domain) {
            case Domain::media:
                return handle_barbi_media_request(static_cast<barbi::Media_Method>(opcode.method), args_start, args_len);
            case Domain::system:
                return handle_barbi_system_request(static_cast<barbi::System_Method>(opcode.method), args_start, args_len);
            case Domain::integration:
                return handle_barbi_integration_request(static_cast<barbi::Integration_Method>(opcode.method), args_start, args_len);
            default:
                elogw(BARBI_LOG_TAG, "Unhandled BARBI domain: {}", static_cast<int>(opcode.domain));
                return error_result(Error::invalid_domain);
        }
    }

private:

    uint16_t error_result(Error error)
    {
        // first byte after opcode in a response is the error code
        _rsp_args_buffer[0] = static_cast<uint8_t>(error);
        return 2;
    }

    uint16_t success_result(uint8_t const* rsp_args, uint16_t rsp_args_len)
    {
        assert(rsp_args_len <= _rsp_args_buffer_len - 1);

        // first byte after opcode in a response is the error code
        _rsp_args_buffer[0] = static_cast<uint8_t>(Error::none);

        // copy into our response args buffer
        if (rsp_args) {
            std::copy(rsp_args, rsp_args + rsp_args_len, _rsp_args_buffer + 1);
        }

        return 2 + rsp_args_len; // 2 bytes for the opcode and error code, plus the length of the response args
    }

    void issue_transport_ctl_cmd(barbi::media::Transport_Ctl action) {
        switch (action) {
            case barbi::media::Transport_Ctl::play:
                es::media::execute(es::media::Command(es::media::cmd::Play()));
                break;
            case barbi::media::Transport_Ctl::pause:
                es::media::execute(es::media::Command(es::media::cmd::Pause()));
                break;
            case barbi::media::Transport_Ctl::next_track:
                es::media::execute(es::media::Command(es::media::cmd::Next()));
                break;
            case barbi::media::Transport_Ctl::previous_track:
                es::media::execute(es::media::Command(es::media::cmd::Previous()));
                break;
            default:
                break;
        }
    }

    void handle_barbi_transport_ctl_request(barbi::media::Transport_Ctl_Req_Args const* args) {

        switch (args->action) {
            case barbi::media::Transport_Ctl::play:
            case barbi::media::Transport_Ctl::pause:
            case barbi::media::Transport_Ctl::next_track:
            case barbi::media::Transport_Ctl::previous_track:
                if (args->pre_delay_ms > 0) {
                    elogi("Transport ctl {} cmd received, pre-delay: {}ms", magic_enum::enum_name(args->action), args->pre_delay_ms);
                    _next_transport_ctl = args->action;
                    _transport_ctl_delay_timer.set_period_and_restart(args->pre_delay_ms);
                } else {
                    issue_transport_ctl_cmd(args->action);
                }
                break;
            default:
                elogw("Unhandled transport control action: {}", magic_enum::enum_name(args->action));
                break;
        }
    }

    uint16_t handle_barbi_media_request(barbi::Media_Method method, uint8_t const* data, uint16_t len) {
        switch (method) {
            case barbi::Media_Method::transport_ctl: {
                if (len < sizeof(barbi::media::Transport_Ctl_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                auto* args = reinterpret_cast<const barbi::media::Transport_Ctl_Req_Args*>(data);
                handle_barbi_transport_ctl_request(args);
                return success_result(nullptr, 0);
            }
            case barbi::Media_Method::play_ui_sound: {
                if (len < sizeof(barbi::media::Play_UI_Sound_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                auto* args = reinterpret_cast<const barbi::media::Play_UI_Sound_Req_Args*>(data);

                if (static_cast<uint8_t>(args->sound_id) >= static_cast<uint8_t>(es::UI_Sound::_END)) {
                    return error_result(Error::invalid_args);
                }
                _next_sound = static_cast<es::UI_Sound>(args->sound_id);
                _next_sound_volume = args->gain_tenth_db / 10.0f;
                _ui_sound_delay_timer.set_period_and_restart(args->pre_delay_ms);

                return success_result(nullptr, 0);
            }
            case barbi::Media_Method::select_source: {
                if (len < sizeof(barbi::media::Select_Source_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                auto* args = reinterpret_cast<const barbi::media::Select_Source_Req_Args*>(data);
                es::media::selectSource(args->source);
                return success_result(nullptr, 0);
            }
            default:
                elogw(BARBI_LOG_TAG, "Unhandled media method: {}", static_cast<int>(method));
                return error_result(Error::invalid_method);
        }
    }

    uint16_t handle_barbi_integration_request(barbi::Integration_Method method, uint8_t const* data, uint16_t len) {
        switch (method) {
            case barbi::Integration_Method::report_supported_hosts: {
                constexpr size_t report_header_len =
                    offsetof(barbi::integration::Report_Supported_Hosts_Req_Args, hosts);
                constexpr size_t host_header_len =
                    offsetof(barbi::integration::Host_Info, name);

                if (len < report_header_len) {
                    return error_result(Error::insufficient_args_len);
                }

                uint16_t num_hosts;
                memcpy(&num_hosts, data, sizeof(num_hosts));
                if (num_hosts > (len - report_header_len) / host_header_len) {
                    return error_result(Error::invalid_args);
                }

                std::vector<App_Context::Supported_Host> supported_hosts;
                supported_hosts.reserve(num_hosts);

                size_t offset = report_header_len;
                for (uint16_t i = 0; i < num_hosts; i++) {
                    if (len - offset < host_header_len) {
                        return error_result(Error::insufficient_args_len);
                    }

                    uint32_t encoded_host_id;
                    memcpy(&encoded_host_id, data + offset, sizeof(encoded_host_id));
                    size_t const name_len = data[offset + sizeof(encoded_host_id)];
                    offset += host_header_len;

                    if (name_len > len - offset) {
                        return error_result(Error::insufficient_args_len);
                    }

                    supported_hosts.push_back({
                        rhid::Id(encoded_host_id),
                        std::string(reinterpret_cast<char const*>(data + offset), name_len)
                    });
                    offset += name_len;

                    auto const& host = supported_hosts.back();
                    elogi(BARBI_LOG_TAG, "Supported host[{}]: 0x{:08X} ({})",
                        i,
                        host.host_id.as_uint32(),
                        host.host_name
                    );
                }

                if (offset != len) {
                    return error_result(Error::invalid_args);
                }

                _ctx->supported_hosts = std::move(supported_hosts);
                elogi(BARBI_LOG_TAG, "Received {} supported host(s)", num_hosts);
                return success_result(nullptr, 0);
            }
            default:
                elogw(BARBI_LOG_TAG, "Unhandled integration method: {}", static_cast<int>(method));
                return error_result(Error::invalid_method);
        }
    }

    uint16_t handle_barbi_system_request(barbi::System_Method method, uint8_t const* data, uint16_t len) {
        switch (method) {
            case barbi::System_Method::checkin: {
                if (len < sizeof(barbi::system::Checkin_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                auto* args = reinterpret_cast<const barbi::system::Checkin_Req_Args*>(data);
                _ctx->host_id = args->host_id;
                _ctx->ric_fw_version = emio::format("{}.{}.{}", args->ric_version_major, args->ric_version_minor, args->ric_version_patch);
                _ctx->signal_ric_checkin();
                elogi(BARBI_LOG_TAG, "RIC checked in:");
                elogi(BARBI_LOG_TAG, "    RIC version = {}. Host ID = 0x{:X}:0x{:X}", _ctx->ric_fw_version, static_cast<uint16_t>(_ctx->host_id.vid), _ctx->host_id.mid);
                elogi(BARBI_LOG_TAG, "    BT name = {}. Host name = {}", args->bt_name, args->host_name);
                
                // Save changed Bluetooth and host names for the next startup.
                std::string bt_name(args->bt_name);
                auto stored_bt_name = _ctx->nvs->get<std::string>(NVS_KEY_BT_NAME);
                if (stored_bt_name.first != ESP_OK || stored_bt_name.second != bt_name) {
                    _ctx->nvs->set(NVS_KEY_BT_NAME, bt_name);
                }

                std::string host_name(args->host_name);
                auto stored_host_name = _ctx->nvs->get<std::string>(NVS_KEY_HOST_NAME);
                if (stored_host_name.first != ESP_OK || stored_host_name.second != host_name) {
                    _ctx->nvs->set(NVS_KEY_HOST_NAME, host_name);
                }

                barbi::system::Checkin_Rsp_Args rsp_args = {
                    .barb_version_major = PROJECT_VERSION_MAJOR,
                    .barb_version_minor = PROJECT_VERSION_MINOR,
                    .barb_version_patch = PROJECT_VERSION_PATCH,
                };
                return success_result(reinterpret_cast<uint8_t*>(&rsp_args), sizeof(rsp_args));
            }
            case barbi::System_Method::power_down: {
                if (len < sizeof(barbi::system::Power_Down_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                elogi(BARBI_LOG_TAG, "Power down request received from host processor");

                // stop all media sources
                es::media::stop();

                // disconnect BT classic profiles and don't allow ourselves to be connectable
                es::platform::setBluetoothDiscoverable(false);
                es::a2dp::execute(es::media::Command(es::media::cmd::Disconnect()));

                // stop rendering audio alltogether
                sause::server::stop();

                // pause shortly for asynchronous BT actions to take effect
                vTaskDelay(pdMS_TO_TICKS(200));

                elogi(BARBI_LOG_TAG, "Power down preparation complete");

                break;
            }
            case barbi::System_Method::report_telemetry: {
                if (len < sizeof(barbi::system::Report_Telemetry_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                auto args = reinterpret_cast<barbi::system::Report_Telemetry_Req_Args const*>(data);

                // save to our cache for asynchronous status reporting
                _ctx->ric_internal_temp_cc = args->ric_internal_temp_cc;
                _ctx->ntc_temp_cc = args->ntc_temp_cc;
                break;
            }
            default:
                elogw(BARBI_LOG_TAG, "Unhandled system method: {}", static_cast<int>(method));
                return error_result(Error::invalid_method);
        }
        return success_result(nullptr, 0);
    }

    uint8_t* _rsp_args_buffer = nullptr;
    uint16_t _rsp_args_buffer_len = 0;

    App_Context* _ctx = nullptr;

    void ui_sound_delay_timer_fired() {
        es::uisound_trigger(_next_sound, _next_sound_volume);
        _next_sound = es::UI_Sound::_END;
    }

    static void _ui_sound_delay_timer_fired(void* arg) {
        static_cast<Request_Handler*>(arg)->ui_sound_delay_timer_fired();
    }

    STimer <
        500,    // delay in milliseconds, we'll change this later
        false,  // repeat
        _ui_sound_delay_timer_fired
    > _ui_sound_delay_timer;

    es::UI_Sound _next_sound = es::UI_Sound::_END;
    float _next_sound_volume = 0.0f;

    void transport_ctl_delay_timer_fired() {
        elogi("Issuing delayed transport ctl: {}", magic_enum::enum_name(_next_transport_ctl));
        issue_transport_ctl_cmd(_next_transport_ctl);
        _next_transport_ctl = barbi::media::Transport_Ctl::none;
    }
    static void _transport_ctl_delay_timer_fired(void* arg) {
        static_cast<Request_Handler*>(arg)->transport_ctl_delay_timer_fired();
    }

    STimer <
        500,    // delay in milliseconds, we'll change this later
        false,  // repeat
        _transport_ctl_delay_timer_fired
    > _transport_ctl_delay_timer;

    barbi::media::Transport_Ctl _next_transport_ctl = barbi::media::Transport_Ctl::none;
};

}   // namespace barbi