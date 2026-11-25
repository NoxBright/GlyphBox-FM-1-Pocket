# 0056 — Slices can start anywhere

- **Status:** accepted (2026-11-25)
- **Extends:** decision 0032 (SLICES: 2–64 equal slices of START..END)

## Context

SLICES cuts a sample's region into equal parts, one per semitone from the root, for chopping a drum loop
across the keys. The owner, using it: real loops are not evenly spaced, so a slice needs its own start.
Asked how, the owner agreed to a slice editor under the Sample screen that moves each slice's start (each
slice ending where the next begins), new slices starting out even.

## Decision

- **A slice-start table per instrument:** `Song::slices`, 128 instruments × 64 starts, each a 16-bit point
  into the sample like START and END, stored little-endian as bytes (`SliceStarts`). Entry k is where slice
  k starts; entry 0 is unused (slice 0 starts at START). **0000 means "where equal slices would put it"**, so
  every existing song plays exactly as before. The song grows by 16 384 bytes to 111 576.
- **One rule for the voice and the screen** (`engine::sliceStartFrame`): slice k starts at its set point, or
  at the equal position if none is set, but never before the slice before it nor past END; slice n ends at
  END. A table left over from more or fewer slices, or a START/END moved past it, therefore never makes a
  slice run backwards.
- **The editor:** with SLICES on, two rows under LOOP ST on the Sample screen. SLICE chooses the slice
  (01 to SLICES − 1); SL ST moves its start (A+Left/Right one pixel at the zoom, A+Up/Down 16), held between
  its neighbours' starts; a start at the very beginning of the sample is stored as 0001, since 0000 means
  even. B+A on SL ST puts it back to even. The waveform zooms to it and draws its line solid.
- **Undo and history:** one edit op per move (2 bytes); the history shows it as the instrument's.
- **File format:** a new optional chunk `SLCE` after `WAVE`. A file without it loads with even slices and no
  warning; an older build skips the chunk with its "made by a newer version" warning and plays even slices.

## Consequences

- Every saved file is 16 392 bytes larger (the chunk and its header); the three demo song files were
  rewritten with the empty chunk and are otherwise unchanged.
- Golden: `sample_slices` gained the two rows; `sample_slice_edit` shows a moved slice.
- Tests: moved starts play from their start to the next, unset ones exactly as the old even rule, a start
  before its predecessor is held there; the edit op, its undo and its classification; the chunk round-trips;
  the screen moves a start, never past its neighbours, resets it, and drops the rows when SLICES goes off.
