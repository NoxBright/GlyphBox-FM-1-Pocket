/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the screens and their controls (pk_ui.h). */
#include "pk_ui.h"

/* ------------------------------------------------------------------ colours --- */

static uint16_t rgb565(uint32_t argb, int swap)
{
    const uint32_t r = (argb >> 16) & 0xFFu, g = (argb >> 8) & 0xFFu, b = argb & 0xFFu;
    const uint16_t c = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    return swap ? (uint16_t)((c >> 8) | (c << 8)) : c;
}

void pk_ui_init(PkUi *ui, const uint8_t (*font)[7], int swap)
{
    /* GlyphBox's default theme (ui/src/palette.cpp) */
    static const uint32_t argb[PK_C_COUNT] = {
        0xFF0E1619, /* Panel */  0xFF1F2B31, /* Grid */   0xFF26353B, /* Empty */  0xFF557178, /* Label */
        0xFF9DBDB5, /* Text */   0xFFEEF6F1, /* Value */  0xFF8EE3D8, /* Name */   0xFF4FD1C5, /* Title */
        0xFF4FD1C5, /* Cursor */ 0xFF0B1214, /* CursorText */ 0xFFF6C177, /* Accent2 */ 0xFF7EE787, /* Play */
        0xFFFF6B6B, /* Warn */
    };
    pk_zero(ui, sizeof *ui);
    ui->font = font;
    for (int i = 0; i < PK_C_COUNT; i++)
        ui->colour[i] = rgb565(argb[i], swap);
    ui->octave = 3;                      /* key 0 is F-3 */
    ui->last_note = 48;                  /* C-4 */
    ui->last_volume = 0xC0;
    ui->sounding_key = -1;
}

/* ------------------------------------------------------------------ drawing --- */

typedef struct {
    uint16_t *px;
    int h;
    const PkUi *ui;
} Canvas;

static void fill_rect(const Canvas *c, int x, int y, int w, int h, uint16_t colour)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < c->h; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < PK_UI_W; i++)
            c->px[j * PK_UI_W + i] = colour;
}

/* Torrent at `scale`, top-left (x, y); returns the x after it. */
static int text(const Canvas *c, int x, int y, const char *s, int scale, int role)
{
    const uint16_t colour = c->ui->colour[role];
    for (; *s; s++, x += 6 * scale) {
        const unsigned ch = (unsigned char)*s;
        if (ch < 0x20u || ch > 0x7Eu || !c->ui->font)
            continue;
        const uint8_t *g = c->ui->font[ch - 0x20u];
        for (int row = 0; row < 7; row++)
            for (int bit = 0; bit < 6; bit++)
                if (g[row] & (0x80u >> bit))
                    fill_rect(c, x + bit * scale, y + row * scale, scale, scale, colour);
    }
    return x;
}

/* A field under the cursor: a solid block, the text in the cursor's colour. */
static void cursor_text(const Canvas *c, int x, int y, const char *s, int scale)
{
    int n = 0;
    while (s[n])
        n++;
    fill_rect(c, x - 1, 0, n * 6 * scale + 2, c->h, c->ui->colour[PK_C_CURSOR]);
    text(c, x, y, s, scale, PK_C_CURSOR_TEXT);
}

/* The play mark: a small triangle pointing right, h pixels high. */
static void play_mark(const Canvas *c, int x, int y, int h, int role)
{
    for (int j = 0; j < h; j++) {
        const int w = j < h / 2 ? j + 1 : h - j;
        fill_rect(c, x, y + j, w, 1, c->ui->colour[role]);
    }
}

static void hex2(char *out, unsigned v)
{
    out[0] = "0123456789ABCDEF"[(v >> 4) & 15u];
    out[1] = "0123456789ABCDEF"[v & 15u];
    out[2] = 0;
}

static void note_text(char *out, uint8_t note)
{
    static const char names[12][3] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
    if (note == PK_NOTE_EMPTY) {
        out[0] = out[1] = out[2] = '-';
    } else if (note == PK_NOTE_OFF) {
        out[0] = 'O'; out[1] = 'F'; out[2] = 'F';
    } else if (note >= PK_NOTES) {
        out[0] = out[1] = out[2] = '?';
    } else {
        out[0] = names[note % 12][0];
        out[1] = names[note % 12][1];
        out[2] = (char)('0' + note / 12);
    }
    out[3] = 0;
}

static void dec3(char *out, unsigned v)
{
    out[0] = v >= 100 ? (char)('0' + v / 100) : ' ';
    out[1] = v >= 10 ? (char)('0' + v / 10 % 10) : ' ';
    out[2] = (char)('0' + v % 10);
    out[3] = 0;
}

