# 0001. Hybrid sound identity
Date: 2026-11-19 · Status: accepted

## Context
The tracker needs one sound identity that decides which instrument types exist and which reference code matters. Candidates were LSDJ‑style authentic chip sound, LGPT‑style samples, or a mix.

## Options
1. Sample‑based only (LGPT‑like): flexible, but loses the chip character.
2. Authentic Game Boy APU: strong identity, but only 4 voices and a dependency (libtrackerboy) not in the workspace.
3. Hybrid: samples plus band‑limited pulse, wave and noise, as instrument types on any track.

## Decision
Hybrid. Instrument types for v1: Sample, Pulse, Wave, Noise, MIDI out. Authentic GB mode is parked for after v1.

## Consequences
All types share one envelope, table, command and FX path, so commands mean the same everywhere. Instrument settings are fixed‑size blocks of equal size for every type. Chip oscillators must be band‑limited. See DESIGN §6.
