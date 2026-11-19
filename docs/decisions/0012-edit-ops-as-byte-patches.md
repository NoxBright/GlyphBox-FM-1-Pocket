# 0012. Edit ops are byte patches with before/after
Date: 2026-11-19 · Status: accepted

## Context
Decision 0007 says every edit is a small, invertible op, applied to the UI's song and to the engine's mirror. M1.2 had to decide what an op actually is. It must be plain data of fixed size (it crosses a lock-free queue to the audio thread), cheap to apply without allocation, and invertible for undo.

## Options
1. **Semantic ops**: one struct per kind of edit (SetPhraseCell, SetChainStep, SetRackParam, ...), each with its own apply and invert. Readable, but every new field needs new op code on both threads, and the variant grows with the model.
2. **Byte patches**: up to 8 bytes at an offset inside `Song`, with the old and new bytes. One op type for everything; the model's fixed layout (decision 0011, static_asserts) makes offsets stable.
3. **Whole-entry copies** (e.g. a full 128-byte phrase per edit): simple, but large ops and coarse undo.

## Decision
Option 2. `EditOp` is `{offset, length 1..8, after[8], before[8]}` = 24 bytes. Ops are built only through typed helpers that compute offsets with `offsetof` and capture the current bytes, so offsets are never hand-written. `classify(offset)` recovers which pool and entry an op touched, for the engine to react to (for example a changed sample slot). A phrase or table step is exactly 8 bytes, so a step edit is one op.

## Consequences
New fields need no new op code, only (optionally) a typed helper. Undo is `invert()`. Applying is a bounded memcpy, safe on the audio thread. The `Document` rejects stale ops (whose `before` no longer matches), which protects undo history from being built against an old state. The trade-off: an op does not say *what* it means; code that needs meaning uses `classify()`. Changing the `Song` layout changes offsets, which is already gated by the static_asserts and the file-format rule.