static void copy_name(char *out, const char *name, int n)
{
    int i = 0;
    for (; i < n && name[i]; i++)
        out[i] = name[i];
    out[i] = 0;
}

static const char *type_name(uint8_t type)
{
    switch (type) {
    case PK_PULSE: return "PULSE";
    case PK_WAVE: return "WAVE";
    case PK_NOISE: return "NOISE";
    default: return "NONE";
    }
}

static const char *const SHAPE_NAMES[PK_WAVE_SHAPES] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "PULSE25", "PULSE12",
                                                        "ORGAN", "HOLLOW"};
static const char *const MODE_NAMES[PK_NOISE_MODES] = {"LONG", "SHORT", "WHITE", "PINK", "BROWN", "METAL", "CRACKLE"};

/* ---- where the sequencer is (for the play marks) ---- */

static int track_playing(const PkSeq *seq, int t)
{
    return seq && pk_seq_playing(seq) && seq->tracks[t].active && seq->tracks[t].started;
}

/* Is song row `row`, track `t` the one playing? */
static int song_cell_playing(const PkSeq *seq, int row, int t)
{
    return track_playing(seq, t) && seq->mode == PK_PLAY_SONG && seq->tracks[t].row == row;
}

/* The chain step of chain `chain` some track plays now, or -1. */
static int chain_step_playing(const PkSeq *seq, const PkSong *s, int chain)
{
    for (int t = 0; t < PK_TRACKS; t++) {
        if (!track_playing(seq, t))
            continue;
        const PkTrack *tr = &seq->tracks[t];
        const int here = seq->mode == PK_PLAY_SONG ? s->rows[tr->row][t] : tr->preview_chain;
        if (here == chain)
            return tr->chain_step;
    }
    return -1;
}

static int phrase_step_playing(const PkSeq *seq, int phrase, int step)
{
    for (int t = 0; t < PK_TRACKS; t++)
        if (track_playing(seq, t) && seq->tracks[t].phrase == phrase && seq->tracks[t].phrase_step == step)
            return 1;
    return 0;
}

/* ---- instrument fields ---- */

enum { F_TYPE, F_VOLUME, F_DUTY, F_SWEEP, F_SHAPE, F_MODE, F_FINE, F_CRUSH, F_ATTACK, F_DECAY, F_SUSTAIN, F_RELEASE,
       F_REPEAT, F_COUNT };
static const char *const FIELD_LABELS[F_COUNT] = {"TYPE", "VOLUME", "DUTY", "SWEEP", "SHAPE", "MODE", "FINE", "CRUSH",
                                                  "ATTACK", "DECAY", "SUSTAIN", "RELEASE", "REPEAT"};

static int inst_fields(uint8_t type, uint8_t *out)
{
    int n = 0;
    out[n++] = F_TYPE;
    if (type == PK_NONE)
        return n;
    out[n++] = F_VOLUME;
    if (type == PK_PULSE) {
        out[n++] = F_DUTY;
        out[n++] = F_SWEEP;
    } else if (type == PK_WAVE) {
        out[n++] = F_SHAPE;
    } else {
        out[n++] = F_MODE;
    }
    out[n++] = F_FINE;
    out[n++] = F_CRUSH;
    out[n++] = F_ATTACK;
    out[n++] = F_DECAY;
    out[n++] = F_SUSTAIN;
    out[n++] = F_RELEASE;
    out[n++] = F_REPEAT;
    return n;
}

static void field_text(const PkInstrument *in, int f, char *out, int *role)
{
    *role = PK_C_VALUE;
    switch (f) {
    case F_TYPE: copy_name(out, type_name(in->type), 8); *role = PK_C_NAME; break;
    case F_VOLUME: hex2(out, in->volume); break;
    case F_DUTY: hex2(out, in->shape); break;
    case F_SWEEP: hex2(out, (uint8_t)in->sweep); if (!in->sweep) *role = PK_C_EMPTY; break;
    case F_SHAPE: copy_name(out, SHAPE_NAMES[in->shape % PK_WAVE_SHAPES], 8); *role = PK_C_NAME; break;
    case F_MODE: copy_name(out, MODE_NAMES[in->shape % PK_NOISE_MODES], 8); *role = PK_C_NAME; break;
    case F_FINE: hex2(out, (uint8_t)in->fine); if (!in->fine) *role = PK_C_EMPTY; break;
    case F_CRUSH: out[0] = "0123456789ABCDEF"[in->crush & 15u]; out[1] = 0; if (!in->crush) *role = PK_C_EMPTY; break;
    case F_ATTACK: hex2(out, in->attack); if (!in->attack) *role = PK_C_EMPTY; break;
    case F_DECAY: hex2(out, in->decay); if (!in->decay) *role = PK_C_EMPTY; break;
    case F_SUSTAIN: hex2(out, in->sustain); if (in->sustain == 0xFF) *role = PK_C_EMPTY; break;
    case F_RELEASE: hex2(out, in->release); if (!in->release) *role = PK_C_EMPTY; break;
    case F_REPEAT: copy_name(out, in->repeat ? "ON" : "OFF", 4); *role = in->repeat ? PK_C_NAME : PK_C_EMPTY; break;
    default: out[0] = 0; break;
    }
}

