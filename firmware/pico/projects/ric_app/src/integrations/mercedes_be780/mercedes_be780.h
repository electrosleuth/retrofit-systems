//
//  Created by Jay Coggin on 11/21/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "integration_app_base.h"
#include "magic_enum/magic_enum.hpp"
#include "NVSOnboard.h"
#include "hardware/irq.h"
#include "electrosleuth/platform/static_rtos.h"
#include "main.h"

#include <memory>

namespace be780 {

#define BE780_LCD_FRAME_SIZE 16u
#define BE780_LCD_CHARACTER_COUNT 5u
#define BE780_LCD_FONT_SIZE 38u

#define SNIFF_AUSIOSP 0

static constexpr uint8_t LCD_SCROLL_POLL_INTERVAL = 2;
static constexpr uint8_t LCD_SCROLL_RESTART_SPACES = 2;
static_assert(LCD_SCROLL_POLL_INTERVAL > 0, "LCD scroll poll interval must be non-zero");

enum class LCD_Char_Type : uint8_t {
    ascii,
    glyph
};

enum class LCD_Glyph_Type : uint8_t {
    play,
    pause
};

static const uint8_t be780_lcd_font[BE780_LCD_FONT_SIZE][2] = {
    {0x80, 0x76}, {0x40, 0x60}, {0xa4, 0x54}, {0xa0, 0x70},
    {0x24, 0x62}, {0xa4, 0x32}, {0xa4, 0x36}, {0x80, 0x60},
    {0xa4, 0x76}, {0xa4, 0x72}, {0x00, 0x00}, {0xa4, 0x66},
    {0xa8, 0x70}, {0x80, 0x16}, {0x88, 0x70}, {0x84, 0x16},
    {0x84, 0x06}, {0xa0, 0x36}, {0x24, 0x66}, {0x08, 0x00},
    {0x00, 0x74}, {0x50, 0x0e}, {0x00, 0x16}, {0x42, 0x66},
    {0x12, 0x66}, {0x80, 0x76}, {0xa4, 0x46}, {0x90, 0x76},
    {0xb4, 0x46}, {0xa4, 0x32}, {0x88, 0x00}, {0x00, 0x76},
    {0x40, 0x0e}, {0x10, 0x6e}, {0x52, 0x08}, {0x42, 0x08},
    {0xc0, 0x18}, {0x24, 0x00}
};

static const uint8_t LCD_14SEG_GLYPH_PLAY[2] = {0x02, 0x0E};
static const uint8_t LCD_14SEG_GLYPH_PAUSE[2] = {0x00, 0x66};

static const uint8_t be780_lcd_position[BE780_LCD_CHARACTER_COUNT][2] = {
    /* visual character 0 -> DISPLAY_CHAR0 */
    {3u, 11u},
    /* visual character 1 -> DISPLAY_CHAR1 */
    {1u, 9u},
    /* visual character 2 -> DISPLAY_CHAR2 */
    {0u, 8u},
    /* visual character 3 -> DISPLAY_CHAR3 */
    {6u, 14u},
    /* visual character 4 -> DISPLAY_CHAR4, the separate preset cell */
    {5u, 13u}
};

static int lcd_ascii_to_font_index(char ch)
{
    const uint8_t c = (uint8_t)ch;

    if (c >= (uint8_t)'0' && c <= (uint8_t)'9') {
        return (int)(c - (uint8_t)'0');
    }
    if (c == (uint8_t)' ') {
        return 0x0a;
    }
    if (c >= (uint8_t)'a' && c <= (uint8_t)'z') {
        return 0x0b + (int)(c - (uint8_t)'a');
    }
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return 0x0b + (int)(c - (uint8_t)'A');
    }
    if (c == (uint8_t)'-') {
        return 0x25;
    }
    return -1;
}

