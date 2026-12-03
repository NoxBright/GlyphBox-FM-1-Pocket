# GlyphBox FM-1 Pocket — Manual

*For GlyphBox Pocket on M-VAVE FM-1. The package identity is `FM-1_639`.*

GlyphBox Pocket is a small edition of the GlyphBox tracker for the M-VAVE FM-1. It has eight tracks of chip
instruments (pulse, wave, noise, supersaw, FM, phase distortion and struck), a filter, drive and delay on every track, an LFO on every instrument, and four
song slots kept on the FM-1.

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
| **SELECT** knob | The four tabs: SONG, PHRASE, INSTRUMENT, DETAIL (DTL). From a page: back to the tab. On FX: the track. |
| **PRESET** knob | The cursor up and down (on HELP: scrolls). |
| **ALGO** knob | The cursor left and right. On FX: into an effect in detail (right) and out (left). |
| **K1–K4** | Change values. What each does depends on the screen (below). |
| **SEL** | Opens what is under the cursor: a song cell's phrase, a step's instrument. On PROJECT and EDIT: does the row. |
| **HOME** | The SONG tab. |
| **FX**, **ENV**, **LFO**, **EDIT** | Their pages. Pressed again: back to the tab. EDIT on INSTRUMENT or DETAIL opens the MATRIX. |
| **GLO** | PROJECT: name, tempo, transpose, theme, slots, save, load, new song. |
| **SEQ** | MIXER. |
| **ARP** | HELP, at the part about the screen you are on. Pressed again: back where you were. |
| **SAVE** | Quick save: the song to its slot. |
| **PLAY** | Play or stop. It plays what the screen you came from plays: from SONG the song, from PHRASE, INSTRUMENT or DETAIL the phrase, looped. A page (FX, ENV, LFO, EDIT, MIXER, PROJECT) and HELP play what the tab they were opened over plays. |
| **REC** | Clears the field under the cursor. On an empty note: OFF. |
| **OCT−**, **OCT+** | Move the keyboard by an octave. |
| Note keys | On PHRASE: write the note, then move down. Elsewhere: play the instrument. |

A quick turn of a knob moves further: two clicks at once count double, three or more eight times. On FX's detail
screens every click is one step.

## 3. How a song is made

- A **song** is 64 rows (`00`–`3F`) of 8 tracks. Each cell names a **phrase** (`00`–`7F`), or is empty (`--`).
- A **phrase** is 16 steps. A step has a note, an instrument, a volume and a command.
- An **instrument** (`00`–`1F`) has an engine (WAVES: a pulse, a wave shape or a noise; SHARK: a supersaw; TIDAL: FM; BREAK: phase distortion; GROVE: a struck body; CEPH: wavetables; WINDS: wind and string instruments; DRUMS: five drum machines), with an envelope, a filter, two LFOs, a second
  envelope and a modulation matrix.
- Phrases are shared: the same phrase can sit in many cells. **EDIT → CLONE TO NEW** makes a copy to change on its
  own.
- The song plays **a row at a time, on every track together**. An empty cell is a rest as long as a phrase (every
  phrase is 16 steps, so a row is always 16 steps). After the last row of a block of rows that have phrases, it goes
  back to the top of that block; an empty row ends a block, so blocks lower down are separate songs to start with
  PLAY.

Values are hexadecimal. A note shows as `C-4`, `D#6`; `OFF` releases the note; `---` is empty.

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

- **PRESET** moves the cursor through the steps, **ALGO** through a step's fields. **K1** changes the field under the
  cursor; **K2** the volume, **K3** the command and **K4** its value, wherever the cursor is. An empty field takes the
  value used last; the instrument or the volume turned below `00` is empty again, and the command turned to its first
  is none.
- Note keys write a note (with the last instrument, on an empty step) and move down.
- **REC** clears the field under the cursor; on an empty note it writes `OFF`.
- **SEL** opens the step's instrument on INSTRUMENT.
- **PLAY** loops the phrase on its track.

The volume is `(v/FF)²`: `C0` is about −5 dB, `FF` full.

### Commands

A step is 6 ticks; a beat is 4 steps. Each command acts on its own step.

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

One instrument's sound, with a picture of its waveform and of its filter. Its envelopes are on **ENV**, its LFOs on
**LFO**, its engine's own settings on the DTL tab.

- **K1** changes the field under the cursor. Note keys play the instrument; **PLAY** loops the phrase you came from.
- On INS, **ALGO** right goes into the name: **ALGO** the letter, **K1** changes it.
- **EDIT** opens the MATRIX (below); EDIT again comes back.

