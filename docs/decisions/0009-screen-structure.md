# 0009. Screen structure, informed by the Dirtywave M8
Date: 2026-11-19 · Status: accepted

## Context
The first mock Phrase screen (M0.4) worked but used space loosely: two-digit step numbers for a 16-step phrase, a play marker far from the note, a full list of screen names in the left panel, and only three text brightness levels. We studied how the Dirtywave M8, a mature controller-driven tracker, structures its screens (its operation manual and screenshots), to borrow structure, not its look.

## Options
1. Keep the first mock as it was.
2. Adopt the M8's structural ideas inside our own layout, font (Torrent) and palette.
3. Copy the M8 screen layout closely.

## Decision
Option 2:
- Phrase step number is one hex digit, followed by an inline play-marker column (row is 21 cells).
- The Song screen shows one play marker per track, because tracks play independently.
- Screen rows: title, blank, column labels, 16 steps, blank, 3 context rows, blank, decode line.
- Text colour roles become Empty < Label < Text < Value, plus Name and Title; new roles Selection, MeterMid and Scope.
- Parameter screens show hex values with proportional value bars.
- Left panel: oscilloscope, stereo output meter, letter mini-map (SCPIT plus the screens above/below the current one). Right panel: tempo, 8-track note monitor, song position.

## Consequences
The phrase row frees one more cell (18 spare). The track note monitor shows every track's activity from any screen. The value-bar widget is reused by the Instrument, Rack and Mixer screens. The palette grows from 16 to 22 roles; themes must define all of them. The M8 remains a reference only: its font, colours and exact layout are not copied. DESIGN.md §2.3, §2.4 (new), §3.3 and §4.1 updated.
