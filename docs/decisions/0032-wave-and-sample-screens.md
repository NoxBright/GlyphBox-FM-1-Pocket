# 0032. Wave and Sample screens
Date: 2026-11-20 · Status: accepted

## Context
PLAN M3.7 asks for Wave and Sample screens: draw or choose waveforms; trim, loop, slice, reverse and normalise samples. DESIGN §3.3 already places one screen below Instrument ("SAMPLE/WAVE"). DESIGN §6 sizes drawn waves as 64 points × 8 bits per frame, with up to 16 frames to morph through. Decision 0026 left drawn waves and morphing for this task. Open questions:
- where drawn waves live;
- how they stay band-limited;
- how edits reach a note that is already playing;
- whether sample editing changes the audio files.

## Options
- **Drawn waves:** inside each instrument (48 bytes is too small for even one 64-point frame), or a song pool of waves that instruments pick from.
- **Band-limiting a drawn wave:** play the points raw (aliases on high notes, against DESIGN §6), or split the points into harmonics and build one table per octave band, as the built-in shapes do.
- **Sample edits:** destructive (write new audio files: needs file handling in the UI, makes undo costly, and replaces files shared by other instruments), or non-destructive settings in the instrument, applied when a note plays.
- **Screen placement:** two screens below Instrument, or one place that opens the editor matching the instrument's type.

## Decision
- **Drawn waves, a song pool:**
  - 16 waves (`DRAWN 0`–`F`). Each has 16 frames of 64 signed 8-bit points, plus a frame count (1–16) and 15 reserved bytes: 1,040 bytes per wave, 16,640 in all. The song is now 95,192 bytes.
  - All zeros (the default) is a silent single-frame wave.
  - The pool is stored in a new optional `WAVE` file chunk, so older files load with no warning.
  - Edit builders `setWavePoint`, `setWaveFrame` and `setWaveFrameCount`; `classify` reports `Pool::Waves`.
- **The Wave instrument picks one:**
  - Byte 17 (WAVE) is 0–7 for the built-in shapes and 8–23 (`08`–`17`) for DRAWN 0–F.
  - Byte 19 is the new MORPH setting: `00` stays on frame 0; otherwise the note crossfades from frame 0 to the last frame in (v/FF)² × 10 s, then holds there.
- **Band-limited tables, built on the UI thread:**
  - `DrawnWaveTables` splits each frame into harmonics 1–32 with a discrete Fourier transform and removes DC.
  - It keeps 6 levels of 512 samples, holding harmonics 1, 2, 4, 8, 16 and 32. A note uses the richest level whose top harmonic stays under 0.45 × the output rate.
  - At full band the table passes exactly through the drawn points.
- **`WaveHost` and live edits:**
  - `WaveHost`, the same protocol as `SampleLibrary` and `RackHost`, rebuilds a wave's tables when its bytes change and sends the engine a pointer.
  - The engine swaps the pointer in at the next block and moves every voice playing the old tables onto the new ones, so an edit is heard on a held note at once. Only then does it hand the old tables back to be freed.
  - The app and the offline renderer both run it.
- **Sample settings stay non-destructive.** Nothing ever writes an audio file. The new settings use spare bytes of the instrument:
  - **24 REVERSE** plays the region (or slice) backwards.
  - **25 NORMALISE** scales by 1 / the sample's peak, measured once when the sample is decoded (`SampleData::peak`).
  - **26 SLICES** (0, or 2–64) divides START..END into equal slices. The root note plays slice 0 and each semitone up plays the next, wrapping round. Every slice plays at the root's pitch, and a looping slice repeats the whole slice.
  - Trimming is START/END, as before.
  - Every setting is undoable, and existing instruments read zeros, so they sound exactly as before.
- **Sample swaps no longer leave voices pointing at freed audio.** When a slot gets a new sample, any voice still playing the old one stops before the old one is handed back. This was a latent bug since M1.4, found while building the wave swap.
- **Screens: one place below Instrument.** SELECT+Down from Instrument opens the **Sample screen** for a Sample instrument and the **Wave screen** for any other. The mini-map shows `S` or `W` under `I` to match.
  - **Wave screen:** WAVE, FRAME, FRAMES; a TOOL to apply with A, then TWEEN; a 64-point graph; and a strip of the 16 frames.
    - TOOL can apply any of the 8 built-in shapes (harmonics up to 32), FLAT, NOISE, INVERT, MIRROR, SMOOTH, DOUBLE or COPY PREV.
    - TWEEN fills the frames between the first and the last with a straight blend.
    - On the graph, Left/Right move along the points, A+Left/Right and A+Up/Down change a point by ±1/±16, and B+A sets it to 0.
    - L/R change frame. The screen opens on the drawn wave the instrument plays.
  - **Sample screen:** a waveform that zooms from 1x to 256x around the point being edited, marking the region, loop start and slice lines, with a bar showing where the view sits.
    - Settings: START, END, LOOP and LOOP ST, then REVERSE, NORMALISE, SLICES and ZOOM.
    - A+Left/Right moves a point by one pixel at the current zoom, so 256x reaches single frames on short samples.
    - L/R change instrument.

## Consequences
- Existing songs render bit-identically: every golden-audio reference still matches.
- Two golden screens are new: `sample_slices` and `wave_draw`. The two Sample instrument screens changed only in the mini-map letter (`S` instead of `W`).
- Measured in tests:
  - drawn tables pass through the drawn points;
  - a drawn sine plays at the note's pitch, with its octave harmonic below 1 % of the fundamental;
  - MORPH moves a note from frame 0's spectrum to the last frame's;
  - editing a frame changes a held note, with no audio-thread allocation.
- Not done:
  - Morphing runs once from frame 0 to the last frame. Looping or ping-pong morphs, and drawing with a held pen, would need new settings.
  - Destructive editing (crop to save space, fades, pitch-shift) stays in BACKLOG as the advanced sample editor.
  - Slices are equal divisions; free slice points would need more bytes than the instrument has.