int lcd_set_glyph(uint8_t* frame, unsigned int position, LCD_Glyph_Type glyph)
{
    const uint8_t *glyph_entry;
    const uint8_t *frame_position;

    if (frame == NULL || position >= BE780_LCD_CHARACTER_COUNT) {
        return -1;
    }

    switch (glyph) {
        case LCD_Glyph_Type::play:
            glyph_entry = LCD_14SEG_GLYPH_PLAY;
            break;
        case LCD_Glyph_Type::pause:
            glyph_entry = LCD_14SEG_GLYPH_PAUSE;
            break;
        default:
            return -1;
    }

    frame_position = be780_lcd_position[position];

    frame[frame_position[0]] = (frame[frame_position[0]] & 0x01) | (glyph_entry[0] & 0xfe);
    frame[frame_position[1]] = (frame[frame_position[1]] & 0x80) | (glyph_entry[1] & 0x7f);

    return 0;
}

/*
 * Replace one visible 14-segment character in an existing 16-byte frame.
 *
 * position is the visual left-to-right character position, 0 through 4.
 * Digits, space, ASCII A-Z (case-insensitive), and '-' are supported. Returns 0
 * for success and -1 for an invalid frame/position or unsupported character.
 * On failure, the frame is unchanged.
 */
int lcd_set_ascii(uint8_t* frame, unsigned int position, char ch)
{
    const int font_index = lcd_ascii_to_font_index(ch);
    const uint8_t *font_entry;
    const uint8_t *frame_position;

    if (frame == NULL || position >= BE780_LCD_CHARACTER_COUNT ||
        font_index < 0) {
        return -1;
    }

    font_entry = be780_lcd_font[font_index];
    frame_position = be780_lcd_position[position];

    /*
     * BP1 font data uses bits 1-7; BP2 font data uses bits 0-6. Preserve
     * bit 0 in BP1 and bit 7 in BP2 because OE may use those reserved
     * positions for display state outside the plain font glyph.
     *
     * 14-segment bit mapping for each {BP1, BP2} font byte:
     *
     *       segment   BP1 mask   BP2 mask
     *          a       0x80       0x00
     *          b       0x00       0x40
     *          c       0x00       0x20
     *          d       0x00       0x10
     *          e       0x00       0x04
     *          f       0x00       0x02
     *          g1      0x04       0x00
     *          g2      0x20       0x00
     *          h       0x02       0x00
     *          i+l     0x08       0x00
     *          j       0x40       0x00
     *          k       0x00       0x08
     *          m       0x10       0x00
     *
     * The digit constraints establish the outer segments and g1/g2. The
     * letter constraints (M/N/Q/R/W/X/Y/Z in particular) establish h/j/k/m,
     * and I/T establish the center-vertical bit at BP1 0x08. BP2 0x01 is the
     * only other bit and none of the 48 OE font entries uses it. Assigning
     * these two as upper i and lower l follows standard 14-segment naming;
     * the OE glyphs do not distinguish that orientation.
     *
     * Derived checks:
     *   0 = abcdef       0 = {0x80, 0x76}
     *   1 = bcj          1 = {0x40, 0x60}
     *   8 = abcdefg1g2   8 = {0xa4, 0x76}
     *   M = bcefhj       M = {0x42, 0x66}
     *   X = hjkm         X = {0x52, 0x08}
     */
    frame[frame_position[0]] =
        (uint8_t)((frame[frame_position[0]] & 0x01u) | font_entry[0]);
    frame[frame_position[1]] =
        (uint8_t)((frame[frame_position[1]] & 0x80u) | font_entry[1]);

    return 0;
}

static constexpr uint8_t REG_ADDR_STATUS                = 0x00;
static constexpr uint8_t REG_ADDR_KEY_EVENT             = 0x01;
static constexpr uint8_t REG_ADDR_LCD_BUFFER            = 0x03;
static constexpr uint8_t REG_ADDR_AUDIO_SRC             = 0x13;
static constexpr uint8_t REG_ADDR_AUDIO_SETTINGS        = 0x14;
static constexpr uint8_t REG_ADDR_MOD_FW_VERSION        = 0x1B;
static constexpr uint8_t REG_ADDR_END                   = 0x1D;

enum class Audio_Source : uint8_t {
    radio,
    bt
};

inline constexpr char NVS_KEY_BE780_LAST_SOURCE[] = "be780_lastsrc";

