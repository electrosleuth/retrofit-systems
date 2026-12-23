//
//  Created by Jay Coggin on 12/21/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <stdint.h>
#include "be780_defs.h"

namespace be780 {

struct RegMap_Event {
    enum class Type : uint8_t {
        mod_oe_fw_version_indicated,
        bt_source_selected,
        bt_source_deselected,
        button_pressed,
        i2c_trace_rx,
        i2c_trace_tx,
        i2c_trace_end,
        lcd_buffer_updated,
        status_request_received,
    };
    Type type;

    union {
        struct {
            uint8_t major;
            uint8_t minor;
        } mod_fw_version;

        struct {
            Flat_Key key;
        } button_event;

        struct {
            uint8_t buffer[16];
            uint8_t val0;
        } lcd_buffer;

        struct {
            uint8_t value;
        } i2c_trace;
    };
};

template <
    uint8_t I2C_IDX,
    uint8_t SCL_PIN,
    uint8_t SDA_PIN,
    uint8_t I2C_ADDR_7BIT,
    void (*isr_regmap_event)(RegMap_Event evt)
>
class I2C_Register_Map
{
public:
    static_assert(I2C_IDX <= 1, "RP2040 only has I2C0 and I2C1");

    I2C_Register_Map() {
        _instance = this;
        _isr_data.forward_prev_key_event = true;
        _isr_data.rs1_owns_lcd = false;
        _isr_data.rs1_pending_lcd_update = false;
        _isr_data.rs1_owns_audio_settings = false;
        _isr_data.rs1_pending_audio_settings_update = false;

        memset((void*)_map, 0, REG_ADDR_END);

        // TDA7300 audio switch register value for Stereo 4 (what we use for BT)
        _map[REG_ADDR_AUDIO_SRC] = 0x43;
    }

    void start() {

        // Start I2C slave peripheral
        gpio_init(SCL_PIN);
        gpio_set_function(SCL_PIN, GPIO_FUNC_I2C);
        gpio_pull_up(SCL_PIN);
        gpio_init(SDA_PIN);
        gpio_set_function(SDA_PIN, GPIO_FUNC_I2C);
        gpio_pull_up(SDA_PIN);
        i2c_init(i2c_inst_from_idx(I2C_IDX), 100000);
        i2c_slave_init(i2c_inst_from_idx(I2C_IDX), I2C_ADDR_7BIT, &_i2c_slave_isr);
    }

    void set_lcd(bool we_own_lcd, uint8_t const* lcd_buffer) {
        const uint i2c_irq = I2C0_IRQ + I2C_IDX;
        const bool i2c_irq_was_enabled = irq_is_enabled(i2c_irq);
        irq_set_enabled(i2c_irq, false);

        if (lcd_buffer) {
            for (uint8_t i = 0; i < 16; i++) {
                _map[REG_ADDR_LCD_BUFFER + i] = lcd_buffer[i];
            }
        }
        _isr_data.rs1_owns_lcd = we_own_lcd;
        _isr_data.rs1_pending_lcd_update = we_own_lcd && lcd_buffer;

        irq_set_enabled(i2c_irq, i2c_irq_was_enabled);
    }

    void set_audio_source(Audio_Source source) {
        const uint i2c_irq = I2C0_IRQ + I2C_IDX;
        const bool i2c_irq_was_enabled = irq_is_enabled(i2c_irq);
        irq_set_enabled(i2c_irq, false);

        switch (source) {
            case Audio_Source::radio:
                _isr_data.rs1_owns_audio_src = false;
                _isr_data.rs1_pending_audio_src_update = false;
                break;
            case Audio_Source::bt:
                _isr_data.rs1_owns_audio_src = true;
                _isr_data.rs1_pending_audio_src_update = true;
                break;
        }

        irq_set_enabled(i2c_irq, i2c_irq_was_enabled);
    }

private:

    static inline I2C_Register_Map* _instance = nullptr;

