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
- **More rack effects** (reverb as an insert, phaser, ring mod, granular) — v1 effect list is fixed · *after M3 review*

## Sequencing
- **Chasing FX/CMD state when starting mid‑song** — v1 resets racks on play for determinism · *post‑v1*
- **More than 16 steps per phrase** · *needs a decision record*
- **Instrument table** (every note of an instrument starts its table, LSDJ‑style) — tables start with `0Z` for now (decision 0020) · *M3, with envelopes*
- **Groove‑paced tables** (one row per step instead of per tick) · *after M2 review*

## Workflow
- **Import .mod/.xm/.it songs or samples** (via libopenmpt) · *post‑v1*
- **Audition a WAV in the File screen before importing it** · *after M2 review*
- **FLAC import** (dr_flac) · *after M2 review*
- **Text entry** for project, instrument and sample names (on‑screen keyboard) · *M4, with Settings*
- **Browse projects by folder** instead of numbered slots · *after M2 review*
- **Import from Renoise** · *post‑v1*
- **Mouse support** — controller‑first is a pillar; mouse would be an extra · *post‑v1*
- **Advanced sample editor** (draw, pitch‑shift, time‑stretch) — v1 is trim/loop/slice/reverse/normalise · *post‑v1*

## Platforms
- **Linux build** — architecture allows it; not tested in v1 · *after M5*
- **Handheld / Steam Deck tuning** · *after M5*
- **Mobile** · *post‑v1*
