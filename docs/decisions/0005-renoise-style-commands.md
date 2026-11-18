# 0005. Renoise‑style CMD column
Date: 2026-11-19 · Status: accepted

## Context
Commands need a display format that fits the panel and is readable.

## Options
1. LSDJ single letter (V80): compact, 26 commands per layer, needs a shift layer.
2. LGPT four letters (VOLM80): readable, wide.
3. Renoise style (0A37): 2‑character code + 2 hex digits, familiar to Renoise users, large code space.

## Decision
Renoise style. Codes keep Renoise's meanings where one exists; tracker‑only commands use free codes.

## Consequences
Commands are stored as id + value bytes, so display can change without breaking files. Volume, pan and sends are not commands (they are the Volume and FX columns). The command table freezes at the end of M2. See DESIGN §4.3.
