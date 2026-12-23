//
//  Created by Jay Coggin on 12/2/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "pico_platform.h"
#include "elog/elog.h"
#include "electrosleuth/platform/static_rtos.h"
#include "electrosleuth/media/MediaCenter.h"

#include <hardware/uart.h>
#include <cstddef>
#include <cstring>
#include <limits>
#include "electrosleuth/bluetooth/barbi.h"
#include "electrosleuth/utility/PeakableRingBuffer.h"
#include "electrosleuth/utility/serial_framer.h"

namespace barbi {

using Async_Event_Callback = void (*)(es::Framer_Error error, uint8_t const* data, uint16_t len);

template <
    uint8_t UART_IDX,
    uint32_t BAUD_RATE,
    uint8_t TX_PIN,
    uint8_t RX_PIN,
    uint32_t MAX_TX_MSG_SIZE,
    uint32_t MAX_RX_MSG_SIZE,
    Async_Event_Callback async_event_callback
>
class Interface
{
public:

    Interface() {
        _instance = this;
    }

    void start() {
        _semaphore.init();
        _queue.init();
        _task.init(nullptr);
    }

    Error checkin(uint8_t major, uint8_t minor, uint16_t patch, uint32_t host_id,
        const char* host_name, const char* bt_name, barbi::system::Checkin_Rsp_Args& rsp_args) {
        barbi::system::Checkin_Req_Args args = {
            .ric_version_major = major,
            .ric_version_minor = minor,
            .ric_version_patch = patch,
            .host_id = host_id
        };

        if (strlen(host_name) > sizeof(args.host_name) - 1) {
            return Error::invalid_args;
        }
        if (strlen(bt_name) > sizeof(args.bt_name) - 1) {
            return Error::invalid_args;
        }

        strncpy(args.host_name, host_name, sizeof(args.host_name) - 1);
        args.host_name[strlen(host_name)] = '\0';

        strncpy(args.bt_name, bt_name, sizeof(args.bt_name) - 1);
        args.bt_name[strlen(bt_name)] = '\0';

        BARBI_Response rsp = send_barbi_request_sync(barbi::Domain::system, static_cast<uint8_t>(barbi::System_Method::checkin),
            reinterpret_cast<uint8_t*>(&args), sizeof(args));
        if (rsp.error == Error::none && rsp.payload && rsp.payload_len == sizeof(rsp_args)) {
            std::copy(rsp.payload, rsp.payload + rsp.payload_len, reinterpret_cast<uint8_t*>(&rsp_args));
        }
        return rsp.error;
    }

    template <typename Registry>
    Error report_supported_integrations(Registry const& integrations) {
        if (integrations.size() > std::numeric_limits<uint16_t>::max())
            return Error::invalid_args;

        std::array<uint8_t, MAX_TX_MSG_SIZE - 1> args_buffer{};
        auto* args = reinterpret_cast<barbi::integration::Report_Supported_Hosts_Req_Args*>(
            args_buffer.data()
        );
        args->num_hosts = static_cast<uint16_t>(integrations.size());

        size_t offset = offsetof(barbi::integration::Report_Supported_Hosts_Req_Args, hosts);
        for (auto const& integration : integrations) {
            char const* name = integration.host_id.name();
            size_t const name_len = strlen(name);
            constexpr size_t host_header_len = offsetof(barbi::integration::Host_Info, name);

            if (name_len > std::numeric_limits<uint8_t>::max()
                    || offset > args_buffer.size()
                    || host_header_len + name_len > args_buffer.size() - offset) {
                return Error::invalid_args;
            }

            auto* host = reinterpret_cast<barbi::integration::Host_Info*>(
                args_buffer.data() + offset
            );
            host->host_id = integration.host_id.as_uint32();
            host->name_length = static_cast<uint8_t>(name_len);
            memcpy(host->name, name, name_len);
            offset += host_header_len + name_len;
        }

        BARBI_Response rsp = send_barbi_request_sync(
            barbi::Domain::integration,
            static_cast<uint8_t>(barbi::Integration_Method::report_supported_hosts),
            args_buffer.data(),
            static_cast<uint16_t>(offset)
        );
        return rsp.error;
    }

    Error report_telemetry(int16_t ric_internal_temp_cc, int16_t ntc_temp_cc) {
        barbi::system::Report_Telemetry_Req_Args args = {
            .ric_internal_temp_cc = ric_internal_temp_cc,
            .ntc_temp_cc = ntc_temp_cc
        };
        BARBI_Response rsp = send_barbi_request_sync(
            barbi::Domain::system,
            static_cast<uint8_t>(barbi::System_Method::report_telemetry),
            reinterpret_cast<uint8_t*>(&args),
            sizeof(args)
        );
        return rsp.error;
    }

