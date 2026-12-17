//
//  Created by Jay Coggin on 6/7/25.
//  SPDX-FileCopyrightText: 2025 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include "integration_app_base.h"
#include "app_statics.h"
#include "crp_platform.h"

#include "electrosleuth/ui/font_14segment_ascii.h"

#include <array>

// bare metal run loop for handling I2C redirection and faking responses to buttong reades by the OE MCU
namespace porsche_cr210 {
    void i2c_redirector_run();

    void i2c_redirector_enable(bool enable);
}

/*
    Reverse engineered positions for each LCD segment in the LCD frame buffer.
    20 byte frame buffer, 160 bit positions, all used.

    Naming syntax:
      Starting letter:
        d = segemnt display digit. #1 starts at left of main 8-character section. #8
            is at right of main 8-character section. Leftmost digit on display (smaller section)
            is #9, rightmost digit of smaller section is #11. Number after the "d" is the digit
            number.

            Value after underscore: concatenation of all segments in the digit lit by that bit.
            Uses standard 14-segment display notation
        g = 1 or more text/graphic glyphs

            Value after underscore: underscore-separated list of glyphs lit by the bit. If a glyph
            name begins with a digit, that means it's above that numbered digit button.
*/
enum class CR210_LCD_Segment : uint8_t {
    d8_j,
    d8_g1,
    d8_il,
    d8_e,
    d8_b,
    d8_k,           // 5
    d8_g2,
    g_dolbyb,
    d8_c,
    d8_d,
    d8_m,           // 10
    g_dolbyc,
    d8_a,
    d8_f,
    d8_h,
    g_eon,          // 15
    d7_j,
    d7_g1,
    d7_il,
    d7_e,
    d7_b,           // 20
    d7_k,
    d7_g2,
    g_1fl,
    d7_c,
    d7_d,           // 25
    d7_m,
    g_8sigma,
    d7_a,
    d7_f,
    d7_h,           // 30
    g_tpbg,
    d6_j,
    d6_g1,
    d6_il,
    d6_e,           // 35
    d6_b,
    d6_k,
    d6_g2,
    g_colon,
    d6_c,           // 40
    d6_d,
    d6_m,
    g_88_99,
    d6_a,
    d6_f,           // 45
    d6_h,
    g_tpfg,
    d5_j,
    d5_g1,
    d5_il,          // 50
    d5_e,
    d5_b,
    d5_k,
    d5_g2,
    d5_dp,          // 55
    d5_c,
    d5_d,
    d5_m,
    g_4t_7rp,
    d5_a,           // 60
    d5_f,
    d5_h,
    g_filter,
    d4_j,
    d4_g1,          // 65
    d4_il,
    d4_e,
    d4_b,
    d4_k,
    d4_g2,          // 70
    g_33_44,
    d4_c,
    d4_d,
    d4_m,
    g_55_66_77,     // 75
    d4_a,
    d4_f,
    d4_h,
    g_9dolby,
    d3_j,           // 80
    d3_g1,
    d3_il,
    d3_e,
    d3_b,
    d3_k,           // 85
    d3_g2,
    g_sb,
    d3_c,
    d3_d,
    d3_m,           // 90
    g_5arrow_6arrow_inner,
    d3_a,
    d3_f,
    d3_h,
    g_0as,          // 95
    d2_j,
    d2_g1,
    d2_il,
    d2_e,
    d2_b,           // 100
    d2_k,
    d2_g2,
    g_rp,
    d2_c,
    d2_d,           // 105
    d2_m,
    g_5arrow_6arrow_outer,
    d2_a,
    d2_f,
    d2_h,           // 110
    g_00,
    d1_j,
    d1_g1,
    d1_il,
    d1_e,           // 115
    d1_b,
    d1_k,
    d1_g2,
    g_1minus_note_2plus_3minus_note_4plus_5b_7up_f_8down_9ld,
    d1_c,           // 120
    d1_d,
    d1_m,
    g_sc,
    d1_a,
    d1_f,           // 125
    d1_h,
    g_9sb,
    d11_f,
    d11_e,
    d11_g1,         // 130
    d11_d,
    d11_a,
    d11_g2,
    d11_b,
    d11_c,          // 135
    d10_a,
    d10_g,
    d10_hj,
    d10_km,
    g_d10uprightvertbarleft, // 140
    d10_b,
    g_d10uprightvertbarright,
    d10_c,
    d9_b,
    d9_g1,         // 145
    d9_cg2,
    d9_d,
    g_as,
    d10_ef,
    d10_left_serifs,    // 150
    d10_d,
    g_21,
    g_11,
    g_22,
    g_3pt5,         // 155
    d9_a,
    d9_f,
    d9_il,
    d9_e,
};

