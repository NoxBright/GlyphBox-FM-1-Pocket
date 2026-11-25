# 0062 — Groove below Phrase

- **Status:** accepted (2026-11-25)
- **Amends:** the Groove screen's place (decision 0021, the map of decisions 0059 and 0061)

## Context

The Groove screen sat below Chain, as in LSDJ, but nothing ties a groove to a chain: a groove is a track's
(chosen with `ZG` in a phrase), and each phrase starts it again at its first row, so groove row *n* times
phrase step *n*. Its rows line up with the phrase's, not the chain's. With the Rack moved beside the Mixer
(decision 0061) nothing was below Phrase. The owner, not concerned with matching LSDJ's layout, asked to
move it there and keep its behaviour as it is.

## Decision

- SELECT+Down from Phrase opens the Groove screen, SELECT+Up goes back to Phrase. It shows the groove it
  showed last, as before; L/R choose another. Chain has nothing below it.
- The mini-map shows `G` under `P`; the cell under `C` is the Rack's alone.
- Grooves themselves, `ZG`, and how they play are unchanged.

## Consequences

- Goldens: the mini-maps of the Chain and Phrase screens (`G` moves from under `C` to under `P`) and the
  Groove screen's (its origin is `P`).
- Tests: the way in and out, and nothing below Chain.
