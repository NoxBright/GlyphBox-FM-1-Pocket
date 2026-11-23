# 0040. B held with a direction or a shoulder is a chord
Date: 2026-11-23 · Status: accepted (M5.B4)

## Context
A B tap goes Back when B is released, unless B took part in a chord (B+A cut, B+D‑pad page jump, B+L/R undo and redo). A chord was only counted when its action fired. Holding a D‑pad direction and tapping B between two repeat ticks fired no page jump, so releasing B went Back: a screen change the player didn't ask for. The quality comparison (Gemini 4 Neon, 2026‑11‑22) found it; phase A of M5 confirmed it in `pad_grammar.cpp`.

## Options
- **Keep it:** a quick B tap is Back unless a page jump actually happened.
- **Count any overlap as a chord:** B held at the same time as a direction or a shoulder never goes Back, whether or not an action fired.

## Decision
The owner chose to count the overlap. B held together with Up, Down, Left, Right, L or R marks B as chorded, so releasing it does nothing. The shoulders are included because B+L/R (undo and redo) has the same gap between repeat ticks.

## Consequences
A B tap during a held direction or shoulder no longer leaves the screen. B alone, and B with nothing else held, still goes Back on release. A unit test covers both the D‑pad and the shoulder case; no golden input log relied on the old behaviour.
