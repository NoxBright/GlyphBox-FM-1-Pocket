// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the registers the board layer uses. Addresses and values are facts about
// the AC791N and the board; HARDWARE.md says where each one comes from.
#pragma once
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))

// Clocks and timers
#define CLK_SYS_DIV   REG32(0x10008u)
#define CLK_CON1      REG32(0x10010u)
#define CLK_CON2      REG32(0x10014u)
#define T4_CON        REG32(0x10800u) // free-running 24 MHz time base
#define T4_CNT        REG32(0x10804u)
#define T4_PRD        REG32(0x10808u)
#define T5_CON        REG32(0x10900u) // periodic tick from 6 MHz
#define T5_CNT        REG32(0x10904u)
#define T5_PRD        REG32(0x10908u)

// SPI1: the screen
#define SPI1_CON      REG32(0x11D00u)
#define SPI1_BAUD     REG32(0x11D04u)
#define SPI1_BUF      REG32(0x11D08u)
#define SPI1_ADR      REG32(0x11D0Cu)
#define SPI1_CNT      REG32(0x11D10u)

// ALNK0: I2S out
#define ALNK_CON0     REG32(0x12E00u)
#define ALNK_CON1     REG32(0x12E04u)
#define ALNK_CON2     REG32(0x12E08u)
#define ALNK_CON3     REG32(0x12E0Cu)
#define ALNK_ADR3     REG32(0x12E1Cu)
#define ALNK_LEN      REG32(0x12E20u)

// SARADC
#define ADC_CON       REG32(0x13100u)
#define ADC_RES       REG32(0x13104u)

// P33, the power domain's serial port
#define P33_CON       REG32(0x13E08u)
#define P33_DAT       REG32(0x13E0Cu)

// GPIO: each port is OUT, IN, DIR (1 = input), DIE, PU, PD, HD0, HD
#define PORT(base, off) REG32((base) + (off))
#define PA            0x50000u
#define PB            0x50040u
#define PC            0x50080u
#define PD            0x500C0u
#define PH            0x501C0u
#define P_OUT         0x00u
#define P_IN          0x04u
#define P_DIR         0x08u
#define P_DIE         0x0Cu
#define P_PU          0x10u
#define P_PD          0x14u
#define P_HD0         0x18u
#define P_HD          0x1Cu

// Pin routing
#define IOMAP_CON1    REG32(0x51020u)
#define IOMAP_CON2    REG32(0x51024u)
#define IOMAP_CON3    REG32(0x51028u)

// Interrupt controller (core 0): a nibble per source, bit 0 enable, bits 1..3 priority
#define IRQ_CFG(n)    REG32(0x01EEF100u + ((n) >> 3) * 4u)
#define VECTORS       ((volatile uint32_t *)0x01C7FE00u)

enum {
    IRQ_TIMER0 = 4,
    IRQ_ALNK0 = 11,
    IRQ_SPI1 = 16,
    IRQ_UART1 = 20,
    IRQ_SARADC = 24,
    IRQ_TIMER5 = 63,
};
