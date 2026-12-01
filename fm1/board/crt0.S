/* SPDX-License-Identifier: MIT
 * GlyphBox for the M-VAVE FM-1: the entry. The loader enters the app at its first byte, which starts
 * `goto +4; rts` (the shape fm1-emu's MIT probes use). Interrupts off, the two stacks set, then C. */
	.section .text.crt0,"ax",@progbits
	.globl _start
_start:
	goto 1f
	rts
1:	cli
	sp = _ustack_top
	ssp = _sstack_top
	call board_start
	goto .
