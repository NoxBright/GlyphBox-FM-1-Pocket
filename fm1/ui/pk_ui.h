/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the screens, 240 x 240, for the M-VAVE FM-1 (fm1/PLAN.md, P2). Portable C11 like fm1/core: the
 * FM-1 app draws them line by line; the desktop draws them whole for golden images (tests/fm1).
 *
 * Screens: SONG -> CHAIN -> PHRASE -> INSTRUMENT, and PROJECT. A header line (16 px, Torrent 1x), then 16 lines
 * (14 px, Torrent 2x: 20 characters), one per step. GlyphBox's colours and conventions: --- and -- for empty, OFF,
 * hex ids, the playing step green with a play mark, the cursor a solid block.
 *
 * Controls (the FM-1's printed names):
 *   SELECT knob  cursor up / down             ALGO knob  cursor between columns
 *   PRESET knob  value -1 / +1                K1 knob    value in big steps (an octave, 16, 10 BPM)
 *   SEL          into what is under the cursor (an empty cell or step: a new chain or phrase)
 *   HOME         back out a level             GLO        PROJECT
 *   PLAY         play this song row / chain / phrase, or stop
 *   REC          clear the field              EDIT       OFF (a phrase's note)
 *   ARP          copy the row                 SEQ        paste it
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
enum { PK_E_ROW, PK_E_COL, PK_E_VALUE, PK_E_BIG, PK_E_K2, PK_E_K3, PK_E_K4, PK_E_COUNT };

enum { PK_SCR_SONG, PK_SCR_CHAIN, PK_SCR_PHRASE, PK_SCR_INSTRUMENT, PK_SCR_PROJECT };

/* GlyphBox's colour roles (ui/src/palette.cpp, the default theme). */
enum { PK_C_PANEL, PK_C_GRID, PK_C_EMPTY, PK_C_LABEL, PK_C_TEXT, PK_C_VALUE, PK_C_NAME, PK_C_TITLE, PK_C_CURSOR,
       PK_C_CURSOR_TEXT, PK_C_ACCENT2, PK_C_PLAY, PK_C_WARN, PK_C_COUNT };

typedef struct {
    uint32_t pressed;               /* buttons that went down this frame: bit PK_B_* */
    int8_t enc[PK_E_COUNT];         /* detents this frame, + clockwise */
    int8_t key_down;                /* a note key pressed this frame, 0 (F3) .. 26 (G5), or -1 */
    int8_t key_up;                  /* a note key released this frame, or -1 */
} PkInput;

/* What the app should do after an input: play, stop, or sound a note. */
enum { PK_DO_NONE, PK_DO_STOP, PK_DO_SONG, PK_DO_CHAIN, PK_DO_PHRASE };
typedef struct {
    uint8_t play;                   /* PK_DO_* */
    uint8_t track;                  /* the chain or phrase preview's track */
    uint8_t id;                     /* PK_DO_SONG: the row; CHAIN, PHRASE: its id */
    int16_t note;                   /* >= 0: sound this note now ... */
    uint8_t instrument;             /* ... with this instrument */
    uint8_t release;                /* 1: release the sounding audition */
    uint8_t edited;                 /* the song changed */
} PkUiOut;

typedef struct {
    uint8_t screen;
    uint8_t track;                  /* the track the chain and phrase screens belong to */
    uint8_t song_row, song_track, song_top;   /* the song's cursor (row, track) and the first row shown */
    uint8_t chain, chain_row, chain_col;
    uint8_t phrase, phrase_row, phrase_col;
    uint8_t instrument, inst_row;
    uint8_t project_row;
    int8_t octave;                  /* the keyboard's: key 0 is F of this octave */
    uint8_t last_chain, last_phrase, last_note, last_instrument, last_volume;
    int8_t sounding_key;            /* the key the audition is sounding, or -1 */
    uint8_t clip_kind;              /* what was copied: 0 nothing, else the screen it came from */
    PkStep clip_step;
    PkChainStep clip_chain;
    uint8_t clip_cell;
    char message[21];               /* shown in the header for a moment */
    uint8_t message_frames;
    const uint8_t (*font)[7];       /* Torrent: 95 glyphs from ' ', 7 rows each, MSB = left pixel */
    uint16_t colour[PK_C_COUNT];    /* RGB565, byte-swapped if the screen wants it */
} PkUi;

/* `font`: the Torrent glyphs; `swap`: 1 to store pixels byte-swapped (the FM-1's panel takes big-endian RGB565). */
void pk_ui_init(PkUi *ui, const uint8_t (*font)[7], int swap);

/* One frame's input against the song (edits it), with the sequencer to know whether it plays. */
PkUiOut pk_ui_input(PkUi *ui, PkSong *song, const PkSeq *seq, const PkInput *in);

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