    uint8_t i2c_next_tx_byte() {

        // simple case of copy value from register map
        uint8_t value = _isr_data.curr_tx_addr < REG_ADDR_END ? _map[_isr_data.curr_tx_addr] : 0x00;

        // status byte has special handling and is created on the fly from flags
        if (_isr_data.curr_tx_addr == REG_ADDR_STATUS) {

            // default behavior returns all 0xFF - deviations zero certain bits

            // create positive-logic value
            value = (_isr_data.rs1_owns_lcd << 1) |
                    (_isr_data.rs1_pending_lcd_update << 2) |
                    (_isr_data.rs1_owns_audio_src << 3) |
                    (_isr_data.rs1_pending_audio_src_update << 4) |
                    (_isr_data.rs1_owns_audio_settings << 5) |
                    (_isr_data.rs1_pending_audio_settings_update << 6);

            // invert since all these are negative-logic in the status byte
            value = ~value;

            // OR in the forward_prev_key_event bit, which is already TRUE for default behavior
            value = value & 0xFE;
            value = value | (_isr_data.forward_prev_key_event << 0);

            RegMap_Event evt = {
                .type = RegMap_Event::Type::status_request_received
            };
            isr_regmap_event(evt);
        }
        // clear pending flags for specific registers
        else if (_isr_data.curr_tx_addr == REG_ADDR_AUDIO_SRC) {
            _isr_data.rs1_pending_audio_src_update = false;
        } else if (_isr_data.curr_tx_addr == REG_ADDR_LCD_BUFFER + 15) {
            _isr_data.rs1_pending_lcd_update = false;

            // send an event indicating the LCD buffer has been updated
            RegMap_Event evt = {
                .type = RegMap_Event::Type::lcd_buffer_updated
            };
            isr_regmap_event(evt);
        } else if (_isr_data.curr_tx_addr == REG_ADDR_AUDIO_SETTINGS) {
            _isr_data.rs1_pending_audio_settings_update = false;
        }
        return value;
    }

    // returns whether the key event should be forwarded on to the OE firmware handler
    bool isr_handle_key_event(Flat_Key key0, Flat_Key key1) {

        // keys that should always be forwarded
        if ((key0 == Flat_Key::none && key1 == Flat_Key::none) ||
             key0 == Flat_Key::volume_down ||
             key0 == Flat_Key::volume_up) {
            return true;
        }
        // keys that we always want to swipe
        if (key0 == KEY_ACTIVATE_BT_SOURCE) {
            // _isr_data.rs1_owns_lcd = true;
            // _isr_data.rs1_pending_lcd_update = true;
            // _isr_data.rs1_owns_audio_src = true;
            // _isr_data.rs1_pending_audio_src_update = true;
            RegMap_Event evt = {
                .type = RegMap_Event::Type::bt_source_selected
            };
            isr_regmap_event(evt);
            return false;
        }
        // asuming our BT activate key is one of the digit keys, this allows us to pass through
        // all other digits (works because of the 'else if')
        else if (key0 == Flat_Key::digit_0 ||
                   key0 == Flat_Key::digit_1 ||
                   key0 == Flat_Key::digit_2 ||
                   key0 == Flat_Key::digit_3 ||
                   key0 == Flat_Key::digit_4 ||
                   key0 == Flat_Key::digit_5 ||
                   key0 == Flat_Key::digit_6 ||
                   key0 == Flat_Key::digit_7 ||
                   key0 == Flat_Key::digit_8 ||
                   key0 == Flat_Key::digit_9) {
            _isr_data.rs1_owns_audio_src = false;
            _isr_data.rs1_owns_lcd = false;
            RegMap_Event evt = {
                .type = RegMap_Event::Type::bt_source_deselected
            };
            isr_regmap_event(evt);
            return true;
        }

        // keys we swipe only when we own the audio source (BT)
        if (_isr_data.rs1_owns_audio_src) {
            if (key0 == KEY_TOGGLE_PLAY_PAUSE ||
                key0 == KEY_TOGGLE_NEXT_TRACK ||
                key0 == KEY_TOGGLE_PREV_TRACK ||
                key0 == KEY_BT_CONNECT ||
                key0 == Flat_Key::scan_up ||
                key0 == Flat_Key::scan_down ||
                key0 == Flat_Key::fine_tune_up ||
                key0 == Flat_Key::fine_tune_down) {
                RegMap_Event evt = {
                    .type = RegMap_Event::Type::button_pressed,
                    .button_event = {
                        .key = key0
                    }
                };
                isr_regmap_event(evt);
                return false;
            }
        }

        // keys that we forward but also need to indicate to ourselves
        if (key0 == Flat_Key::off) {
            RegMap_Event evt = {
                .type = RegMap_Event::Type::button_pressed,
                .button_event = {
                    .key = key0
                }
            };
            isr_regmap_event(evt);
        }

        // default to forwarding
        return true;
    }

