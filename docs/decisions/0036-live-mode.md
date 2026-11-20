# 0036. Live mode: per-track chain queueing
Date: 2026-11-21 · Status: accepted

## Context
M4.4 asks for a live mode: queueing chains per track, as in LGPT (and LSDJ). In song mode every track walks down the song. For performing, each track should instead hold a chain and change only when told, in time with the music.

Four things had to be decided:
- how the mode is entered;
- which buttons queue;
- when a queued chain takes over;
- how an idle track joins tracks that are already playing.

## Options
- **Entering live mode:** a project setting saved in the file (a format change); a field on the Project screen (far from the Song screen when performing); or a toggle on the Song screen itself. The Song screen has no use for L/R (there is only one song), and the grammar already reads L/R as "previous / next item".
- **When a playing track changes:** at once (out of time); at the next phrase end; or at the end of its chain, as LGPT and LSDJ do. Chain ends let a chain be a section of any length.
- **When an idle track starts:** at once (out of time with the others); on a global bar grid (grooves and hops make one track's bar differ from another's); or on another track's next phrase start.
- **Queueing a row:** START on the row number (the cursor never goes there); or a new combination. B + START is free: B with START did nothing different from START.

## Decision
- **Mode:** L / R on the Song screen switch it between SONG and LIVE; the title shows which. The mode is not saved with the project.
- **In LIVE mode:**
  - START on a cell queues that chain on its track. START on the chain the track already plays, or on an empty cell, queues a stop. START on what is already queued cancels it. START never stops playback here.
  - B + START (new action `PlayRow`) queues the whole row, with stops for empty cells.
  - SELECT + START stops everything at once, from any screen, while live play runs.
- **Sequencer:** a new play mode, `Live`, in which every track loops its chain.
  - Each track holds one queued entry: a song row, `kLiveStop` or `kLiveNone`. A newer request replaces the old one.
  - A playing track takes its entry when its chain ends. A stop releases its note.
  - Idle tracks with a queued chain start together on the next phrase start (step 00) of the lowest-numbered playing track, or at once when nothing plays.
  - Queueing while not in live play starts live play, like any play (`resetForPlay`), with every track idle. So queueing a chain while stopped starts it at once.
- **Engine:** commands `LiveQueue` (track, row) and `LiveQueueRow` (row). Each track's queued entry is published with the play positions. Live play sends MIDI clock like the song.
- **Song screen markers:**
  - ▶ in the play colour: the row a track plays.
  - ▶ in the FX-value colour: the row queued next.
  - ▶ in the warning colour: a track that will stop.
  - NEXT under the grid: what the cursor's track does next (ROW xx, STOP, LOOP, `--`).

## Consequences
- **Tested (unit tests, sequencer and engine):**
  - Queueing while stopped starts at once.
  - A track loops its chain.
  - An idle track starts on the lead track's next phrase start.
  - A playing track waits for the end of its chain, including a two-phrase chain, then loops the new one.
  - A row queues every track, and an empty cell stops its track, releasing its note.
  - A request can be cancelled, and a stop for an idle track is ignored.
  - The engine starts live play from a command and sends MIDI clock Start.
- **Tested (controls):**
  - L / R switch the mode.
  - Each START case sends the right queue request.
  - B + START queues the row and its release is not Back.
  - SELECT + START stops.
- **Reference screen:** `song_live`.
- **Not tested:** playing it by hand with a controller.
- **Limits:**
  - A hop (ZB) to a step other than 00 makes the lead track skip that phrase start, so an idle track waits for the next one.
  - There is no "change now" or "change at the next phrase" option.
  - A chain's transpose and the song's row structure are used as they are.
  - Exports always play song mode.
