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
#include "elog/elog.h"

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

    // RIC UART
    static constexpr gpio_num_t RIC_UART_TX         = GPIO_NUM_32;
    static constexpr gpio_num_t RIC_UART_RX         = GPIO_NUM_33;

    // GPIO Outputs
    static constexpr gpio_num_t RESET               = GPIO_NUM_15;
    static constexpr gpio_num_t RIC_BOOTLOAD_SEL    = GPIO_NUM_23;
    static constexpr gpio_num_t RIC_RESET           = GPIO_NUM_21;
    static constexpr gpio_num_t RIC_AUX_IO_1        = GPIO_NUM_19;

    // ADC Inputs
    static constexpr gpio_num_t NTC_TEMP_ADC        = GPIO_NUM_4;

}   // namespace pin

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  APP OPTIONS                                      ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

static constexpr bool DIAG_ENABLE_TASK_STATS_LOGS = true;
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

static constexpr uint32_t BARBI_MAX_RX_PAYLOAD_SIZE = 256;
static constexpr uint32_t BARBI_MAX_TX_PAYLOAD_SIZE = 2048;
static constexpr uint32_t BARBI_BAUD_RATE = 921600;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                    NVS KEYS                                       ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

static constexpr char NVS_KEY_LAST_SRC_WAS_SHARED[] = "rs1lsws";
static constexpr char NVS_KEY_BT_NAME[] = "btname";
static constexpr char NVS_KEY_HOST_NAME[] = "radioname";

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  RTOS PARAMETERS                                  ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

// ESP-IDF's "main" task, which runs app_main() through app startup
inline constexpr const std::string_view& MAIN_TASK_LOG_COLOR = elog::ansi::green;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                    LOG TAGS                                       ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

// app-level elog labels shown in place of the task name (drawn with the color as background);
// component tags live in each component's LogTags.h
inline constexpr elog::Tag MAIN_LOG_TAG{"BARB", elog::ansi::bright_white};
inline constexpr elog::Tag MEDIA_LOG_TAG{"RS1MED", elog::ansi::bright_yellow};
inline constexpr elog::Tag OE_AUDIO_LOG_TAG{"OEAUD", elog::ansi::white};
inline constexpr elog::Tag RADIO_STATE_LOG_TAG{"RADSP", elog::ansi::bright_black};
inline constexpr elog::Tag UI_SOUND_LOG_TAG{"UISND", elog::ansi::bright_cyan};
inline constexpr elog::Tag BARBI_LOG_TAG{"BARBI", elog::ansi::yellow};
inline constexpr elog::Tag FRAMER_LOG_TAG{"Framer", elog::ansi::bright_black};