// Primary key codes sent my OE mod firmware
enum class Flat_Key : uint8_t {
    none,
    digit_8,
    digit_7,
    digit_6,
    digit_5,
    antenna,
    star,
    digit_0,
    digit_9,
    seek_up,
    seek_down,
    fine_tune_up,
    fine_tune_down,
    treble,
    bass,
    volume_up,
    volume_down,
    scan_up,
    scan_down,
    digit_2_alt,
    digit_1_alt,
    digit_4,
    digit_3,
    digit_2,
    digit_1,
    off
};

static constexpr Flat_Key KEY_ACTIVATE_BT_SOURCE = Flat_Key::digit_0;
static constexpr Flat_Key KEY_TOGGLE_PLAY_PAUSE = Flat_Key::star;
static constexpr Flat_Key KEY_TOGGLE_NEXT_TRACK = Flat_Key::seek_up;
static constexpr Flat_Key KEY_TOGGLE_PREV_TRACK = Flat_Key::seek_down;
static constexpr Flat_Key KEY_BT_CONNECT = Flat_Key::antenna;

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

class App : public Integration_App
{
public:

    static constexpr uint8_t RS1_I2C_ADDR = 0x06;

    enum class Power_Mode {

        // normal power up mode
        normal,

        // For when 12V_IGN is active but radio is turned off by user
        // ESP32 is powered down, RP2040 is monitoring for user turn-on
        light_sleep,

        // 12V_IGN is turned off. ESP32 powered down, RP2040 in dormant mode
        // awaiting ignition-on signal
        dormant
    };

    App(App_Context* ctx)
        : Integration_App(ctx)
    {
        _instance = this;
    }

    virtual bool start() override {
        _lcd_mutex.init();
        _queue.init();
        _task.init();
        return true;
    }

private:

    struct Event {

        enum class Type {
            ignition_on_signal_turned_off,
            regmap_isr_evt,
            i2c_sniff_rx,
            power_on_detect_timer_fired
        };
        Type type;

        union {
            RegMap_Event event;
            struct {
                uint8_t size;
                uint8_t payload[16];
            } i2c_sniff;
        };
    };

    void perform_power_down_reboot() {

        // inform the ESP32 to power down
        barbi::Error err = _ctx->bt.power_down();
        if (err != barbi::Error::none) {
            eloge("ESP32 Power down error: {}", magic_enum::enum_name(err));
        } else {
            elogi("ESP32 powered down successfully");
        }

        // commit any pending NVS changes before powering down
        if (_ctx->nvs->isDirty()) {
            _ctx->nvs->commit();
        }

        // pause to allow the ESP32 to power down
        vTaskDelay(pdMS_TO_TICKS(500));

        elogi("Rebooting system after power down...");

        // allow final log to print
        vTaskDelay(pdMS_TO_TICKS(50));

        // trigger a reboot at user power off as a way to reset the system to a known state
        // when we reboot, we'll see the radio is powered off by the user and enter light sleep
        reboot();
    }

    void handle_button_pressed(Flat_Key key) {
        elogd("Button pressed: {}", magic_enum::enum_name(key));
        switch (key) {
            case Flat_Key::off:
                perform_power_down_reboot();
                break;
            case Flat_Key::star:

                elogi("Play/pause button pressed");
                if (_is_playing) {
                    barbi::Error err = _ctx->bt.pause();
                    if (err != barbi::Error::none) {
                    	eloge("Pause error: {}", magic_enum::enum_name(err));
                    }
                } else {
                    barbi::Error err = _ctx->bt.play();
                    if (err != barbi::Error::none) {
                        eloge("Play error: {}", magic_enum::enum_name(err));
                    }
                }
                // _is_playing = !_is_playing;
                // update_lcd_bt();
                break;
            case Flat_Key::seek_up: {
                elogi("Seek up pressed");
                barbi::Error err = _ctx->bt.next_track();
                if (err != barbi::Error::none) {
                    eloge("Next track error: {}", magic_enum::enum_name(err));
                }
                break;
            }
            case Flat_Key::seek_down: {
                elogi("Seek down pressed");
                barbi::Error err = _ctx->bt.previous_track();
                if (err != barbi::Error::none) {
                	eloge("Previous track error: {}", magic_enum::enum_name(err));
                }
                break;
            }
        }
    }

