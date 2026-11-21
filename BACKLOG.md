# Backlog — the parking lot

Ideas that are **not** in the current plan. Writing one down here commits to nothing.
At each milestone review (PLAN §3.4) we re‑read this list and promote at most three items.

Format: **Idea** — why it's parked · *earliest sensible point*

## Sound
- **Authentic Game Boy APU mode** (tracks 1–4 restricted to emulated hardware, via libtrackerboy) — v1 is hybrid; needs a separate dependency and its own constraints · *post‑v1*
- **FM synth instrument** — new synthesis type; v1 instrument list is fixed · *post‑v1*
- **Polyphony within a track** — breaks the one‑voice‑per‑track model and the voice budget · *post‑v1, needs a decision record*
- **VST/CLAP hosting** — real‑time risk and large scope · *post‑v1*
- **Audio input recording / resampling a track to a new sample** · *post‑v1*
- **More rack effects** (reverb as an insert, phaser, ring mod, granular) — v1 effect list is fixed; kept parked at the M3 review · *post‑v1*
- **Looping and ping‑pong MORPH** for drawn waves — v1 morphs once, first frame to last (decision 0032) · *after M4*

## Sequencing
- **Chasing FX/CMD state when starting mid‑song** — v1 resets racks on play for determinism · *post‑v1*
- **More than 16 steps per phrase** · *needs a decision record*
- **Instrument table** (every note of an instrument starts its table, LSDJ‑style) — tables start with `0Z` for now (decision 0020) · *M5*
- **Groove‑paced tables** (one row per step instead of per tick) · *after M2 review*
- **Resume mid‑song on MIDI Continue** (read Song Position Pointer, F2) — Continue starts from the top for now (decision 0034) · *post‑v1*
- **Live mode options:** change now, or at the next phrase, instead of at the chain's end; save the mode with the project (decision 0036) · *post‑v1*

## Workflow
- **Import .mod/.xm/.it songs or samples** (via libopenmpt) · *post‑v1*
- **Audition a WAV in the File screen before importing it** · *after M2 review*
- **FLAC import** (dr_flac) · *after M2 review*
- **Text entry** for project, instrument and sample names (on‑screen keyboard) · *M5*
- **Rebind keys on the Settings screen** ("press the key for A") — bindings are edited in settings.txt for now (decision 0038) · *M5*
- **Browse projects by folder** instead of numbered slots · *after M2 review*
- **Backup browser:** load one of a slot's five backups from the Project screen — restored by hand for now (decision 0037) · *M5*
- **MIDI file export** of the song's MIDI instrument notes (decision 0035) · *post‑v1*
- **Import from Renoise** · *post‑v1*
- **Mouse support** — controller‑first is a pillar; mouse would be an extra · *post‑v1*
- **Advanced sample editor** (draw, pitch‑shift, time‑stretch, destructive crop and fades) — v1 is non‑destructive trim/loop/slice/reverse/normalise (decision 0032) · *post‑v1*
- **Free slice points** instead of equal slices — needs more bytes than an instrument has · *post‑v1*
- **A pen for drawing waves** (hold A and move to draw across points) · *after M4*

## Platforms
- **Local Clang build** on the Windows machine, standing in for macOS CI now that tasks are not pushed one by one · *when wanted*
- **Linux build** — architecture allows it; not tested in v1 · *after M5*
- **Handheld / Steam Deck tuning** · *after M5*
- **Mobile** · *post‑v1*
