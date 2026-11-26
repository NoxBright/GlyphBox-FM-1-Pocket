# 0065 — START auditions a WAV on the File screen

- **Status:** accepted (2026-11-25)
- **Extends:** the File screen (decisions 0025, 0054)

## Context

The owner asked to hear a WAV before importing it: START on a file in the File screen plays it.

## Decision

- **START on a WAV** decodes it and plays it as it is (its own pitch, start to end, at a new Sample
  instrument's volume) on the instrument's track; START again stops it, as for any preview. The bottom
  line shows its name and length. START on a folder or `..` plays the song, as before.
- **Where it plays from:** the engine's sample bank gains one slot after the song's 128, the audition
  slot (`kAuditionSlot`). The decoded file goes there through the sample library like any sample, so the
  audio thread never sees a sample freed under it. No song can name it: instruments read only slots below
  128. The engine command `AuditionSample` starts it on a track without an instrument.
- Nothing in the song changes, and nothing is undone or saved: an audition is not an edit.

## Consequences

- The File screen now knows the track it imports for (passed in from the Instrument screen).
- The last audition's sample stays in memory until the next one replaces it.
- Tests: the engine plays the slot until Stop; START on a WAV loads it and auditions it on the right track
  without changing the song; START on a folder plays the song.

## Amendment (2026-11-26)

Auditions take turns between two slots (`kAuditionSlot` and the one after it). The next WAV
goes into the slot not playing, so the one playing fades out as a new note would, instead of
being cut dead when its slot is refilled. Each audition's sample is freed two auditions later.