    void lcd_write(char const* main_str, LCD_Char_Type preset_char_type, uint8_t preset_char) {
        uint8_t frame[BE780_LCD_FRAME_SIZE];
        memset(frame, 0, sizeof(frame));

        for (uint8_t i = 0; i < 4; i++) {
            if (main_str[i] == '\0') break;
            lcd_set_ascii(frame, i, main_str[i]);
        }
        switch (preset_char_type) {
            case LCD_Char_Type::ascii:
                lcd_set_ascii(frame, 4, preset_char);
                break;
            case LCD_Char_Type::glyph:
                lcd_set_glyph(frame, 4, static_cast<LCD_Glyph_Type>(preset_char));
                break;
            default:
                break;
        }

        _reg_map.set_lcd(true, frame);
    }

    void update_lcd_bt() {
        SMutex_Lock lock(_lcd_mutex);
        if (!lock.acquired()) {
            eloge("Failed to lock LCD state");
            return;
        }
        lcd_write(_lcd_live_text, LCD_Char_Type::glyph,
            _is_playing ? static_cast<uint8_t>(LCD_Glyph_Type::play) : static_cast<uint8_t>(LCD_Glyph_Type::pause));
    }

    void render_lcd_scroll_text() {
        if (_lcd_scroll_text.empty()) {
            return;
        }

        for (size_t i = 0; i < 4; ++i) {
            _lcd_live_text[i] = _lcd_scroll_text[(_lcd_scroll_offset + i) % _lcd_scroll_text.size()];
        }
        _lcd_live_text[4] = '\0';
    }

    void update_lcd_media_text(std::string const& title, std::string const& artist) {
        std::string scroll_text;
        if (!title.empty() && !artist.empty()) {
            scroll_text = title + " - " + artist;
        } else {
            scroll_text = title.empty() ? artist : title;
        }

        if (scroll_text.empty()) {
            _lcd_scroll_text.clear();
            _lcd_scroll_offset = 0;
            _lcd_scroll_poll_count = 0;
            strcpy(_lcd_live_text, "  BT");
            return;
        }

        scroll_text.append(LCD_SCROLL_RESTART_SPACES, ' ');
        if (scroll_text != _lcd_scroll_text) {
            _lcd_scroll_text = std::move(scroll_text);
            _lcd_scroll_offset = 0;
            _lcd_scroll_poll_count = 0;
            render_lcd_scroll_text();
        }
    }

    void handle_lcd_buffer_updated() {
        {
            SMutex_Lock lock(_lcd_mutex);
            if (!lock.acquired()) {
                eloge("Failed to lock LCD scroll state");
                return;
            }

            if (_lcd_scroll_text.empty()) {
                return;
            }

            ++_lcd_scroll_poll_count;
            if (_lcd_scroll_poll_count >= LCD_SCROLL_POLL_INTERVAL) {
                _lcd_scroll_poll_count = 0;
                _lcd_scroll_offset = (_lcd_scroll_offset + 1) % _lcd_scroll_text.size();
                render_lcd_scroll_text();
            }
        }

        // Keep the LCD update pending so the next OE poll continues the cadence.
        update_lcd_bt();
    }

