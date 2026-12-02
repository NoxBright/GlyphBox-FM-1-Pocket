# GlyphBox FM-1 Pocket: the instruments plan

Status: **agreed** (2026-12-03): see Decisions at the end. Nothing here is built yet.

## Where we are

- The Pocket's instruments are the desktop's three chip types: PULSE, WAVE and NOISE (`pocket.h` `PK_PULSE`...).
- Pages from INS:
  - ENV: ADSR 1;
  - LFO: LFO 1;
  - EDIT: one page with the filter, pitch envelope, glide, pan and a MOD slot. MOD is ENV 2 *or* LFO 2, with two routes.
- A saved instrument is 46 bytes (song file v1).
- The desktop GlyphBox has two more synths: CEPH (a macro synth with 7 models) and SHARK (a supersaw, decision 0073).
  Neither is on the Pocket yet. SHARK is ported from the desktop's; the Pocket's CEPH is a new, wavetable synth.

## Where we're going

| Screen | Reached by | Holds |
|---|---|---|
| **INS** | the tab bar | engine, volume, fine, crush, and the main sound control (one per engine) |
| **ENV** / **LFO** | as now | ADSR 1 / LFO 1 |
| **INS → EDIT** | EDIT on INS | what every engine shares: filter (mode, cutoff, reso, key), pitch envelope, glide, pan |
| **DTL** | a new tab after INS; follows the cursor's instrument | top: this engine's own controls; bottom: **ENV 2** and **LFO 2** (both, no ENV/LFO switch) |
| **DTL → EDIT: MATRIX** | EDIT on DTL | a 5 × 7 grid: sources across the top, destinations down the side, an amount in each cell |

### The matrix

- **Sources:**
  - LFO 1;
  - LFO 2;
  - ENV 2;
  - KEY (the note, centred on C-5);
  - RAND (a new value each note).
- **Destinations:** five shared rows, plus two that depend on the engine.
  - Shared: PITCH, CUTOFF, RESO, VOLUME, PAN.
  - Each engine's own two rows are listed with that engine below.
- **Controls:**
  - ROW/COL move the cursor;
  - K1 sets the amount, bipolar (80 = none);
  - K1 below the lowest value clears a cell, as on the Song screen.
- Cells holding an amount are highlighted.
- LFO 1's target on the LFO page is the same setting as its cell in the grid, so the two can't disagree.
- Modulation runs per block (control rate), not per sample.

## The engines, in build order

Each engine is one step. It lands as a commit of its own, with its own decision record.

| # | Engine | What it is | DTL (engine section) | Its two matrix rows | Cost |
|---|---|---|---|---|---|
| 1 | **WAVES** | the basic waves: PULSE, WAVE and NOISE, as one engine | WAVE (pulse / shapes / noise modes), DUTY, SUB, DETUNE (2nd osc), FOLD | DUTY, FOLD | as now |
| 2 | **SHARK** | supersaw, ported from the desktop | VOICES, DETUNE, MIX, SPREAD | DETUNE, SPREAD | 1–9 polyBLEP saws: measure 9 |
| 3 | **TIDAL** | two-operator FM | RATIO, FINE, INDEX, FEEDBACK, MOD DECAY | INDEX, RATIO | cheap |
| 4 | **BREAK** | phase distortion (CZ-style) | SHAPE (saw / square / pulse / reso), AMOUNT, DECAY | AMOUNT, SHAPE | cheap |
| 5 | **GROVE** | struck resonator | EXCITER (mallet / pluck / noise), HARDNESS, DAMP, MATERIAL, POSITION | HARDNESS, DAMP | a delay line or a few resonators per voice: RAM |
| 6 | **CEPH** | wavetable (no longer the macro synth) | TABLE, POSITION, WARP, WARP AMT | POSITION, WARP | **flash** for the tables |
| 7 | **SWARM** | granular | SOURCE, SIZE, DENSITY, POSITION, SPRAY, PITCH SPREAD | POSITION, DENSITY | **CPU**: a cap on grains |

**Why this order:**
- WAVES and SHARK first: they exist (WAVES on the Pocket, SHARK on the desktop), so they prove the new screens and the
  matrix without a new sound to debug at the same time.
- TIDAL and BREAK next: cheap to run and quick to build.
- GROVE: it needs more RAM.
- CEPH and SWARM last: they need the most flash and CPU, so they get the most measuring.

## Phase 0: the groundwork (before any new engine)

1. **Song file v2.** Each instrument gains:
   - an engine byte;
   - an engine block of 12 bytes, whose meaning depends on the engine (every engine's DTL fits in 12);
   - the matrix's 35 amounts.

   That's roughly 46 → 92 bytes per instrument, 32 instruments: about 3 KB a song.
   - v1 files still load: an instrument's MOD routes become matrix cells, and its LFO 1 target becomes its cell.
   - Should each engine keep its own settings when the engine changes (as on the desktop), or should one block be
     shared? See the questions.
2. **The modulation engine.** Per voice, per block:
   - sources → the matrix → a sum per destination, read by the voice.
   - This replaces today's two MOD routes and LFO 1's single target.
   - Tests: each source on each shared destination; old songs sound as before.
3. **Screens.**
   - INS slims down;
   - INS → EDIT keeps the shared controls;
   - the DTL tab and its EDIT → MATRIX are new.
   - HELP gets a part for each, the manual is updated, and new goldens are made.
4. **Budgets, checked on every step after this:**
   - worst-case CPU on the emulator (now about 70 %);
   - the firmware's size: the package must keep the room the OTA loader needs (the safety pass);
   - free RAM in PLAT_POOL.

## Each engine's step

1. A decision record: controls, ranges, defaults, its two matrix rows.
2. The voice in `pk_voice.c`: real-time safe, band-limited, the same envelope, crush and glide.
3. The DTL section, its matrix rows, HELP, the manual, goldens.
4. Tests:
   - pitch;
   - the same sound in any block size;
   - silence after release;
   - its controls' ranges;
   - a file round trip.
5. Measure:
   - CPU, with 4 tracks all on this engine at its heaviest;
   - flash and RAM.
6. The emulator, then your FM-1.

## Decisions (2026-12-03)

1. **The FM-1 only.**
   - The focus is the FM-1 version of GlyphBox. The desktop GlyphBox is not changed by this plan, and parity with
     it is not a goal for the new engines.
2. **CEPH is the Pocket's wavetable synth.**
   - The desktop's CEPH stays its macro synth, untouched.
   - The two share a name and nothing else.
3. **WAVES merges PULSE, WAVE and NOISE.**
   - One engine; WAVE picks a pulse, one of the 8 shapes or one of the 7 noise modes.
   - v1 songs load as WAVES and sound the same.
4. **Changing engine starts the new one from its defaults.**
   - One 12-byte engine block per instrument.
   - The matrix's two engine rows are cleared on a change; the five shared rows stay.
5. **SWARM's source:** decided when we get to SWARM (it's last).
6. **CEPH's tables are generated at boot** from small recipes, into RAM.
   - Almost no flash.
   - The RAM and the boot time get measured in CEPH's step.
