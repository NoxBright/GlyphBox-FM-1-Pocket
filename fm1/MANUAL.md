# GlyphBox FM-1 Pocket — Manual

*For GlyphBox Pocket on M-VAVE FM-1. The package identity is `FM-1_639`.*

GlyphBox Pocket is a small edition of the GlyphBox tracker for the M-VAVE FM-1. It has eight tracks of chip
instruments (pulse, wave and noise), a filter, drive and delay on every track, an LFO on every instrument, and four
song slots kept on the FM-1. Its sound follows desktop GlyphBox: its sequencer, voices and effects are checked against
the desktop's own code.

On the FM-1 itself, **ARP** opens HELP at the part about the screen you are on.

---

## 1. Getting started

Install the firmware (section 10) and switch the FM-1 on. A release opens the last
saved song or starts with a blank song and four starter instruments. On a first
boot of a development build, the demo opens instead.

1. From **SONG**, press **SEL** on a cell to open its phrase. An empty cell gets a new phrase.
2. On **PHRASE**, turn **PRESET** to move to an empty step, then press a note key. The note is entered and the cursor moves down.
3. Press **PLAY** to hear the phrase loop, then press **PLAY** again to stop.
4. Press **HOME** to return to **SONG**, then press **PLAY** to hear the song from the selected row.
5. Press **SAVE** to keep the song in its slot.

## 2. The panel

| Control | What it does |
|---|---|
| **SELECT** knob | The three tabs: SONG, PHRASE, INSTRUMENT. From a page: back to the tab. On FX: the track. |
| **PRESET** knob | The cursor up and down (on HELP: scrolls). |
| **ALGO** knob | The cursor left and right. On FX: into an effect in detail (right) and out (left). |
| **K1–K4** | Change values. What each does depends on the screen (below). |
| **SEL** | Opens what is under the cursor: a song cell's phrase, a step's instrument. On PROJECT and EDIT: does the row. |
| **HOME** | The SONG tab. |
| **FX**, **ENV**, **LFO**, **EDIT** | Their pages. Pressed again: back to the tab. |
| **GLO** | PROJECT: name, tempo, transpose, theme, slots, save, load, new song. |
| **SEQ** | MIXER. |
| **ARP** | HELP, at the part about the screen you are on. Pressed again: back where you were. |
| **SAVE** | Quick save: the song to its slot. |
| **PLAY** | Play or stop. It plays what the screen you came from plays: from SONG the song, from PHRASE or INSTRUMENT the phrase, looped. A page (FX, ENV, LFO, EDIT, MIXER, PROJECT) and HELP play what the tab they were opened over plays. |
| **REC** | Clears the field under the cursor. On an empty note: OFF. |
| **OCT−**, **OCT+** | Move the keyboard by an octave. |
| Note keys | On PHRASE: write the note, then move down. Elsewhere: play the instrument. |

A quick turn of a knob moves further: two clicks at once count double, three or more eight times. On FX's detail
screens every click is one step.

## 3. How a song is made

- A **song** is 64 rows (`00`–`3F`) of 8 tracks. Each cell names a **phrase** (`00`–`7F`), or is empty (`--`).
- A **phrase** is 16 steps. A step has a note, an instrument, a volume and a command.
- An **instrument** (`00`–`1F`) is PULSE, WAVE or NOISE, with an envelope and an LFO.
- Phrases are shared: the same phrase can sit in many cells. **EDIT → CLONE TO NEW** makes a copy to change on its
  own.
- The song plays **a row at a time, on every track together**. An empty cell is a rest as long as a phrase (every
  phrase is 16 steps, so a row is always 16 steps). After the last row of a block of rows that have phrases, it goes
  back to the top of that block; an empty row ends a block, so blocks lower down are separate songs to start with
  PLAY.

Values are hexadecimal, as on the desktop. A note shows as `C-4`, `D#6`; `OFF` releases the note; `---` is empty.

## 4. The tabs

### SONG

The cells of the song: 8 tracks across, 16 rows at a time. The row numbers on the left turn green as they play.

- **K1** changes the cell's phrase, **K2** by 16. Below `00` the cell is empty again; an empty cell turned either
  way takes the phrase used last.
- **SEL** opens the cell's phrase on PHRASE. On an empty cell it makes a new, empty phrase first.
- **SELECT** turned to PHRASE (however many clicks) also opens the cell's phrase, on its track (an empty cell keeps
  the phrase shown before).
