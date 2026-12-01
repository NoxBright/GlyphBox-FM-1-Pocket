// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the 1 MiB SPI NOR flash, reached directly (HARDWARE.md, Flash).
// Every function runs from RAM with interrupts off: the flash cannot run code while it is spoken to.
#pragma once
#include <stdint.h>

enum { FLASH_SIZE = 1u << 20, FLASH_SECTOR = 4096u, FLASH_PAGE = 256u };

// The three JEDEC id bytes (85 60 14 or B3 60 14 on an FM-1).
void flash_id(uint8_t id[3]);
// Plain reads, erases and programs at flash offsets. Return 0, or -1 for a bad range or a timeout.
int flash_read(uint32_t addr, void *dst, uint32_t n);
int flash_erase_sector(uint32_t addr); // the 4 KiB sector at addr (aligned)
// Programs erased bytes (1 -> 0). src must be in RAM: the flash cannot be read while it is written.
int flash_program(uint32_t addr, const void *src, uint32_t n);