/* ---- the header ---- */

static void draw_header(const Canvas *c, const PkUi *ui, const PkSong *s, const PkSeq *seq)
{
    char t[24];
    int x = 4;
    const int y = 5;
    fill_rect(c, 0, c->h - 1, PK_UI_W, 1, ui->colour[PK_C_GRID]);
    switch (ui->screen) {
    case PK_SCR_SONG:
        x = text(c, x, y, "SONG", 1, PK_C_TITLE);
        break;
    case PK_SCR_CHAIN:
        x = text(c, x, y, "CHAIN ", 1, PK_C_TITLE);
        hex2(t, ui->chain);
        x = text(c, x, y, t, 1, PK_C_VALUE);
        break;
    case PK_SCR_PHRASE:
        x = text(c, x, y, "PHRASE ", 1, PK_C_TITLE);
        hex2(t, ui->phrase);
        x = text(c, x, y, t, 1, PK_C_VALUE);
        break;
    case PK_SCR_INSTRUMENT: {
        const PkInstrument *in = &s->instruments[ui->instrument];
        x = text(c, x, y, "INSTRUMENT ", 1, PK_C_TITLE);
        hex2(t, ui->instrument);
        x = text(c, x, y, t, 1, PK_C_VALUE);
        copy_name(t, in->name, PK_NAME);
        x = text(c, x + 6, y, t, 1, PK_C_NAME);
        break;
    }
    default:
        x = text(c, x, y, "PROJECT", 1, PK_C_TITLE);
        break;
    }
    if (ui->message_frames) {
        text(c, x + 12, y, ui->message, 1, PK_C_ACCENT2);
        return;
    }
    /* the right: the track (chain, phrase), the octave, the tempo, and the play mark */
    int rx = PK_UI_W - 4 - 3 * 6;
    dec3(t, s->tempo);
    text(c, rx, y, t, 1, PK_C_VALUE);
    rx -= 6 * 6;
    t[0] = 'O';
    t[1] = 'C';
    t[2] = 'T';
    t[3] = (char)('0' + (ui->octave % 10));
    t[4] = 0;
    text(c, rx, y, t, 1, PK_C_LABEL);
    if (ui->screen == PK_SCR_CHAIN || ui->screen == PK_SCR_PHRASE) {
        rx -= 4 * 6;
        t[0] = 'T';
        t[1] = (char)('1' + ui->track);
        t[2] = 0;
        text(c, rx, y, t, 1, PK_C_LABEL);
    }
    if (seq && pk_seq_playing(seq))
        play_mark(c, rx - 12, y, 7, PK_C_PLAY);
}

/* ---- the screens' lines ---- */

static void draw_song_line(const Canvas *c, const PkUi *ui, const PkSong *s, const PkSeq *seq, int i)
{
    const int row = ui->song_top + i;
    char t[4];
    if (row >= PK_ROWS)
        return;
    int any = 0;
    for (int k = 0; k < PK_TRACKS; k++)
        any |= song_cell_playing(seq, row, k);
    hex2(t, (unsigned)row);
    text(c, 2, 4, t, 1, any ? PK_C_PLAY : row == ui->song_row ? PK_C_TEXT : row % 4 == 0 ? PK_C_LABEL : PK_C_EMPTY);
    for (int k = 0; k < PK_TRACKS; k++) {
        const int x = 18 + k * 28;
        const uint8_t id = s->rows[row][k];
        if (id < PK_CHAINS)
            hex2(t, id);
        else
            t[0] = t[1] = '-', t[2] = 0;
        if (row == ui->song_row && k == ui->song_track)
            cursor_text(c, x, 0, t, 2);
        else
            text(c, x, 0, t, 2, song_cell_playing(seq, row, k) ? PK_C_PLAY : id < PK_CHAINS ? PK_C_VALUE : PK_C_EMPTY);
    }
}

