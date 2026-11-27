# Future Synth Instruments

Design notes and candidate specifications for post-v1 synthesizer instruments in GlyphBox.

Every instrument here obeys GlyphBox's core constraints ([DESIGN.md](../DESIGN.md)):
- **Never glitch the audio:** zero heap allocations, locks, or syscalls on the audio thread; de-clicked transitions and smoothed modulation.
- **Controller-first:** compact hex parameters (`00`–`FF`) that fit on the 39×25 Instrument screen with value bars and a live waveform preview — no deep sub-menus.
- **Deterministic:** identical seed and state on play/export so offline renders remain bit-identical.
- **Monophonic per track:** one voice per track, sharing the existing ADSR + Repeat envelope, bit-crush, instrument table, phrase commands, and per-track effect rack.
- **Band-limited:** PolyBLEP, oversampling, or harmonic tables where needed to keep aliasing under control.

---

## Parameter Budget (`Instrument::params[0..47]`)

Every `Instrument` is a fixed 64-byte block (`type`, 3 reserved bytes, 12-byte name, 48-byte `params`). Existing v1 instruments occupy non-overlapping slices so switching types preserves each type's settings:

| Bytes | Owner | Contents |
|---|---|---|
| `0–11` | Sample | slot, volume, root, fine, start (2), end (2), loop, loop start (2), interpolation |
| `12–15` | Pulse | volume, duty, sweep, fine |
| `16–19` | Wave | volume, shape, fine, morph |
| `20–22` | Noise | volume, mode, fine |
| `23` | *free* | 1 byte |
| `24–26` | Sample | reverse, normalise, slices |
| `27–31` | CEPH | volume, model, timbre, color, mod |
| `32–38` | Shared | attack, decay, sustain drop, release, crush, table, env repeat |
| `39` | *free* | **1 byte** |
| `40–45` | MIDI Out | channel, velocity, program, bend range, CC, volume CC |
| `46–47` | CEPH | mod decay, fine |

