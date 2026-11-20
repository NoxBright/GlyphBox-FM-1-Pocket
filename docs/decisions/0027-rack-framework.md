# 0027. Rack framework
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §5.4 fixed the rack's shape: 8 effect slots per track after the voice, then the channel strip and sends. Each effect has at most 16 parameters mapped from `00`–`FF`, described by static data. Changes are smoothed over ~5 ms, effect types are swapped off the audio thread, and play resets racks to their stored values. M3.2 had to build the machinery that the seven effects (M3.3), the FX column decode and Rack screen (M3.4), and the busses (M3.5) all stand on.

## Options
- **Effect storage:** preallocate every effect type's state in every slot (no allocation, but delay lines for 64 slots cost megabytes), or build one effect object per used slot on the UI thread and hand it over.
- **Where FX values live:** write them into the song (they would become edits and undo steps), or into a live copy owned by the engine.
- **When effects run:** once per 256-frame sub-block (FX changes land up to 5 ms late), or on each stretch between sequencer events (sample-accurate, like the voices).

## Decision
- **Effects are objects built on the UI thread** by `RackHost`, with the same protocol as `SampleLibrary`:
  - `sync(song)` builds an effect for every slot whose type changed and posts a plain pointer.
  - The engine swaps it in at the next block, `reset()`s it to the slot's live values, and hands the old one back.
  - `collect()` frees the returned ones on the UI thread.
  - At most 64 replacements wait to be returned; the queues are sized so they never fill.
  - Between a type edit and its swap, the slot passes sound through, because the engine checks that the effect's type matches the slot.
- **Static metadata** (`effect_info.hpp`) for all seven v1 effects and the channel strip covers each parameter's name, unit, range, curve and default. The curves are linear, exponential, stepped, dB, centred (80 = exactly 0) and the (v/FF)² volume curve. One `paramValue()` maps bytes for both the UI and the effects, so what the screen says is what plays.
- **Live racks:** the engine keeps a copy of every track's rack in the song's own byte layout. Rack edits copy their bytes into it, so edits made while playing are heard at once. The **FX column** writes it directly: slot 0 is the channel strip (volume, pan, sends, width), slots 1–8 are effects. Values last until changed. **Every play start resets the live racks to the song's values** and snaps effect parameters, so playback is deterministic from any point.
- **Smoothing:** each effect parameter glides linearly over 5 ms (`Smoothed`); play resets snap instead. The strip keeps its 256-frame glide.
- **Effects run inside the sample-accurate render:** after the voices on each stretch between events, in slot order, and even on a silent track, so delay and reverb tails ring on.
- **Proof effect:** Drive (gain into a tanh soft clipper, tone low-pass, mix, output). The other six effects have their metadata now and are built in M3.3; until then their slots pass sound through.

## Consequences
FX column changes are not undo steps and are not saved; they are performance data, as in other trackers. Chasing earlier FX writes when starting mid-song stays post-v1 (BACKLOG). Songs without effects render bit-identically. Tests check that a parameter jump on Drive never moves a sample by more than 1/200 of the signal, and that swaps and effects allocate nothing on the audio thread.
