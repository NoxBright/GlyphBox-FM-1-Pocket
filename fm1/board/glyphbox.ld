/* SPDX-License-Identifier: MIT
 * GlyphBox for the M-VAVE FM-1: the memory map (HARDWARE.md).
 *   XIP    code and constants, run from flash; the app starts at 0x02000120
 *   RAMTEXT code that must run while the flash is busy (the flash driver)
 *   FAST   hot code (audio), copied to RAM at start
 *   RAM    data and zeroed data
 *   STACKS user stack, then the interrupt (supervisor) stack
 * The top of RAM from 0x01C7FD50 belongs to the boot object, mailboxes and the vector table. */
MEMORY
{
    XIP     (rx)  : ORIGIN = 0x02000120, LENGTH = 0xC0000
    RAMTEXT (rwx) : ORIGIN = 0x01C00000, LENGTH = 0x8000
    FAST    (rwx) : ORIGIN = 0x01C08000, LENGTH = 0x10000
    RAM     (rw)  : ORIGIN = 0x01C18000, LENGTH = 0x5C000
    STACKS  (rw)  : ORIGIN = 0x01C74000, LENGTH = 0x8000
}
SECTIONS
{
    .text : { KEEP(*(.text.crt0)) *(.text*) *(.rodata*) . = ALIGN(4); } > XIP
    .ram_text : { . = ALIGN(4); _ram_text_start = .; KEEP(*(.ram_text*)) . = ALIGN(4); _ram_text_end = .; } > RAMTEXT AT > XIP
    _ram_text_load = LOADADDR(.ram_text);
    .fast_text : { . = ALIGN(4); _fast_text_start = .; KEEP(*(.fast_text*)) . = ALIGN(4); _fast_text_end = .; } > FAST AT > XIP
    _fast_text_load = LOADADDR(.fast_text);
    .data : { . = ALIGN(4); _data_start = .; *(.data*) *(.sdata*) . = ALIGN(4); _data_end = .; } > RAM AT > XIP
    _data_load = LOADADDR(.data);
    .bss (NOLOAD) : { . = ALIGN(4); _bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(4); _bss_end = .; } > RAM
    _image_end = LOADADDR(.data) + SIZEOF(.data);
    _ustack_top = 0x01C7A000;
    _sstack_top = 0x01C7C000;
    /DISCARD/ : { *(.comment) *(.note*) }
}