    void handle_regmap_event(RegMap_Event evt) {
        switch (evt.type) {
            case RegMap_Event::Type::mod_oe_fw_version_indicated:
                elogd("Radio powered ON. Mod OE FW Version v{}.{}", evt.mod_fw_version.major, evt.mod_fw_version.minor);
                _power_on_det_delay_timer.stop();
                vTaskDelay(pdMS_TO_TICKS(500));
                esp32_enable(true);
                break;
            case RegMap_Event::Type::bt_source_selected:
                _reg_map.set_audio_source(Audio_Source::bt);
                update_lcd_bt();
                elogd("BT source SELECTED");
                _ctx->nvs->set_u8(NVS_KEY_BE780_LAST_SOURCE, static_cast<uint8_t>(Audio_Source::bt));
                break;
            case RegMap_Event::Type::bt_source_deselected:
                elogd("BT source DESELECTED");
                _ctx->nvs->set_u8(NVS_KEY_BE780_LAST_SOURCE, static_cast<uint8_t>(Audio_Source::radio));
                break;
            case RegMap_Event::Type::button_pressed:
                handle_button_pressed(evt.button_event.key);
                break;
            case RegMap_Event::Type::i2c_trace_rx:
                elogd("I2C RX: {:02X}", evt.i2c_trace.value);
                break;
            case RegMap_Event::Type::i2c_trace_tx:
                elogd("I2C TX: {:02X}", evt.i2c_trace.value);
                break;
            case RegMap_Event::Type::i2c_trace_end:
                elogd("I2C FINISH");
                break;
            case RegMap_Event::Type::lcd_buffer_updated:
                handle_lcd_buffer_updated();
                break;
            case RegMap_Event::Type::status_request_received:

                if (_power_on_det_delay_timer.is_active()) {
                    _power_on_det_delay_timer.stop();
                    elogd("Status request received, radio appears to be powered ON");
                    esp32_enable(true);
                }
                break;
        }
    }

    void print_tda7300_sniff(uint8_t const* data, uint8_t size) {
        // elogd_buf(data, size, "Sniff TDA7300");
        printf("TDA7300: ");
        for (uint8_t i = 0; i < size; ++i) {
            uint8_t val = data[i];

            // audio switch - top 3 bits set to 0b010
            if ((val & 0xE0) == 0x40) {
                printf("Source=");
                uint8_t src = val & 0x07;
                switch (src) {
                    case 0: printf("Stereo 1,"); break;
                    case 1: printf("Stereo 2,"); break;
                    case 2: printf("Stereo 3,"); break;
                    case 3: printf("Stereo 4,"); break;
                    case 4: printf("Mono,"); break;
                    default: printf("Not allowed,"); break;
                }
            }

            // volume control - top 2 bits set to 0
            if ((val & 0xC0) == 0) {
                uint8_t vol_bits_coarse = (val & 0x38) >> 3;
                uint8_t vol_bits_fine = val & 0x07;
                if (vol_bits_fine <= 4) {
                    int16_t vol_coarse_db = 10 - (vol_bits_coarse * 10);
                    int16_t vol_fine_db = -1 * (vol_bits_fine * 2);
                    int16_t vol_db = vol_coarse_db + vol_fine_db;
                    printf("Vol=%ddB, ", vol_db);
                } else {
                    printf("Vol=Not allowed, ");
                }
            }

            static constexpr int16_t tone_tenths_db_by_code[] = {
                -150, -150, -125, -100, -75, -50, -25, 0,
                150, 150, 125, 100, 75, 50, 25, 0,
            };

            // bass control - top 4 bits set to 0b0110
            if ((val & 0xF0) == 0x60) {
                uint8_t bass_code = val & 0x0F;
                int16_t bass_tenths_db = tone_tenths_db_by_code[bass_code];
                int16_t bass_magnitude_tenths_db =
                    bass_tenths_db < 0 ? -bass_tenths_db : bass_tenths_db;
                printf("Bass=%s%d.%ddB, ",
                    bass_tenths_db < 0 ? "-" : "",
                    bass_magnitude_tenths_db / 10,
                    bass_magnitude_tenths_db % 10);
            }

            // treble control - top 4 bits set to 0b0111
            if ((val & 0xF0) == 0x70) {
                uint8_t treble_code = val & 0x0F;
                int16_t treble_tenths_db = tone_tenths_db_by_code[treble_code];
                int16_t treble_magnitude_tenths_db =
                    treble_tenths_db < 0 ? -treble_tenths_db : treble_tenths_db;
                printf("Treble=%s%d.%ddB, ",
                    treble_tenths_db < 0 ? "-" : "",
                    treble_magnitude_tenths_db / 10,
                    treble_magnitude_tenths_db % 10);
            }

            // speaker attenuators - top bit set to 1, next 2 bits select the speaker
            if ((val & 0xE0) >= 0x80) {
                static constexpr char const* speaker_by_code[] = {"LF", "RF", "LR", "RR"};
                char const* speaker = speaker_by_code[((val & 0xE0) >> 5) - 4];

                uint8_t speaker_bits_coarse = (val & 0x18) >> 3;
                uint8_t speaker_bits_fine = val & 0x07;
                if (speaker_bits_fine <= 4) {
                    int16_t speaker_attenuation_db =
                        -1 * (speaker_bits_coarse * 10 + speaker_bits_fine * 2);
                    printf("%s=%ddB, ", speaker, speaker_attenuation_db);
                } else {
                    printf("Speaker%s=Not allowed, ", speaker);
                }
            }
        }
        printf("\n");
    }

