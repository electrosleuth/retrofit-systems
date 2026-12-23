//
// pico_platform.h
//
//  Created by Jay Coggin on 10/25/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "hardware/gpio.h"

#include <stdint.h>
#include <functional>
#include <array>

// Electrosleuth Pico Platform
namespace epp {

// ============================ TIME ============================
uint64_t get_time_us();
uint64_t get_time_ms();

// ============================ DEBUG UART ============================

struct Debug_UART_Config {
    uint8_t tx_pin;
    uint32_t baud_rate;
};

void debug_uart_init(Debug_UART_Config conf);

// ============================ GPIO ============================

enum class GPIO_Pull : uint8_t {
    none,
    up,
    down
};

enum class GPIO_Trigger : uint8_t {
    none,
    rising,
    falling,
    both
};

using GPIO_ISR_Callback = void (*)(void* context, uint8_t pin, GPIO_Trigger edge);

struct GPIO_Input {
    uint8_t pin;
    GPIO_Pull pull;
    GPIO_Trigger edge;
    void* context = nullptr;
    GPIO_ISR_Callback isr_callback = nullptr;
};

struct GPIO_Output {
    uint8_t pin;
    bool initial_state;
};

template<
    // 0 or 1, the core this server is running on. A separate instance is needed for each core.
    // This template param allows differentiating instances, but is not actually used in the implementation.
    uint8_t core_id
>
class GPIO_Server
{
public:

    GPIO_Server() {
        _instance = this;
    }

    void init() {
        for (auto& entry : _callbacks) {
            entry.context = nullptr;
            entry.callback = nullptr;
        }
        gpio_set_irq_callback(_isr_callback);
    }

    uint8_t register_input(GPIO_Input const& conf) {
        // registering a callback twice on one pin is an error
        assert(_callbacks[conf.pin].callback == nullptr);

        gpio_init(conf.pin);
        gpio_set_dir(conf.pin, GPIO_IN);
        gpio_set_pulls(conf.pin, conf.pull == GPIO_Pull::up, conf.pull == GPIO_Pull::down);

        // setup the IRQ if a callback was given
        if (conf.isr_callback) {
            _callbacks[conf.pin].context = conf.context;
            _callbacks[conf.pin].callback = conf.isr_callback;
            uint32_t events = 0;
            switch (conf.edge) {
                case GPIO_Trigger::rising:   events = GPIO_IRQ_EDGE_RISE; break;
                case GPIO_Trigger::falling:  events = GPIO_IRQ_EDGE_FALL; break;
                case GPIO_Trigger::both:     events = GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL; break;
                default: break;
            }
            gpio_set_irq_enabled(conf.pin, events, true);
        }
        return 0;
    }

    void register_output(GPIO_Output const& conf) {
        assert(conf.pin < NUM_GPIOS);
        gpio_init(conf.pin);
        gpio_put(conf.pin, conf.initial_state);
        gpio_set_dir(conf.pin, GPIO_OUT);
    }

    void start() {
        irq_set_enabled(IO_IRQ_BANK0, true);
    }

    bool read(uint8_t pin) {
        assert(pin < NUM_GPIOS);
        return gpio_get(pin);
    }

    void write(uint8_t pin, bool state) {
        assert(pin < NUM_GPIOS);
        gpio_put(pin, state);
    }

private:

    static constexpr uint8_t NUM_GPIOS = 32;

    static void _isr_callback(unsigned int gpio, uint32_t events) {
        if (gpio >= NUM_GPIOS) return;
        auto& entry = _instance->_callbacks[gpio];
        if (entry.callback) {
            GPIO_Trigger edge = GPIO_Trigger::none;
            if (events & GPIO_IRQ_EDGE_RISE) edge = GPIO_Trigger::rising;
            if (events & GPIO_IRQ_EDGE_FALL) edge = GPIO_Trigger::falling;
            entry.callback(entry.context, gpio, edge);
        }
    }

    static inline GPIO_Server* _instance = nullptr;

    struct Callback_Entry {
        void* context;
        GPIO_ISR_Callback callback;
    };
    std::array<Callback_Entry, NUM_GPIOS> _callbacks;
};

// ============================ LOW POWER ============================

// Puts the RP2040 into "dormant" mode: the lowest-power state it supports while still being able to
// wake itself back up from a GPIO. This stops the crystal oscillator (and, with it, every clock derived
// from it, including the CPU clock) so the entire chip is frozen - no code anywhere, on either core,
// runs again - until the given pin reaches wake_level, at which point the oscillator restarts and this
// function returns to its caller with clocks restored to the same configuration they had beforehand.
//
// This call blocks for as long as the chip is dormant and must be made on core 0. pin must already be
// configured as an input (e.g. via crp_gpio_register_input()); its pulls are left untouched.
void enter_dormant_until_gpio_level(uint8_t pin, bool wake_level);

// ============================ ADC ============================

void adc_initialize();

void adc_setup_gpio(uint8_t pin);

uint16_t adc_read(uint8_t pin, uint8_t num_samples);

}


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