    Error play(uint16_t pre_delay_ms = 0) {
        return send_transport_ctl(barbi::media::Transport_Ctl::play, pre_delay_ms);
    }

    Error pause(uint16_t pre_delay_ms = 0) {
        return send_transport_ctl(barbi::media::Transport_Ctl::pause, pre_delay_ms);
    }

    Error next_track(uint16_t pre_delay_ms = 0) {
        return send_transport_ctl(barbi::media::Transport_Ctl::next_track, pre_delay_ms);
    }

    Error previous_track(uint16_t pre_delay_ms = 0) {
        return send_transport_ctl(barbi::media::Transport_Ctl::previous_track, pre_delay_ms);
    }

    Error power_down() {
        barbi::system::Power_Down_Req_Args args = {
            .reserved = 0
        };
        BARBI_Response rsp = send_barbi_request_sync(barbi::Domain::system, static_cast<uint8_t>(barbi::System_Method::power_down),
            reinterpret_cast<uint8_t*>(&args), sizeof(args), 500);
        return rsp.error;
    }

    Error play_ui_sound(es::UI_Sound sound_id, uint16_t pre_delay_ms = 0) {
        barbi::media::Play_UI_Sound_Req_Args args = {
            .sound_id = sound_id,
            .pre_delay_ms = pre_delay_ms
        };
        BARBI_Response rsp = send_barbi_request_sync(
            barbi::Domain::media,
            static_cast<uint8_t>(barbi::Media_Method::play_ui_sound),
            reinterpret_cast<uint8_t*>(&args),
            sizeof(args)
        );
        return rsp.error;
    }

    Error select_source(es::media::Source source) {
        barbi::media::Select_Source_Req_Args args = {
            .source = source
        };
        BARBI_Response rsp = send_barbi_request_sync(
            barbi::Domain::media,
            static_cast<uint8_t>(barbi::Media_Method::select_source),
            reinterpret_cast<uint8_t*>(&args),
            sizeof(args)
        );
        return rsp.error;
    }

private:

    struct Task_Event {
        enum class Type {
            rx_available,
            barbi_send_recv,
            barbi_cancel
        } type;

        union {
            struct {
                uint16_t payload_len;
                uint16_t timeout_ms;
                uint32_t seq;
            } barbi_send_recv;
        };
    };

    struct BARBI_Response {
        Domain domain;
        uint8_t method;
        Error error;
        uint8_t const* payload;
        uint16_t payload_len;
    };

    void uart_task_run(void *arg) {

        uart_init(uart_inst_from_idx(UART_IDX), BAUD_RATE);

        // Set the TX and RX pins by using the function select on the GPIO
        gpio_set_function(TX_PIN, GPIO_FUNC_UART);
        gpio_set_function(RX_PIN, GPIO_FUNC_UART);

        // Set UART flow control CTS/RTS, we don't want these, so turn them off
        uart_set_hw_flow(uart_inst_from_idx(UART_IDX), false, false);

        uart_set_fifo_enabled(uart_inst_from_idx(UART_IDX), true);

        // Set up a RX interrupt
        // We need to set up the handler first
        // Select correct interrupt for the UART we are using
        int UART_IRQ = UART_IDX == 0 ? UART0_IRQ : UART1_IRQ;

        // And set up and enable the interrupt handlers
        irq_set_exclusive_handler(UART_IRQ, _uart_rx_isr);
        irq_set_enabled(UART_IRQ, true);

        // Now enable the UART to send interrupts - RX only
        uart_set_irq_enables(uart_inst_from_idx(UART_IDX), true, false);

        Task_Event event;
        for (;;) {
            if (xQueueReceive(_queue(), &event, portMAX_DELAY) == pdTRUE) {
                handle_uart_task_event(event);
            }
        }
    }

