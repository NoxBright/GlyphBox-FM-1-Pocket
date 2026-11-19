# 0021. Groove screen
Date: 2026-11-20 · Status: accepted

## Context
Grooves already play: groove 00 for every track, and `ZG` picks another per track (decisions 0013, 0019). M2.3 adds the screen that edits them. The screen map (DESIGN §3.3) puts Groove under Chain. Still open were the value range, the edit steps, and what the screen should show so that swing is easy to make.

## Options
- **Range:** 1–255 ticks, as the storage byte allows, or a musical cap.
- **Big step:** ±16, as on the other screens, or something that suits tick counts.
- **Display:** numbers only, or numbers with length bars and derived timings.

## Decision
- **Placement:** SELECT+Down from Chain opens the Groove screen and SELECT+Up returns. The mini-map lights `G` below `C`.
- **Values:** step lengths are 1–32 ticks (32 ticks = a dotted quarter at 24 per beat; longer steps are not useful in a 16-step phrase). 00 ends the groove at that step; the groove loops from the top and restarts with each phrase, as the sequencer already did.
- **Grammar:**
  - A on 00 inserts the last length used (6 by default);
  - A+Left/Right ±1, A+Up/Down ±4 (±16 would jump past most useful values);
  - B+A sets 00;
  - L/R previous/next groove;
  - START plays the song from row 00.
- **Display:** each step's length is drawn as a bar, one pixel per tick, so 6 ticks is one cell. Steps after the end are dimmed. The panel shows the number of steps, the swing percentage for 2-step grooves (first ÷ both), and the length of one phrase in ticks and in milliseconds at the current tempo. The decode line gives the cursor step in ticks and ms.

## Consequences
A swing groove takes four button presses (for example 08/04 = 66 %). The play position within a groove is not shown: the per-track groove step is not yet published by the engine, and the Phrase screen's markers already show the timing.