static void draw_chain_line(const Canvas *c, const PkUi *ui, const PkSong *s, const PkSeq *seq, int step)
{
    const PkChainStep *cs = &s->chains[ui->chain].steps[step];
    const int playing = chain_step_playing(seq, s, ui->chain) == step;
    char t[4];
    t[0] = "0123456789ABCDEF"[step];
    t[1] = 0;
    text(c, 0, 0, t, 2, playing ? PK_C_PLAY : step % 4 == 0 ? PK_C_TEXT : PK_C_LABEL);
    if (playing)
        play_mark(c, 14, 3, 8, PK_C_PLAY);
    if (cs->phrase < PK_PHRASES)
        hex2(t, cs->phrase);
    else
        t[0] = t[1] = '-', t[2] = 0;
    if (ui->chain_row == step && ui->chain_col == 0)
        cursor_text(c, 24, 0, t, 2);
    else
        text(c, 24, 0, t, 2, cs->phrase < PK_PHRASES ? PK_C_VALUE : PK_C_EMPTY);
    hex2(t, (uint8_t)cs->transpose);
    if (ui->chain_row == step && ui->chain_col == 1)
        cursor_text(c, 60, 0, t, 2);
    else
        text(c, 60, 0, t, 2, cs->transpose ? PK_C_VALUE : PK_C_EMPTY);
    /* the right: what the columns are */
    if (step == 0) {
        text(c, 108, 4, "PHR TSP", 1, PK_C_LABEL);
    }
}

static void draw_phrase_line(const Canvas *c, const PkUi *ui, const PkSong *s, const PkSeq *seq, int step)
{
    const PkStep *ps = &s->phrases[ui->phrase].steps[step];
    const int playing = phrase_step_playing(seq, ui->phrase, step);
    char t[12];
    t[0] = "0123456789ABCDEF"[step];
    t[1] = 0;
    text(c, 0, 0, t, 2, playing ? PK_C_PLAY : step % 4 == 0 ? PK_C_TEXT : PK_C_LABEL);
    if (playing)
        play_mark(c, 14, 3, 8, PK_C_PLAY);
    note_text(t, ps->note);
    if (ui->phrase_row == step && ui->phrase_col == 0)
        cursor_text(c, 24, 0, t, 2);
    else
        text(c, 24, 0, t, 2, ps->note == PK_NOTE_EMPTY ? PK_C_EMPTY : ps->note == PK_NOTE_OFF ? PK_C_NAME : PK_C_VALUE);
    if (ps->instrument < PK_INSTRUMENTS)
        hex2(t, ps->instrument);
    else
        t[0] = t[1] = '-', t[2] = 0;
    if (ui->phrase_row == step && ui->phrase_col == 1)
        cursor_text(c, 72, 0, t, 2);
    else
        text(c, 72, 0, t, 2, ps->instrument < PK_INSTRUMENTS ? PK_C_VALUE : PK_C_EMPTY);
    if (ps->flags & PK_HAS_VOLUME)
        hex2(t, ps->volume);
    else
        t[0] = t[1] = '-', t[2] = 0;
    if (ui->phrase_row == step && ui->phrase_col == 2)
        cursor_text(c, 108, 0, t, 2);
    else
        text(c, 108, 0, t, 2, (ps->flags & PK_HAS_VOLUME) ? PK_C_VALUE : PK_C_EMPTY);
    /* the right: the cursor step's instrument */
    const PkStep *cur = &s->phrases[ui->phrase].steps[ui->phrase_row];
    const uint8_t id = cur->instrument < PK_INSTRUMENTS ? cur->instrument : ui->last_instrument;
    const PkInstrument *in = &s->instruments[id];
    if (step == 0) {
        text(c, 150, 4, "NOT IN VL", 1, PK_C_LABEL);
    } else if (step == 2) {
        text(c, 150, 4, "INS", 1, PK_C_LABEL);
        hex2(t, id);
        text(c, 174, 4, t, 1, cur->instrument < PK_INSTRUMENTS ? PK_C_VALUE : PK_C_EMPTY);
    } else if (step == 3) {
        copy_name(t, in->name, PK_NAME);
        text(c, 150, 4, t, 1, PK_C_NAME);
    } else if (step == 4) {
        text(c, 150, 4, type_name(in->type), 1, PK_C_TEXT);
    }
}

