//
// pico_platform.cpp
//
//  Created by Jay Coggin on 10/25/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "pico_platform.h"

#include "hardware/uart.h"
#include "hardware/i2c.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/xosc.h"
#include "hardware/pll.h"
#include "pico/stdio_uart.h"
#include "pico/runtime_init.h"

#include <memory>
#include <assert.h>
#include <map>

using namespace std;

namespace epp {

uint64_t get_time_us()
{
    return to_us_since_boot(get_absolute_time());
}

uint64_t get_time_ms()
{
    return to_ms_since_boot(get_absolute_time());
}

void debug_uart_init(Debug_UART_Config conf)
{
    uart_inst_t* uartDbg = nullptr;
    switch (conf.tx_pin) {
        case 0:
        case 12:
        case 16:
            uartDbg = uart0;
            break;
        case 4:
        case 8:
            uartDbg = uart1;
            break;
        default: break;
    }
    assert(uartDbg);

    uint32_t baudRate = conf.baud_rate;
    uart_init(uartDbg, baudRate);
    gpio_set_function(conf.tx_pin, GPIO_FUNC_UART);
    stdio_uart_init_full(uartDbg, baudRate, conf.tx_pin, -1);
}

void enter_dormant_until_gpio_level(uint8_t pin, bool wake_level)
{
    // we only support entering dormant mode from core 0, since that's where clocks/PLLs get managed
    assert(get_core_num() == 0);

    // remember the system clock speed so we can restore the exact same configuration on the way out
    uint32_t sys_clock_khz = clock_get_hz(clk_sys) / 1000;

    // arm the GPIO as a dormant wake source: this is a separate set of registers from the normal
    // (non-dormant) GPIO IRQs set up by crp_gpio_register_input(), and is what actually restarts the
    // oscillator once the pin reaches the given level
    uint32_t event = wake_level ? GPIO_IRQ_LEVEL_HIGH : GPIO_IRQ_LEVEL_LOW;
    gpio_set_dormant_irq_enabled(pin, event, true);

    // drop clk_ref/clk_sys down to run directly off the crystal (bypassing the PLLs), then power the
    // PLLs down. The PLLs depend on the crystal as their reference, so they must not be left running
    // when it stops
    clock_configure(clk_ref, CLOCKS_CLK_REF_CTRL_SRC_VALUE_XOSC_CLKSRC, 0, XOSC_HZ, XOSC_HZ);
    clock_configure(clk_sys, CLOCKS_CLK_SYS_CTRL_SRC_VALUE_CLK_REF, 0, XOSC_HZ, XOSC_HZ);
    pll_deinit(pll_sys);
    pll_deinit(pll_usb);

    // stop the crystal oscillator. This blocks here - the entire chip is frozen, on both cores - until
    // the dormant wake IRQ configured above fires and restarts the oscillator, at which point this call
    // returns and execution continues on, right where it left off
    xosc_dormant();

    // we're awake again: clear the latched dormant wake event and disarm it
    gpio_acknowledge_irq(pin, event);
    gpio_set_dormant_irq_enabled(pin, event, false);

    // fully restore the system clock (PLLs included) to what it was before we went dormant.
    // NOTE: we must use clocks_init() here rather than going straight to set_sys_clock_khz() -
    // set_sys_clock_khz() assumes pll_usb is still alive and uses it as a bridge clock while it
    // retunes pll_sys, which would hang forever (waiting on a clock edge from a powered-down PLL)
    // since we deinit'd both PLLs above. clocks_init() rebuilds the whole clock tree from the
    // oscillator up without assuming either PLL is already running, reinitializing both of them
    // itself, after which set_sys_clock_khz() can safely retune pll_sys to our target frequency
    clocks_init();
    set_sys_clock_khz(sys_clock_khz, true);
}

}

namespace crp
{

// class GPIOServer;
// GPIOServer* sGPIOServer_Core0 = nullptr;
// GPIOServer* sGPIOServer_Core1 = nullptr;
// class GPIOServer
// {
// public:

//     GPIOServer(uint8_t core)
//     {
//         switch (core) {
//             case 0:
//                 sGPIOServer_Core0 = this;
//                 gpio_set_irq_callback(sGPIOIRQHandler_Core0);
//                 break;
//             case 1:
//                 sGPIOServer_Core1 = this;
//                 gpio_set_irq_callback(sGPIOIRQHandler_Core1);
//                 break;
//             default: assert(0);
//         }
//     }

//     uint8_t registerInput(crp_gpio_input_conf_t conf)
//     {
//         // registering a callback twice on one pin is an error
//         assert(mCallbacks.find(conf.pin) == mCallbacks.end());

//         gpio_init(conf.pin);
//         gpio_set_dir(conf.pin, GPIO_IN);
//         gpio_set_pulls(conf.pin, conf.pull == crp_gpio_pull_t::up, conf.pull == crp_gpio_pull_t::down);

//         // setup the IRQ if a callback was given
//         if (conf.isr_callback) {
//             mCallbacks[conf.pin] = conf.isr_callback;
//             uint32_t events = 0;
//             switch (conf.edge) {
//                 case crp_gpio_trigger_edge_t::rising:   events = GPIO_IRQ_EDGE_RISE; break;
//                 case crp_gpio_trigger_edge_t::falling:  events = GPIO_IRQ_EDGE_FALL; break;
//                 case crp_gpio_trigger_edge_t::both:     events = GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL; break;
//                 default: break;
//             }
//             gpio_set_irq_enabled(conf.pin, events, true);
//         }
//         return 0;
//     }

//     void start()
//     {
//         irq_set_enabled(IO_IRQ_BANK0, true);
//     }

// private:

//     static void sGPIOIRQHandler_Core0(uint gpio, uint32_t events)
//     {
//         if (sGPIOServer_Core0->mCallbacks.find(gpio) != sGPIOServer_Core0->mCallbacks.end()) {
//             crp_gpio_trigger_edge_t edge = events & GPIO_IRQ_EDGE_RISE ? crp_gpio_trigger_edge_t::rising : crp_gpio_trigger_edge_t::falling;
//             sGPIOServer_Core0->mCallbacks[gpio](edge);
//         }
//     }

//     static void sGPIOIRQHandler_Core1(uint gpio, uint32_t events)
//     {
//         if (sGPIOServer_Core1->mCallbacks.find(gpio) != sGPIOServer_Core1->mCallbacks.end()) {
//             crp_gpio_trigger_edge_t edge = events & GPIO_IRQ_EDGE_RISE ? crp_gpio_trigger_edge_t::rising : crp_gpio_trigger_edge_t::falling;
//             sGPIOServer_Core1->mCallbacks[gpio](edge);
//         }
//     }

//     map<uint8_t, crp_gpio_irq_callback_t> mCallbacks;
// };

}

