// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: audio out, 44.1 kHz stereo.
#pragma once
#include <stdint.h>

enum { AUDIO_RATE = 44100, AUDIO_FRAMES = 256 }; // frames per refill (5.8 ms)

// Fills `frames` interleaved stereo frames (L, R), each a signed 24-bit value in an int32. Runs in the audio
// interrupt: it must finish well inside a refill period.
typedef void (*AudioRender)(int32_t *stereo, unsigned frames);

void audio_start(AudioRender render);
uint32_t audio_refills(void); // refills done since start (a heartbeat)