#define CR210_I2C_INST_SLAVE i2c1
#define CR210_i2C_INST_MASTER i2c0

class CR210_LCD_Driver
{
public:
    static constexpr uint8_t I2C_ADDR_LCD = 0x38;
    static constexpr uint8_t FRAME_BUFFER_LEN = 20;
    static constexpr uint8_t LCD_NUM_SEGMENTS = FRAME_BUFFER_LEN * 8;

    CR210_LCD_Driver()
    {
        // Initialize the LCD driver, if needed
    }

    void set_all_segments_on()
    {
        std::fill(_lcd_frame_buffer.begin(), _lcd_frame_buffer.end(), 0xFF);
        write_lcd_frame_buffer();
    }
    void set_all_segments_off()
    {
        std::fill(_lcd_frame_buffer.begin(), _lcd_frame_buffer.end(), 0);
        write_lcd_frame_buffer();
    }

    void set_single_segment_on(uint8_t segment)
    {
        std::fill(_lcd_frame_buffer.begin(), _lcd_frame_buffer.end(), 0);
        if (segment < LCD_NUM_SEGMENTS) {
            _lcd_frame_buffer[segment / 8] |= (1 << (segment % 8));
        }
        write_lcd_frame_buffer();
    }

    void display_text(const char* text)
    {
        // Clear the frame buffer
        std::fill(_lcd_frame_buffer.begin(), _lcd_frame_buffer.end(), 0);

        render_small_bt();

        // Display the text on the LCD
        uint32_t text_len = strlen(text);
        for (uint32_t i = 0; i < text_len && i < 8; ++i) {
            render_char_at_index(text[i], i + 1);   // Start at index 1 for the first digit
        }

        write_lcd_frame_buffer();
    }

private:
    // Segment J is the first in each digit. These are the offset of the each segment relative to J.
    static constexpr uint8_t FB_OFFSET_G1 = 1;
    static constexpr uint8_t FB_OFFSET_IL = 2;
    static constexpr uint8_t FB_OFFSET_E = 3;
    static constexpr uint8_t FB_OFFSET_B = 4;
    static constexpr uint8_t FB_OFFSET_K = 5;
    static constexpr uint8_t FB_OFFSET_G2 = 6;
    static constexpr uint8_t FB_OFFSET_DP = 7;  // only valid on digit 5
    static constexpr uint8_t FB_OFFSET_C = 8;
    static constexpr uint8_t FB_OFFSET_D = 9;
    static constexpr uint8_t FB_OFFSET_M = 10;
    static constexpr uint8_t FB_OFFSET_A = 12;
    static constexpr uint8_t FB_OFFSET_F = 13;
    static constexpr uint8_t FB_OFFSET_H = 14;

    void set_segment_on(CR210_LCD_Segment segment)
    {
        // Calculate the index in the frame buffer
        uint8_t idx = static_cast<uint8_t>(segment);
        if (idx < LCD_NUM_SEGMENTS) {
            _lcd_frame_buffer[idx / 8] |= (1 << (idx % 8));
        }
    }

    void render_small_hi()
    {
        set_segment_on(CR210_LCD_Segment::d10_ef);
        set_segment_on(CR210_LCD_Segment::d10_g);
        set_segment_on(CR210_LCD_Segment::d10_b);
        set_segment_on(CR210_LCD_Segment::d10_c);

        set_segment_on(CR210_LCD_Segment::d11_e);
        set_segment_on(CR210_LCD_Segment::d11_f);
    }

