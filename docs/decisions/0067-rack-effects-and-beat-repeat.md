# 0067 — Four rack effects, beat repeat, and a command list that moves the way you press

- **Status:** accepted (2026-11-26)
- **Extends:** the rack (decisions 0027-0029, 0064); the commands (DESIGN.md §4.4)

## Context

Asked what else could go in the rack, the owner chose tremolo/autopan, a gate and transient shaper, a
resonator and a phaser/flanger, and put stutter/beat repeat with the commands rather than the rack: it is
an event at a step, so it belongs where the step is written, with no slot to set up and no FX steps to
turn it on and off. They also found the command list backwards: A+Up stepped to the next command, which
the list drew below the current one.

## Decision

- **TREM:** MODE level/pan, RATE a note value (1/1 to 1/64, dotted and triplet) at the playing tempo (the
  engine hands it the length of a beat before each block, so `ZT` and a followed clock move it), DEPTH,
  SHAPE sine/triangle/square/saw (smoothed over 2 ms). Its cycle starts with play. Unlike `0T`, it is in
  time with the song and runs on the track, not the note.
- **GATE:** THRESHOLD (00: no gate), ATTACK and SUSTAIN (±12 dB on a sound's start and body, from a fast and
  a slow follower), RELEASE. A wire at its defaults.
- **RESO:** a feedback comb at NOTE (shown as a note, A+Left/Right a semitone) or, with FOLLOW, the note the
  track plays (the engine passes it); DECAY as a 60 dB ring time, TONE a low-pass in the loop whose delay is
  taken off the line so it rings in tune; MIX. The ring is scaled to unity at the resonance.
- **PHASER:** MODE phaser (six all-pass stages swept 200 Hz-4 kHz, sides a quarter cycle apart) or flanger
  (0.5-8 ms, swept), RATE, DEPTH, FEEDBACK, MIX.
- Stepped parameters can now name up to 12 values; a `Note` curve shows a note.
- **`0B xy`, BEAT REPEAT** (the free code B; `ZB` is a different command): from the frame of the step, the
  track's sound after its rack is recorded for one slice (x: 1/4 to 1/64 and triplets, 0 = 1/16) while it
  plays, then that slice replaces the track's sound until it has been heard y times (0 or 1: twice), its
  edges faded over 64 frames, and the track comes back faded in. Slices follow the tempo and are at most a
  second (each track keeps a one-second buffer, made with the engine). `0R` restarts the note; `0B` loops
  what came out, effects included.
- **The command chooser** runs bottom to top, so A+Up and A+Right move up it.

## Consequences

- Saved songs are unchanged: the effects are new values of a slot's type byte, `0B` a new command id.
- The command list grew by one, so input scripts that step through it by count step one further (the
  `table_edit` golden script gained an A+Right).
- Tests: each effect's character (the cycle and the sides, the lifted onset and the closed gate, the ring in
  tune at NOTE and with FOLLOW, phaser and flanger different), their dry settings exact; `0B` repeating its
  slice exactly and letting the track go on; its value's meaning; the manual's tables.