- **PLAY** plays the song from the cursor's row: every track moves down together, empty cells resting, and the row
  numbers and cells turn green as they play. A row with no phrase on any track does not start.
- **REC** empties the cell.

### PHRASE

The 16 steps of one phrase: note, instrument, volume, command and its value. On the right: the track, the command
under the cursor and the step's instrument.

- **K1** the note (on the instrument column: the instrument), **K2** the volume, **K3** the command, **K4** its value.
  An empty field takes the value used last.
- Note keys write a note (with the last instrument, on an empty step) and move down.
- **REC** clears the field; on an empty note it writes `OFF`.
- **SEL** opens the step's instrument on INSTRUMENT.
- **PLAY** loops the phrase on its track.

The volume is `(v/FF)²`, as on the desktop: `C0` is about −5 dB, `FF` full.

### Commands

A step is 6 ticks; a beat is 4 steps. Each command acts on its own step, as on the desktop.

| Code | Name | What x and y (or xx) do | Example |
|---|---|---|---|
| `0A xy` | Arpeggio | The note, then +x, then +y semitones, one a tick, over and over | `0A C4` on C-4: C-4, C-5, E-4 (C = 12, an octave; 4, a major third). `0A 47`: a major chord; `0A 37`: minor |
| `0U xx` | Slide up | Up by xx/16 semitone a tick, this step | `0U 10`: a semitone a tick |
| `0D xx` | Slide down | Down by xx/16 semitone a tick | `0D 08`: half a semitone a tick |
| `0G xx` | Glide | From the note before to this one, xx/16 semitone a tick, without a new attack | `0G 08`: a slow portamento |
| `0V xy` | Vibrato | x the speed, y the depth (F: about ±2 semitones) | `0V 43`: gentle |
| `0T xy` | Tremolo | x the speed, y the depth (the level dips) | `0T 8F`: a fast pulse |
| `0I xx` | Fade in | On a step with a new note: the note starts silent and rises by xx a tick to full, past the step if it takes longer. On a step without one: the level up by xx a tick, that step | `0I 10` on a note: full in 16 ticks; `0I 04`: a slow swell |
| `0O xx` | Fade out | Level down by xx a tick, this step | `0O 20`: silent in 8 ticks |
| `0C xy` | Cut | Level x/F at tick y (x = 0: release) | `0C 03`: released at tick 3; `0C 82`: half level at tick 2 |
| `0Q xx` | Delay | The step xx ticks late | `0Q 03`: half a step late (swing) |
| `0R xy` | Retrigger | The note again every y ticks, x/16 quieter each time | `0R 02`: a roll; `0R 42`: a roll that dies away |
| `0X xx` | Kill | Release and stop the step's effects at tick xx | `0X 04`: cut short at tick 4 |
| `0Y xx` | Chance | Play the step with chance xx/FF (the song's seed makes it repeatable) | `0Y 80`: half the time |

On the FM-1, HELP's COMMANDS part has these too (ARP on PHRASE opens it nearby).

### INSTRUMENT

One instrument, with a picture of its waveform and of its envelope.

- **K1** changes the field under the cursor: the instrument (`INS`), its type, then the type's fields.
- On the envelope (the bottom row) **K1–K4** are attack, decay, sustain and release.
- Note keys play it; **PLAY** loops the phrase you came from.
- **EDIT** opens the instrument's EDIT page (below); EDIT again comes back.

| Field | Range |
|---|---|
| TYPE | NONE, PULSE, WAVE, NOISE (a new type starts from its defaults; the name stays) |
| VOL | `00`–`FF`, `(v/FF)²` |
| DUTY (pulse) | `01`–`FF`, `80` = 50 % |
| WAVE (wave) | SINE, TRIANGLE, SAW, SQUARE, PULSE25, PULSE12, ORGAN, HOLLOW (band-limited, as on the desktop) |
| NOISE (noise) | LONG, SHORT (the chip noises), WHITE, PINK, BROWN, METAL, CRACKLE |
| FINE | −128…127, 1/128 semitone |
| CRU | `0` clean, `1`–`F` fewer levels (bit crush) |
| SWEEP (pulse) | −128…127: the pitch moves value/4 semitones a second |
| A, D, S, R | Attack, decay and release `(v/FF)² × 10 s`; sustain `FF` = full |

## 5. The pages

### INSTRUMENT EDIT (EDIT on INSTRUMENT)

The instrument's finer part, on one page: **PRESET** chooses the row, **K1–K4** set its four values, **EDIT** goes
back. The pictures show the filter's response (left) and the modulator's shape (right).

| Row | K1 | K2 | K3 | K4 |
|---|---|---|---|---|
| FLT, the filter | Mode: OFF, LOW, HIGH, BAND | Cutoff, 20 Hz–20 kHz | Resonance | Key tracking: higher notes brighter (FF: an octave an octave, from C-5) |
| MOD, the modulator: ENV 2 (attack, decay, sustain, release) or LFO 2 (shape, rate, depth, sync); **SEL** switches, and both are kept | A or shape | D or rate | S or depth | R or sync |
| MOD>, its two routes | Where the first goes | How much, + or − | Where the second goes | How much |
| PITCH | A drop or rise at the note's start, in semitones (±48) | How fast it falls back, 5 ms–2 s | Glide: a new note on a sounding one slides to it, as `0G` on every step | Pan |

The routes go to **PIT** (pitch, ±12 semitones at full), **CUT** (the filter's cutoff, ±6 octaves; the filter must be
on), **VOL** (volume: full at the modulator's top, a negative amount at its bottom), **PAN**, **TIM** (a pulse's duty,
the only timbre yet) or **RAT** (LFO 1's rate, ±2 octaves). Choosing a destination with no amount gives it `+40`.
Nothing routed, the modulator does nothing and costs nothing.

The filter, the pitch envelope and pan are the desktop's voice settings (its VOICE screen), the same sound; the
modulator and its routes, key tracking and glide are the Pocket's own, and a desktop project has nothing like them.

### ENV

The envelope full size. **K1–K4**: attack, decay, sustain, release. **REPEAT** (PRESET down, K1) cycles the attack
and decay while a note is held.

### LFO

The LFO of one instrument, with a picture of its shape at its depth.

| Field | |
|---|---|
| INS | The instrument |
| TARGET | OFF, PITCH (up to ±12 semitones, finer at small depths), VOLUME, CUTOFF (the instrument's filter, ±4 octaves), PAN, DUTY (pulse only) |
| SHAPE | SINE, TRIANGLE, SQUARE, SAW (falling), RANDOM (a new value each cycle) |
| RATE | 0.05–30 Hz; with SYNC, a note value at the tempo: 1/1 … 1/64, dotted and triplet ones too |
| DEPTH | `00`–`FF` (choosing a target with no depth sets it to `40`) |
| SYNC | OFF (Hz) or TEMPO (a note value) |

The LFO starts with each note. The note keys play the page's instrument.

### FX

Each track's filter, drive and send, and the one delay every track shares.

- **SELECT** chooses the track, **PRESET** the field, **K1** changes it.
- **ALGO right** opens the field's effect on a screen of its own: a picture of it, and its four settings on
  **K1–K4**, one step a click, in real units. **ALGO left** goes back to the overview. **SELECT** there moves to the
  same effect on the next track.

| Effect | Settings (K1–K4 in detail) | The picture |
|---|---|---|
| FILTER | Mode (OFF, LOW, HIGH, BAND), cutoff 20 Hz–20 kHz, resonance 0–100 % | The response, 20 Hz–20 kHz, +18 to −30 dB, the cutoff marked |
| DRIVE | Amount 0–36 dB (`00` = off), tone 500 Hz–20 kHz, mix 0–100 %, output −24–0 dB | What comes out for an input from −1 to 1, against a straight line |
| DELAY | Time 20–500 ms, feedback 0–95 %, tone 500 Hz–20 kHz (in the feedback), return | The echoes over two seconds at this track's send |

A track goes through its filter, then its drive, then its mixer strip; the send to the delay is taken after the
strip (post-fader). The delay's echoes join the master. The settings are the desktop's, on the same curves (the
Pocket's delay is at most 500 ms; the desktop's goes to 1 s).

### MIXER

A fader and a meter per track, and the master (`M`).

- **ALGO** chooses the track (or the master), **K1** its volume, **K2** its pan (a balance: centre `80`), **K3** mutes
  it (right) or not (left), **K4** the master.

### EDIT

Tools for the phrase on the PHRASE tab. **PRESET** chooses a row, **SEL** does it.

| Row | |
|---|---|
| PHRASE | Which phrase (K1) |
| CLONE TO NEW | A copy in the first free phrase; the song cell that opened the phrase now plays the copy |
| CLEAR | Empties the phrase |
| TRANSPOSE | K1 a semitone, K2 an octave, every note |
| COPY, PASTE | A whole phrase, from one to another |

### PROJECT (GLO)

| Row | |
|---|---|
| NAME | Up to 12 characters: ALGO the character, K1 changes it |
| TEMPO | 20–999 BPM: K1 by 1, K2 by 10 |
| TRANSPOSE | Every note: K1 a semitone, K2 an octave |
| THEME | DEFAULT, HIGH CONTRAST, AMBER, MOSS, PAPER (the desktop's) |
| SLOT | 1–4, with the song saved there named beside it (or EMPTY) |
| SAVE, LOAD | SEL saves the song to the slot, or loads the slot's song |
| NEW SONG | SEL starts an empty song; the instruments stay |

## 6. Saving

- **SAVE** keeps the song in its slot at once ("SAVED TO SLOT 1"). The slot is the one on PROJECT.
- The FM-1 opens the song saved last when it starts.
- A save writes the song's second copy and makes it current only when it has been read back whole. If the power goes
  during a save, the song saved before it is still there. A damaged copy is passed over for the other.
- Saving while the song plays does not interrupt the sound: the flash is erased a millisecond at a time, the sound
  going on in between.
- **LOAD** replaces the song on screen without asking: save first if you want to keep it. Loading stops the playing
  and clears the delay's echoes; so does NEW SONG. Nothing asked for before (a PLAY, a note) plays on the new song:
  press PLAY again.

## 7. Themes and the screen

The screen is 240 × 240, in Torrent, GlyphBox's pixel font. The header and the short hints at the foot of some pages
use it at 1×; the screens' own text uses it at 2×, and every line, frame and picture drawn with it sits on that
2-pixel grid. The cursor is a block one font pixel around the characters. PROJECT's THEME chooses the colours.

## 8. Limits, and what is not built yet

- 8 tracks, 64 song rows, 128 phrases of 16 steps, 32 instruments, 4 song slots.
- Chip instruments only: no samples, no CEPH or SHARK, no MIDI.
- No chains: a song cell holds a phrase (it plays as a desktop chain of that one phrase would).
- One send (the delay); the desktop's second send (reverb) is not here.
- Not yet: importing a desktop project's chip parts (its chains flattened into song rows).

## 9. Trying it without an FM-1

The package runs unchanged in [fm1-emu](https://github.com/joakimeriksson/fm1-emu) (MIT):

    fm1-emu --fwsc fm1/app/build/glyphbox.fwsc --ms 5000 --keys '100:pot:900,1500:PLAY' --snap 3000 --wav out.wav
    fm1-live --fwsc fm1/app/build/glyphbox.fwsc --flash flash.bin

Wait about 1.5 s after the start before pressing anything, turn the volume (`pot`) up, and name the knobs by their
printed names (`K1:+1`, `PRESET:+2`, `ALGO:+1`; the emulator's `encN` numbers differ from fm1-base's). SEL is `SCL`
there. `fm1-live --flash FILE` keeps the flash between runs, so saved songs come back.

## 10. Installing

Over USB from a computer, with fm1-base's installer (it checks the package and the FM-1's identity, and resumes an
install that was cut off):

    python3 fm1/base/tools/fm1_install.py fm1/app/build/glyphbox.fwsc

Or with M-VAVE's own updater, **M-UPGRADE**: choose GlyphBox's `.fwsc` there as you would M-VAVE's firmware
(GlyphBox's package identity is `FM-1_639`). The FM-1 goes back to M-VAVE's firmware either way, with M-VAVE's own
package. Building the package is in [README.md](README.md).

## 11. Licence

GlyphBox's code is MIT. The FM-1 firmware is built on fm1-base and felucca-bsp (MPL-2.0) and is distributed under
GPL-3.0-only as a whole, so it may use GPL-3.0-only code from the other FM-1 firmwares; each such file is listed in
[THIRD_PARTY.md](../THIRD_PARTY.md). The Torrent font is CC0.