    void render_small_bt()
    {
        set_segment_on(CR210_LCD_Segment::d10_a);
        set_segment_on(CR210_LCD_Segment::d10_b);
        set_segment_on(CR210_LCD_Segment::d10_c);
        set_segment_on(CR210_LCD_Segment::d10_d);
        set_segment_on(CR210_LCD_Segment::d10_ef);
        set_segment_on(CR210_LCD_Segment::d10_g);
        set_segment_on(CR210_LCD_Segment::d10_left_serifs);

        set_segment_on(CR210_LCD_Segment::d11_d);
        set_segment_on(CR210_LCD_Segment::d11_e);
        set_segment_on(CR210_LCD_Segment::d11_f);
        set_segment_on(CR210_LCD_Segment::d11_g1);
        set_segment_on(CR210_LCD_Segment::d11_g2);
    }

    void render_char_at_index(char c, uint8_t idx)
    {
        // ASCII font starts at a space, so subtract ' ' to get the char index in the array
        uint16_t char_bitmap = FONT_14_SEG_ASCII[c - ' '];

        uint8_t digit_start_idx = 0;
        switch (idx) {
            case 8: digit_start_idx = (uint8_t)CR210_LCD_Segment::d8_j; break;
            case 7: digit_start_idx = (uint8_t)CR210_LCD_Segment::d7_j; break;
            case 6: digit_start_idx = (uint8_t)CR210_LCD_Segment::d6_j; break;
            case 5: digit_start_idx = (uint8_t)CR210_LCD_Segment::d5_j; break;
            case 4: digit_start_idx = (uint8_t)CR210_LCD_Segment::d4_j; break;
            case 3: digit_start_idx = (uint8_t)CR210_LCD_Segment::d3_j; break;
            case 2: digit_start_idx = (uint8_t)CR210_LCD_Segment::d2_j; break;
            case 1: digit_start_idx = (uint8_t)CR210_LCD_Segment::d1_j; break;
            default:
                return;
        }

        // Each char_bitmap has its 14 segments arranged from H..L as:
        //      DP-N-M-L-K-J-H-G2-G1-F-E-D-C-B-A
        // But their naming is different than ours - they skip the "i" segment, so the mapping of just segment names is:
        //      Theres:  DP-N-M-L-K-J-H-G2-G1-F-E-D-C-B-A
        //      Ours:    DP-M-L-K-J-I-H-G2-G1-F-E-D-C-B-A
        // In addition, our segments are arranged in a random order relative to the first segment of the digit in the frame buffer

        uint8_t digit_idx = 0;

        // if the A segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 0)) {
            digit_idx = digit_start_idx + FB_OFFSET_A;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the B segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 1)) {
            digit_idx = digit_start_idx + FB_OFFSET_B;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the C segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 2)) {
            digit_idx = digit_start_idx + FB_OFFSET_C;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the D segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 3)) {
            digit_idx = digit_start_idx + FB_OFFSET_D;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the E segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 4)) {
            digit_idx = digit_start_idx + FB_OFFSET_E;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the F segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 5)) {
            digit_idx = digit_start_idx + FB_OFFSET_F;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the G1 segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 6)) {
            digit_idx = digit_start_idx + FB_OFFSET_G1;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the G2 segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 7)) {
            digit_idx = digit_start_idx + FB_OFFSET_G2;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the H segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 8)) {
            digit_idx = digit_start_idx + FB_OFFSET_H;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // Our I and L segments are tied together in hardware, so if either the "J" or "M" (their naming) segment is on,
        // set our il bit
        if (char_bitmap & (1 << 9) || char_bitmap & (1 << 12)) {
            digit_idx = digit_start_idx + FB_OFFSET_IL;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if (our) J segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 10)) {
            digit_idx = digit_start_idx;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if (our) K segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 11)) {
            digit_idx = digit_start_idx + FB_OFFSET_K;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if (our) M segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 13)) {
            digit_idx = digit_start_idx + FB_OFFSET_M;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
        // if the DP segment is set, set the corresponding bit in the frame buffer
        if (char_bitmap & (1 << 14)) {
            digit_idx = digit_start_idx + FB_OFFSET_DP;
            _lcd_frame_buffer[digit_idx / 8] |= (1 << (digit_idx % 8));
        }
    }

    void write_lcd_frame_buffer()
    {
        uint8_t prep_msg[2] = {0xE0, 0x48};
        crp_i2c_write(I2C_ADDR_LCD, prep_msg, sizeof(prep_msg));

        uint8_t i2c_tx_buffer[FRAME_BUFFER_LEN + 1];
        i2c_tx_buffer[0] = 0;
        memcpy(i2c_tx_buffer + 1, _lcd_frame_buffer.data(), FRAME_BUFFER_LEN);
        crp_i2c_write(I2C_ADDR_LCD, i2c_tx_buffer, FRAME_BUFFER_LEN + 1);
    }

    std::array<uint8_t, FRAME_BUFFER_LEN> _lcd_frame_buffer = {0};
};

