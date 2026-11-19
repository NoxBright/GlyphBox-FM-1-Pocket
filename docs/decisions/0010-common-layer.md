# 0010. A header-only `common` layer for shared plain types
Date: 2026-11-19 · Status: accepted

## Context
The virtual pad is produced by `platform` (reading SDL devices) and consumed by `ui` (the controller grammar). The layer rule (decision 0007 context, DESIGN §5.1) forbids `ui` and `platform` from including each other, and the pad is not an engine concept either.

## Options
1. Define the pad in `ui` and have `platform` return an undocumented `uint16_t`, with `app` bridging the two.
2. Define it in `engine`, although the engine has nothing to do with input.
3. Add a `common` layer: header-only plain types, no logic, no dependencies; every layer may include it and it includes only the standard library.

## Decision
Option 3. `tracker_common` is an INTERFACE library; its first type is `PadButton` / `PadBits` in `tracker/common/pad.hpp`.

## Consequences
Shared vocabulary types have one definition and one place. The layer check (`tools/check_layers.py`) forbids `common/` from including any other layer or SDL. `common` must stay small: if something needs behaviour or dependencies, it belongs in a real layer. DESIGN §3.1 and §5.1 updated.
