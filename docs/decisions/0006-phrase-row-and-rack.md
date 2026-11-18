# 0006. Phrase row with FX column and per‑track rack
Date: 2026-11-19 · Status: accepted

## Context
Renoise separates volume, panning and delay columns from effects. We want a clearer split that fits the panel.

## Options
1. Note | Inst | Vol | FX | CMD (one FX, one CMD).
2. Two CMD columns, or two FX columns, at 27 cells.
3. FX only, with pitch/time effects in tables.

## Decision
Row is Note | Inst | Vol | FX | CMD (22 of 39 cells). FX = slot · parameter · value (125E = slot 1, parameter 2, value 5E). Each track has a rack: slot 0 = channel strip, slots 1–8 = effects.

## Consequences
Parameters are revealed on a decode line under the cursor and in full on a new RACK screen, keeping the phrase screen dense. Every effect exposes ≤16 parameters mapped from 00–FF, smoothed ~5 ms. Racks reset to stored values on play, for determinism. Sends are channel‑strip parameters. See DESIGN §4.1–4.2, §5.4.
