//
//  barbi_uart.h
//
//  Created by Jay Coggin on 12/3/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "hal/gpio_types.h"
#include "driver/uart.h"
#include "electrosleuth/utility/serial_framer.h"
#include "electrosleuth/bluetooth/barbi.h"
#include "electrosleuth/platform/Platform.h"
#include "app_statics.h"

namespace barbi {

template<
    uart_port_t UART_PORT_NUM,
    uint32_t BAUD_RATE,
    gpio_num_t RX_PIN,
    gpio_num_t TX_PIN,
    uint16_t MAX_TX_PAYLOAD_SIZE,
    uint16_t MAX_RX_PAYLOAD_SIZE,
    void (*rx_msg_callback)(uint8_t const* data, uint16_t len)
>
class UART_Interface
{
public:
    UART_Interface() {
        _instance = this;
    }

    void init() {

        _framer.reset();

        uart_config_t uart_config;
        uart_config.baud_rate = BAUD_RATE;
        uart_config.data_bits = UART_DATA_8_BITS;
        uart_config.parity = UART_PARITY_DISABLE;
        uart_config.stop_bits = UART_STOP_BITS_1;
        uart_config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
        uart_config.rx_flow_ctrl_thresh = 0;
        uart_config.source_clk = UART_SCLK_APB;
        uart_config.flags.backup_before_sleep = 0;

        // configure UART
        ESP_ERROR_CHECK(uart_param_config(UART_PORT_NUM, &uart_config));

        // Set RX and TX pins
        ESP_ERROR_CHECK(uart_set_pin(UART_PORT_NUM, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

        /* Install UART driver for interrupt-driven reads and writes */
        ESP_ERROR_CHECK(uart_driver_install(UART_PORT_NUM,
            MAX_RX_PAYLOAD_SIZE, MAX_TX_PAYLOAD_SIZE, 20, &_uart_queue, 0));

        xTaskCreatePinnedToCore([](void* arg) {
            ((UART_Interface*)arg)->uart_task_run();
        }, "ric_uart", 3072, this, configMAX_PRIORITIES - 4, &_uart_task, 0);
    }

    void close_uart() {

        // stop the UART task
        if (_uart_task) {
            vTaskDelete(_uart_task);
            _uart_task = nullptr;
        }
        _uart_queue = nullptr;

        // uninstall the UART driver
        uart_driver_delete(UART_PORT_NUM);
    }

    void notify_booted() {
        send_barbi_request(barbi::Domain::system, static_cast<uint8_t>(barbi::System_Method::barb_booted));
    }

    void change_host_id(uint32_t host_id) {
        barbi::integration::Set_Host_Req_Args args;
        args.host_id = host_id;
        send_barbi_request(barbi::Domain::integration, static_cast<uint8_t>(barbi::Integration_Method::set_host),
            reinterpret_cast<uint8_t*>(&args), sizeof(args));
    }

    void factory_reset() {
        send_barbi_request(barbi::Domain::system, static_cast<uint8_t>(barbi::System_Method::factory_reset));
    }

    void reboot_system() {
        send_barbi_request(barbi::Domain::system, static_cast<uint8_t>(barbi::System_Method::reboot));
    }

    uint8_t* get_tx_payload_buffer() {
        return _framer.get_tx_payload_buffer();
    }

    uint16_t get_tx_payload_buffer_len() {
        return _framer.get_max_tx_payload_len();
    }

    void send_payload(uint16_t payload_len) {
        _framer.send_payload(payload_len);
    }

    void send_barbi_request(barbi::Domain domain, uint8_t method, uint8_t const* data = nullptr, uint16_t len = 0) {
        uint8_t* tx_buffer = _framer.get_tx_payload_buffer();
        tx_buffer[0] = barbi::Opcode(domain, method, false).encode();
        if (data && len > 0) {
            memcpy(tx_buffer + 1, data, len);
        }
        _framer.send_payload(len + 1);
    }

private:

    void uart_task_run() {
        uart_event_t event;
        for (;;) {
            if (pdTRUE == xQueueReceive(_uart_queue, &event, portMAX_DELAY)) {

                switch (event.type) {
                    case UART_DATA:
                    {
                        uint32_t bytes_remain = event.size;
                        while (bytes_remain > 0) {
                            uint32_t chunk_size = bytes_remain > sizeof(_transfer_buffer) ? sizeof(_transfer_buffer) : bytes_remain;
                            uart_read_bytes(UART_PORT_NUM, _transfer_buffer, chunk_size, portMAX_DELAY);
                            _framer.handle_received_bytes(_transfer_buffer, chunk_size);
                            bytes_remain -= chunk_size;
                        }
                        break;
                    }
                    //Event of HW FIFO overflow detected
                    case UART_FIFO_OVF:
                        // eloge(BARBI_LOG_TAG, "hw fifo overflow");
                        break;
                    //Event of UART ring buffer full
                    case UART_BUFFER_FULL:
                        // eloge(BARBI_LOG_TAG, "ring buffer full");
                        break;
                    //Event of UART RX break detected
                    case UART_BREAK:
                        // elogd(BARBI_LOG_TAG, "uart rx break");
                        break;
                    //Event of UART parity check error
                    case UART_PARITY_ERR:
                        // eloge(BARBI_LOG_TAG, "uart parity error");
                        break;
                    //Event of UART frame error
                    case UART_FRAME_ERR:
                        // eloge(BARBI_LOG_TAG, "uart frame error");
                        break;
                    default:
                        // elogd(BARBI_LOG_TAG, "uart event type: {}", (int)event.type);
                        break;
                }
            }
        }
    }

    void framer_rx_msg_callback(es::Framer_Error error, uint8_t const* data, uint16_t len) {

        if (error != es::Framer_Error::none) {
            eloge(FRAMER_LOG_TAG, "Framer error: {}", static_cast<int>(error));
            return;
        }

        rx_msg_callback(data, len);
    }
    void send_bytes_callback(uint8_t const* data, uint16_t len) {
        uart_write_bytes(UART_PORT_NUM, (const char*)data, len);
    }

    static void _framer_rx_msg_callback(es::Framer_Error error, uint8_t const* data, uint16_t len) {
        _instance->framer_rx_msg_callback(error, data, len);
    }
    static void _send_bytes_callback(uint8_t const* data, uint16_t len) {
        _instance->send_bytes_callback(data, len);
    }

    static inline UART_Interface* _instance = nullptr;
    QueueHandle_t _uart_queue;
    TaskHandle_t _uart_task;

    es::Framer<
        MAX_RX_PAYLOAD_SIZE,
        MAX_TX_PAYLOAD_SIZE,
        _framer_rx_msg_callback,
        _send_bytes_callback,
        es::generic_crc16,
        es::generic_crc32,
        es::platform::get_time_ms
    > _framer;

    uint8_t _transfer_buffer[128];
};

} // namespace barbi