static void draw_instrument_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkInstrument *in = &s->instruments[ui->instrument];
    uint8_t fields[F_COUNT];
    const int n = inst_fields(in->type, fields);
    if (i >= n)
        return;
    char t[12];
    int role;
    text(c, 0, 0, FIELD_LABELS[fields[i]], 2, i == ui->inst_row ? PK_C_TEXT : PK_C_LABEL);
    field_text(in, fields[i], t, &role);
    if (i == ui->inst_row)
        cursor_text(c, 108, 0, t, 2);
    else
        text(c, 108, 0, t, 2, role);
}

static void draw_project_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    static const char *const legend[] = {
        "SELECT KNOB UP/DOWN  ALGO KNOB COLUMN",
        "PRESET KNOB VALUE    K1 KNOB BIG STEP",
        "SEL  GO INTO         HOME  GO BACK",
        "PLAY PLAY / STOP     GLO   PROJECT",
        "REC  CLEAR           EDIT  NOTE OFF",
        "ARP  COPY ROW        SEQ   PASTE ROW",
        "OCT- OCT+  KEYBOARD OCTAVE",
        "KEYS ON PHRASE: WRITE THE NOTE",
    };
    char t[8];
    if (i == 0 || i == 1) {
        text(c, 0, 0, i == 0 ? "TEMPO" : "TRANSPOSE", 2, i == ui->project_row ? PK_C_TEXT : PK_C_LABEL);
        if (i == 0)
            dec3(t, s->tempo);
        else
            hex2(t, (uint8_t)s->transpose);
        if (i == ui->project_row)
            cursor_text(c, 132, 0, t, 2);
        else
            text(c, 132, 0, t, 2, PK_C_VALUE);
    } else if (i >= 4 && i - 4 < (int)(sizeof legend / sizeof legend[0])) {
        text(c, 4, 4, legend[i - 4], 1, PK_C_LABEL);
    }
}

void pk_ui_draw_line(const PkUi *ui, const PkSong *song, const PkSeq *seq, int line, uint16_t *buf)
{
    const Canvas c = {buf, pk_ui_line_h(line), ui};
    fill_rect(&c, 0, 0, PK_UI_W, c.h, ui->colour[PK_C_PANEL]);
    if (line == 0) {
        draw_header(&c, ui, song, seq);
        return;
    }
    const int i = line - 1;
    switch (ui->screen) {
    case PK_SCR_SONG: draw_song_line(&c, ui, song, seq, i); break;
    case PK_SCR_CHAIN: draw_chain_line(&c, ui, song, seq, i); break;
    case PK_SCR_PHRASE: draw_phrase_line(&c, ui, song, seq, i); break;
    case PK_SCR_INSTRUMENT: draw_instrument_line(&c, ui, song, i); break;
    default: draw_project_line(&c, ui, song, i); break;
    }
}

/* ------------------------------------------------------------------ input --- */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void say(PkUi *ui, const char *m)
{
    copy_name(ui->message, m, 20);
    ui->message_frames = 90;              /* 1.5 s at 60 frames a second */
}

void pk_ui_tick(PkUi *ui)
{
    if (ui->message_frames)
        ui->message_frames--;
}

static int chain_empty(const PkSong *s, int c)
{
    for (int i = 0; i < PK_STEPS; i++)
        if (s->chains[c].steps[i].phrase != PK_EMPTY)
            return 0;
    return 1;
}

static int phrase_empty(const PkSong *s, int p)
{
    for (int i = 0; i < PK_STEPS; i++) {
        const PkStep *st = &s->phrases[p].steps[i];
        if (st->note != PK_NOTE_EMPTY || st->instrument != PK_EMPTY || st->flags)
            return 0;
    }
    return 1;
}

/* The first chain nothing uses and nothing is in, or -1. */
static int new_chain(const PkSong *s)
{
    for (int c = 0; c < PK_CHAINS; c++) {
        int used = !chain_empty(s, c);
        for (int r = 0; r < PK_ROWS && !used; r++)
            for (int t = 0; t < PK_TRACKS && !used; t++)
                used = s->rows[r][t] == c;
        if (!used)
            return c;
    }
    return -1;
}

static int new_phrase(const PkSong *s)
{
    for (int p = 0; p < PK_PHRASES; p++) {
        int used = !phrase_empty(s, p);
        for (int c = 0; c < PK_CHAINS && !used; c++)
            for (int i = 0; i < PK_STEPS && !used; i++)
                used = s->chains[c].steps[i].phrase == p;
        if (!used)
            return p;
    }
    return -1;
}

/* An id field turned by d: empty takes the last one used, else it moves, kept in 0..max-1. */
static uint8_t turn_id(uint8_t v, int d, uint8_t last, int max)
{
    if (v >= max)
        return last < max ? last : 0;
    return (uint8_t)clampi(v + d, 0, max - 1);
}

