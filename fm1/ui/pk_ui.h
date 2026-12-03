/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the screens, 240 x 240, for the M-VAVE FM-1 (fm1/PLAN.md). Portable C11 like fm1/core: the FM-1
 * app draws them line by line; the desktop draws them whole for golden images (tests/fm1).
 *
 * Four tabs, SONG -> PHRASE -> INSTRUMENT -> DETAIL, and pages: FX, ENV, LFO, EDIT, PROJECT, HELP, MIXER, and
 * INSTRUMENT's EDIT and DETAIL's MATRIX. A header line
 * (16 px, Torrent 1x: the tabs, the tempo), then 16 lines (14 px, Torrent 2x: 20 characters). GlyphBox's colours,
 * themes and conventions: --- and -- for empty, OFF, hex ids, the playing step green with a play mark, the cursor a
 * solid block.
 *
 * Controls (the FM-1's printed names):
 *   SELECT knob  the tabs: SONG, PHRASE, INSTRUMENT, DETAIL (from a page: back to the tabs); from SONG to PHRASE it
 *                opens the phrase under the song's cursor
 *   PRESET knob  the cursor up / down        ALGO knob  the cursor between columns
 *   K1..K4       depend on the screen:
 *                  SONG        K1 the cell's phrase, K2 by 16
 *                  PHRASE      the cursor is a whole step: ALGO the note, K1 the instrument, K2 the volume,
 *                              K3 the command, K4 its value (K1, K2 below 00: empty)
 *                  INSTRUMENT  K1 the field under the cursor; on the envelope: K1 attack, K2 decay, K3 sustain,
 *                              K4 release
 *                  pages       K1 the field under the cursor (MIXER: K1 volume, K2 pan, K3 mute, K4 master)
 *   FX page      a track's filter (mode, cutoff, resonance), drive (amount, tone) and delay send; below them the
 *                delay every send goes to (time, feedback, tone, return). Here SELECT chooses the track, PRESET
 *                the field, K1 changes it; ALGO right opens the field's effect in detail (a picture of it, K1-K4
 *                its four settings, a click a step), ALGO left goes back
 *   LFO page     an instrument's LFO 1: target and depth (its column of the matrix: pitch, cutoff, resonance,
 *                volume, pan, the engine's own), shape, rate (free, or a note value with SYNC)
 *   DETAIL       the instrument's engine in detail (PULSE: SWEEP), then ENV 2 (A D S R) and LFO 2 (shape, rate,
 *                sync); PRESET the row, K1-K4 its values
 *   SEL          open what is under the cursor: a song cell's phrase (an empty cell gets a new one), a phrase
 *                step's instrument; on PROJECT and EDIT, do the row's action
 *   HOME         SONG                          GLO   PROJECT (name, tempo, theme, save, load)
 *   FX ENV LFO EDIT  their pages               SEQ  MIXER   (pressed again: back to the tab)
 *   EDIT on INSTRUMENT   its EDIT page (PK_PG_SYNTH; EDIT again: back), what every engine shares: rows FLT
 *                (filter mode, cutoff, resonance, key tracking), PITCH (the pitch envelope's amount and time,
 *                glide, pan); PRESET the row, K1-K4 its four values
 *   EDIT on DETAIL       the MATRIX (PK_PG_MATRIX; EDIT again: back): sources across (LFO 1, LFO 2, ENV 2, KEY,
 *                RAND), destinations down (PITCH, CUTOFF, RESO, VOLUME, PAN, the engine's two); ALGO and PRESET
 *                the cell, K1 its amount (-7F..7F; from none the first click is 40), REC clears it
 *   ARP          HELP, at the part about the screen it is pressed on (again: back to that screen, as it was)
 *   SAVE         quick save to the song's slot PLAY  play this song row / phrase, or stop
 *   REC          clear the field (an empty note: OFF)
 *   OCT- OCT+    the keyboard's octave
 *   note keys    PHRASE: write the note (and the instrument, on an empty step), then the next row; elsewhere play it
 */
#ifndef GLYPHBOX_POCKET_UI_H
#define GLYPHBOX_POCKET_UI_H

#include "../core/pocket.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PK_UI_W = 240, PK_UI_H = 240, PK_UI_LINES = 17, PK_UI_HEADER_H = 16, PK_UI_LINE_H = 14 };

/* Buttons and knobs, in fm1-base's order (plat.h B_*, EN_*): the app passes its bits straight through. */
enum { PK_B_FX, PK_B_SEL, PK_B_ENV, PK_B_LFO, PK_B_EDIT, PK_B_GLO, PK_B_HOME, PK_B_SAVE, PK_B_ARP, PK_B_SEQ,
       PK_B_PLAY, PK_B_REC, PK_B_OCTDN, PK_B_OCTUP };
enum { PK_E_TAB, PK_E_COL, PK_E_ROW, PK_E_K1, PK_E_K2, PK_E_K3, PK_E_K4, PK_E_COUNT };

/* The tabs, then the pages. */
enum { PK_SCR_SONG, PK_SCR_PHRASE, PK_SCR_INSTRUMENT, PK_SCR_DETAIL, PK_TABS,
       PK_PG_FX = PK_TABS, PK_PG_ENV, PK_PG_LFO, PK_PG_EDIT, PK_PG_PROJECT, PK_PG_HELP, PK_PG_MIXER, PK_PG_SYNTH,
       PK_PG_MATRIX };

/* GlyphBox's colour roles (ui/src/palette.cpp) and its five themes. */
enum { PK_C_PANEL, PK_C_GRID, PK_C_EMPTY, PK_C_LABEL, PK_C_TEXT, PK_C_VALUE, PK_C_NAME, PK_C_TITLE, PK_C_CURSOR,
       PK_C_CURSOR_TEXT, PK_C_ACCENT, PK_C_ACCENT2, PK_C_PLAY, PK_C_WARN, PK_C_COUNT };
enum { PK_THEMES = 5 };
const char *pk_theme_name(int theme);       /* DEFAULT, HIGH CONTRAST, AMBER, MOSS, PAPER */

enum { PK_SLOTS = 4 };                      /* songs kept on the FM-1 */

typedef struct {
    uint32_t pressed;               /* buttons that went down this frame: bit PK_B_* */
    int8_t enc[PK_E_COUNT];         /* detents this frame, + clockwise */
    int8_t key_down;                /* a note key pressed this frame, 0 (F3) .. 26 (G5), or -1 */
    uint32_t keys_up;               /* the note keys released this frame: bit k for key k (all of them, so the one
                                     * sounding is never missed) */
} PkInput;

/* What the app should do after an input: play, stop, sound a note, save, load. */
enum { PK_DO_NONE, PK_DO_STOP, PK_DO_SONG, PK_DO_PHRASE };
typedef struct {
    uint8_t play;                   /* PK_DO_* */
    uint8_t track;                  /* the phrase preview's track */
    uint8_t id;                     /* PK_DO_SONG: the row; PK_DO_PHRASE: the phrase */
    int16_t note;                   /* >= 0: sound this note now ... */
    uint8_t instrument;             /* ... with this instrument */
    uint8_t release;                /* 1: release the sounding audition (the app sends it before a new note) */
    uint8_t edited;                 /* the song changed */
    uint8_t save;                   /* 1 + the slot to save the song to */
    uint8_t load;                   /* 1 + the slot to load from */
    uint8_t clear;                  /* 1: start a new, empty song */
} PkUiOut;

typedef struct {
    uint8_t screen;                 /* a tab or a page */
    uint8_t tab;                    /* the tab a page goes back to */
    uint8_t track;                  /* the track the phrase screen belongs to */
    uint8_t song_row, song_track, song_top;
    uint8_t phrase, phrase_row;
    uint8_t instrument, inst_row, inst_col;
    uint8_t dtl_row;                /* DETAIL's cursor */
    uint8_t mx_row, mx_col;         /* the MATRIX's: a destination, a source */
    uint8_t page_row, page_col;     /* the cursor on a page */
    uint8_t fx_detail;              /* FX: 0 the overview, else the effect shown in detail (FILTER, DRIVE, DELAY) */
    uint8_t help_top;
    uint8_t help_from;              /* the screen HELP was opened on: ARP again goes back to it, as it was */
    uint8_t slot;                   /* the song's slot: SAVE writes it */
    uint8_t slot_used;              /* a bit per slot with a song saved (the app fills these) */
    char slot_name[PK_SLOTS][PK_SONG_NAME + 1];   /* ... and its name */
    char about[40];                 /* a line for PROJECT about this firmware (a test firmware's flash part), or "" */
    int8_t octave;                  /* the keyboard's: key 0 is F of this octave */
    uint8_t last_phrase, last_note, last_instrument, last_volume, last_cmd;
    int8_t sounding_key;            /* the key the audition is sounding, or -1 */
    uint8_t has_clip;
    PkPhrase clip;                  /* EDIT's copy */
    char message[21];               /* shown in the header for a moment */
    uint8_t message_frames;
    uint8_t meter[PK_TRACKS];       /* each track's level for the mixer, 0-255 (the app fills it) */
    const uint8_t (*font)[7];       /* Torrent: 95 glyphs from ' ', 7 rows each, MSB = left pixel */
    const int16_t *tables;          /* the WAVE tables (pk_waves_build), for the waveform */
    uint16_t colour[PK_THEMES][PK_C_COUNT];   /* RGB565, byte-swapped if the screen wants it */
} PkUi;

/* `font`: the Torrent glyphs; `tables`: the WAVE tables; `swap`: 1 to store pixels byte-swapped (the FM-1's panel
 * takes big-endian RGB565). */
void pk_ui_init(PkUi *ui, const uint8_t (*font)[7], const int16_t *tables, int swap);

/* One frame's input against the song (edits it), with the sequencer to know whether it plays. */
PkUiOut pk_ui_input(PkUi *ui, PkSong *song, const PkSeq *seq, const PkInput *in);

/* A message in the header for a moment (the app's: "SAVED"). */
void pk_ui_say(PkUi *ui, const char *message);
/* Ages the header message; call once a frame. */
void pk_ui_tick(PkUi *ui);

/* Line `line` (0 the header, 1..16 the rows) into buf, 240 x pk_ui_line_h(line) pixels. */
static inline int pk_ui_line_y(int line) { return line == 0 ? 0 : PK_UI_HEADER_H + (line - 1) * PK_UI_LINE_H; }
static inline int pk_ui_line_h(int line) { return line == 0 ? PK_UI_HEADER_H : PK_UI_LINE_H; }
void pk_ui_draw_line(const PkUi *ui, const PkSong *song, const PkSeq *seq, int line, uint16_t *buf);

#ifdef __cplusplus
}
#endif

#endif
