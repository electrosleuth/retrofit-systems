//
//  Created by Jay Coggin on 12/21/26
//  SPDX-FileCopyrightText: 2026 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#pragma once

#include <cstdint>

namespace be780 {

#define BE780_LCD_FRAME_SIZE 16u
#define BE780_LCD_CHARACTER_COUNT 5u
#define BE780_LCD_FONT_SIZE 38u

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

    if (frame == nullptr || position >= BE780_LCD_CHARACTER_COUNT) {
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

    if (frame == nullptr || position >= BE780_LCD_CHARACTER_COUNT ||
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

}   // namespace be780