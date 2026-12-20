//
//  Created by Jay Coggin on 11/22/26.
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>
#include "FreeRTOS.h"
#include "elog/elog.h"

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                           PERIPHERAL RESOURCE ALLOCATION                          ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

constexpr uint8_t BT_UART_IDX = 0;
constexpr uint32_t BT_UART_BAUD_RATE = 921600;

constexpr uint8_t BT_UART_TX_PIN = 12;
constexpr uint8_t BT_UART_RX_PIN = 13;

constexpr uint8_t GPIO_ESP_EN = 29;

constexpr uint32_t CPU_CLOCK_SPEED_KHZ = 133e3; // 133 MHz
constexpr uint32_t DBG_UART_BAUD_RATE = 921600;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  BUFFER SIZING                                    ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

constexpr uint32_t BT_UART_MAX_RX_MSG_SIZE = 2048;
constexpr uint32_t BT_UART_MAX_TX_MSG_SIZE = 256;

constexpr uint32_t BT_UART_MAX_ASYNC_RX_MSG_SIZE = 256;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  RTOS PARAMETERS                                  ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

inline constexpr char UART_TASK_NAME[] = "UART";
inline constexpr const std::string_view& UART_TASK_LOG_COLOR = elog::ansi::cyan;

// queue depth used to be 10 and fine, but increased to 20 due to DC UART Rx data coming in 1/2 bytes
// at a time. Could change DC UART to use FIFO with simple notificaiton flag to main queue
constexpr uint8_t UART_TASK_QUEUE_DEPTH = 20;
constexpr uint16_t UART_TASK_STACK_SIZE_WORDS = 512;
constexpr uint8_t UART_TASK_PRIORITY = configMAX_PRIORITIES - 5;

inline constexpr char MAIN_TASK_NAME[] = "MAIN";
inline constexpr const std::string_view& MAIN_TASK_LOG_COLOR = elog::ansi::green;
constexpr uint8_t MAIN_TASK_QUEUE_DEPTH = 10;
constexpr uint16_t MAIN_TASK_STACK_SIZE_WORDS = 512;
constexpr uint8_t MAIN_TASK_PRIORITY = configMAX_PRIORITIES - 6;

inline constexpr char READ_TEMPS_TIMER_NAME[] = "TEMPS";

inline constexpr const std::string_view& INTEGRATION_TASK_LOG_COLOR = elog::ansi::blue;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  LOG TAGS                                         ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

// custom elog labels shown in place of the task name (drawn with the color as background)
inline constexpr elog::Tag BARBI_LOG_TAG{"barbi", elog::ansi::yellow};

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  APP OPTIONS                                      ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

constexpr bool ERASE_NVS_ON_STARTUP = false;
constexpr bool FORCE_HOST_ID = false;

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                  NVS KEYS                                         ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

inline constexpr char NVS_KEY_HOST_ID[] = "host_id";

// ╔═══════════════════════════════════════════════════════════════════════════════════╗
// ║                                   PINOUT                                          ║
// ╚═══════════════════════════════════════════════════════════════════════════════════╝

#define RS1_HARDWARE_ID_CPN_A208_RS1_REVE               1

#ifndef RS1_HARDWARE_ID
#error "RS1_HARDWARE_ID must be defined!"
#endif

#if RS1_HARDWARE_ID == RS1_HARDWARE_ID_CPN_A208_RS1_REVE

constexpr uint8_t PLATPIN_UART_DEBUG_TX             = 8;
constexpr uint8_t PLATPIN_UART_TOHOST_TX_PIN        = 12;
constexpr uint8_t PLATPIN_UART_TOHOST_RX_PIN        = 13;
constexpr uint8_t PLATPIN_AMDET                     = 0;
constexpr uint8_t PLATPIN_PIO_DEBUG1                = 29;
constexpr uint8_t PLATPIN_PIO_DEBUG2                = 27;
constexpr uint8_t PLATPIN_BOOTLOAD_SEL               = 28;
constexpr uint8_t PLATPIN_AUX_IO_1                  = 26;

/* BEGIN_PIO_PINS */
constexpr uint8_t PLATPIN_OETAP_D0                  = 11;
constexpr uint8_t PLATPIN_OETAP_D1                  = 10;
constexpr uint8_t PLATPIN_OETAP_D2                  = 7;
constexpr uint8_t PLATPIN_OETAP_D3                  = 6;
constexpr uint8_t PLATPIN_OETAP_D4                  = 5;
constexpr uint8_t PLATPIN_OETAP_D5                  = 4;
constexpr uint8_t PLATPIN_OETAP_D6                  = 3;
constexpr uint8_t PLATPIN_OETAP_D7                  = 2;
constexpr uint8_t PLATPIN_PIO_SIG0                  = 18;
constexpr uint8_t PLATPIN_PIO_SIG1                  = 19;
constexpr uint8_t PLATPIN_PIO_SIG2                  = 20;
constexpr uint8_t PLATPIN_PIO_SIG3                  = 21;
constexpr uint8_t PLATPIN_PIO_SIG4                  = 22;
constexpr uint8_t PLATPIN_OETAP_D0_R1               = 15;
constexpr uint8_t PLATPIN_OETAP_D1_R1               = 14;
constexpr uint8_t PLATPIN_OETAP_D0_R2               = 17;
constexpr uint8_t PLATPIN_OETAP_D1_R2               = 16;
/* END_PIO_PINS */

#endif