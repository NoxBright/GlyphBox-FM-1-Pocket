# 0024. Play modes
Date: 2026-11-20 · Status: accepted

## Context
START already meant "play what this screen shows": the song from the cursor row on the Song screen, a phrase preview on the Phrase screen, an instrument or table audition on those screens. On the Chain screen it played the whole song from the row the chain was opened from, a stopgap until M2.6. Two things were missing: a way to hear just one chain, and a way to play the song from any screen. The display also never said what was playing.

## Options
- **Chain screen START:** play the song (as before), or loop the chain alone.
- **Song from anywhere:** go back to the Song screen first, or add a chord.
- **Showing the mode:** in the top bezel (2 px: too small), on each screen, or in the right panel.

## Decision
- **START on the Chain screen loops that chain on its track** (sequencer `playChain`, engine `PlayChain`). Its steps play in order with their transposes, then back to the first; no song walk, and other tracks are silent.
- **SELECT+START plays the whole song from any screen** (new grammar action `PlaySong`). On the Song screen it starts at the cursor row, elsewhere at the row the Chain screen was opened from.
- **The modes are SONG, CHAIN, PHRASE and TABLE** (`engine::PlayMode`). The engine publishes the mode and each track's current chain. The right panel shows the mode word at its bottom in the play colour while something plays.
- **Play markers follow the mode:** the Song screen shows row markers only in SONG mode, and the Chain screen marks the step of any track walking that chain, in SONG or CHAIN mode.
- The CMD decode line asked for in M2.6 was already built with the command table in M2.1 (decision 0019). It names the command and spells out its value on both Phrase and Table screens, and updates live while A is held.

## Consequences
Each screen's START now auditions exactly what the screen edits, which is the LSDJ habit. The song is one chord away from anywhere. Instrument previews (PreviewNote) bypass the sequencer, so they show no mode word.