    void power_on_det_delay_timer_fired() {
        elogd("Power on detect delay timer fired, radio appears to be powered off");
        esp32_enable(false);
    }

    void task_run()
    {
        elog::set_task_color(INTEGRATION_TASK_LOG_COLOR);

        // setup our OETAP_D7 GPIO to trigger on a change to know when we should enter/exit low-power mode
        // based on when the 12V_SW actually turns on (which will turn on the 5V rail connected to AMDET
        // that powers the OE MCU). Rising edge handling is done by a specific dormant-power-mode handler
        epp::GPIO_Input turn_on_det_input = {
            .pin = PLATPIN_AMDET,
            .pull = epp::GPIO_Pull::none,
            .edge = epp::GPIO_Trigger::falling,
            .context = this,
            .isr_callback = [](void* context, uint8_t pin, epp::GPIO_Trigger edge) {
                auto* self = static_cast<App*>(context);
                Event evt;
                evt.type = Event::Type::ignition_on_signal_turned_off;
                xQueueSendFromISR(self->_queue(), &evt, nullptr);
            }
        };
        _ctx->gpio.register_input(turn_on_det_input);

        epp::GPIO_Input turn_on_det_conf = {
            .pin = PLATPIN_AMDET,
            .pull = epp::GPIO_Pull::none,
            .edge = epp::GPIO_Trigger::falling,
            .context = this,
            .isr_callback = [](void* context, uint8_t pin, epp::GPIO_Trigger edge) {
                auto* self = static_cast<App*>(context);
                Event evt;
                evt.type = Event::Type::ignition_on_signal_turned_off;
                xQueueSendFromISR(self->_queue(), &evt, nullptr);
            }
        };
        _ctx->gpio.register_input(turn_on_det_conf);

        _prev_ign_on_signal = _ctx->gpio.read(PLATPIN_AMDET);

        if (_ctx->nvs->contains(NVS_KEY_BE780_LAST_SOURCE)) {
            uint8_t val = 0;
            _ctx->nvs->get_u8(NVS_KEY_BE780_LAST_SOURCE, &val);
            _source = static_cast<Audio_Source>(val);
        }
        elogi("BE780 startup audio source: {}", magic_enum::enum_name(_source));

#if SNIFF_AUSIOSP
        I2CSlaveSniffer::Config i2c_conf = {
            .i2cInst = i2c1,
            .sclPin = PLATPIN_OETAP_D0,
            .sdaPin = PLATPIN_OETAP_D1,
            .i2cAddr = 0x44,
            .onMessageRxIRQ = [this](uint8_t const* data, uint8_t size) {
                Event evt;
                evt.type = Event::Type::i2c_sniff_rx;
                evt.i2c_sniff.size = size;
                memcpy(evt.i2c_sniff.payload, data, size);
                xQueueSendFromISR(_queue(), &evt, nullptr);
            }
        };
        _audiosp_sniffer = make_unique<I2CSlaveSniffer>(i2c_conf);
#else
        // if the 5V ignition signal is not on, enter dormant mode immediately
        _prev_ign_on_signal = _ctx->gpio.read(PLATPIN_AMDET);

        elogi("Initial ignition signal state: {}", _prev_ign_on_signal);
        if (!_prev_ign_on_signal) {
            esp32_enable(false);
            epp::enter_dormant_until_gpio_level(PLATPIN_AMDET, true);
            _prev_ign_on_signal = _ctx->gpio.read(PLATPIN_AMDET);
            elogi("Woke from dormant power mode");
        }

        _power_on_det_delay_timer.init();
        _power_on_det_delay_timer.start();

        // initialize our I2C slave register map class with who the current source should be
        _reg_map.set_audio_source(_source);
        {
            SMutex_Lock lock(_lcd_mutex);
            if (lock.acquired()) {
                strcpy(_lcd_live_text, "  BT");
            } else {
                eloge("Failed to initialize LCD state");
            }
        }
        update_lcd_bt();
        _reg_map.start();
#endif

        elogd("BE780 task entering event loop");
        Event evt;
        for (;;) {
            if (pdTRUE == xQueueReceive(_queue(), &evt, portMAX_DELAY)) {
                switch (evt.type) {
                    case Event::Type::ignition_on_signal_turned_off: {
                        bool new_val = _ctx->gpio.read(PLATPIN_AMDET);
                        if (!new_val && _prev_ign_on_signal) {
                            _prev_ign_on_signal = new_val;
                            elogi("Ignition turned OFF");
                            perform_power_down_reboot();
                        }
                        break;
                    }
                    case Event::Type::regmap_isr_evt:
                        handle_regmap_event(evt.event);
                        break;
                    case Event::Type::i2c_sniff_rx:
                        print_tda7300_sniff(evt.i2c_sniff.payload, evt.i2c_sniff.size);
                        break;
                    case Event::Type::power_on_detect_timer_fired:
                        power_on_det_delay_timer_fired();
                        break;
                }
            }
        }
    }