// void crp_gpio_init()
// {
//     // get the current CPU core we're executing on
//     int core_num = get_core_num();
//     new crp::GPIOServer(core_num);
// }

// uint8_t crp_gpio_register_input(crp_gpio_input_conf_t conf)
// {
//      int core_num = get_core_num();
//      switch (core_num) {
//             case 0:
//                 assert(crp::sGPIOServer_Core0);
//                 return crp::sGPIOServer_Core0->registerInput(conf);
//             case 1:
//                 assert(crp::sGPIOServer_Core1);
//                 return crp::sGPIOServer_Core1->registerInput(conf);
//             default:
//                 assert(0);
//                 return 1;
//      }
// }

// bool crp_gpio_get(uint8_t pin)
// {
//     return gpio_get(pin);
// }

// uint8_t crp_gpio_register_output(crp_gpio_output_conf_t conf)
// {
//     gpio_init(conf.pin);
//     gpio_put(conf.pin, conf.initial_state);
//     gpio_set_dir(conf.pin, GPIO_OUT);
//     return 0;
// }

// void crp_gpio_set(uint8_t pin, bool state)
// {
//     gpio_put(pin, state);
// }

// void crp_gpio_start()
// {
//     int core_num = get_core_num();
//     switch (core_num) {
//         case 0:
//             assert(crp::sGPIOServer_Core0);
//             crp::sGPIOServer_Core0->start();
//             break;
//         case 1:
//             assert(crp::sGPIOServer_Core1);
//             crp::sGPIOServer_Core1->start();
//             break;
//         default: assert(0);
//     }
// }

void adc_init()
{
    adc_init();
}

void adc_setup_gpio(uint8_t gpio_num)
{
    adc_gpio_init(gpio_num);
}

uint16_t adc_read(uint8_t gpio_num, uint8_t num_samples)
{
    switch (gpio_num) {
        case 26:
            adc_select_input(0);
            break;
        case 27:
            adc_select_input(1);
            break;
        case 28:
            adc_select_input(2);
            break;
        case 29:
            adc_select_input(3);
            break;
        default:
            // Invalid GPIO for ADC
            assert(0);
    }

    uint32_t sum = 0;
    for (uint8_t i = 0; i < num_samples; i++) {
        sum += adc_read();
    }
    return sum / num_samples;
}

i2c_inst_t* sI2cMasterInst = nullptr;

void crp_i2c_master_init(crp_i2c_conf_t conf)
{
    switch (conf.scl_pin) {
        case 1:
        case 5:
        case 9:
        case 13:
        case 17:
        case 21:
            sI2cMasterInst = i2c0;
            break;
        case 3:
        case 7:
        case 11:
        case 15:
        case 19:
        case 27:
            sI2cMasterInst = i2c1;
            break;
        default:
            assert(0);
    }

    gpio_init(conf.scl_pin);
    gpio_set_function(conf.scl_pin, GPIO_FUNC_I2C);
    if (!conf.disable_pullups) {
        gpio_pull_up(conf.scl_pin);
    }

    gpio_init(conf.sda_pin);
    gpio_set_function(conf.sda_pin, GPIO_FUNC_I2C);
    if (!conf.disable_pullups) {
        gpio_pull_up(conf.sda_pin);
    }

    i2c_init(sI2cMasterInst, conf.baud_rate);
}

bool crp_i2c_test_responsive(uint8_t addr)
{
    uint8_t payload[1] = {0x01};
    int ret = i2c_write_blocking_until(sI2cMasterInst, addr, payload, sizeof(payload), false, make_timeout_time_ms(50));
    return ret >= 0;
}

int crp_i2c_read(uint8_t dev_addr, uint8_t reg_addr, uint8_t* data, size_t len)
{
    // Send the memory address (write phase)
    int ret = i2c_write_blocking(sI2cMasterInst, dev_addr, &reg_addr, 1, true);
    if (ret < 0) {
        return ret;
    }
    ret = i2c_read_blocking(sI2cMasterInst, dev_addr, data, len, false);
    if (ret < 0) {
        return ret;
    }
    return 0;
}

int crp_i2c_write(uint8_t dev_addr, uint8_t* data, size_t len)
{
    // Write the data to the device
    return i2c_write_blocking(sI2cMasterInst, dev_addr, data, len, false);
}