static void move_cursor(PkUi *ui, const PkSong *s, int rows, int cols)
{
    switch (ui->screen) {
    case PK_SCR_SONG:
        ui->song_row = (uint8_t)clampi(ui->song_row + rows, 0, PK_ROWS - 1);
        ui->song_track = (uint8_t)clampi(ui->song_track + cols, 0, PK_TRACKS - 1);
        if (ui->song_row < ui->song_top)
            ui->song_top = ui->song_row;
        if (ui->song_row > ui->song_top + 15)
            ui->song_top = (uint8_t)(ui->song_row - 15);
        break;
    case PK_SCR_CHAIN:
        ui->chain_row = (uint8_t)clampi(ui->chain_row + rows, 0, PK_STEPS - 1);
        ui->chain_col = (uint8_t)clampi(ui->chain_col + cols, 0, 1);
        break;
    case PK_SCR_PHRASE:
        ui->phrase_row = (uint8_t)clampi(ui->phrase_row + rows, 0, PK_STEPS - 1);
        ui->phrase_col = (uint8_t)clampi(ui->phrase_col + cols, 0, 2);
        break;
    case PK_SCR_INSTRUMENT: {
        uint8_t f[F_COUNT];
        const int n = inst_fields(s->instruments[ui->instrument].type, f);
        ui->inst_row = (uint8_t)clampi(ui->inst_row + rows, 0, n - 1);
        break;
    }
    default:
        ui->project_row = (uint8_t)clampi(ui->project_row + rows, 0, 1);
        break;
    }
}

/* The field under the cursor changes by d (fine) or big (a big step). Returns 1 if the song changed. */
static int change(PkUi *ui, PkSong *s, int d, int big)
{
    switch (ui->screen) {
    case PK_SCR_SONG: {
        uint8_t *cell = &s->rows[ui->song_row][ui->song_track];
        *cell = turn_id(*cell, big ? d * 16 : d, ui->last_chain, PK_CHAINS);
        ui->last_chain = *cell;
        return 1;
    }
    case PK_SCR_CHAIN: {
        PkChainStep *cs = &s->chains[ui->chain].steps[ui->chain_row];
        if (ui->chain_col == 0) {
            cs->phrase = turn_id(cs->phrase, big ? d * 16 : d, ui->last_phrase, PK_PHRASES);
            ui->last_phrase = cs->phrase;
        } else {
            cs->transpose = (int8_t)clampi(cs->transpose + (big ? d * 12 : d), -128, 127);
        }
        return 1;
    }
    case PK_SCR_PHRASE: {
        PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
        if (ui->phrase_col == 0) {
            st->note = st->note < PK_NOTES ? (uint8_t)clampi(st->note + (big ? d * 12 : d), 0, PK_NOTES - 1)
                                           : ui->last_note;
            ui->last_note = st->note;
        } else if (ui->phrase_col == 1) {
            st->instrument = turn_id(st->instrument, big ? d * 16 : d, ui->last_instrument, PK_INSTRUMENTS);
            ui->last_instrument = st->instrument;
        } else {
            st->volume = (st->flags & PK_HAS_VOLUME) ? (uint8_t)clampi(st->volume + (big ? d * 16 : d), 0, 255)
                                                     : ui->last_volume;
            st->flags |= PK_HAS_VOLUME;
            ui->last_volume = st->volume;
        }
        return 1;
    }
    case PK_SCR_INSTRUMENT: {
        PkInstrument *in = &s->instruments[ui->instrument];
        uint8_t f[F_COUNT];
        inst_fields(in->type, f);
        const int b = big ? d * 16 : d;
        switch (f[ui->inst_row]) {
        case F_TYPE: {
            const uint8_t type = (uint8_t)clampi(in->type + d, PK_NONE, PK_NOISE);
            if (type != in->type) {
                char name[PK_NAME];
                for (int i = 0; i < PK_NAME; i++)
                    name[i] = in->name[i];
                *in = pk_instrument(type, 0);   /* each type from its defaults; the name stays */
                for (int i = 0; i < PK_NAME; i++)
                    in->name[i] = name[i];
            }
            break;
        }
        case F_VOLUME: in->volume = (uint8_t)clampi(in->volume + b, 0, 255); break;
        case F_DUTY: in->shape = (uint8_t)clampi(in->shape + b, 1, 255); break;
        case F_SWEEP: in->sweep = (int8_t)clampi(in->sweep + b, -128, 127); break;
        case F_SHAPE: in->shape = (uint8_t)clampi(in->shape + d, 0, PK_WAVE_SHAPES - 1); break;
        case F_MODE: in->shape = (uint8_t)clampi(in->shape + d, 0, PK_NOISE_MODES - 1); break;
        case F_FINE: in->fine = (int8_t)clampi(in->fine + b, -128, 127); break;
        case F_CRUSH: in->crush = (uint8_t)clampi(in->crush + d, 0, 15); break;
        case F_ATTACK: in->attack = (uint8_t)clampi(in->attack + b, 0, 255); break;
        case F_DECAY: in->decay = (uint8_t)clampi(in->decay + b, 0, 255); break;
        case F_SUSTAIN: in->sustain = (uint8_t)clampi(in->sustain + b, 0, 255); break;
        case F_RELEASE: in->release = (uint8_t)clampi(in->release + b, 0, 255); break;
        case F_REPEAT: in->repeat = (uint8_t)(d > 0); break;
        default: break;
        }
        uint8_t g[F_COUNT];
        ui->inst_row = (uint8_t)clampi(ui->inst_row, 0, inst_fields(in->type, g) - 1);
        return 1;
    }
    default:
        if (ui->project_row == 0)
            s->tempo = (uint16_t)clampi(s->tempo + (big ? d * 10 : d), PK_MIN_TEMPO, PK_MAX_TEMPO);
        else
            s->transpose = (int8_t)clampi(s->transpose + (big ? d * 12 : d), -128, 127);
        return 1;
    }
}

