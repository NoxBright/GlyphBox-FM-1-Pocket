// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the 240x240 screen.
#pragma once
#include <stdint.h>

enum { LCD_W = 240, LCD_H = 240 };

// RGB565 as the panel takes it: big-endian on the wire, so stored byte-swapped.
static inline uint16_t lcd_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    const uint16_t c = (uint16_t)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
    return (uint16_t)((c >> 8) | (c << 8));
}

void lcd_init(void);
// Sends rows y0..y1 (inclusive) of a full-screen framebuffer of LCD_W * LCD_H pixels.
void lcd_push(const uint16_t *fb, unsigned y0, unsigned y1);