template<
    void (*on_state_change)(uint8_t* state_vector, uint16_t len)
>
class RS_Driver_Porsche_CR210 : public RS_Driver
{
public:

    using CRSV_Type = crsv_bmw_cm5903l_t;
    static constexpr uint32_t RADIO_ID = CR_RADIO_ID_PORSCHE_CR210;
    static constexpr uint16_t STATE_VECTOR_LEN = sizeof(CRSV_Type);

    static constexpr uint8_t REDIRECTED_I2C_ADDR = 0x00;
    static constexpr uint8_t MAX_I2C_SLAVE_RX_SIZE = 32;
    static constexpr uint8_t PAYLOAD_LEN_LCD = 20;

    static constexpr uint8_t I2C_ADDR_LCD       = 0x38;
    static constexpr uint8_t I2C_ADDR_BTN_RMV   = 0x20;
    static constexpr uint8_t I2C_ADDR_BTN_FIXED = 0x21;

    RS_Driver_Porsche_CR210()
    {
        _instance = this;
        _queue = xQueueCreate(20, sizeof(Event));

        xTaskCreate([](void* arg) {
            ((RS_Driver_Porsche_CR210*)arg)->runTask();
        }, "RSNIFF", 4096, this, configMAX_PRIORITIES - 3, NULL);
    }

    virtual std::pair<uint8_t const*, uint16_t> get_state_vector() override
    {
        return { (uint8_t*)&_state_vector, STATE_VECTOR_LEN };
    }

    virtual QueueHandle_t get_queue() override { return _queue; }

private:

    static inline RS_Driver_Porsche_CR210* _instance = nullptr;

    struct Event {

        enum class Type {
            i2c_slave_rx,
            i2c_slave_tx,
            key_interrupt,
        };
        Type type;

        struct Button_Matrix_Timestamp {
            uint64_t timestamp;
            bool is_row_1;
            int8_t col_idx;
        };
        struct I2C_Slave_Rx {
            uint8_t payload[MAX_I2C_SLAVE_RX_SIZE];
            uint8_t size;
        };

        union {
            Button_Matrix_Timestamp btn_matrix_ts;
            I2C_Slave_Rx i2c_slave_rx;
        };
    };