    BARBI_Response send_barbi_request_sync(Domain domain, uint8_t method, uint8_t const* payload = nullptr, uint16_t payload_len = 0, uint16_t timeout_ms = 200) {
        assert(payload_len + 1 <= _framer.get_max_tx_payload_len());

        uint8_t* tx_buffer = _framer.get_tx_payload_buffer();

        // insert the opcode first
        Opcode opcode(domain, method, false);
        tx_buffer[0] = opcode.encode();

        // and copy any args
        if (payload && payload_len > 0) {
            std::copy(payload, payload + payload_len, tx_buffer + 1);
        }

        // then send
        auto rsp = send_barbi_payload_sync(payload_len + 1, timeout_ms);

        BARBI_Response response;
        if (rsp.first == nullptr) {
            response.domain = domain;
            response.method = method;
            response.error = Error::timeout;
            response.payload = nullptr;
            response.payload_len = 0;
        } else if (rsp.second < 2) {
            response.domain = domain;
            response.method = method;
            response.error = Error::insufficient_args_len;
            response.payload = nullptr;
            response.payload_len = 0;
        } else {
            Opcode rsp_opcode(rsp.first[0]);
            response.domain = rsp_opcode.domain;
            response.method = rsp_opcode.method;
            response.error = static_cast<Error>(rsp.first[1]);
            response.payload = rsp.first + 2;
            response.payload_len = rsp.second - 2;
        }
        return response;
    }

    std::pair<uint8_t const*, uint16_t> send_barbi_payload_sync(uint16_t len, uint16_t timeout_ms = 200)
    {
        if (++_barbi_seq == 0) {
            ++_barbi_seq;
        }
        _barbi_wait_seq = _barbi_seq;
        _semaphore.take(0);

        Task_Event event = {
            .type = Task_Event::Type::barbi_send_recv,
            .barbi_send_recv = {
                .payload_len = len,
                .timeout_ms = timeout_ms,
                .seq = _barbi_seq
            }
        };
        xQueueSend(_queue(), &event, portMAX_DELAY);

        // wait on a semaphore for a response with a timeout
        bool success = _semaphore.take(timeout_ms);
        if (!success) {
            elogw("Framer receive timed out after {} ms", timeout_ms);

            // Stop a late reply from being handed to the next request.
            _barbi_wait_seq = 0;
            _semaphore.take(0);
            Task_Event cancel = { .type = Task_Event::Type::barbi_cancel };
            xQueueSend(_queue(), &cancel, portMAX_DELAY);
            return {nullptr, 0};
        }
        return {_rx_payload_buf, _rx_payload_len};
    }

    void handle_uart_task_event(Task_Event const& event) {
        switch (event.type) {
            case Task_Event::Type::rx_available:
                // Clear pending flag first to allow new notifications
                _uart_rx_pending = false;

                // Process all available bytes in the ring buffer
                while (_rx_buffer.get_num_ready() > 0) {
                    auto [data_ptr, data_len] = _rx_buffer.peak();
                    if (data_len > 0 ) {
                    	_framer.handle_received_bytes(data_ptr, data_len);
	                    _rx_buffer.commit_read(data_len);
                    }
                }
                break;
            case Task_Event::Type::barbi_send_recv:
                if (event.barbi_send_recv.seq != _barbi_wait_seq) {
                    break;  // caller already timed out
                }

                // wait for the Tx buffer mutex
                _state = State::barbi_send_recv_active;
                _barbi_active_seq = event.barbi_send_recv.seq;
                _barbi_expected_rsp_opcode = _framer.get_tx_payload_buffer()[0] | 0x01;
                _framer.reset();

                elogd("Sending BARBI payload of len {}", event.barbi_send_recv.payload_len);
                _framer.send_payload(event.barbi_send_recv.payload_len);
                break;
            case Task_Event::Type::barbi_cancel:
                if (_state == State::barbi_send_recv_active) {
                    _state = State::idle;
                }
                break;
        }
    }

    Error send_transport_ctl(barbi::media::Transport_Ctl action, uint16_t pre_delay_ms = 0, uint8_t arg = 0) {
        barbi::media::Transport_Ctl_Req_Args args = {
            .action = action,
            .pre_delay_ms = pre_delay_ms,
            .arg = arg
        };

        BARBI_Response rsp = send_barbi_request_sync(barbi::Domain::media, static_cast<uint8_t>(barbi::Media_Method::transport_ctl), reinterpret_cast<uint8_t*>(&args), sizeof(args));
        return rsp.error;
    }

    void send_barbi_request(barbi::Domain domain, uint8_t method, uint8_t const* data = nullptr, uint16_t len = 0) {
        uint8_t* tx_buffer = _framer.get_tx_payload_buffer();
        tx_buffer[0] = barbi::Opcode(domain, method, false).encode();
        if (data && len > 0) {
            memcpy(tx_buffer + 1, data, len);
        }
        _framer.send_payload(len + 1);
    }

    static uart_inst* uart_inst_from_idx(uint8_t idx) {
        switch (idx) {
            case 0: return uart0;
            case 1: return uart1;
            default: assert(0); return nullptr;
        }
    }

