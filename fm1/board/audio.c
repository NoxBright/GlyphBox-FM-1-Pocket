// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: ALNK0 plays a two-half buffer by DMA; when a half finishes, the interrupt
// refills it while the other plays (HARDWARE.md, Audio).
#include "audio.h"
#include "board.h"
#include "regs.h"

#define WORDS_PER_HALF (AUDIO_FRAMES * 2)

static int32_t buffer[2 * WORDS_PER_HALF] __attribute__((aligned(4)));
static AudioRender renderer;
static volatile uint32_t refills;

static void silence(int32_t *stereo, unsigned frames)
{
    for (unsigned i = 0; i < frames * 2; ++i) stereo[i] = 0;
}

static void ISR alnk_isr(void)
{
    ALNK_CON2 = 0x88; // clear the finished half's pending
    const unsigned playing = (ALNK_CON0 >> 15) & 1u;
    int32_t *half = buffer + (playing ^ 1u) * WORDS_PER_HALF;
    renderer(half, AUDIO_FRAMES); // signed 24-bit samples, sign-extended in each word
    refills++;
}

void audio_start(AudioRender render)
{
    renderer = render ? render : silence;
    for (unsigned i = 0; i < 2 * WORDS_PER_HALF; ++i) buffer[i] = 0;

    PORT(PC, P_DIR) = 0; // port C all outputs, as working firmwares leave it (the screen's pins included)
    IOMAP_CON2 = 0x3100;
    IOMAP_CON3 = 0x50;
    ALNK_CON0 = 0;
    ALNK_CON1 = 0;
    ALNK_CON2 = 0;
    ALNK_CON3 = 0x83;
    ALNK_CON0 = 0x180;
    ALNK_LEN = WORDS_PER_HALF;
    ALNK_CON1 = 0x5000;
    ALNK_ADR3 = (uint32_t)(uintptr_t)buffer;
    irq_install(IRQ_ALNK0, alnk_isr, 3);
    ALNK_CON0 = 0x980; // run
}

uint32_t audio_refills(void) { return refills; }
