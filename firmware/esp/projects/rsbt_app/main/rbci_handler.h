//
//  rbci_handler.h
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

#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

namespace rbci {

class Request_Handler 
{
public:


    void init(App_Context* ctx) {
        _ctx = ctx;
    }

    uint16_t handle_message(uint8_t const* payload, uint16_t payload_len, uint8_t* rsp_buffer, uint16_t rsp_buffer_len) {
        Opcode opcode(payload[0]);
        uint8_t const* args_start = payload + 1;
        uint16_t args_len = payload_len - 1;

        assert(rsp_buffer != nullptr);
        assert(rsp_buffer_len >= 2); // at least two bytes for the opcode and error code

        if (opcode.is_response) {
            elogi(RBCI_LOG_TAG, "Received response message, but this handler only processes requests");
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
                return handle_rbci_media_request(static_cast<rbci::Media_Method>(opcode.method), args_start, args_len);
            case Domain::system:
                return handle_rbci_system_request(static_cast<rbci::System_Method>(opcode.method), args_start, args_len);
            case Domain::integration:
                return handle_rbci_integration_request(static_cast<rbci::Integration_Method>(opcode.method), args_start, args_len);
            default:
                elogw(RBCI_LOG_TAG, "Unhandled RBCI domain: {}", static_cast<int>(opcode.domain));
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

    void handle_rbci_transport_ctl_request(rbci::media::Transport_Ctl_Req_Args const* args) {
        switch (args->action) {
            case rbci::media::Transport_Ctl::play:
                elogi(RBCI_LOG_TAG, "PLAY cmd received");
                es::media::execute(es::media::Command(es::media::cmd::Play()));
                break;
            case rbci::media::Transport_Ctl::pause:
                elogi(RBCI_LOG_TAG, "PAUSE cmd received");
                es::media::execute(es::media::Command(es::media::cmd::Pause()));
                break;
            case rbci::media::Transport_Ctl::next_track:
                elogi(RBCI_LOG_TAG, "NEXT TRACK cmd received");
                es::media::execute(es::media::Command(es::media::cmd::Next()));
                break;
            case rbci::media::Transport_Ctl::previous_track:
                elogi(RBCI_LOG_TAG, "PREVIOUS TRACK cmd received");
                es::media::execute(es::media::Command(es::media::cmd::Previous()));
                break;
            default:
                elogw(RBCI_LOG_TAG, "Unhandled transport control action: {}", static_cast<int>(args->action));
                break;
        }
    }

    uint16_t handle_rbci_media_request(rbci::Media_Method method, uint8_t const* data, uint16_t len) {
        switch (method) {
            case rbci::Media_Method::transport_ctl: {
                if (len >= sizeof(rbci::media::Transport_Ctl_Req_Args)) {
                    auto* args = reinterpret_cast<const rbci::media::Transport_Ctl_Req_Args*>(data);
                    handle_rbci_transport_ctl_request(args);
                }
                return success_result(nullptr, 0);
            }
            default:
                elogw(RBCI_LOG_TAG, "Unhandled media method: {}", static_cast<int>(method));
                return error_result(Error::invalid_method);
        }
    }
    uint16_t handle_rbci_integration_request(rbci::Integration_Method method, uint8_t const* data, uint16_t len) {
        switch (method) {
            case rbci::Integration_Method::report_supported_hosts: {
                constexpr size_t report_header_len =
                    offsetof(rbci::integration::Report_Supported_Hosts_Req_Args, hosts);
                constexpr size_t host_header_len =
                    offsetof(rbci::integration::Host_Info, name);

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
                    elogi(RBCI_LOG_TAG, "Supported host[{}]: 0x{:08X} ({})",
                        i,
                        host.host_id.as_uint32(),
                        host.host_name
                    );
                }

                if (offset != len) {
                    return error_result(Error::invalid_args);
                }

                _ctx->supported_hosts = std::move(supported_hosts);
                elogi(RBCI_LOG_TAG, "Received {} supported host(s)", num_hosts);
                return success_result(nullptr, 0);
            }
            default:
                elogw(RBCI_LOG_TAG, "Unhandled integration method: {}", static_cast<int>(method));
                return error_result(Error::invalid_method);
        }
    }

    uint16_t handle_rbci_system_request(rbci::System_Method method, uint8_t const* data, uint16_t len) {
        switch (method) {
            case rbci::System_Method::checkin: {
                if (len < sizeof(rbci::system::Checkin_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                auto* args = reinterpret_cast<const rbci::system::Checkin_Req_Args*>(data);
                _ctx->host_id = args->host_id;
                _ctx->rcu_fw_version = emio::format("{}.{}.{}", args->rcu_version_major, args->rcu_version_minor, args->rcu_version_patch);
                _ctx->signal_rcu_checkin();
                elogi(RBCI_LOG_TAG, "RCU checked in:");
                elogi(RBCI_LOG_TAG, "    RCU version = {}. Host ID = 0x{:X}:0x{:X}", _ctx->rcu_fw_version, static_cast<uint16_t>(_ctx->host_id.vid), _ctx->host_id.mid);
                elogi(RBCI_LOG_TAG, "    BT name = {}. Host name = {}", args->bt_name, args->host_name);
                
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

                rbci::system::Checkin_Rsp_Args rsp_args = {
                    .btm_version_major = PROJECT_VERSION_MAJOR,
                    .btm_version_minor = PROJECT_VERSION_MINOR,
                    .btm_version_patch = PROJECT_VERSION_PATCH,
                };
                return success_result(reinterpret_cast<uint8_t*>(&rsp_args), sizeof(rsp_args));
            }
            case rbci::System_Method::power_down: {
                if (len < sizeof(rbci::system::Power_Down_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                elogi(RBCI_LOG_TAG, "Power down request received from host processor");

                // stop all media sources
                es::media::stop();

                // disconnect BT classic profiles and don't allow ourselves to be connectable
                es::platform::setBluetoothDiscoverable(false);
                es::a2dp::execute(es::media::Command(es::media::cmd::Disconnect()));

                // stop rendering audio alltogether
                sause::server::stop();

                // pause shortly for asynchronous BT actions to take effect
                vTaskDelay(pdMS_TO_TICKS(200));

                elogi(RBCI_LOG_TAG, "Power down preparation complete");

                break;
            }
            case rbci::System_Method::report_telemetry: {
                if (len < sizeof(rbci::system::Report_Telemetry_Req_Args)) {
                    return error_result(Error::insufficient_args_len);
                }
                auto args = reinterpret_cast<rbci::system::Report_Telemetry_Req_Args const*>(data);

                // save to our cache for asynchronous status reporting
                _ctx->rcu_internal_temp_cc = args->rcu_internal_temp_cc;
                _ctx->ntc_temp_cc = args->ntc_temp_cc;
                break;
            }
            default:
                elogw(RBCI_LOG_TAG, "Unhandled system method: {}", static_cast<int>(method));
                return error_result(Error::invalid_method);
        }
        return success_result(nullptr, 0);
    }

    uint8_t* _rsp_args_buffer = nullptr;
    uint16_t _rsp_args_buffer_len = 0;

    App_Context* _ctx = nullptr;
};

}   // namespace rbci