/* REC: the field under the cursor emptied. */
static int clear(PkUi *ui, PkSong *s)
{
    switch (ui->screen) {
    case PK_SCR_SONG: s->rows[ui->song_row][ui->song_track] = PK_EMPTY; return 1;
    case PK_SCR_CHAIN: {
        PkChainStep *cs = &s->chains[ui->chain].steps[ui->chain_row];
        if (ui->chain_col == 0)
            cs->phrase = PK_EMPTY;
        cs->transpose = 0;
        return 1;
    }
    case PK_SCR_PHRASE: {
        PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
        if (ui->phrase_col == 0)
            st->note = PK_NOTE_EMPTY;
        else if (ui->phrase_col == 1)
            st->instrument = PK_EMPTY;
        else
            st->flags &= (uint8_t)~PK_HAS_VOLUME, st->volume = 0;
        return 1;
    }
    default: return 0;
    }
}

/* SEL: into what is under the cursor. */
static void enter(PkUi *ui, PkSong *s, int *edited)
{
    if (ui->screen == PK_SCR_SONG) {
        uint8_t *cell = &s->rows[ui->song_row][ui->song_track];
        if (*cell >= PK_CHAINS) {
            const int c = new_chain(s);
            if (c < 0) {
                say(ui, "NO FREE CHAIN");
                return;
            }
            *cell = (uint8_t)c;
            *edited = 1;
        }
        ui->chain = *cell;
        ui->last_chain = *cell;
        ui->track = ui->song_track;
        ui->chain_row = 0;
        ui->screen = PK_SCR_CHAIN;
    } else if (ui->screen == PK_SCR_CHAIN) {
        PkChainStep *cs = &s->chains[ui->chain].steps[ui->chain_row];
        if (cs->phrase >= PK_PHRASES) {
            const int p = new_phrase(s);
            if (p < 0) {
                say(ui, "NO FREE PHRASE");
                return;
            }
            cs->phrase = (uint8_t)p;
            *edited = 1;
        }
        ui->phrase = cs->phrase;
        ui->last_phrase = cs->phrase;
        ui->phrase_row = 0;
        ui->screen = PK_SCR_PHRASE;
    } else if (ui->screen == PK_SCR_PHRASE) {
        const PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
        ui->instrument = st->instrument < PK_INSTRUMENTS ? st->instrument : ui->last_instrument;
        ui->inst_row = 0;
        ui->screen = PK_SCR_INSTRUMENT;
    }
}

static void back(PkUi *ui)
{
    switch (ui->screen) {
    case PK_SCR_INSTRUMENT: ui->screen = PK_SCR_PHRASE; break;
    case PK_SCR_PHRASE: ui->screen = PK_SCR_CHAIN; break;
    default: ui->screen = PK_SCR_SONG; break;
    }
}