| Field | Range |
|---|---|
| INS | The instrument, `00`-`1F`, and its name |
| TYPE | The engine: NONE, WAVES, SHARK, TIDAL, BREAK, GROVE, CEPH, WINDS or DRUMS (more to come); or, left of NONE, MIDI OUT. A new engine starts its own settings from their defaults (and the matrix's engine rows from nothing); the envelopes, filter, LFOs, the rest of the matrix and the name stay |
| VOL | `00`-`FF`, `(v/FF)²` |
| WAVE (WAVES) | One list: PULSE (its width on DETAIL); SINE, TRIANGLE, SAW, SQUARE, PULSE25, PULSE12, ORGAN, HOLLOW (band-limited tables); NOISE LONG, SHORT (the chip noises), WHITE, PINK, BROWN, METAL, CRACKLE. Another wave keeps the engine's settings, and a pulse's width is kept for when you come back to it |
| SAWS (SHARK) | 1, 3, 5, 7 or 9 saws, one of them on the note |
| RATIO (TIDAL) | The second sine's pitch to the note's: 0.25, 0.5, 1, 1.41, 1.5, 2, 3, 3.5, 4 … 9, 11, 14. Whole numbers are in tune; 1.41 and 3.5 are bells |
| SHAPE (BREAK) | What the sine bends into: SAW, SQUARE, PULSE, HALF (one side steep), or RESO 1-3 (it rings, as a resonant filter does, under a falling, a triangular or a held window) |
| HIT (GROVE) | What strikes it: MALLET, PLUCK, BRUSH (a burst of noise), or BREATH (blown for as long as the note is held) |
| TABLE (CEPH) | The wavetable, eight waves that run into each other: RISE (a sine to a saw), PULSE (a square to a sliver), VOWEL (a e i o u), ORGAN, GLASS, TEAR (a saw restarted), FOLD or COMB |
| SOUND (WINDS) | FLUTE, SAX, VIOLIN, CELLO, GUITAR or PIANO. One sets the engine's settings, the envelope, LFO 1 (the vibrato) and the pitch's start, all yours to change after; the volume, the filter and the name stay |
| KIT (DRUMS) | The drum machine its sounds are modelled on: 808, 909, 606, CR78 or SDS. **ALGO right**: the drum. BY KEY, each key of an octave is another: C kick, C# rim, D snare, D# clap, E cowbell, F low tom, F# hat, G middle tom, G# shaker, A high tom, A# open hat, B cymbal. Or one drum on every key, the key its pitch (C-5 as it was). PHRASE names the drum under the cursor |
| CHANNEL (MIDI OUT) | It makes no sound: its notes are sent over USB, as MIDI, on this channel, 1-16 (the FM-1's MIDI jack is an input). VOL and the volume column are how hard; a muted track sends none. Slides, vibrato and the other commands that bend a note are not sent |
| FINE | −128…127, 1/128 semitone |
| CRU | `0` clean, `1`-`F` fewer levels (bit crush) |

The last two rows have four values each, on **K1-K4**:

| Row | K1 | K2 | K3 | K4 |
|---|---|---|---|---|
| FLT, the filter | Mode: OFF, LOW, HIGH, BAND | Cutoff, 20 Hz-20 kHz | Resonance | Key tracking: higher notes brighter (FF: an octave an octave, from C-5) |
| PITCH | A drop or rise at the note's start, in semitones (±48) | How fast it falls back, 5 ms-2 s | Glide: a new note on a sounding one slides to it, as `0G` on every step | Pan |

## 5. The pages

### DETAIL (the DTL tab)

The instrument's engine in detail, with a picture of the wave it makes. **PRESET** chooses the row, **K1-K4** set it;
the header's `INS` says which instrument. **EDIT** opens the MATRIX.

CEPH's picture is its whole table: eight waves one behind the other, the one that sounds lit. As a note plays, it moves
with whatever moves POSITION.

| Row | K1 | K2 | K3 | K4 |
|---|---|---|---|---|
| OSC (WAVES) | DUTY: a pulse's width, `01`–`FF`, `80` = 50 % (`--` for the other waves) | SUB: a square an octave down, its level | DETUNE: a second oscillator, up to a semitone off, the two either side of the note (`--` for a noise) | FOLD: a wavefolder, `00` off |
| SAWS (SHARK) | DETUNE: how far off the outer saws are, `(v/FF)²` semitones each way (the rest evenly between) | MIX: the side saws' level, `00` the middle one alone | SPREAD: how wide they stand, `00` mono | |
| FM (TIDAL) | INDEX: how much the second sine bends the first, so how bright | FEEDBACK: the second sine into itself, rougher | DECAY: how fast the index dies away, 20 ms-4 s; `00` it stays | FINE: the second sine up to a semitone off, + or −, so it beats |
| PD (BREAK) | AMOUNT: how far it bends, `00` the sine; on a RESO, how high it rings | DECAY: how fast the amount falls, 20 ms-4 s; `00` it stays | FLOOR: how much of the amount is left, `FF` all of it | |
| BODY (GROVE) | HARD: a soft hit is dull, a hard one bright | DAMP: how soon it dies away, from many seconds to a tick | MATERIAL: `00` a string, `55` a bar, `AA` a bell, `FF` a drum's skin, and between | PLACE: where it is struck, `00` the edge (thin), `FF` the middle (hollow) |
| WT (CEPH) | POSITION: where in the table, `00` its first wave, `FF` its last | WARP: how the wave is read: BND (bent to one side), RIP (rippled), SQZ (squeezed into part of the cycle: thinner and quieter), SYN (repeated within the cycle) | AMOUNT: how far, `00` not at all; less on high notes | |
| WIND (WINDS) | TONE: how bright it is played | MUTE: muted; a string dies away sooner | BODY: the body's size, `00` small (GUITAR and PIANO: what it is made of, as GROVE's MATERIAL) | PLACE: where it is bowed or struck; FLUTE and SAX, how much breath is heard |
| DRUM (DRUMS) | TUNE: an octave each way | DECAY: how long it rings | TONE: darker or brighter; a driven kick, how driven | SNAP: the click, how far the pitch falls, a snare's rattle. `80` is each as it was |
| SWEEP | −128…127: the pitch moves value/4 semitones a second, any wave | | | |

A drum rings out when its key is let go or the next note comes, so a release of `00` does not cut it short; set a release
to gate it. An `OFF`, or PLAY to stop, ends it, and a hat cuts the open hat on its track.

### MATRIX (EDIT on INSTRUMENT or DETAIL)

What moves what, for one instrument: five sources across, seven destinations down, an amount in each cell. **ALGO**
and **PRESET** move the cursor, **K1** sets the amount (`−7F`…`+7F`; from nothing the first click is `±40`), **REC**
clears it. Below the grid: the cell's source and destination, its amount and what that does at the source's top.

| Sources | |
|---|---|
| LFO 1 | Its shape and rate on the LFO page |
| LFO 2 | Its shape and rate on the LFO page |
| ENV 2 | Its A D S R on the ENV page (0 to 1; the others go −1 to 1) |
| KEY | The note played: 0 at C-5, ±1 five octaves away |
| RAND | A new value each note (the same each play) |

| Destinations | At `+7F` |
|---|---|
| PIT | ±12 semitones (amount × amount: fine at small ones) |
| CUT | ±6 octaves of the filter's cutoff (the filter must be on: FLT, on INSTRUMENT) |
| RES | All the resonance (the filter must be on) |
| VOL | All of it: full at the source's top, a negative amount at its bottom |
| PAN | All the way |
| The engine's two | WAVES: DUT, a pulse's DUTY (half the width at full; a pulse only), and FOL, FOLD (all of it). SHARK: DET, DETUNE, and SPR, SPREAD (all of each). TIDAL: IND, INDEX (all of it), and RAT, RATIO (an octave). BREAK: AMO, AMOUNT (all of it), and SHA, SHAPE (through all seven, a new one coming in as the wave starts again, so without a click). GROVE: HAR, HARD (as it is struck), and DAM, DAMP (all of each). CEPH: POS, POSITION, and WAR, the warp's AMOUNT (all of each). WINDS: TON, TONE, and MUT, MUTE (all of each). DRUMS: DEC, DECAY, and TON, TONE (all of each, as it is hit) |

Every source's amounts on a destination add up. An empty matrix costs nothing.

### ENV

Both envelopes of one instrument, a picture of each. ENV opens on ENV 1, so **K1-K4** set it at once.

| Row | |
|---|---|
| INS | K1: another instrument |
| ENV1 | The volume's: K1-K4 attack, decay, sustain, release (times `(v/FF)² × 10 s`; sustain `FF` = full) |
| REPEAT | ON: attack and decay cycle while a note is held |
| ENV2 | A second envelope, for anything else: K1-K4 as ENV 1's |
| TO | What ENV 2 moves (K1) and how much (K2) |

### LFO

Both LFOs of one instrument, a picture of each (lit when it moves something). They start with each note; the note keys
play the instrument.

| Row | |
|---|---|
| INS | K1: another instrument |
| LFO1, LFO2 | K1 the shape: SN sine, TR triangle, SQ square, SW saw (falling), RN random (a new value each cycle). K2 the rate: 0.05-30 Hz, or with SYNC a note value at the tempo, 1/1 … 1/64, dotted and triplet ones too. K3: FREE or SYNC |
| TO | What it moves (K1): OFF, PITCH, CUTOFF, RESO, VOLUME, PAN, or the engine's own (WAVES: a pulse's DUTY, FOLD; SHARK: DETUNE, SPREAD; TIDAL: INDEX, RATIO; BREAK: AMOUNT, SHAPE; GROVE: HARD, DAMP; CEPH: POSITION, WARP; WINDS: TONE, MUTE; DRUMS: DECAY, TONE); and how much (K2), `−7F`…`+7F`. A new target starts at `+40` |