    void runTask()
    {
        rlogd("Porsche CR210 interface task starting");

        // porsche_cr210::i2c_redirector_enable(true);

        setup_i2c_slave();
        setup_i2c_master();

        // Porsche_CR210_I2C_Redirector::Config redir_conf = {
        //     .debug_pin = PLATPIN_PIO_SIG3
        // };
        // _i2c_redirector = std::make_unique<Porsche_CR210_I2C_Redirector>(redir_conf);

        // register an interrupt for the key interrupt pin
        crp_gpio_input_conf_t key_int_conf = {
            .pin = PLATPIN_OETAP_D2,
            .pull = crp_gpio_pull_t::up,
            .edge = crp_gpio_trigger_edge_t::falling,
            .isr_callback = [this](crp_gpio_trigger_edge_t edge) {
                // disable this IRQ until re-enabled
                gpio_set_irq_enabled(PLATPIN_OETAP_D2, GPIO_IRQ_EDGE_FALL, false);
                porsche_cr210::i2c_redirector_enable(false);
                Event evt = {
                    .type = Event::Type::key_interrupt
                };
                xQueueSendFromISR(_queue, &evt, nullptr);
            }
        };
        crp_gpio_register_input(key_int_conf);

        Event evt;
        uint32_t num_key_ints = 0;
        for (;;) {
            if (pdTRUE == xQueueReceive(_queue, &evt, portMAX_DELAY)) {
                switch (evt.type) {
                    case Event::Type::i2c_slave_rx:
                        handle_i2c_slave_rx(evt.i2c_slave_rx.payload, evt.i2c_slave_rx.size);
                        break;
                    case Event::Type::i2c_slave_tx:
                        rlogd("I2C Slave TX requested");
                        break;
                    case Event::Type::key_interrupt:
                    {
                        uint32_t button_bitfield = read_buttons();
                        num_key_ints++;
                        if (num_key_ints == 2) {
                            _should_redirect = true;
                        }
                        if (_should_redirect){
                            porsche_cr210::i2c_redirector_enable(true);
                        }
                        gpio_set_irq_enabled(PLATPIN_OETAP_D2, GPIO_IRQ_EDGE_FALL, true);
                        rlogd("Button bitfield: 0x%08x", button_bitfield);
                        break;
                    }
                }
            }
        }
    }

    uint32_t _lcd_bufs_recvd = 0;

    void handle_i2c_slave_rx(uint8_t* data, uint8_t len)
    {
        // rlogd_buf(data, len, "I2C Slave RX: ");

        // I2C write would be to a start address of 0, then 20 bytes of payload
        if (data[0] == 0 && len == PAYLOAD_LEN_LCD + 1) {
            // rlogd_buf(data + 1, len - 1, "LCD Frame Buffer: ");

            // copy the payload into our last LCD frame buffer
            memcpy(_last_oe_lcd_frame_buffer.data(), data + 1, PAYLOAD_LEN_LCD);

            _lcd_bufs_recvd++;
            if (_lcd_bufs_recvd == 5) {
                rlogd("Enabled LCD SW passthrough");
                _lcd_sw_passthrough_enabled = true;
            }

            if (_lcd_sw_passthrough_enabled) {
                if (_lcd_bufs_recvd < 10) {

                    porsche_cr210::i2c_redirector_enable(false);
                    _lcd_driver.set_all_segments_on();
                    porsche_cr210::i2c_redirector_enable(_should_redirect);
                    rlogd("Showing all segments on LCD");
                } else {
                    // memcpy(_lcd_write_frame_buffer.data(), data + 1, PAYLOAD_LEN_LCD);
                    // write_lcd_frame_buffer();
                    // set_all_lcd_segments_on();
                    // display_next_segment();
                    rlogd("Showing important message");
                    porsche_cr210::i2c_redirector_enable(false);
                    _lcd_driver.display_text("COMING");
                    porsche_cr210::i2c_redirector_enable(_should_redirect);
                }
            }
        }
    }

    uint32_t _segment_bit_index = 0;

    void display_next_segment()
    {
        if (_segment_bit_index >= PAYLOAD_LEN_LCD * 8) {
            _segment_bit_index = 0; // reset to the start
        }

        porsche_cr210::i2c_redirector_enable(false);

        _lcd_driver.set_single_segment_on(_segment_bit_index);

        porsche_cr210::i2c_redirector_enable(_should_redirect);

        rlogd("Displaying segment %d", _segment_bit_index);

        _segment_bit_index++;
    }

