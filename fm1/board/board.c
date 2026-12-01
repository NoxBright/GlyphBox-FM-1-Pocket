// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: start-up, time, interrupts and the small C library.
#include "board.h"
#include "regs.h"

extern uint32_t _ram_text_start[], _ram_text_end[], _ram_text_load[];
extern uint32_t _fast_text_start[], _fast_text_end[], _fast_text_load[];
extern uint32_t _data_start[], _data_end[], _data_load[];
extern uint32_t _bss_start[], _bss_end[];

static void copy_words(uint32_t *d, const uint32_t *s, const uint32_t *end)
{
    while (d < end) *d++ = *s++;
}

void board_start(void)
{
    copy_words(_ram_text_start, _ram_text_load, _ram_text_end);
    copy_words(_fast_text_start, _fast_text_load, _fast_text_end);
    copy_words(_data_start, _data_load, _data_end);
    for (uint32_t *p = _bss_start; p < _bss_end; ++p) *p = 0;

    // The clocks stay as the loader leaves them (360 MHz). Core 1 stays stopped: it starts on a write of bit 3
    // to 0x10008 (HARDWARE.md, Clocks), which nothing here does.

    // TIMER4 free-running at 24 MHz: the time base.
    T4_CON = 0;
    T4_PRD = 0xFFFFFFFFu;
    T4_CNT = 0;
    T4_CON = 0x4009;

    // Every interrupt source off until a driver installs one.
    for (unsigned i = 0; i < 8; ++i) REG32(0x01EEF100u + i * 4u) = 0;
    irq_master_on();

    main();
    for (;;) {
    }
}

uint32_t board_ticks(void) { return T4_CNT; }
uint32_t board_us(void) { return T4_CNT / 24u; }

void board_delay_us(uint32_t us)
{
    const uint32_t start = T4_CNT;
    const uint32_t span = us * 24u;
    while (T4_CNT - start < span) {
    }
}

void irq_install(unsigned n, void (*handler)(void), unsigned priority)
{
    VECTORS[n] = (uint32_t)(uintptr_t)handler;
    const unsigned shift = (n & 7u) * 4u;
    IRQ_CFG(n) = (IRQ_CFG(n) & ~(0xFu << shift)) | ((1u | ((priority & 7u) << 1)) << shift);
}

void irq_disable(unsigned n)
{
    const unsigned shift = (n & 7u) * 4u;
    IRQ_CFG(n) &= ~(0xFu << shift);
}

void *memset(void *d, int c, size_t n)
{
    uint8_t *p = d;
    while (n--) *p++ = (uint8_t)c;
    return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
    uint8_t *p = d;
    const uint8_t *q = s;
    while (n--) *p++ = *q++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    uint8_t *p = d;
    const uint8_t *q = s;
    if (p < q) {
        while (n--) *p++ = *q++;
    } else {
        while (n--) p[n] = q[n];
    }
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *p = a, *q = b;
    for (; n; --n, ++p, ++q) {
        if (*p != *q) return *p < *q ? -1 : 1;
    }
    return 0;
}