**Free bytes now:** `23` and `39` (2 bytes), since CEPH took `27–31` and `46–47` (decision 0052). It fit with **zero binary format change** (`sizeof(Song)` stayed 95,192 bytes; older files load unchanged). The slice starts of decision 0056 later added their own pool (111,576 bytes).
- Further synths will need to share a slice with CEPH (keeping every other type's settings) or an optional, backward-compatible `.trk` chunk for extra parameters.

---

## Candidate Instruments

### 1. `CEPH` — Multi-Engine Macro Synth *(Implemented)*
A single instrument type inspired by Mutable Instruments Plaits and Dirtywave M8's MacroSynth: choose a `MODEL` and sculpt it with universal hex controls that remap cleanly to each engine's most musical axes.

- **Parameters (7 bytes, in `27–31` + `46–47`):**
  - `VOLUME` (`00`–`FF`, default `C0`)
  - `MODEL` (`00`–`07`):
    - `00 CHORD` — 4-oscillator chord stack (`TIMBRE` selects one of 12 voicings: 5th, sus2, min, maj, sus4, min7, dom7, maj7, dim, min9, maj9, oct; `COLOR` = triangle → saw → pulse). Brings chords to a single monophonic track without breaking the 1-voice-per-track model.
    - `01 FOLD` — Sine/triangle into a West-Coast wavefolder (`TIMBRE` = fold amount, `COLOR` = symmetry/bias).
    - `02 SYNC` — Hard-synced dual oscillator (`TIMBRE` = slave pitch ratio, `COLOR` = shape).
    - `03 SUPER` — Detuned 5-saw stack (`TIMBRE` = detune spread, `COLOR` = side-osc mix). *Spun out as the SHARK instrument (decision 0073); 03 is retired.*
    - `04 FM2` — 2-operator phase modulation (`TIMBRE` = index, `COLOR` = harmonic ratio).
    - `05 PLUCK` — Karplus-Strong waveguide (`TIMBRE` = damping, `COLOR` = exciter brightness).
    - `06 FORMANT` — 3-band vocal vowel resonator (`TIMBRE` = vowel morph, `COLOR` = throat shift).
    - `07 RING` — Ring-modulated dual oscillator (`TIMBRE` = modulator ratio, `COLOR` = waveform).
  - `TIMBRE` (`00`–`FF`) — primary tonal axis
  - `COLOR` (`00`–`FF`) — secondary tonal axis
  - `MOD` (`00`–`FF`, signed `80` = 0) — internal decay envelope depth applied to `TIMBRE`
  - `MOD DECAY` (`00`–`FF`) — internal modulation envelope decay time
  - `FINE` (`-128..+127`) — fine tune in 1/128 semitone
- **Shared controls:** `ATTACK`, `DECAY`, `SUSTAIN`, `RELEASE`, `REPEAT`, `CRUSH`, `TABLE`.
- **UI:** Fits directly on the Instrument screen; waveform preview renders one cycle (or transient snapshot) of the active model.
- **As built:** see decision 0052. A review measured PLUCK out of tune and FOLD, SYNC and FM2 aliasing on high notes; PLUCK's delay now allows for its damping filter, FOLD and FM2 limit their index on high notes, and SYNC polyBLEPs every jump.

---

### 2. 2-Operator Chiptune FM (`FM`)
*Parked in [BACKLOG.md](../BACKLOG.md#L10).* A focused Mega Drive / OPL2–OPL3 style phase-modulation synth.

- **Parameters (~10 bytes):**
  - `VOLUME`, `FINE`
  - `CAR WAVE` & `MOD WAVE` (sine, half-sine, abs-sine, quarter-sine, triangle, pulse)
  - `RATIO` (musical harmonic table `0.5`, `1`, `1.5`, `2`, `3`, `4`, `5`, `6`, `7`, `8`, `12`, `16` + detune)
  - `INDEX` (modulation depth)
  - `FEEDBACK` (modulator self-feedback for gritty saw/noise textures)
  - `MOD DECAY` & `MOD SUS` (dedicated modulator envelope so attacks bite and tails mellow)
  - `ALGO` (`FM` serial vs `ADD` parallel dual-osc)
- **Strengths:** Classic FM bass, metallic bells, crunchy percussion, and evolving leads with tiny CPU cost.

---

### 3. Synthesized Drum / Percussion (`DRUM`)
A dedicated analog + chip percussion voice that eliminates sample hunting for bread-and-butter drums.

- **Parameters (~9 bytes):**
  - `VOLUME`, `MODEL` (`KICK`, `SNARE`, `CLAP`, `HAT`, `TOM`, `ZAP`, `RIM`)
  - `TONE` (base frequency / body pitch; tracks the played note for melodic 808s and toms)
  - `SWEEP` (pitch envelope depth)
  - `SWEEP TIME` (pitch drop speed)
  - `SNAP` (transient click / initial burst)
  - `NOISE` (filtered noise or 6-oscillator metallic square cluster for 808 hats/cowbell)
  - `DECAY` (body/tail length)
  - `DRIVE` (pre-envelope saturation)
- **Strengths:** Instant, velocity-sensitive, deterministic drums with zero external WAV files.

---

### 4. Formant / Chip-Speech Synth (`SPEAK`)
A 3-band parallel formant resonator inspired by Speak & Spell and SAM.

- **Parameters (~8 bytes):**
  - `VOLUME`, `FINE`
  - `VOWEL` (`00`–`FF`, morphs through `AH / EE / IH / EH / OH / OO / UH` or selects discrete phonemes)
  - `THROAT` (scales formant frequencies up/down for voice character)
  - `BREATH` (glottal pulse vs filtered noise mix for whispered/consonant sounds)
  - `RESO` (formant filter Q — smooth choir to sharp robotic talkbox)
  - `GLIDE` (formant smoothing rate)
  - `VIBRATO` (subtle built-in pitch modulation)
- **Strengths:** Driving `VOWEL` from an instrument **Table** lets GlyphBox sing robotic vocal hooks and choppy choir phrases in pure hex.

---

### 5. Physical-Modeling String / Mallet (`PLUCK`)
A Karplus-Strong waveguide resonator for organic acoustic-meets-lo-fi textures.

- **Parameters (~8 bytes):**
  - `VOLUME`, `FINE`
  - `EXCITE` (pick, soft mallet, noise burst, metallic click)
  - `DAMP` (lowpass damping in the feedback loop — nylon string to bright harpsichord)
  - `DECAY` (feedback amount / sustain length)
  - `POS` (comb-filtered pluck position along the string)
  - `STIFF` (allpass dispersion — guitar string to glassy bell / marimba)
  - `BODY` (subtle resonant body colour)
- **Strengths:** Adds warm plucked basses, kalimbas, bells, and harpsichords that contrast naturally with `PULSE`, `WAVE`, and `NOISE`.

---

## Suggested Build Order

1. **Multi-Engine Macro Synth** — highest musical breadth (covers chords, wavefolding, supersaw, sync, 2-op FM, pluck, and formants in one 7-byte instrument that fits in the free bytes of `Instrument::params` with zero `.trk` format breakage).
2. **`FM` (2-Op OPL/MD)** — deep specialist sibling to `PULSE`/`WAVE`/`NOISE`.
3. **`DRUM`** — self-contained synthesized percussion.
4. **`SPEAK`** — signature text-mode vocal synth.
5. **`PLUCK`** — dedicated physical-modeling waveguide (expanding on Macro's `PLUCK` model).