    uint32_t get_button_bitfield_for_raw_read(uint64_t raw_val)
    {
        switch (raw_val) {
            // expected value when no buttons are pressed
            case 0x5E6E4E7F3F5F7F1F:    return 0;
            // emperically determined sequence of values for different buttons, I'm sure it makes sense if you try to figure
            // out the button matrix. Or, just use a uint64 to signal the 20 possible buttons

            // buttons on removable panel
            case 0x5E6E4E7F3D5F7F1D:    return crsv_porsche_cr210_t::BTNMASK_NUM_1;
            case 0x5E6E4E7F3F5D7F1D:    return crsv_porsche_cr210_t::BTNMASK_NUM_2;
            case 0x5E6E4E7F3F5E7F1E:    return crsv_porsche_cr210_t::BTNMASK_NUM_3;
            case 0x5E6E4E7F3E5F7F1E:    return crsv_porsche_cr210_t::BTNMASK_NUM_4;
            case 0x5E6E4E7F3B5F7F1B:    return crsv_porsche_cr210_t::BTNMASK_NUM_5;
            case 0x5E6E4E7F3F5B7F1B:    return crsv_porsche_cr210_t::BTNMASK_NUM_6;
            case 0x5E6E4E7F375F7F17:    return crsv_porsche_cr210_t::BTNMASK_NUM_7;
            case 0x5E6E4E7F3F577F17:    return crsv_porsche_cr210_t::BTNMASK_NUM_8;
            case 0x5E6E4E7F2F5F7F0F:    return crsv_porsche_cr210_t::BTNMASK_NUM_9;
            case 0x5E6E4E7F3F4F7F0F:    return crsv_porsche_cr210_t::BTNMASK_NUM_0;
            case 0x5E6E4E7E1E:          return crsv_porsche_cr210_t::BTNMASK_VOL_DOWN;
            case 0x5E6E4E7D1D:          return crsv_porsche_cr210_t::BTNMASK_VOL_UP;
            case 0x5E6E4E7717:          return crsv_porsche_cr210_t::BTNMASK_TUNE_DOWN;
            case 0x5E6E4E7B1B:          return crsv_porsche_cr210_t::BTNMASK_TUNE_UP;

            // fixed buttons
            case 0x1E2E0E7F3F5F7F1F:    return crsv_porsche_cr210_t::BTNMASK_POWER;
            case 0x5C6E4C7F3F5F7F1F:    return crsv_porsche_cr210_t::BTNMASK_TONE;
            case 0x5E6C4C7F3F5F7F1F:    return crsv_porsche_cr210_t::BTNMASK_EJECT;
            case 0x5A6E4A7F3F5F7F1F:    return crsv_porsche_cr210_t::BTNMASK_S;
            case 0x5E6A4A7F3F5F7F1F:    return crsv_porsche_cr210_t::BTNMASK_DOWN_ARROW;
            case 0x566E467F3F5F7F1F:    return crsv_porsche_cr210_t::BTNMASK_BD;
            case 0x5E66467F3F5F7F1F:    return crsv_porsche_cr210_t::BTNMASK_TP;
            default:                    return 0;
        }
    }

    uint32_t read_buttons()
    {
        // run the sequence of writes & reads just like the OE MCU
        uint64_t tot_reg_val = 0;
        uint8_t io_vals;

        crp_i2c_read(I2C_ADDR_BTN_FIXED, 0xDF, &io_vals, 1);
        tot_reg_val = (tot_reg_val << 8) | io_vals;

        crp_i2c_read(I2C_ADDR_BTN_FIXED, 0xEF, &io_vals, 1);
        tot_reg_val = (tot_reg_val << 8) | io_vals;

        crp_i2c_read(I2C_ADDR_BTN_FIXED, 0xCF, &io_vals, 1);
        tot_reg_val = (tot_reg_val << 8) | io_vals;

        crp_i2c_read(I2C_ADDR_BTN_RMV, 0x7F, &io_vals, 1);
        tot_reg_val = (tot_reg_val << 8) | io_vals;
        bool skip_next_three = io_vals != 0x7F;

        if (!skip_next_three) {
            crp_i2c_read(I2C_ADDR_BTN_RMV, 0x3F, &io_vals, 1);
            tot_reg_val = (tot_reg_val << 8) | io_vals;

            crp_i2c_read(I2C_ADDR_BTN_RMV, 0x5F, &io_vals, 1);
            tot_reg_val = (tot_reg_val << 8) | io_vals;

            crp_i2c_read(I2C_ADDR_BTN_RMV, 0x7F, &io_vals, 1);
            tot_reg_val = (tot_reg_val << 8) | io_vals;
        }

        crp_i2c_read(I2C_ADDR_BTN_RMV, 0x1F, &io_vals, 1);
        tot_reg_val = (tot_reg_val << 8) | io_vals;

        return get_button_bitfield_for_raw_read(tot_reg_val);
    }

