// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the flash driver's test, for fm1-emu only (it erases a sector). Results are
// left at 0x01C70000 for `fm1-emu --dump 0x01C70000 8`: "FLSH", the JEDEC id, failures, the first bad offset.
#include "board/board.h"
#include "board/flash.h"

#define RESULTS ((volatile uint32_t *)0x01C70000u)
#define TEST_ADDR 0x93000u // past the app, in the plain (unscrambled) part of the flash

static uint8_t out[600], in[600];

int main(void)
{
    uint8_t id[3];
    flash_id(id);
    RESULTS[1] = (uint32_t)id[0] << 16 | (uint32_t)id[1] << 8 | id[2];

    uint32_t fails = 0, first_bad = 0xFFFFFFFFu;
    for (unsigned i = 0; i < sizeof out; ++i) out[i] = (uint8_t)(i * 7u + 3u);
    if (flash_erase_sector(TEST_ADDR)) fails |= 1;
    if (flash_read(TEST_ADDR, in, sizeof in)) fails |= 2;
    for (unsigned i = 0; i < sizeof in; ++i) {
        if (in[i] != 0xFF) { fails |= 4; break; }
    }
    // 600 bytes from 100 into the sector: crosses two page boundaries.
    if (flash_program(TEST_ADDR + 100, out, sizeof out)) fails |= 8;
    if (flash_read(TEST_ADDR + 100, in, sizeof in)) fails |= 16;
    for (unsigned i = 0; i < sizeof in; ++i) {
        if (in[i] != out[i]) { fails |= 32; first_bad = i; break; }
    }
    // And through the execute-in-place window, which must see it too.
    const volatile uint8_t *xip = (const volatile uint8_t *)(0x02000000u + TEST_ADDR - 0x4000u + 100u);
    for (unsigned i = 0; i < sizeof out; ++i) {
        if (xip[i] != out[i]) { fails |= 64; if (first_bad == 0xFFFFFFFFu) first_bad = 0x10000u + i; break; }
    }
    RESULTS[2] = fails;
    RESULTS[3] = first_bad;
    RESULTS[0] = 0x48534C46u; // "FLSH"
    for (;;) {
    }
}