    void i2c_trace_event(RegMap_Event::Type type, uint8_t value) {
        RegMap_Event evt = {
            .type = type,
            .i2c_trace = {
                .value = value
            }
        };
        isr_regmap_event(evt);
    }

    void i2c_slave_isr(i2c_slave_event_t event) {
        switch (event) {
            case I2C_SLAVE_RECEIVE: {
                uint8_t value = i2c_read_byte_raw(i2c_inst_from_idx(I2C_IDX));

                // i2c_trace_event(RegMap_Event::Type::i2c_trace_rx, value);

                // first byte received is the next read/write address
                if (!_isr_data.addr_byte_received) {
                    _isr_data.start_rw_addr = value;
                    _isr_data.curr_tx_addr = value;
                    _isr_data.addr_byte_received = true;
                    _isr_data.rx_buffer_idx = 0;
                }
                // after first byte is the payload itself, store in our receive buffer
                else if (_isr_data.start_rw_addr + _isr_data.rx_buffer_idx < REG_ADDR_END) {
                    _map[_isr_data.start_rw_addr + _isr_data.rx_buffer_idx] = value;
                    _isr_data.rx_buffer_idx = _isr_data.rx_buffer_idx + 1;
                } else {
                    // Buffer overflow, discard the byte to clear the I2C hardware
                }
                break;
            }
            case I2C_SLAVE_REQUEST: {
                uint8_t value = i2c_next_tx_byte();
                // i2c_trace_event(RegMap_Event::Type::i2c_trace_tx, value);
                i2c_write_byte_raw(i2c_inst_from_idx(I2C_IDX), value);
                _isr_data.curr_tx_addr = _isr_data.curr_tx_addr + 1;
                break;
            }
            case I2C_SLAVE_FINISH: {
                // i2c_trace_event(RegMap_Event::Type::i2c_trace_end, 0);
                if (_isr_data.start_rw_addr == REG_ADDR_KEY_EVENT && _isr_data.rx_buffer_idx >= 2) {
                    Flat_Key const key0 = static_cast<Flat_Key>(_map[_isr_data.start_rw_addr]);
                    Flat_Key const key1 = static_cast<Flat_Key>(_map[_isr_data.start_rw_addr + 1]);
                    _isr_data.forward_prev_key_event = isr_handle_key_event(key0, key1);
                } else if (_isr_data.start_rw_addr == REG_ADDR_MOD_FW_VERSION && _isr_data.rx_buffer_idx >= 2) {
                    RegMap_Event evt = {
                        .type = RegMap_Event::Type::mod_oe_fw_version_indicated,
                        .mod_fw_version = {
                            .major = _map[_isr_data.start_rw_addr],
                            .minor = _map[_isr_data.start_rw_addr + 1]
                        }
                    };
                    isr_regmap_event(evt);
                }

                _isr_data.start_rw_addr = 0;
                _isr_data.rx_buffer_idx = 0;
                _isr_data.addr_byte_received = false;
                // intentionally only set curr_tx_addr on the first byte of a write to us (I2C_SLAVE_RECEIVE)
                break;
            }
        }
    }

    static void _i2c_slave_isr(i2c_inst_t *i2c, i2c_slave_event_t event) {
        if (_instance && i2c == i2c_inst_from_idx(I2C_IDX)) {
            _instance->i2c_slave_isr(event);
        }
    }

    static i2c_inst_t* i2c_inst_from_idx(uint8_t idx) {
        switch (idx) {
            case 0: return i2c0;
            case 1: return i2c1;
            default: return nullptr;
        }
    }

    struct ISR_Data {
        bool addr_byte_received = false;
        uint8_t start_rw_addr = 0;
        uint8_t curr_tx_addr = 0;
        uint8_t rx_buffer_idx = 0;

        bool forward_prev_key_event = false;
        bool rs1_owns_lcd = false;
        bool rs1_pending_lcd_update = false;
        bool rs1_owns_audio_src = false;
        bool rs1_pending_audio_src_update = false;
        bool rs1_owns_audio_settings = false;
        bool rs1_pending_audio_settings_update = false;
    };
    volatile ISR_Data _isr_data;
    volatile uint8_t _map[REG_ADDR_END];
};

}   // namespace be780