    static uint32_t uart_reg_base_from_idx(uint8_t idx) {
        switch (idx) {
            case 0: return UART0_BASE;
            case 1: return UART1_BASE;
            default: assert(0); return 0;
        }
    }

    void uart_rx_isr() {
        uint32_t const irq_status =
            *(uint32_t const*)(uart_reg_base_from_idx(UART_IDX) + 0x40);
        if (irq_status & (UART_UARTMIS_RXMIS_BITS | UART_UARTMIS_RTMIS_BITS)) {
            while (uart_is_readable(uart_inst_from_idx(UART_IDX))) {
                uint8_t byte = uart_getc(uart_inst_from_idx(UART_IDX));
                _rx_buffer.write_nonblocking(&byte, 1);
            }
        }

        if (!_uart_rx_pending) {
            _uart_rx_pending = true;
            Task_Event event = {
                .type = Task_Event::Type::rx_available
            };
            xQueueSendFromISR(_queue(), &event, 0);
        }
    }
    static void _uart_rx_isr() {
        _instance->uart_rx_isr();
    }

    void framer_rx_msg_callback(es::Framer_Error error, uint8_t const* data, uint16_t len) {
        if (error != es::Framer_Error::none) {
            // if there was an error receiving the message, call out to the callback with the error and return early
            async_event_callback(error, data, len);
            return;
        }

        // we want to route async notifications differently from our sync request/response flow, which
        // we can know by looking at the low bit of the first payload byte
        bool is_response = data[0] & 0x1;

        if (is_response && _state != State::barbi_send_recv_active) {
            elogw("Late reply opcode 0x{:02X} dropped", data[0]);
        } else if (is_response) {
            if (data[0] != _barbi_expected_rsp_opcode) {
                elogw("Reply opcode 0x{:02X}, expected 0x{:02X}, dropped", data[0], _barbi_expected_rsp_opcode);
                return;
            }

            _state = State::idle;

            // save this data to members so they can be returned in the synchronous send_laci_payload_sync() call
            // that is waiting on the semaphore
            taskENTER_CRITICAL();
            if (_barbi_active_seq == _barbi_wait_seq) {
                _rx_payload_buf = data;
                _rx_payload_len = len;
                _semaphore.give();
            }
            taskEXIT_CRITICAL();
        } else {
            // ulogd("Framer calling async message callback");

            // if it's not a response, it's an async notification, send to owner's async callback
            async_event_callback(es::Framer_Error::none, data, len);
        }
    }
    void send_bytes_callback(uint8_t const* data, uint16_t len) {
        uart_write_blocking(uart_inst_from_idx(UART_IDX), data, len);
    }
    static void _framer_rx_msg_callback(es::Framer_Error error, uint8_t const* data, uint16_t len) {
        _instance->framer_rx_msg_callback(error, data, len);
    }
    static void _send_bytes_callback(uint8_t const* data, uint16_t len) {
        _instance->send_bytes_callback(data, len);
    }

    static void _uart_task_run(void *arg) {
        elog::set_task_color(UART_TASK_LOG_COLOR);
        _instance->uart_task_run(arg);
    }

    static inline Interface* _instance = nullptr;

    SQueue<
        UART_TASK_QUEUE_DEPTH,
        sizeof(Task_Event)
    > _queue;

    STask<
        UART_TASK_NAME,
        UART_TASK_STACK_SIZE_WORDS,
        UART_TASK_PRIORITY,
        _uart_task_run
    > _task;

    PeakableRingBuffer<
        uint8_t,
        MAX_RX_MSG_SIZE
    > _rx_buffer;

    // Thread-safe flag to prevent flooding UART queue with UART RX notifications
    // Set in ISR when data arrives, cleared in UART task after processing
    volatile bool _uart_rx_pending = false;

    es::Framer<
        MAX_RX_MSG_SIZE,
        MAX_TX_MSG_SIZE,
        _framer_rx_msg_callback,
        _send_bytes_callback,
        es::generic_crc16,
        es::generic_crc32,
        epp::get_time_ms
    > _framer;

    SBinary_Semaphore _semaphore;
    uint32_t _barbi_seq = 0;
    volatile uint32_t _barbi_wait_seq = 0;
    uint8_t const* _rx_payload_buf;
    uint16_t _rx_payload_len;

    enum class State {
        idle,
        barbi_send_recv_active,
    };
    State _state = State::idle;
    uint8_t _barbi_expected_rsp_opcode = 0;
    uint32_t _barbi_active_seq = 0;
};

} // namespace barbi