TO, here and on ENV, is the source's column of the MATRIX, seen from here. `+1` after it: it moves more, set there.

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
| DELAY | Send (this track's); time 20–500 ms across the knob, or with **SYNC** (SEL on TIME, or on the delay's own screen) a note value at the song's tempo, 1/1 to 1/64 with dotted and triplet ones, at most 500 ms; feedback 0–95 %; tone 500 Hz–20 kHz (in the feedback). RETURN, how loud the echoes are, is on the overview | The echoes over two seconds at this track's send |

A track is heard in the delay only as much as it sends to it: SEND is the desktop's volume curve, so `40` sends 2.5 %
and `80` 25 %, and the FX page shows the share. Its first click up from `00` goes straight to `80`. A new TIME glides,
as a tape delay's would (about 60 ms, never faster than a quarter of the playing speed): the echoes bend in pitch
instead of chirping. The Pocket's TIME spreads 20–500 ms over the whole knob (the desktop's runs on to 1000 ms).

Notes played on the keys go through the effects and the mixer strip of the track the screen is about (on SONG, the one
under the cursor; on FX and MIXER, the one chosen there). On a muted track they are still heard, without its effects.

A track goes through its filter, then its drive, then its mixer strip; the send to the delay is taken after the
strip (post-fader). The delay's echoes join the master. The maximum delay time is 500 ms.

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
| THEME | DEFAULT, HIGH CONTRAST, AMBER, MOSS, PAPER |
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
- Songs saved before the MATRIX (song file version 1) still open. An instrument's LFO target and depth, and its old
  MOD routes from ENV 2 or LFO 2, become cells of its matrix that sound the same (a pitch route keeps its semitones;
  LFO 2's old depth scales its cells). A route to LFO 1's rate has no cell and is dropped. A song saved now is
  version 2, which older firmware does not open.

## 7. Themes and the screen

The screen is 240 × 240, in Torrent, GlyphBox's pixel font. The header and the short hints at the foot of some pages
use it at 1×; the screens' own text uses it at 2×, and every line, frame and picture drawn with it sits on that
2-pixel grid. The cursor is a block one font pixel around the characters. PROJECT's THEME chooses the colours.

## 8. Limits

- A song can ask for more sound than the FM-1 can make (many tracks with long releases, SUB, DETUNE, FOLD and a full
  MATRIX). It then shortens the notes that are fading out, for 10 seconds at a time, rather than stutter; notes
  still held are left alone. If releases sound clipped, use fewer of those or shorter releases.
- 8 tracks, 64 song rows, 128 phrases of 16 steps, 32 instruments, 4 song slots.
- Pulse, wave, noise, supersaw, FM, phase distortion and struck instruments.
- TIDAL's INDEX and FEEDBACK, and BREAK's AMOUNT, do less on high notes, where their overtones would not fit: it stays clean instead.
- Each song cell holds a phrase.
- Each track has one send to the shared delay.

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
package. See the [repository README](../README.md#install) for the firmware download.

## 11. Licence

GlyphBox's code is MIT. The FM-1 firmware is built on fm1-base and felucca-bsp (MPL-2.0) and is distributed under
GPL-3.0-only as a whole, so it may use GPL-3.0-only code from the other FM-1 firmwares; each such file is listed in
[THIRD_PARTY.md](../THIRD_PARTY.md). The Torrent font is CC0.
