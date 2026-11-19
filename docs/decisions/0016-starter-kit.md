# 0016. A built-in starter kit in every new project
Date: 2026-11-19 · Status: accepted

## Context
M1's exit criterion is a song made with samples, entirely with a controller. Importing sample files with the controller needs the file browser, which is planned for M2.7. Without some sound available from the start, the first real screens (M1.6) could not be heard, and M1 could not be finished.

## Options
1. Pull the file browser forward from M2.7 into M1: a large task in the wrong milestone.
2. Load every WAV from a fixed folder at start-up: needs files the user may not have, and the folder is invisible from the controller.
3. Ship a few sounds generated in code and put them in every new project.

## Decision
Option 3. Five sounds (KICK, SNARE, HAT, BASS, LEAD) are synthesised deterministically in code and placed in sample slots 00-04, with Sample instruments 00-04 playing them (bass and lead looping, with their root notes set). Slots are named `KIT:<NAME>`, so saving a project stores the name and loading regenerates the sound; no audio data or files are involved.

## Consequences
A new project makes music immediately, on any machine, with no assets. The kit's sounds are deliberately simple; they are a starting point, not a sample library. The `KIT:` prefix is reserved in sample slot names. M2.7 (file import) is unchanged and adds real samples alongside the kit.
