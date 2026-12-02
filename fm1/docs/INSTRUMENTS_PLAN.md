# GlyphBox FM-1 Pocket: the instruments plan

Status: **agreed** (2026-12-03): see Decisions at the end. **Phase 0 is built** (see its section); no new engine yet.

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
  - REC clears a cell (an amount is bipolar, so there is no "below the lowest" to clear it with); from nothing the
    first click is ±40.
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

   As built: 46 → 85 bytes per instrument (v1's LFO target and depth, MOD type, LFO 2 depth and routes went into the
   matrix), 15,635 bytes a song. A slot copy holds 16,352: **717 bytes are left**, about 22 an instrument, for
   everything the engines add later. An engine that needs more must fit in its 12 bytes or the slots must grow.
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

### Phase 0 as built (2026-12-03)

- **Song file version 2** (`pk_file.h`): version 1 still reads; its LFO target and MOD routes become cells that sound
  the same. A route to LFO 1's rate has no cell and is dropped. Older firmware does not open version 2.
- **The matrix** (`pk_voice.c`): sources and sums every 16 frames, VOLUME and PAN ramped a frame at a time. Pitch is
  amount × |amount| (fine at small amounts; a v1 linear pitch route converts by its square root). Unused sources
  cost nothing; an empty matrix skips it all.
- **Screens:** the DTL tab (PULSE: SWEEP moved here from INS; ENV 2, LFO 2), EDIT on DTL → MATRIX, INS → EDIT now
  FLT and PITCH. The LFO page's TARGET and DEPTH edit LFO 1's column (`+1` after TARGET: more cells).
- **Changing engine** keeps the envelope, filter, LFOs, the matrix's shared rows and the name; resets shape, sweep,
  the engine block and the engine rows.
- **CPU** (fm1-emu, cpu0 in the audio interrupt, 7 s of a stress song: 8 tracks a note every step at 240 BPM, each
  instrument's filter on, METAL noise on the noise tracks, drive and full sends): before Phase 0 79.7 %; after it,
  matrix empty 76.1 %, every one of the 35 cells set on all 8 instruments 56.6 %. The full matrix costing *less* is
  not explained yet (the emulator counts instructions, and soft float's cost depends on the values); it is not
  more. Over 12 s the same song before Phase 0 read 85.6 %: this song is far past a real one, and the headroom left
  for the engines is what each engine's step measures.
- **Memory** (fm1-base's build report): RAM .data+.bss 69,448 → 74,392 B of 98,304 (+4,944: the song's 32
  instruments +1,248, the 16 voices' matrix state the rest), **23,912 B free**; the pool unchanged, 321,196 of
  344,064 (22,868 free); the image 126,828 → 131,100 B. CEPH's tables (generated at boot, into RAM) must fit in
  what is free: about 23 KB of RAM, or the pool's 22 KB.
- **Phase 0 is done**: every item above is built and measured. Next: WAVES.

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
