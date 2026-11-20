# 0029. Rack screen and FX decode
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §4.2 kept the Phrase screen dense: an FX cell shows only its four hex characters. The meaning goes on the decode line, and the full detail on a Rack screen, "every parameter by name, its stored value and its live value". The screen map puts Rack below Phrase. With the effects built (decisions 0027, 0028), M3.4 had to decide how values read as text, where live values come from, and how a slot gets an effect.

## Options
- **Value text:** per-effect formatting code, or one formatter driven by the metadata's units and curves.
- **Live values:** a request/response from the UI to the engine, or the engine publishing every rack's live values as plain atomics each block (8 × 9 × 16 bytes).
- **Choosing an effect:** a picker list, or A+Left/Right stepping through the types in place, as the CMD codes do.

## Decision
- **One formatter** (`ui/fx_text`) reads values from the metadata, at most 8 characters each. Examples: `20HZ`, `8.4KHZ`, `10MS`, `+3.0DB`, `-INF`, `50%`, `4.0:1`, pan as `C` / `L50` / `R25`, and named steps such as `LOW` / `HIGH` / `BAND`. The Phrase and Table decode lines use it, for example `S1 FILTER CUTOFF 8.4KHZ` or `STRIP VOLUME -12.0DB`; an empty slot or an unused parameter says so.
- **Live values:** the engine publishes its live racks every block (relaxed atomics), and the app copies them into `Telemetry::rack` once per frame. The Rack screen shows ▶ and the live value beside any stored value the FX column has changed.
- **Rack screen** (SELECT+Down from Phrase, SELECT+Up back; mini-map `R`): the strip and slots 1–8 on the left, the selected slot's parameters on the right. The right column shows each parameter's name, stored hex, its meaning, and the live value when different.
  - **On a slot:** A on an empty slot adds the last effect chosen, and A+Left/Right steps through the effect types. Each change resets every parameter to its default and counts as one undo step. B+A empties the slot; the strip's type never changes.
  - **On a parameter:** A±1 / ±16 edits it, and B+A restores its default.
  - **Everywhere:** Left/Right switches columns, L/R changes track, and START previews the phrase the screen was opened from, on this track.
- **The manual** gets an effects table between `effects:begin/end` markers, and a test checks it against the metadata (names and parameter order), like the command table.

## Consequences
The FX column now does audible things that the screen explains. Effects are set up entirely with the controller. The send busses on the strip (SEND A/B) take effect with M3.5.
