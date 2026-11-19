# 0017. Project file format, version 1
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §5.6 fixed the shape (a project folder; `project.trk` as a chunked binary with a version; unknown chunks skipped; atomic saves) but not the chunk list, byte order, integrity check or how reading handles imperfect files. M1.7 needed exact answers before any song could be saved.

## Options
- **Encoding of the pools:** field-by-field serialisation of every struct, or the pools' bytes as they are. The pools are byte arrays with no padding and byte alignment (pinned by static_asserts), so their memory *is* a stable representation; only the project settings hold 16/32-bit fields.
- **Integrity:** none; a per-chunk checksum; one CRC over the whole file.
- **Imperfect files:** reject anything unexpected, or accept what can be read and say what was not.

## Decision
- Header `TRKP`, u16 version 1, u16 reserved; then chunks of 4-char id + u32 length + payload; all integers little-endian.
- Chunks: PROJ (settings, written field by field: 16-byte name, u16 tempo, i8 transpose, pad, u32 random seed = 24 bytes), ROWS, CHNS, PHRS, INST, TABL, GROV, RACK, SMPL (each the pool's raw bytes), and finally CRC (CRC-32/IEEE of every byte before it).
- Reading is **forgiving where old files must keep working** (unknown chunks skipped, missing chunks give defaults, short chunks fill what they have, long ones are truncated, a missing CRC is accepted) and **strict where data would be wrong** (bad magic, newer version, truncated chunk, CRC mismatch: an error, nothing loaded). Every leniency produces a warning the UI can show.
- Out-of-range values that would break playback (tempo) are clamped on load.
- Encoding and decoding are pure functions in the engine (`engine/io/project_format.hpp`); file access lives in the platform/app layers.

## Consequences
A project file is about 78 KB, identical on every platform, and a save → load → save round trip is byte-identical (tested). Growing a pool later is backward compatible: older files fill what they have. Changing an existing pool's layout needs a new format version and a converter (PLAN §5.2 item 5). A single flipped bit anywhere is detected.
