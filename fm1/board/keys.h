// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the buttons, note keys, encoders and LEDs.
#pragma once
#include <stdint.h>

// Ids 0..13 are the panel's buttons, 14..40 the note keys (F3..G5, KEY_NOTE0 + semitone).
enum { KEY_COUNT = 41, KEY_NOTE0 = 14, ENC_COUNT = 7 };

void keys_init(void); // starts the 10 kHz scan on TIMER5

uint64_t keys_held(void);          // a bit per id, 1 = down
uint64_t keys_take_pressed(void);  // the ids pressed since the last call
uint64_t keys_take_released(void); // the ids released since the last call
int keys_take_steps(unsigned enc); // encoder clicks since the last call, + = clockwise

void leds_set(uint64_t on); // a bit per id; ids without a LED are ignored