    static void isr_i2c_slave(i2c_inst_t *i2c, i2c_slave_event_t event)
    {
        switch (event) {
            case I2C_SLAVE_RECEIVE:
            {
                _instance->_irq_i2c_rx_buffer[_instance->_irq_i2c_rx_count++] = i2c_read_byte_raw(CR210_I2C_INST_SLAVE);
                if (_instance->_irq_i2c_rx_count >= MAX_I2C_SLAVE_RX_SIZE) {
                    Event evt = {
                        .type = Event::Type::i2c_slave_rx,
                        .i2c_slave_rx = {
                            .size = _instance->_irq_i2c_rx_count
                        }
                    };
                    memcpy(evt.i2c_slave_rx.payload, _instance->_irq_i2c_rx_buffer.data(), _instance->_irq_i2c_rx_count);
                    xQueueSendFromISR(_instance->_queue, &evt, nullptr);
                    _instance->_irq_i2c_rx_count = 0;
                }
                break;
            }
            case I2C_SLAVE_REQUEST:
            {
                i2c_write_byte_raw(CR210_I2C_INST_SLAVE, 0);
                Event evt = {
                    .type = Event::Type::i2c_slave_tx
                };
                xQueueSendFromISR(_instance->_queue, &evt, nullptr);
                break;
            }
            case I2C_SLAVE_FINISH:
            {
                if (_instance->_irq_i2c_rx_count > 0) {
                    Event evt = {
                        .type = Event::Type::i2c_slave_rx,
                        .i2c_slave_rx = {
                            .size = _instance->_irq_i2c_rx_count
                        }
                    };
                    memcpy(evt.i2c_slave_rx.payload, _instance->_irq_i2c_rx_buffer.data(), _instance->_irq_i2c_rx_count);
                    xQueueSendFromISR(_instance->_queue, &evt, nullptr);
                    _instance->_irq_i2c_rx_count = 0;
                }
                break;
            }
        }
    }

    void setup_i2c_slave()
    {
        gpio_init(PLATPIN_OETAP_D0_R1);
        gpio_set_function(PLATPIN_OETAP_D0_R1, GPIO_FUNC_I2C);
        gpio_disable_pulls(PLATPIN_OETAP_D0_R1);

        gpio_init(PLATPIN_OETAP_D1_R1);
        gpio_set_function(PLATPIN_OETAP_D1_R1, GPIO_FUNC_I2C);
        gpio_disable_pulls(PLATPIN_OETAP_D1_R1);

        i2c_init(CR210_I2C_INST_SLAVE, 100e3);
        i2c_slave_init(CR210_I2C_INST_SLAVE, REDIRECTED_I2C_ADDR, &isr_i2c_slave);
    }

    void setup_i2c_master()
    {
        crp_i2c_conf_t i2c_conf = {
            .scl_pin = PLATPIN_OETAP_D0_R2,
            .sda_pin = PLATPIN_OETAP_D1_R2,
            .baud_rate = 100000,
            .disable_pullups = false
        };
        crp_i2c_master_init(i2c_conf);
    }

    void notify_state_update()
    {
        // rlogd_buf((uint8_t*)&_state_vector, STATE_VECTOR_LEN, "RS UPDATE: ");
        on_state_change((uint8_t*)&_state_vector, STATE_VECTOR_LEN);
    }

    QueueHandle_t _queue;
    CRSV_Type _state_vector = {0};
    std::unique_ptr<Porsche_CR210_I2C_Redirector> _i2c_redirector;

    std::array<uint8_t, MAX_I2C_SLAVE_RX_SIZE> _irq_i2c_rx_buffer = {0};
    uint8_t _irq_i2c_rx_count = 0;

    std::array<uint8_t, 20> _last_oe_lcd_frame_buffer = {0};
    std::array<uint8_t, 20> _lcd_write_frame_buffer = {0};

    bool _lcd_sw_passthrough_enabled = false;
    bool _should_redirect = false;

    CR210_LCD_Driver _lcd_driver;
};