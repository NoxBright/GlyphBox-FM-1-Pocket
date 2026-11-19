# 0011. FF means empty; 255 chains and phrases; volume presence flag
Date: 2026-11-19 · Status: accepted

## Context
Writing the data model (M1.1) showed two gaps in DESIGN §4:
1. A Song cell is "a chain id or empty", but 256 chains would use every byte value `00`-`FF` as an id, leaving nothing for "empty". The same holds for chain steps (phrase ids).
2. The Volume column is `00`-`FF` with a blank meaning "no change": 257 states, one more than a byte holds.

## Options
1. Widen ids to 16 bits: wasteful, and every on-screen id is two hex digits anyway.
2. `FF` = empty, 255 usable chains and phrases (`00`-`FE`), as LSDJ does.
3. For volume: shrink the range to `00`-`FE` or `00`-`80` (Renoise), or keep `00`-`FF` and add a per-step flags byte.

## Decision
`FF` is the empty marker for every id-like byte (song cells, chain steps, instrument column, FX address), so chains and phrases are `00`-`FE`. Volume keeps `00`-`FF`; a flags byte in each phrase and table step says whether volume is set. Notes are `00`-`77` (C-0..B-9), `FE` = OFF, `FF` = empty. CMD id `00` = no command.

## Consequences
One chain and one phrase fewer than DESIGN first said (255, not 256). Phrase and table steps are exactly 8 bytes each, with no padding. The flags byte has 7 spare bits for later per-step features. DESIGN §4 updated; the layouts are pinned by static_asserts in `engine/model/song.hpp`.