static void copy_row(PkUi *ui, const PkSong *s)
{
    ui->clip_kind = (uint8_t)(ui->screen + 1);
    if (ui->screen == PK_SCR_SONG)
        ui->clip_cell = s->rows[ui->song_row][ui->song_track];
    else if (ui->screen == PK_SCR_CHAIN)
        ui->clip_chain = s->chains[ui->chain].steps[ui->chain_row];
    else if (ui->screen == PK_SCR_PHRASE)
        ui->clip_step = s->phrases[ui->phrase].steps[ui->phrase_row];
    else
        ui->clip_kind = 0;
    say(ui, ui->clip_kind ? "COPIED" : "NOTHING TO COPY");
}

static int paste_row(PkUi *ui, PkSong *s)
{
    if (ui->clip_kind != ui->screen + 1) {
        say(ui, "NOTHING TO PASTE");
        return 0;
    }
    if (ui->screen == PK_SCR_SONG)
        s->rows[ui->song_row][ui->song_track] = ui->clip_cell;
    else if (ui->screen == PK_SCR_CHAIN)
        s->chains[ui->chain].steps[ui->chain_row] = ui->clip_chain;
    else
        s->phrases[ui->phrase].steps[ui->phrase_row] = ui->clip_step;
    say(ui, "PASTED");
    return 1;
}

PkUiOut pk_ui_input(PkUi *ui, PkSong *s, const PkSeq *seq, const PkInput *in)
{
    PkUiOut out;
    pk_zero(&out, sizeof out);
    out.note = -1;
    const uint32_t p = in->pressed;
    int edited = 0;

    if (in->enc[PK_E_ROW] || in->enc[PK_E_COL])
        move_cursor(ui, s, in->enc[PK_E_ROW], in->enc[PK_E_COL]);
    if (in->enc[PK_E_VALUE])
        edited |= change(ui, s, in->enc[PK_E_VALUE], 0);
    if (in->enc[PK_E_BIG])
        edited |= change(ui, s, in->enc[PK_E_BIG], 1);

    if (p & (1u << PK_B_SEL))
        enter(ui, s, &edited);
    if (p & (1u << PK_B_HOME))
        back(ui);
    if (p & (1u << PK_B_GLO))
        ui->screen = ui->screen == PK_SCR_PROJECT ? PK_SCR_SONG : PK_SCR_PROJECT;
    if (p & (1u << PK_B_REC))
        edited |= clear(ui, s);
    if ((p & (1u << PK_B_EDIT)) && ui->screen == PK_SCR_PHRASE && ui->phrase_col == 0) {
        s->phrases[ui->phrase].steps[ui->phrase_row].note = PK_NOTE_OFF;
        edited = 1;
    }
    if (p & (1u << PK_B_ARP))
        copy_row(ui, s);
    if (p & (1u << PK_B_SEQ))
        edited |= paste_row(ui, s);
    if (p & (1u << PK_B_OCTDN))
        ui->octave = (int8_t)clampi(ui->octave - 1, 0, 8);
    if (p & (1u << PK_B_OCTUP))
        ui->octave = (int8_t)clampi(ui->octave + 1, 0, 8);

    if (p & (1u << PK_B_PLAY)) {
        if (seq && pk_seq_playing(seq)) {
            out.play = PK_DO_STOP;
        } else if (ui->screen == PK_SCR_CHAIN) {
            out.play = PK_DO_CHAIN;
            out.track = ui->track;
            out.id = ui->chain;
        } else if (ui->screen == PK_SCR_PHRASE || ui->screen == PK_SCR_INSTRUMENT) {
            out.play = PK_DO_PHRASE;
            out.track = ui->track;
            out.id = ui->phrase;
        } else {
            out.play = PK_DO_SONG;
            out.id = ui->song_row;
        }
    }

    if (in->key_down >= 0) {
        const int note = clampi(ui->octave * 12 + 5 + in->key_down, 0, PK_NOTES - 1);
        uint8_t inst = ui->screen == PK_SCR_INSTRUMENT ? ui->instrument : ui->last_instrument;
        if (ui->screen == PK_SCR_PHRASE) {
            PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
            st->note = (uint8_t)note;
            if (st->instrument >= PK_INSTRUMENTS)
                st->instrument = ui->last_instrument;
            inst = st->instrument;
            ui->phrase_row = (uint8_t)((ui->phrase_row + 1) % PK_STEPS);
            edited = 1;
        }
        ui->last_note = (uint8_t)note;
        out.note = (int16_t)note;
        out.instrument = inst;
        ui->sounding_key = in->key_down;
    }
    if (in->key_up >= 0 && in->key_up == ui->sounding_key && in->key_down < 0) {
        out.release = 1;
        ui->sounding_key = -1;
    }
    out.edited = (uint8_t)edited;
    return out;
}
