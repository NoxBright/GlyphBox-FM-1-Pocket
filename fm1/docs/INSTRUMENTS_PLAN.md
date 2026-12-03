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
| **INS** | the tab bar | instrument and its name, engine, volume, wave, fine, crush, the filter, pitch / glide / pan |
| **ENV** | ENV | ENV 1 (the volume's) and ENV 2, and what ENV 2 moves |
| **LFO** | LFO | LFO 1 and LFO 2, and what each moves |
| **DTL** | a tab after INS; follows the cursor's instrument | this engine's own controls, nothing else |
| **MATRIX** | EDIT on INS or DTL | a 5 × 7 grid: sources across the top, destinations down the side, an amount in each cell |

(Changed 2026-12-03: one home for each control. The ADSR left INS for ENV, ENV 2 and LFO 2 left DTL for ENV and LFO,
and INS's EDIT page folded into INS.)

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
| 6 | **CEPH** | wavetable (no longer the macro synth) | TABLE, POSITION, WARP, WARP AMT | POSITION, WARP | its tables: the flash has room |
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
  matrix empty 76.1 %, every one of the 35 cells set on all 8 instruments 56.6 %. That last number is **wrong as a cost**: the
  full-matrix run was overloaded and skipped audio blocks, so it did less work, not the same work for less (found
  while measuring WAVES). Measured on a PC, all 35 cells cost about 65 % more than none at the time, and less since
  WAVES (its sources now run at the 16-frame rate). A CPU figure counts only if every audio interrupt was served
  (about 1,135 in these 7 s runs).
- **Memory** (fm1-base's build report): RAM .data+.bss 69,448 → 74,392 B of 98,304 (+4,944: the song's 32
  instruments +1,248, the 16 voices' matrix state the rest), **23,912 B free**; the pool unchanged, 321,196 of
  344,064 (22,868 free); the image 126,828 → 131,100 B. CEPH's tables (generated at boot, into RAM) must fit in
  what is free: about 23 KB of RAM, or the pool's 22 KB.
- **Phase 0 is done**: every item above is built and measured. Next: WAVES.

### WAVES as built (2026-12-03)

- **One engine over three kinds.** PULSE, WAVE and NOISE stay the instrument's type byte (so every saved song loads
  unchanged), but INS's TYPE now picks the engine (NONE, WAVES) and its WAVE picks one of 16: PULSE, the 8 shapes, the
  7 noises. Changing kind keeps the engine's settings and the matrix's engine rows; a pulse's duty is kept in the
  engine block while another kind is chosen.
- **DTL:** OSC (K1 DUTY, a pulse's; K2 SUB, a polyBLEP square an octave down; K3 DETUNE, a second oscillator up to
  a semitone off, the two either side of the note, not for a noise; K4 FOLD, a sine wavefolder) and SWEEP (now for
  every kind). Engine bytes: SUB, DETUNE, FOLD, the kept duty; 8 of 12 free.
- **Matrix rows:** DUTY (a pulse only) and FOLD.
- **Cost** (fm1-emu, the stress song: 8 tracks a note every step at 240 BPM, 2 voices a track sounding, filters,
  drive, full sends):
  - WAVES with nothing set: 194.7 M audio-interrupt instructions a second (190.7 before WAVES; its extra stage is
    skipped when unused). That song is at the edge already: the budget is about 195-200 M.
  - Everything at full (SUB, DETUNE and FOLD FF, all 35 matrix cells): 4 tracks fit (163.8 M); 6 or 8 do not. The
    FM-1 then misses about half its audio blocks (it stutters); the controls keep working and STOP stops it.
  - Made cheaper on the way: the matrix's LFOs and ENV 2 now run at its 16-frame rate (nothing a frame), and FOLD
    uses a parabolic sine (within 0.1 %) instead of the full one (FOLD alone was the costliest part: +35 % of a
    voice, now +12 %).
- **Memory:** RAM .data+.bss 74,936 B (+544), 23,368 free; image 132,172 B.
- **The overload guard** (`pk_engine_overload`, fm1-base's APP_OVERLOAD): when a block takes over 90 % of its time,
  the notes already fading out are cut in 1.5 ms, and for 10 s so is each note a new one replaces. Held notes are
  never touched. The same stress song with everything at full, blocks missed of 944: 6 tracks 466 -> 1, 8 tracks
  467 -> 86 (one at each step, when 8 such notes start in one block: past what the FM-1 can do).

### SHARK as built (2026-12-03)

- **The desktop's supersaw** (its decision 0073): SAWS (1-9, odd) on INS where WAVES has WAVE; DETUNE, MIX and SPREAD on
  DTL; its matrix rows DETUNE and SPREAD. Compared with the desktop's own code note by note: 60-80 dB down in the
  middle of the keyboard, 40 dB or better at its very top (float against double pitch, drifting over a second).
- **Stereo:** with SPREAD the voice has two channels through its filter; otherwise one, as before.
- **Cost:** between its jumps a sum of saws is a straight line, so the whole stack is one ramp with each saw's jumps put
  in (`shark_block`): nine saws cost hardly more than seven. The stress song (8 tracks a note every step at 240 BPM,
  filters, drive, full sends) with 9 saws on every track: 166.7 M instructions a second in fm1-emu (see "Measured as an
  FM-1 is" below: it does not fit a real one).
- **Memory:** RAM .data+.bss 80,168 B (+5,168: the 17 voices' saws), 18,136 free; image 134,044 B.

### Measured as an FM-1 is (2026-12-03)

**The CPU figures above are too low.** They come from fm1-emu, which charges every instruction alike. fm1-live with
`FM1_STRICT=1` charges what a real FM-1 was measured to take (branches, calls, flash cache misses): the demo song twice
as much, the heavy songs up to two thirds more. In it, 8 tracks of 9 saws at 240 BPM with filters, drive and full
sends miss half their audio blocks, guard and all. **Measure each engine's step this way from here on:** fm1-live
`--bench`, `FM1_DUMPRAM`, and fm1-base's `fm1b_dbg.cpu_q12` (the audio's share of its time) and `late`.

| Song (8 tracks at 140 BPM but the demo) | Before | Now |
|---|---|---|
| the demo (4 tracks) | 36.9 % | 31.5 % |
| WAVES' wave shapes | 56.7 % | 56.5 % |
| the same with DETUNE | 71.6 % | 70.1 % |
| SHARK, 7 saws | 56.7 % | 52.9 % |
| 9 saws, a note every step at 240 BPM, filters, drive, sends | 132 % | 111 % |

- **The WAVE tables are in the flash** (`app/tools/gen_waves.py`, made with the firmware), not built in RAM at every
  start: the pool has 186,708 B free (22,868 before), .data+.bss 26,328. The image is 301,400 B of a slot of 581,564.
- **The audio is built for speed** (`app/audio.c`, -O2; the rest for size), and a silent track is passed over.
- **Running it from RAM** (PLAT_RAM_CODE) was tried and left out: no faster.

### TIDAL as built (2026-12-03)

- **Two sines**, the second into the first's phase: RATIO (16 of them) on INS; INDEX, FEEDBACK, DECAY (the index's) and
  FINE on DTL; its matrix rows INDEX (all of it) and RATIO (an octave).
- **Clean at the top:** the index and the feedback are held to the overtones that fit below half the rate. Measured over
  six ratios, notes 45-105 and all of INDEX and FEEDBACK, what falls where no overtone belongs is 39 dB down or more
  (8 dB, before the limit followed the feedback).
- **Load** (as an FM-1 is, 8 tracks at 140 BPM): 62.1 % (WAVES 57.0 %, SHARK 52.6 %).
- The screens describe an engine in a table now (`ENGINE_UI`): a new one is a row there.

### BREAK as built (2026-12-03)

- **One sine read unevenly** into SAW, SQUARE, PULSE, HALF or three RESOs (SHAPE, on INS); AMOUNT, DECAY and FLOOR (not in
  the first plan: how much of the amount the decay leaves) on DTL; its matrix rows AMOUNT and SHAPE. Every shape starts its
  cycle at the sine's lowest point and changes there, so without a click.
- **Clean:** notes 33-93, every shape and amount: what falls where no overtone belongs is 39 dB down or more; its offset
  is taken out exactly. A RESO on a 7 kHz note: 29 dB.
- **Load** (as an FM-1 is, 8 tracks at 140 BPM): 62.2 %.

### GROVE as built (2026-12-03)

- **Eight ringing tones** a note, struck (MALLET, PLUCK) or driven by noise (BRUSH, BREATH: HIT, on INS); HARD, DAMP,
  MATERIAL and PLACE on DTL; its matrix rows HARD and DAMP. MATERIAL runs from a string's tones through a bar's and a bell's
  to a drum's.
- **In tune** within half a cent, notes 12-108; about as loud as the other engines. Tones above hearing are left out.
- **Load** (as an FM-1 is, 8 tracks at 140 BPM): 54.5 %; 71.8 % at its hardest (BREATH on a string: every tone rings on).
  A tone that has died away costs nothing.
- **Memory:** its tones take 230 B a voice; no delay line (the plan's worry) is needed.

### CEPH as built (2026-12-03)

- **Eight tables of eight waves**, GlyphBox's own (`app/tools/gen_ceph.py`): TABLE on INS; POSITION, WARP (BEND, RIP,
  SQUEEZE, SYNC) and AMOUNT on DTL; its matrix rows POSITION and WARP. Two neighbouring waves are read and mixed.
- **DTL shows the table in 3D:** its eight waves one behind the other, warped as they sound, the one at POSITION lit; it
  follows a playing note (`pk_engine_position`).
- **Its tables are in the flash**, 155,648 B, read from there as it plays: no copy in RAM is needed.
- **Clean:** each wave is kept at seven brightnesses. The worst of all tables and positions, notes 33-105: what falls where
  no overtone belongs is 30 dB down or more; warped, 32 dB, but 26 dB for SQUEEZE and 28 dB for SYNC at the top.
- **Load** (as an FM-1 is, 8 tracks at 140 BPM, each a warped table): 58.3 %, as WAVES is.
- **Memory:** the image is 467,760 B of a slot of 581,564: about 111 KB are left for SWARM. .data+.bss 78,652 B.

### WINDS as built (2026-12-03)

- **Six sounds, not in the first plan:** FLUTE, SAX, VIOLIN, CELLO, GUITAR, PIANO (SOUND, on INS); TONE, MUTE, BODY and PLACE
  on DTL; its matrix rows TONE and MUTE. Choosing one sets the envelope, LFO 1 and the pitch's start too.
- **The first four are held:** the note's own wave (two saws apart, or nearly a sine) and its breath through four
  resonances of a body; LFO 1 comes in over the first half second. GUITAR and PIANO ring as GROVE does.
- **In tune** within a cent, notes 36-96.
- **Load** (as an FM-1 is, 8 tracks at 140 BPM, with the vibrato): VIOLIN 72 %, SAX 73 %.

### DRUMS as built (2026-12-03)

- **Five drum machines** (KIT, on INS), not in the first plan: 808, 909, 606, CR-78 and SDS-V, ten drums each, from what
  their circuits do (`DRUMS` in `pk_voice.c`): two tones whose pitch falls, noise or six squares' metal through a filter, a
  click, a drive. No samples.
- **A drum a key,** or one on every key, tuned (ALGO right). TUNE, DECAY, TONE and SNAP on DTL; its matrix rows DECAY and TONE.
- **A hit rings on** when its key is let go or another note comes; a hat cuts the open hat on its track; an OFF ends it.
- **Load** (as an FM-1 is, 8 tracks at 140 BPM): the lightest engine, 41.2 %. Adding it cost the others about 2 points (WAVES 58.7 to 60.8 %).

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
6. **CEPH's tables:** in the flash. (First decided as generated at boot, on a wrong premise: that the flash was short.
   It was the RAM.)
