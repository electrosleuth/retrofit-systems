//
//  app_statics.h
//
//  Created by Jay Coggin on 12/4/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>
#include "hal/gpio_types.h"
#include "driver/i2c_master.h"
#include "driver/uart.h"

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                           PERIPHERAL RESOURCE ALLOCATION                          ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

static constexpr uart_port_t UART_NUM               = UART_NUM_1;
static constexpr i2c_port_num_t I2C_PORT            = 0;

namespace pin {

    // I2C
    static constexpr gpio_num_t I2C_SCL             = GPIO_NUM_26;
    static constexpr gpio_num_t I2C_SDA             = GPIO_NUM_25;

    // I2S
    static constexpr gpio_num_t I2S_MCLK            = GPIO_NUM_0;
    static constexpr gpio_num_t I2S_BCLK            = GPIO_NUM_13;
    static constexpr gpio_num_t I2S_LRCLK           = GPIO_NUM_12;
    static constexpr gpio_num_t I2S_DSPK            = GPIO_NUM_14;
    static constexpr gpio_num_t I2S_DIN             = GPIO_NUM_27;
    static constexpr gpio_num_t I2S_DEBUG           = GPIO_NUM_NC;

    // Coprocessor UART
    static constexpr gpio_num_t CPUART_TX           = GPIO_NUM_32;
    static constexpr gpio_num_t CPUART_RX           = GPIO_NUM_33;

    // GPIO Outputs
    static constexpr gpio_num_t RESET               = GPIO_NUM_15;
    static constexpr gpio_num_t COPRO_BOOTLOAD_SEL  = GPIO_NUM_23;
    static constexpr gpio_num_t COPRO_RESET         = GPIO_NUM_21;
    static constexpr gpio_num_t COPRO_AUX_IO_1      = GPIO_NUM_19;

    // ADC Inputs
    static constexpr gpio_num_t NTC_TEMP_ADC        = GPIO_NUM_4;

}   // namespace pin

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  APP OPTIONS                                      ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

static constexpr bool DIAG_ENABLE_TASK_STATS_LOGS = false;
static constexpr bool AUDIO_ENABLE_OUTPUT_DSP_PLUGIN = true;

static constexpr uint32_t DIAG_PRINT_TASK_STATS_PERIOD_MS = 5000;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                      AUDIO                                        ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

static constexpr uint32_t SAUSE_SERVER_SAMPLE_RATE = 44100;
static constexpr uint16_t SAUSE_SERVER_BLOCK_SIZE = 256;
static constexpr uint16_t SAUSE_MCLK_MULTIPLE = 256;
static constexpr uint8_t SAUSE_BIT_DEPTH = 32;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  BUFFER SIZING                                    ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

static constexpr uint32_t RBCI_MAX_RX_PAYLOAD_SIZE = 256;
static constexpr uint32_t RBCI_MAX_TX_PAYLOAD_SIZE = 2048;
static constexpr uint32_t RBCI_BAUD_RATE = 921600;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                    NVS KEYS                                       ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

static constexpr char NVS_KEY_LAST_SRC_WAS_SHARED[] = "rs1lsws";
static constexpr char NVS_KEY_BT_NAME[] = "btname";
static constexpr char NVS_KEY_RADIO_NAME[] = "radioname";