    virtual void a2dp_state_changed(Integration_App::A2DP_State const& state) override {
        elogi("A2DP state changed: connected={}, transport={}", state.connected, magic_enum::enum_name(state.transport_state));
        elogi("     artist='{}', album='{}', title='{}'", state.artist, state.album, state.title);
        {
            SMutex_Lock lock(_lcd_mutex);
            if (!lock.acquired()) {
                eloge("Failed to lock LCD metadata state");
                return;
            }
            _is_playing = state.transport_state == barbi::media::Transport_State::playing;
            update_lcd_media_text(state.title, state.artist);
        }
        update_lcd_bt();
    }

private:

    static inline App* _instance = nullptr;

    static void _task_run(void *arg) {
        _instance->task_run();
    }

    static constexpr char TASK_NAME[] = "BE780";

    SQueue<
        20,
        sizeof(Event)
    > _queue;

    STask<
        TASK_NAME,
        1024,
        configMAX_PRIORITIES - 3,
        _task_run
    > _task;

    bool _prev_ign_on_signal = false;

    void i2c_rx_callback(RegMap_Event evt) {
        Event e;
        e.type = Event::Type::regmap_isr_evt;
        e.event = evt;
        xQueueSendFromISR(_queue(), &e, nullptr);
    }

    static void _i2c_rx_callback(RegMap_Event evt) {
        if (_instance) {
            _instance->i2c_rx_callback(evt);
        }
    }

    I2C_Register_Map<
        1,
        PLATPIN_OETAP_D0,
        PLATPIN_OETAP_D1,
        RS1_I2C_ADDR,
        _i2c_rx_callback
    > _reg_map;

    static constexpr char POWER_ON_DETECT_DELAY_TIMER_NAME[] = "PWRONDET";
    static void power_on_det_delay_timer_fired(void* arg) {
        Event e;
        e.type = Event::Type::power_on_detect_timer_fired;
        xQueueSend(_instance->_queue(), &e, portMAX_DELAY);
    }

    STimer <
        POWER_ON_DETECT_DELAY_TIMER_NAME,
        400, // delay in milliseconds, twice the OE MCU's polling interval
        false, // repeat
        power_on_det_delay_timer_fired
    > _power_on_det_delay_timer;

    std::unique_ptr<I2CSlaveSniffer> _audiosp_sniffer;

    Audio_Source _source = Audio_Source::bt;

    bool _is_playing = false;

    char _lcd_live_text[5];
    std::string _lcd_scroll_text;
    size_t _lcd_scroll_offset = 0;
    uint8_t _lcd_scroll_poll_count = 0;
    SMutex _lcd_mutex;


};

}