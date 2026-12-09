//
//  Created by Jay Coggin on 6/7/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "porsche_cr210.h"

#define CR210_I2C_INST_SLAVE i2c1
#define CR210_i2C_INST_MASTER i2c0

#pragma GCC push_options
#pragma GCC optimize("Ofast")

namespace porsche_cr210 {

static constexpr uint8_t I2CRD_SCL                  = PLATPIN_OETAP_D0;
static constexpr uint8_t I2CRD_SDA                  = PLATPIN_OETAP_D1;

static constexpr uint8_t I2CRD_DBG1                 = PLATPIN_PIO_SIG0;
static constexpr uint8_t I2CRD_DBG2                 = PLATPIN_PIO_SIG1;
static constexpr uint8_t I2CRD_DBG3                 = PLATPIN_PIO_SIG2;
static constexpr uint8_t I2CRD_DBG4                 = PLATPIN_PIO_SIG3;
static constexpr uint8_t I2C_ADDR_LEN               = 7;    // 7-bit address

static constexpr uint8_t I2C_ADDR_CAPTURE_BITS      = 1;
static constexpr uint8_t I2C_ADDR_EXP_FOR_REDIR     = 0;
static constexpr uint8_t I2C_ADDR_HOLD_LOW_BITS     = (I2C_ADDR_LEN - I2C_ADDR_CAPTURE_BITS);

void i2c_redirector_setup()
{
    crp_gpio_input_conf_t scl_conf = {
        .pin = I2CRD_SCL,
        .pull = crp_gpio_pull_t::none,
        .edge = crp_gpio_trigger_edge_t::none,
        .isr_callback = nullptr
    };
    crp_gpio_register_input(scl_conf);

    crp_gpio_input_conf_t sda_conf = {
        .pin = I2CRD_SDA,
        .pull = crp_gpio_pull_t::none,
        .edge = crp_gpio_trigger_edge_t::none,
        .isr_callback = nullptr
    };
    crp_gpio_register_input(sda_conf);

    crp_gpio_output_conf_t dbg_conf = {
        .pin = I2CRD_DBG1,
        .initial_state = false
    };
    crp_gpio_register_output(dbg_conf);

    dbg_conf.pin = I2CRD_DBG2;
    crp_gpio_register_output(dbg_conf);

    dbg_conf.pin = I2CRD_DBG3;
    crp_gpio_register_output(dbg_conf);

    // dbg_conf.pin = I2CRD_DBG4;
    // crp_gpio_register_output(dbg_conf);

    crp_gpio_output_conf_t dbg2_conf = {
        .pin = I2CRD_DBG2,
        .initial_state = false
    };
    crp_gpio_register_output(dbg2_conf);

    // write a 0 to the SDA line output register so we just need to change direction at runtime to assert/deassert
    gpio_put(I2CRD_SDA, 0);

    crp_gpio_output_conf_t redir_en_conf = {
        .pin = PLATPIN_PIO_SIG3,
        .initial_state = false
    };
    crp_gpio_register_output(redir_en_conf);
}

enum Event {
    start,
    stop,
    scl_rise,
    scl_fall,
    redirect_enabled,
    redirect_disabled
};

enum State {
    idle,
    address_capture,
    address_hold_low,
    started_ignore,
    rw_bit,
    ack_bit,
    data_capture,
    data_output,
    redir_write_cap_complete,
    redir_read_out_complete
};

State _state = State::idle;
uint8_t _addr_capture_bits_remaining = 0;
uint8_t _addr_hold_low_bits_remaining = 0;
uint8_t _captured_addr = 0;
bool _is_read = false;
uint8_t _last_redir_write_data_byte = 0;
uint8_t _redir_write_byte_bits_remaining = 0;
uint8_t _next_redir_read_data_byte = 0;
uint8_t _redir_read_byte_bits_remaining = 0;
bool _redir_enable = true;

// set by the RTOS core to enable/disable redirection
bool _redirect_enable_signal = true;

bool _loop_toggle = false;

enum class Pending_Enable_Change {
    none,
    enable,
    disable
};
Pending_Enable_Change _pending_enable_change = Pending_Enable_Change::none;

void i2c_redirector_set_next_read_data_byte()
{
    // to make the OE MCU think no buttons are pressed, we need to report static values of data when it
    // reads after writing a particular value. This maps those write values -> read values. It is totally CR210-specific
    switch (_last_redir_write_data_byte) {
        case 0xDF: _next_redir_read_data_byte = 0x5E; break;
        case 0xEF: _next_redir_read_data_byte = 0x6E; break;
        case 0xCF: _next_redir_read_data_byte = 0x4E; break;
        default: _next_redir_read_data_byte = _last_redir_write_data_byte; break;
    }
}

void i2c_redirector_handle_event(Event const& evt, bool sda = false)
{
    switch (evt) {
        case Event::start:
            if (_state == State::idle) {
                if (_redir_enable) {
                    _addr_capture_bits_remaining = I2C_ADDR_CAPTURE_BITS;
                    _addr_hold_low_bits_remaining = 0;
                    _captured_addr = 0;
                    _last_redir_write_data_byte = 0;
                    _state = State::address_capture;
                    gpio_put(I2CRD_DBG3, 1);
                } else {
                    // not redirecting, ignore the rest of the message
                    _state = State::started_ignore;
                }
            }
            break;

        case Event::stop:
            if (_state == State::redir_write_cap_complete) {
                i2c_redirector_set_next_read_data_byte();
            }
            if (_pending_enable_change == Pending_Enable_Change::enable) {
                _redir_enable = 1;
                _pending_enable_change = Pending_Enable_Change::none;
            } else if (_pending_enable_change == Pending_Enable_Change::disable) {
                _redir_enable = 0;
                _pending_enable_change = Pending_Enable_Change::none;
            }
            _state = State::idle;
            gpio_put(I2CRD_DBG3, 0);
            break;

        case Event::scl_rise:
            switch (_state) {
                case State::address_capture:
                    // shift SDA onto the captured address from the right
                    _captured_addr = (_captured_addr << 1) | sda;
                    _addr_capture_bits_remaining--;
                    if (_addr_capture_bits_remaining == 0) {
                        if (_captured_addr == I2C_ADDR_EXP_FOR_REDIR) {
                            // + 1 to account for the falling edge of the last address-collect bit once we've decided to redirect
                            _addr_hold_low_bits_remaining = I2C_ADDR_HOLD_LOW_BITS + 1;
                            _state = State::address_hold_low;
                        } else {
                            // not redirecting this message, ignore the rest
                            _state = State::started_ignore;
                        }
                    }
                    break;
                case State::rw_bit:
                    // capture the read/write bit
                    _is_read = sda;
                    break;
                case State::data_capture:
                    _last_redir_write_data_byte = (_last_redir_write_data_byte << 1) | sda;
                    _redir_write_byte_bits_remaining--;
                    if (_redir_write_byte_bits_remaining == 0) {
                        _state = State::redir_write_cap_complete;
                    }
                    break;
                default: break;
            }
            break;

        case Event::scl_fall:
            switch (_state) {
                case State::address_hold_low:
                    _addr_hold_low_bits_remaining--;
                    gpio_set_dir(I2CRD_SDA, _addr_hold_low_bits_remaining == 0 ? GPIO_IN : GPIO_OUT);
                    gpio_put(I2CRD_DBG1,  _addr_hold_low_bits_remaining != 0);
                    if (_addr_hold_low_bits_remaining == 0) {
                        _state = State::rw_bit;
                    }
                    break;
                case State::rw_bit:
                    _state = State::ack_bit;
                    // if this is a setup to read of a redirected address, we need to do the ACK ourselves
                    if (_is_read) {
                        gpio_set_dir(I2CRD_SDA, GPIO_OUT);
                    }
                    break;
                case State::ack_bit:
                    // this will fire once the ACK bit period is over, release SDA if this was a redirected read
                    if (_is_read) {
                        _state = State::data_output;
                        _redir_read_byte_bits_remaining = 8;

                        bool bit_val = (_next_redir_read_data_byte >> (_redir_read_byte_bits_remaining - 1)) & 0x01;
                        gpio_set_dir(I2CRD_SDA, bit_val ? GPIO_IN : GPIO_OUT);
                    } else {
                        _state = State::data_capture;
                        _redir_write_byte_bits_remaining = 8;
                    }
                    break;
                case State::data_output:
                    _redir_read_byte_bits_remaining--;
                    if (_redir_read_byte_bits_remaining == 0) {
                        gpio_set_dir(I2CRD_SDA, GPIO_IN);
                        _state = State::redir_read_out_complete;
                    } else {
                        bool bit_val = (_next_redir_read_data_byte >> (_redir_read_byte_bits_remaining - 1)) & 0x01;
                        gpio_set_dir(I2CRD_SDA, bit_val ? GPIO_IN : GPIO_OUT);
                    }
                    break;
            }
            break;

        case Event::redirect_enabled:
            if (_state == State::idle) {
                _redir_enable = 1;
                // printf("Redirector enabled\n");
            } else {
                _pending_enable_change = Pending_Enable_Change::enable;
                // printf("Redirector pending enable change\n");
            }
            break;

        case Event::redirect_disabled:
            if (_state == State::idle) {
                _redir_enable = 0;
                // printf("Redirector disabled\n");
            } else {
                _pending_enable_change = Pending_Enable_Change::disable;
                // printf("Redirector pending disable change\n");
            }
            break;
    }
}

void i2c_redirector_run()
{
    i2c_redirector_setup();

    printf("Redirector loop starting...\n");

    bool scl = gpio_get(I2CRD_SCL);
    bool sda = gpio_get(I2CRD_SDA);
    bool enable = gpio_get(PLATPIN_PIO_SIG3);
    bool prev_scl = scl;
    bool prev_sda = sda;
    bool prev_enable = enable;

    _redir_enable = enable;

    while (1) {

        _loop_toggle = !_loop_toggle;
        gpio_put(I2CRD_DBG2, _loop_toggle);

        scl = gpio_get(I2CRD_SCL);
        sda = gpio_get(I2CRD_SDA);
        enable = gpio_get(PLATPIN_PIO_SIG3);

        if (scl != prev_scl) {
            i2c_redirector_handle_event(scl ? Event::scl_rise : Event::scl_fall, sda);
        }

        if (sda != prev_sda && scl) {
            i2c_redirector_handle_event(sda ? Event::stop : Event::start);
        }


        // if (enable != prev_enable) {
        //     printf("Redirect enable signal changed to %d\n", enable);
        // }

        if (enable != prev_enable) {
            i2c_redirector_handle_event(enable ? Event::redirect_enabled : Event::redirect_disabled);
        }
        // else if (!enable && prev_enable) {
        //     i2c_redirector_handle_event(Event::redirect_disabled);
        // }

        prev_scl = scl;
        prev_sda = sda;
        prev_enable = enable;
    }
}

void i2c_redirector_enable(bool enable)
{
    // printf("Redirector enable signal set to %d\n", enable);
    gpio_put(PLATPIN_PIO_SIG3, enable ? 1 : 0);
}

#pragma GCC pop_options

} // namespace porsche_cr210