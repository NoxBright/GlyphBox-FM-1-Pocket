# 0057 — The side panels swap sides, and their text sits on the screen grid

- **Status:** accepted (2026-11-25)
- **Changes:** decision 0009's side panel contents (DESIGN.md §2.3)

## Context

The left panel held the scope, the meter, the pad diagnostic and the mini-map; the right panel the tempo,
the track note monitor, the audio diagnostics and the play mode. The owner, sketching layouts, wanted the
playing information under the scope on the left, and the pad, the last action and the mini-map on the
right. Each panel also placed its text by hand (lines 8 or 9 px apart, a 3 px inset on the right), so
nothing in the side panels lined up with the rows of the centre panel.

## Decision

- **One grid for the whole screen** (`layout::gridX`, `gridY`): the centre panel's 6 × 7 cells continued
  into both side panels, 53 columns from x = 1 by 25 rows from y = 2, leaving 1 px at the left and right
  edges. The left panel is columns 0–6, the centre 7–45, the right panel 46–52. In an image editor: 53
  columns of 6 px with 1 px margins, 25 rows of 7 px with margins of 2 px at the top and 3 px at the bottom.
- **Left panel:** the oscilloscope in rows 0–3 and the stereo meter in row 4 (free pixels, as before),
  then the tempo and play state in row 6, tracks 1–8 in rows 8–15, CPU, BUF, XRN and ALC in rows 17–20,
  the MIDI clock mark in row 23 (last cell) and the play mode in row 24.
- **Right panel:** PAD in rows 0–3, LAST and the action in rows 5–6, what an undo changed in row 7, and the
  mini-map in rows 22–24, centred on whole cells.
- Every line of text in both panels is drawn at a grid cell; only the scope and the meters draw free pixels.

## Consequences

- Side-panel text now lines up with the centre panel's rows. The track lines are 7 px apart instead of 9.
- Goldens: every screen's frame changed (30 PNGs), the centre panels unchanged.
- Tests: the side panels hold what they should on each side, at the grid rows; PHRASE and the MIDI mark still
  do not overlap; the layout asserts the grid meets the centre and right panels exactly.
