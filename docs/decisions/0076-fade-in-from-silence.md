# 0076 — 0I on a new note fades it in from silence

- **Status:** accepted (2026-12-02)
- **Changes:** decision 0019's `0I` (FADE IN)

## Context

`0I xx` raised the track's level by xx a tick, on its own step only. A new note starts at full level, so `0I` on
the step of a note had nothing to raise and did nothing: it was heard only after a `0O` or a `0C` had lowered the
level. The owner, using it on the FM-1 Pocket, took it for a bug, and the manual's one line ("level up xx per tick")
did not say otherwise. A fade in is wanted on the note it starts.

## Decision

- **`0I xx` on a step that starts a note** (not a `0G` glide into it): the note starts silent and its level rises by
  xx a tick until it is full, past the step's end if it takes longer (`0I 08`: 32 ticks, a little over five steps).
- **`0I` on a step without a new note** is as before: the level up by xx a tick, that step only.
- The rise stops at a `0O` or `0X`, and at a `0C` that sets a level; a new note starts full again.
- Desktop GlyphBox and the FM-1 Pocket do the same (the Pocket's sequencer is checked against the desktop's).
- An instrument table's `0I` keeps its old meaning: the rise is the step's own command on a new note.

## Consequences

- Songs that put `0I` on a note's step change: those notes now fade in instead of starting full. Before, the
  command did nothing there, so the change makes them do what they asked for.
- The manual's command table and the Pocket's HELP say so.
