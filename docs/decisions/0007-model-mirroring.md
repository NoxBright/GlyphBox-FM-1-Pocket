# 0007. Model mirroring with edit ops
Date: 2026-11-19 · Status: accepted

## Context
The UI edits the song while the audio thread plays it. Sharing one copy causes data races (as in LGPT).

## Options
1. Shared model, audio thread reads live data: simple, racy.
2. Locks around the model: risks audio dropouts.
3. UI copy plus engine mirror, kept identical by small edit ops sent over a lock‑free queue.

## Decision
Mirror. The UI owns the authoritative song; every change is an edit op applied to the UI copy, recorded for undo, and sent to the engine.

## Consequences
No locks or allocation on the audio thread. Undo/redo and session replay come from the same ops. Large immutable data (samples) is shared by reference and freed on the UI thread. See DESIGN §5.2–5.3.
