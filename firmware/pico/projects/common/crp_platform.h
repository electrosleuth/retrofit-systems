//
// crp_platform.h
//
//  Created by Jay Coggin on 10/25/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>
#include <functional>

// ============================ TIME ============================

uint64_t crp_get_time_us();
uint64_t crp_get_time_ms();

// ============================ DEBUG UART ============================

struct crp_debug_uart_conf_t {
    uint8_t tx_pin;
    uint32_t baud_rate;
};

void crp_debug_uart_init(crp_debug_uart_conf_t conf);

// ============================ GPIO ============================

enum class crp_gpio_pull_t : uint8_t {
    none,
    up,
    down
};

enum class crp_gpio_trigger_edge_t : uint8_t {
    none,
    rising,
    falling,
    both
};

// call before calling anything else below. Must be called on each core where these GPIO facilities are used
void crp_gpio_init();

using crp_gpio_irq_callback_t = std::function<void(crp_gpio_trigger_edge_t)>;

struct crp_gpio_input_conf_t {
    uint8_t pin;
    crp_gpio_pull_t pull;
    crp_gpio_trigger_edge_t edge;
    crp_gpio_irq_callback_t isr_callback;
};

uint8_t crp_gpio_register_input(crp_gpio_input_conf_t conf);

bool crp_gpio_get(uint8_t pin);

struct crp_gpio_output_conf_t {
    uint8_t pin;
    bool initial_state;
};

uint8_t crp_gpio_register_output(crp_gpio_output_conf_t conf);

void crp_gpio_set(uint8_t pin, bool state);

// call only after registering all inputs and outputs, enables IRQ handling. Must be called on each core where inputs
// with IRQs have been registered
void crp_gpio_start();

// ============================ LOW POWER ============================

// Puts the RP2040 into "dormant" mode: the lowest-power state it supports while still being able to
// wake itself back up from a GPIO. This stops the crystal oscillator (and, with it, every clock derived
// from it, including the CPU clock) so the entire chip is frozen - no code anywhere, on either core,
// runs again - until the given pin reaches wake_level, at which point the oscillator restarts and this
// function returns to its caller with clocks restored to the same configuration they had beforehand.
//
// This call blocks for as long as the chip is dormant and must be made on core 0. pin must already be
// configured as an input (e.g. via crp_gpio_register_input()); its pulls are left untouched.
void crp_enter_dormant_until_gpio_level(uint8_t pin, bool wake_level);

// ============================ ADC ============================

void crp_adc_init();

void crp_adc_setup_gpio(uint8_t pin);

uint16_t crp_adc_read(uint8_t pin, uint8_t num_samples);

// ============================ I2C ============================

struct crp_i2c_conf_t {
    uint8_t scl_pin;
    uint8_t sda_pin;
    uint32_t baud_rate;
    bool disable_pullups;
};
void crp_i2c_master_init(crp_i2c_conf_t conf);

// returns true if the device at the given address is alive on the bus and ACKs our test message
bool crp_i2c_test_responsive(uint8_t dev_addr);

int crp_i2c_read(uint8_t dev_addr, uint8_t reg_addr, uint8_t* data, size_t len);

int crp_i2c_write(uint8_t dev_addr, uint8_t* data, size_t len);
