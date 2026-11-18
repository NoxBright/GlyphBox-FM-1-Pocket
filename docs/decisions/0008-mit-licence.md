# 0008. MIT licence
Date: 2026-11-19 · Status: accepted

## Context
The project needs a licence before code is written, because it limits which dependencies can be used.

## Options
1. MIT: permissive, simple.
2. GPL‑3: copyleft; would allow GPL dependencies but restrict reuse.
3. Closed.

## Decision
MIT.

## Consequences
Every dependency and borrowed file must be MIT‑compatible (MIT, BSD, zlib, Boost, public domain/CC0). GPL/LGPL code is not allowed. Current inputs all comply: SDL3 zlib, LGPT and OpenMPT BSD‑3, Trackerboy MIT, Torrent CC0. See PLAN §5.1.
