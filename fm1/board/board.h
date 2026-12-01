// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the board layer's entry points.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define FAST_TEXT __attribute__((section(".fast_text")))
#define RAM_TEXT __attribute__((section(".ram_text")))
#define ISR __attribute__((interrupt("")))

// Called by crt0: copies the RAM sections in, zeroes the rest, sets up clocks, timers and pins, then calls main.
void board_start(void);
int main(void);

// Time since start-up, from TIMER4's 24 MHz count (wraps after about 179 s in microseconds; compare by subtraction).
uint32_t board_ticks(void); // 24 MHz ticks
uint32_t board_us(void);
void board_delay_us(uint32_t us);

// Interrupts: put a handler in the vector table and enable it at a priority 0..7 (higher wins).
void irq_install(unsigned n, void (*handler)(void), unsigned priority);
void irq_disable(unsigned n);
static inline void irq_on(void) { __asm__ volatile("sti" ::: "memory"); }
// icfg bit 8, the master enable beside sti/cli (M-VAVE's loader leaves it set; the app sets it itself).
static inline void irq_master_on(void)
{
    unsigned v;
    __asm__ volatile("%0 = icfg" : "=r"(v));
    v |= 0x100u;
    __asm__ volatile("icfg = %0" ::"r"(v) : "memory");
}
static inline void irq_off(void) { __asm__ volatile("cli" ::: "memory"); }

// The few C library functions the compiler may call.
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
