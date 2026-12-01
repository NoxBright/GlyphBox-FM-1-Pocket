// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the flash through SPI0, with execute-in-place switched off for the duration.
// Everything here lives in RAM (.ram_text) and touches no constant in flash.
#include "flash.h"
#include "board.h"
#include "regs.h"

#define SFC_CON REG32(0x40200u)
#define SPI0_CON REG32(0x11C00u)
#define SPI0_BUF REG32(0x11C08u)
#define SPI_BASE 0x21u      // the configuration bits working firmwares use
#define SPI_ON (1u << 3)
#define SPI_RX (1u << 12)
#define SPI_DONE (1u << 15)
#define SPI_CLEAR (1u << 14)
#define CS_PIN 1u           // PD0, low = selected

static RAM_TEXT uint8_t spi_byte(uint8_t out, uint32_t dir)
{
    SPI0_CON = SPI_BASE | dir | SPI_ON;
    SPI0_BUF = out;
    for (uint32_t n = 0; n < 100000u && !(SPI0_CON & SPI_DONE); ++n) {
    }
    const uint8_t in = (uint8_t)SPI0_BUF;
    SPI0_CON = SPI_BASE | dir | SPI_CLEAR;
    return in;
}

static RAM_TEXT void cs_low(void)
{
    REG32(PD + P_DIR) &= ~CS_PIN;
    REG32(PD + P_OUT) &= ~CS_PIN;
}

static RAM_TEXT void cs_high(void) { REG32(PD + P_OUT) |= CS_PIN; }

static RAM_TEXT uint32_t begin(void)
{
    uint32_t flags;
    __asm__ volatile("%0 = icfg" : "=r"(flags));
    __asm__ volatile("cli" ::: "memory");
    const uint32_t sfc = SFC_CON;
    SFC_CON = 0; // execute-in-place off: SPI0 owns the chip
    SPI0_CON = 0;
    SPI0_CON = SPI_BASE | SPI_RX;
    return sfc | (flags & 0x200u) << 16; // the SFC's word, and whether interrupts were on (bit 25)
}

static RAM_TEXT void end(uint32_t saved)
{
    cs_high();
    SPI0_CON = 0;
    SFC_CON = saved & ~(1u << 25);
    if (saved & (1u << 25)) __asm__ volatile("sti" ::: "memory");
}

static RAM_TEXT void command(uint8_t c)
{
    cs_low();
    spi_byte(c, 0);
    cs_high();
}

static RAM_TEXT void command_addr(uint8_t c, uint32_t addr)
{
    cs_low();
    spi_byte(c, 0);
    spi_byte((uint8_t)(addr >> 16), 0);
    spi_byte((uint8_t)(addr >> 8), 0);
    spi_byte((uint8_t)addr, 0);
}

// Waits for the write in progress to finish (status bit 0): up to about 400 ms (a sector erase).
static RAM_TEXT int wait_ready(void)
{
    for (uint32_t n = 0; n < 4000000u; ++n) {
        cs_low();
        spi_byte(0x05, 0);
        const uint8_t status = spi_byte(0xFF, SPI_RX);
        cs_high();
        if (!(status & 1u)) return 0;
    }
    return -1;
}

static RAM_TEXT void ram_flash_id(uint8_t id[3])
{
    const uint32_t s = begin();
    cs_low();
    spi_byte(0x9F, 0);
    id[0] = spi_byte(0xFF, SPI_RX);
    id[1] = spi_byte(0xFF, SPI_RX);
    id[2] = spi_byte(0xFF, SPI_RX);
    end(s);
}

static RAM_TEXT int ram_flash_read(uint32_t addr, void *dst, uint32_t n)
{
    if (addr >= FLASH_SIZE || n > FLASH_SIZE - addr) return -1;
    const uint32_t s = begin();
    command_addr(0x03, addr);
    uint8_t *d = dst;
    while (n--) *d++ = spi_byte(0xFF, SPI_RX);
    end(s);
    return 0;
}

static RAM_TEXT int ram_flash_erase_sector(uint32_t addr)
{
    if (addr >= FLASH_SIZE || (addr & (FLASH_SECTOR - 1u))) return -1;
    const uint32_t s = begin();
    command(0x06); // write enable
    command_addr(0x20, addr);
    cs_high();
    const int r = wait_ready();
    end(s);
    return r;
}

static RAM_TEXT int ram_flash_program(uint32_t addr, const void *src, uint32_t n)
{
    if (addr >= FLASH_SIZE || n > FLASH_SIZE - addr) return -1;
    const uint8_t *p = src;
    int r = 0;
    while (n && !r) {
        uint32_t k = FLASH_PAGE - (addr & (FLASH_PAGE - 1u)); // to the end of the page
        if (k > n) k = n;
        const uint32_t s = begin();
        command(0x06);
        command_addr(0x02, addr);
        for (uint32_t i = 0; i < k; ++i) spi_byte(p[i], 0);
        cs_high();
        r = wait_ready();
        end(s);
        addr += k;
        p += k;
        n -= k;
    }
    return r;
}

// Code in flash cannot call code in RAM directly (too far for a call): through pointers, which live in RAM.
static void (*volatile p_id)(uint8_t *) = ram_flash_id;
static int (*volatile p_read)(uint32_t, void *, uint32_t) = ram_flash_read;
static int (*volatile p_erase)(uint32_t) = ram_flash_erase_sector;
static int (*volatile p_program)(uint32_t, const void *, uint32_t) = ram_flash_program;

void flash_id(uint8_t id[3]) { p_id(id); }
int flash_read(uint32_t addr, void *dst, uint32_t n) { return p_read(addr, dst, n); }
int flash_erase_sector(uint32_t addr) { return p_erase(addr); }
int flash_program(uint32_t addr, const void *src, uint32_t n) { return p_program(addr, src, n); }
