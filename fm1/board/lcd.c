// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the screen, an ST7789-class panel on SPI1 (HARDWARE.md, Screen).
#include "lcd.h"
#include "board.h"
#include "regs.h"

#define PIN_CS (1u << 7)  // PC7, low = selected
#define PIN_DC (1u << 8)  // PC8, high = data
#define SPI_DONE (1u << 15)
#define SPI_CLEAR (1u << 14)
#define DMA_CHUNK 14400u  // bytes per DMA transfer (30 rows)

static void spi_wait(void)
{
    // A stuck transfer would otherwise hang the app; 1 s is far past the longest one.
    const uint32_t start = board_ticks();
    while (!(SPI1_CON & SPI_DONE) && board_ticks() - start < 24000000u) {
    }
    SPI1_CON |= SPI_CLEAR;
}

static void select(int data)
{
    if (data) {
        PORT(PC, P_OUT) |= PIN_DC;
    } else {
        PORT(PC, P_OUT) &= ~PIN_DC;
    }
    PORT(PC, P_OUT) &= ~PIN_CS;
    SPI1_CON |= SPI_CLEAR;
}

static void deselect(void) { PORT(PC, P_OUT) |= PIN_CS; }

static void command(uint8_t c)
{
    select(0);
    SPI1_BUF = c;
    spi_wait();
    deselect();
}

static void send(const void *p, uint32_t n)
{
    select(1);
    while (n) {
        const uint32_t k = n > DMA_CHUNK ? DMA_CHUNK : n;
        SPI1_ADR = (uint32_t)(uintptr_t)p;
        SPI1_CNT = k;
        spi_wait();
        p = (const uint8_t *)p + k;
        n -= k;
    }
    deselect();
}

static void command1(uint8_t c, uint8_t arg)
{
    static uint8_t a;
    a = arg;
    command(c);
    send(&a, 1);
}

static void window(unsigned x0, unsigned y0, unsigned x1, unsigned y1)
{
    static uint8_t a[4];
    a[0] = (uint8_t)(x0 >> 8); a[1] = (uint8_t)x0; a[2] = (uint8_t)(x1 >> 8); a[3] = (uint8_t)x1;
    command(0x2A);
    send(a, 4);
    a[0] = (uint8_t)(y0 >> 8); a[1] = (uint8_t)y0; a[2] = (uint8_t)(y1 >> 8); a[3] = (uint8_t)y1;
    command(0x2B);
    send(a, 4);
    command(0x2C);
}

void lcd_init(void)
{
    // PC7..PC10 outputs; SPI1 routed to PC9 (clock) and PC10 (data); backlight PA2 an output, left low.
    PORT(PC, P_OUT) |= PIN_CS;
    PORT(PC, P_DIR) &= ~(PIN_CS | PIN_DC | (1u << 9) | (1u << 10));
    PORT(PA, P_OUT) &= ~(1u << 2);
    PORT(PA, P_DIR) &= ~(1u << 2);
    IOMAP_CON1 |= 0x10;
    SPI1_BAUD = 4;
    SPI1_CON = 0x4021;

    command(0x01);          // software reset
    board_delay_us(120000);
    command(0x11);          // sleep out
    board_delay_us(120000);
    command1(0x3A, 0x55);   // 16 bits a pixel
    command1(0x36, 0x00);   // rows top to bottom, columns left to right, RGB
    command(0x21);          // inversion on (the panel's colours are inverted otherwise)
    command(0x13);          // normal display mode
    command(0x29);          // display on
}

void lcd_push(const uint16_t *fb, unsigned y0, unsigned y1)
{
    if (y1 >= LCD_H) y1 = LCD_H - 1;
    if (y0 > y1) return;
    window(0, y0, LCD_W - 1, y1);
    send(fb + y0 * LCD_W, (y1 - y0 + 1) * LCD_W * 2u);
}
