/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the screens and their controls (pk_ui.h). */
#include "pk_ui.h"
#include "../core/pk_math.h"

/* ------------------------------------------------------------------ colours --- */

/* GlyphBox's themes (ui/src/palette.cpp), the roles the Pocket uses. */
static const uint32_t THEMES[PK_THEMES][PK_C_COUNT] = {
    /* DEFAULT */
    {0x0E1619, 0x1F2B31, 0x26353B, 0x557178, 0x9DBDB5, 0xEEF6F1, 0x8EE3D8, 0x4FD1C5, 0x4FD1C5, 0x0B1214, 0x4FD1C5,
     0xF6C177, 0x7EE787, 0xFF6B6B},
    /* HIGH CONTRAST */
    {0x000000, 0x3A3A3A, 0x4A4A4A, 0xB0B0B0, 0xE8E8E8, 0xFFFFFF, 0x7FFFF0, 0xFFE14D, 0xFFE14D, 0x000000, 0x5CE1FF,
     0xFFB347, 0x5CFF7A, 0xFF5050},
    /* AMBER */
    {0x120E08, 0x2B2213, 0x3A2E19, 0x8A6A35, 0xD9A85A, 0xFFE6B3, 0xFFC46B, 0xFFB000, 0xFFB000, 0x120E08, 0xFFB000,
     0xFF7A3D, 0xFFD27A, 0xFF4D3D},
    /* MOSS */
    {0x13220F, 0x223A1E, 0x2E4A27, 0x5E8C47, 0x9BBC0F, 0xE0F8D0, 0xC4E86A, 0x9BBC0F, 0x9BBC0F, 0x0F1A0F, 0x8BAC0F,
     0xE0F8D0, 0xC4E86A, 0xFF5A4D},
    /* PAPER */
    {0xF2ECDF, 0xDDD5C4, 0xCFC5B1, 0x8C8170, 0x3F3A33, 0x101010, 0x1F5F8B, 0xB0412E, 0x1F5F8B, 0xF2ECDF, 0x1F5F8B,
     0xB0412E, 0x2E7D32, 0xC62828},
};

const char *pk_theme_name(int theme)
{
    static const char *const names[PK_THEMES] = {"DEFAULT", "HIGH CONTRAST", "AMBER", "MOSS", "PAPER"};
    return names[(unsigned)theme % PK_THEMES];
}

static uint16_t rgb565(uint32_t rgb, int swap)
{
    const uint32_t r = (rgb >> 16) & 0xFFu, g = (rgb >> 8) & 0xFFu, b = rgb & 0xFFu;
    const uint16_t c = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    return swap ? (uint16_t)((c >> 8) | (c << 8)) : c;
}

void pk_ui_init(PkUi *ui, const uint8_t (*font)[7], const int16_t *tables, int swap)
{
    pk_zero(ui, sizeof *ui);
    ui->font = font;
    ui->tables = tables;
    for (int t = 0; t < PK_THEMES; t++)
        for (int i = 0; i < PK_C_COUNT; i++)
            ui->colour[t][i] = rgb565(THEMES[t][i], swap);
    ui->octave = 3;                      /* key 0 is F-3 */
    ui->last_note = 48;                  /* C-4 */
    ui->last_volume = 0xC0;
    ui->last_cmd = PK_CMD_ARPEGGIO;
    ui->sounding_key = -1;
}

/* ------------------------------------------------------------------ drawing --- */

/* A strip of the screen: rows y0 .. y0 + h - 1, drawn in screen coordinates and clipped to the strip. */
typedef struct {
    uint16_t *px;
    int y0, h;
    const uint16_t *colour;
    const PkUi *ui;
} Canvas;

static void fill_rect(const Canvas *c, int x, int y, int w, int h, int role)
{
    const uint16_t colour = c->colour[role];
    const int top = y < c->y0 ? c->y0 : y, bottom = y + h > c->y0 + c->h ? c->y0 + c->h : y + h;
    const int left = x < 0 ? 0 : x, right = x + w > PK_UI_W ? PK_UI_W : x + w;
    for (int j = top; j < bottom; j++)
        for (int i = left; i < right; i++)
            c->px[(j - c->y0) * PK_UI_W + i] = colour;
}

static int text_len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

/* Torrent at `scale`, top-left (x, y) in screen coordinates; returns the x after it. */
static int text(const Canvas *c, int x, int y, const char *s, int scale, int role)
{
    if (y + 7 * scale <= c->y0 || y >= c->y0 + c->h)
        return x + 6 * scale * text_len(s);
    for (; *s; s++, x += 6 * scale) {
        const unsigned ch = (unsigned char)*s;
        if (ch < 0x20u || ch > 0x7Eu || !c->ui->font)
            continue;
        const uint8_t *g = c->ui->font[ch - 0x20u];
        for (int row = 0; row < 7; row++)
            for (int bit = 0; bit < 6; bit++)
                if (g[row] & (0x80u >> bit))
                    fill_rect(c, x + bit * scale, y + row * scale, scale, scale, role);
    }
    return x;
}

/* A highlight behind text at (x, y): one font pixel (at that scale) around a character's 5 x 5 ink on every side.
 * A cell is 6 x 7, the ink its top-left 5 x 5 after a blank row: so the blank rows above and below and the last
 * character's blank column are the border already, and only the left needs a column more. */
static void highlight(const Canvas *c, int x, int y, int chars, int scale, int role)
{
    fill_rect(c, x - scale, y, (chars * 6 + 1) * scale, 7 * scale, role);
}

/* A field under the cursor: highlighted, the text in the cursor's colour. */
static void cursor_text(const Canvas *c, int x, int y, const char *s, int scale)
{
    highlight(c, x, y, text_len(s), scale, PK_C_CURSOR);
    text(c, x, y, s, scale, PK_C_CURSOR_TEXT);
}

/* The play mark: a small triangle pointing right, h pixels high. */
static void play_mark(const Canvas *c, int x, int y, int h, int role)
{
    for (int j = 0; j < h; j++) {
        const int w = j < h / 2 ? j + 1 : h - j;
        fill_rect(c, x, y + j, w, 1, role);
    }
}

/* The play mark at the large size: the triangle in 2 px blocks, 8 px high. */
static void play_mark2(const Canvas *c, int x, int y, int role)
{
    static const uint8_t w[4] = {2, 4, 4, 2};
    for (int j = 0; j < 4; j++)
        fill_rect(c, x, y + 2 * j, w[j], 2, role);
}

/* Below the header everything is on the large font's 2 px grid: frames 2 px thick, at even places. */
static void frame_rect(const Canvas *c, int x, int y, int w, int h, int role)
{
    fill_rect(c, x, y, w, 2, role);
    fill_rect(c, x, y + h - 2, w, 2, role);
    fill_rect(c, x, y, 2, h, role);
    fill_rect(c, x + w - 2, y, 2, h, role);
}

/* A curve in 2 px dots, one a column pair: ys[k] the top of dot k (made even), each joined to the one before. */
static void draw_curve(const Canvas *c, int x, const int *ys, int n, int lo, int hi, int role)
{
    int prev = 0;
    for (int k = 0; k < n; k++) {
        int y = ys[k] & ~1;
        y = y < lo ? lo : y > hi - 2 ? hi - 2 : y;
        if (k == 0)
            prev = y;
        const int top = y < prev ? y : prev, bottom = y < prev ? prev : y;
        fill_rect(c, x + 2 * k, top, 2, bottom - top + 2, role);
        prev = y;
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
    out[0] = v >= 100 ? (char)('0' + v / 100 % 10) : ' ';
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

static void cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static const char *const SHAPE_NAMES[PK_WAVE_SHAPES] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "PULSE25", "PULSE12",
                                                        "ORGAN", "HOLLOW"};
static const char *const MODE_NAMES[PK_NOISE_MODES] = {"LONG", "SHORT", "WHITE", "PINK", "BROWN", "METAL", "CRACKLE"};

/* WAVES' WAVE, one list of its three kinds: PULSE, then the WAVE shapes, then the noises */
enum { WAVES_WAVES = 1 + PK_WAVE_SHAPES + PK_NOISE_MODES };

static int ui_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int wave_index(const PkInstrument *in)
{
    return in->type == PK_PULSE ? 0 : in->type == PK_WAVE ? 1 + in->shape % PK_WAVE_SHAPES
                                                          : 1 + PK_WAVE_SHAPES + in->shape % PK_NOISE_MODES;
}

/* its name: PULSE, SAW, NOISE PINK */
static void wave_name(char *out, const PkInstrument *in)
{
    const int k = wave_index(in);
    out[0] = 0;
    if (k == 0) {
        cat(out, "PULSE");
    } else if (k <= PK_WAVE_SHAPES) {
        cat(out, SHAPE_NAMES[k - 1]);
    } else {
        cat(out, "NOISE ");
        cat(out, MODE_NAMES[k - 1 - PK_WAVE_SHAPES]);
    }
}

/* a new kind, the same engine: the pulse's duty kept while another kind is chosen */
static void set_wave(PkInstrument *in, int k)
{
    if (k == wave_index(in))
        return;
    if (in->type == PK_PULSE)
        in->engine[PK_WV_DUTY_KEPT] = in->shape;
    if (k == 0) {
        in->type = PK_PULSE;
        in->shape = in->engine[PK_WV_DUTY_KEPT] ? in->engine[PK_WV_DUTY_KEPT] : 0x80;
    } else if (k <= PK_WAVE_SHAPES) {
        in->type = PK_WAVE;
        in->shape = (uint8_t)(k - 1);
    } else {
        in->type = PK_NOISE;
        in->shape = (uint8_t)(k - 1 - PK_WAVE_SHAPES);
    }
}

/* ---- where the sequencer is (for the play marks) ---- */

static int track_playing(const PkSeq *seq, int t)
{
    return seq && pk_seq_playing(seq) && seq->tracks[t].active && seq->tracks[t].started;
}

static int song_cell_playing(const PkSeq *seq, int row, int t)
{
    return track_playing(seq, t) && seq->mode == PK_PLAY_SONG && seq->tracks[t].row == row;
}

static int phrase_step_playing(const PkSeq *seq, int phrase, int step)
{
    for (int t = 0; t < PK_TRACKS; t++)
        if (track_playing(seq, t) && seq->tracks[t].phrase == phrase && seq->tracks[t].phrase_step == step)
            return 1;
    return 0;
}

/* ---- the header: the tabs (or the page), then the tempo ---- */

static const char *page_name(int screen)
{
    switch (screen) {
    case PK_PG_FX: return "FX";
    case PK_PG_ENV: return "ENV";
    case PK_PG_LFO: return "LFO";
    case PK_PG_EDIT: return "EDIT";
    case PK_PG_PROJECT: return "PROJECT";
    case PK_PG_HELP: return "HELP";
    case PK_PG_MIXER: return "MIXER";
    case PK_PG_MATRIX: return "MATRIX";
    default: return "";
    }
}

static void draw_header(const Canvas *c, const PkUi *ui, const PkSong *s, const PkSeq *seq)
{
    char t[24];
    const int y = 5;
    int x = 4;
    fill_rect(c, 0, PK_UI_HEADER_H - 1, PK_UI_W, 1, PK_C_GRID);
    const int on_page = ui->screen >= PK_TABS;
    if (on_page) {
        const char *name = page_name(ui->screen);
        highlight(c, x, y, text_len(name), 1, PK_C_ACCENT2);
        x = text(c, x, y, name, 1, PK_C_CURSOR_TEXT) + 8;
    }
    if (ui->message_frames) {
        text(c, x, y, ui->message, 1, PK_C_ACCENT2);
        return;
    }
    for (int tab = 0; tab < PK_TABS; tab++) {
        t[0] = 0;
        if (tab == PK_SCR_SONG) {
            cat(t, "SONG");
        } else if (tab == PK_SCR_PHRASE) {
            cat(t, "PHR ");
            hex2(t + 4, ui->phrase);
        } else if (tab == PK_SCR_INSTRUMENT) {
            cat(t, "INS ");
            hex2(t + 4, ui->instrument);
        } else {
            cat(t, "DTL");
        }
        if (!on_page && tab == ui->screen) {
            highlight(c, x, y, text_len(t), 1, PK_C_CURSOR);
            x = text(c, x, y, t, 1, PK_C_CURSOR_TEXT);
        } else {
            x = text(c, x, y, t, 1, on_page ? PK_C_EMPTY : PK_C_LABEL);
        }
        x += 8;
    }
    /* the right: the tempo, and the play mark while playing */
    const int rx = PK_UI_W - 4 - 3 * 6;
    dec3(t, s->tempo);
    text(c, rx, y, t, 1, PK_C_VALUE);
    if (seq && pk_seq_playing(seq))
        play_mark(c, rx - 10, y, 7, PK_C_PLAY);
}

/* ---- SONG ---- */

static void draw_song_line(const Canvas *c, const PkUi *ui, const PkSong *s, const PkSeq *seq, int i)
{
    const int row = ui->song_top + i, y = c->y0;
    char t[4];
    if (row >= PK_ROWS)
        return;
    int any = 0;
    for (int k = 0; k < PK_TRACKS; k++)
        any |= song_cell_playing(seq, row, k);
    hex2(t, (unsigned)row);
    text(c, 2, y + 4, t, 1, any ? PK_C_PLAY : row == ui->song_row ? PK_C_TEXT : row % 4 == 0 ? PK_C_LABEL : PK_C_EMPTY);
    for (int k = 0; k < PK_TRACKS; k++) {
        const int x = 18 + k * 28;
        const uint8_t id = s->rows[row][k];
        if (id < PK_PHRASES)
            hex2(t, id);
        else
            t[0] = t[1] = '-', t[2] = 0;
        if (row == ui->song_row && k == ui->song_track)
            cursor_text(c, x, y, t, 2);
        else
            text(c, x, y, t, 2, song_cell_playing(seq, row, k) ? PK_C_PLAY : id < PK_PHRASES ? PK_C_VALUE : PK_C_EMPTY);
    }
}

/* ---- PHRASE ---- */

enum { PH_NOTE, PH_INST, PH_VOL, PH_CMD, PH_VAL, PH_COLS };
static const int PH_X[PH_COLS] = {24, 66, 96, 126, 156};

static void draw_phrase_line(const Canvas *c, const PkUi *ui, const PkSong *s, const PkSeq *seq, int step)
{
    const PkStep *ps = &s->phrases[ui->phrase].steps[step];
    const int playing = phrase_step_playing(seq, ui->phrase, step), y = c->y0;
    char t[12];
    t[0] = "0123456789ABCDEF"[step];
    t[1] = 0;
    text(c, 0, y, t, 2, playing ? PK_C_PLAY : step % 4 == 0 ? PK_C_TEXT : PK_C_LABEL);
    if (playing)
        play_mark2(c, 14, y + 4, PK_C_PLAY);
    for (int col = 0; col < PH_COLS; col++) {
        int role = PK_C_VALUE;
        switch (col) {
        case PH_NOTE:
            note_text(t, ps->note);
            role = ps->note == PK_NOTE_EMPTY ? PK_C_EMPTY : ps->note == PK_NOTE_OFF ? PK_C_NAME : PK_C_VALUE;
            break;
        case PH_INST:
            if (ps->instrument < PK_INSTRUMENTS)
                hex2(t, ps->instrument);
            else
                t[0] = t[1] = '-', t[2] = 0, role = PK_C_EMPTY;
            break;
        case PH_VOL:
            if (ps->flags & PK_HAS_VOLUME)
                hex2(t, ps->volume);
            else
                t[0] = t[1] = '-', t[2] = 0, role = PK_C_EMPTY;
            break;
        case PH_CMD:
            copy_name(t, pk_command_code(ps->cmd), 2);
            role = ps->cmd ? PK_C_TEXT : PK_C_EMPTY;
            break;
        default:
            if (ps->cmd)
                hex2(t, ps->cmd_value);
            else
                t[0] = t[1] = '-', t[2] = 0;
            role = ps->cmd ? PK_C_TEXT : PK_C_EMPTY;
            break;
        }
        if (ui->phrase_row == step && ui->phrase_col == col)
            cursor_text(c, PH_X[col], y, t, 2);
        else
            text(c, PH_X[col], y, t, 2, role);
    }
    /* the right: the track, the cursor step's command and instrument */
    const PkStep *cur = &s->phrases[ui->phrase].steps[ui->phrase_row];
    const uint8_t id = cur->instrument < PK_INSTRUMENTS ? cur->instrument : ui->last_instrument;
    if (step == 0) {
        t[0] = 'T';
        t[1] = (char)('1' + ui->track);
        t[2] = 0;
        text(c, 192, y + 4, t, 1, PK_C_LABEL);
    } else if (step == 2) {
        text(c, 190, y + 4, cur->cmd ? pk_command_name(cur->cmd) : "", 1, PK_C_NAME);
    } else if (step == 4) {
        text(c, 190, y + 4, "INS", 1, PK_C_LABEL);
        hex2(t, id);
        text(c, 214, y + 4, t, 1, cur->instrument < PK_INSTRUMENTS ? PK_C_VALUE : PK_C_EMPTY);
    } else if (step == 5) {
        copy_name(t, s->instruments[id].name, PK_NAME);
        text(c, 190, y + 4, t, 1, PK_C_NAME);
    } else if (step == 6 && s->instruments[id].type == PK_DRUMS && cur->note < PK_NOTES) {   /* the drum its note plays */
        const int note = ui_clamp(cur->note + s->transpose, 0, PK_NOTES - 1);
        text(c, 190, y + 4, pk_drum_name(pk_drum_of(&s->instruments[id], (uint8_t)note)), 1, PK_C_VALUE);
    }
}

/* ---- INSTRUMENT: what every engine shares but its envelopes and LFOs (the ENV and LFO pages) ---- */

/* the cursor's rows: INS | the name's letters; TYPE | VOL; WAVE; FINE | CRUSH; the filter; pitch, glide and pan */
enum { IR_INS, IR_TYPE, IR_SHAPE, IR_FINE, IR_FLT, IR_PITCH, IR_ROWS };

static int inst_row_valid(const PkInstrument *in, int row)
{
    return row == IR_INS || row == IR_TYPE || (in->type != PK_NONE && (in->type != PK_MIDI || row == IR_SHAPE));
}

/* (DRUMS' KIT has its DRUM beside it) */
static int inst_cols(const PkInstrument *in, int row)
{
    return row == IR_INS ? 1 + PK_NAME : row == IR_TYPE || row == IR_FINE || (row == IR_SHAPE && in->type == PK_DRUMS) ? 2 : 1;
}

/* The envelope as a solid shape in the box (x, y, w, h): attack up, decay to the sustain, held, release down. */
static void draw_envelope(const Canvas *c, const PkInstrument *in, int x, int y, int w, int h, int selected)
{
    frame_rect(c, x, y, w, h, selected ? PK_C_CURSOR : PK_C_GRID);
    if (in->type == PK_NONE)
        return;
    /* in 2 px columns (n of them) and 2 px levels, inside the 2 px frame and a 2 px gap */
    const int bx = x + 4, by = y + 4, n = (w - 8) / 2, ih = (h - 8) & ~1;
    const int span = n / 4;                  /* attack, decay and release each up to a quarter; sustain the rest */
    const int wa = 1 + (int)in->attack * (span - 1) / 255;
    const int wd = 1 + (int)in->decay * (span - 1) / 255;
    const int wr = 1 + (int)in->release * (span - 1) / 255;
    const int ws = n - wa - wd - wr;
    const int sus = in->sustain == 0xFF ? ih : (int)in->sustain * ih / 255;
    for (int i = 0; i < n; i++) {
        int level;
        if (i < wa)
            level = in->attack ? ih * (i + 1) / wa : ih;
        else if (i < wa + wd)
            level = ih - (ih - sus) * (i - wa + 1) / wd;
        else if (i < wa + wd + ws)
            level = sus;
        else
            level = sus - sus * (i - wa - wd - ws + 1) / wr;
        level &= ~1;
        if (level > 0) {
            fill_rect(c, bx + 2 * i, by + ih - level, 2, level, PK_C_ACCENT);
            fill_rect(c, bx + 2 * i, by + ih - level, 2, 2, PK_C_VALUE);   /* the edge */
        }
    }
}

/* One cycle of the oscillator in the box (x, y, w, h). */
static void draw_waveform(const Canvas *c, const PkUi *ui, const PkInstrument *in, int x, int y, int w, int h)
{
    frame_rect(c, x, y, w, h, PK_C_GRID);
    const int mid = (y + h / 2) & ~1;
    fill_rect(c, x + 2, mid, w - 4, 2, PK_C_GRID);
    if (in->type == PK_NONE || y + h <= c->y0 || y >= c->y0 + c->h)
        return;
    int ys[116];
    const int n = (w - 8) / 2 > 116 ? 116 : (w - 8) / 2;
    /* worked out when the instrument changes, not for every strip of the screen (a drum's takes a while) */
    static float cycle[116];
    static uint32_t drawn;
    uint32_t key = 2166136261u ^ (uint32_t)n ^ (ui->tables ? 0x1000u : 0u);
    for (uint32_t i = 0; i < sizeof *in; i++)
        key = (key ^ ((const uint8_t *)in)[i]) * 16777619u;
    if (key != drawn)
        pk_voice_cycle(in, ui->tables, cycle, n);
    drawn = key;
    /* scaled to its own peak: a narrow pulse, centred on zero, swings past 1 */
    float peak = 1e-6f;
    for (int i = 0; i < n; i++)
        peak = cycle[i] > peak ? cycle[i] : -cycle[i] > peak ? -cycle[i] : peak;
    const float amp = (float)(h / 2 - 6) / peak;
    for (int i = 0; i < n; i++)
        ys[i] = mid - (int)(cycle[i] * amp);
    draw_curve(c, x + 4, ys, n, y + 4, y + h - 4, PK_C_TITLE);
}

/* CEPH's wavetable in the box (x, y, w, h): its eight waves one behind the other, the first in front, and over them the
 * one that sounds (or will): where POSITION is, or a sounding note has been moved to */
enum { WT_N = 80, WT_AMP = 24, WT_DX = 8, WT_DY = 14 };
static void wavetable_curve(const PkUi *ui, const PkInstrument *in, int position, int8_t *out)
{
    float cycle[WT_N];
    PkInstrument at = *in;
    at.engine[PK_CP_POSITION] = (uint8_t)position;
    pk_voice_cycle(&at, ui->tables, cycle, WT_N);
    for (int i = 0; i < WT_N; i++) {
        const int y = (int)(cycle[i] * (float)WT_AMP / 1.2f);   /* (a wave's peak) */
        out[i] = (int8_t)(y < -WT_AMP ? -WT_AMP : y > WT_AMP ? WT_AMP : y);
    }
}

static void draw_wavetable(const Canvas *c, const PkUi *ui, const PkInstrument *in, int x, int y, int w, int h)
{
    /* the screen is drawn in strips, many times a second: the curves are worked out only when they change */
    static int8_t waves[PK_CP_FRAMES + 1][WT_N];
    static uint32_t drawn, drawn_at;
    frame_rect(c, x, y, w, h, PK_C_GRID);
    if (y + h <= c->y0 || y >= c->y0 + c->h)
        return;
    const uint32_t key = 0x80000000u | (uint32_t)in->crush << 24 | (uint32_t)in->engine[PK_CP_TABLE] << 16 |
                         (uint32_t)in->engine[PK_CP_WARP] << 8 | in->engine[PK_CP_AMOUNT];
    const int position = ui->position ? ui->position - 1 : in->engine[PK_CP_POSITION];
    if (key != drawn)
        for (int k = 0; k < PK_CP_FRAMES; k++)
            wavetable_curve(ui, in, k * 255 / (PK_CP_FRAMES - 1), waves[k]);
    if (key != drawn || drawn_at != (uint32_t)position)
        wavetable_curve(ui, in, position, waves[PK_CP_FRAMES]);
    drawn = key;
    drawn_at = (uint32_t)position;
    const int left = x + 8, base = y + h - 8 - WT_AMP;
    for (int k = PK_CP_FRAMES - 1; k >= -1; k--) {         /* the farthest first; last the one that sounds */
        const int8_t *const wave = waves[k < 0 ? PK_CP_FRAMES : k];
        const int depth = k < 0 ? position * (PK_CP_FRAMES - 1) : k * 255;
        const int mid = base - depth * WT_DY / 255, x0 = (left + depth * WT_DX / 255) & ~1;
        if (mid + WT_AMP + 2 <= c->y0 || mid - WT_AMP >= c->y0 + c->h)
            continue;
        int ys[WT_N];
        for (int i = 0; i < WT_N; i++) {
            ys[i] = mid - wave[i];
            if (k >= 0)                                    /* it hides what is behind it */
                fill_rect(c, x0 + 2 * i, ys[i] & ~1, 2, mid + WT_AMP - (ys[i] & ~1), PK_C_PANEL);
        }
        draw_curve(c, x0, ys, WT_N, y + 4, y + h - 4, k < 0 ? PK_C_TITLE : PK_C_LABEL);
    }
}

static void field(const Canvas *c, int x, int y, const char *label, const char *value, int role, int selected)
{
    const int vx = text(c, x, y, label, 2, selected ? PK_C_TEXT : PK_C_LABEL) + 12;
    if (selected)
        cursor_text(c, vx, y, value, 2);
    else
        text(c, vx, y, value, 2, role);
}

/* ---- the pages ---- */

static void draw_text_page_line(const Canvas *c, const char *const *lines, int n, int top, int i)
{
    const int k = top + i;
    if (k < n && lines[k]) {
        const int heading = lines[k][0] == '#';
        text(c, 4, c->y0 + 4, lines[k] + (heading ? 2 : 0), 1, heading ? PK_C_TITLE : PK_C_TEXT);
    }
}

static const char *const HELP[] = {
    "# GLYPHBOX FM-1 POCKET",
    "A POCKET TRACKER. A SONG IS 64 ROWS;",
    "EACH ROW PLAYS A PHRASE ON EACH OF 8",
    "TRACKS. A PHRASE IS 16 STEPS: NOTE,",
    "INSTRUMENT, VOLUME AND A COMMAND.",
    "PRESET SCROLLS THIS HELP. ARP AGAIN:",
    "BACK WHERE YOU WERE.",
    "",
    "# MOVING ABOUT",
    "SELECT  SONG / PHRASE / INSTRUMENT /",
    "        DETAIL",
    "PRESET  THE CURSOR UP AND DOWN",
    "ALGO    THE CURSOR LEFT AND RIGHT",
    "K1-K4   CHANGE VALUES, BY SCREEN",
    "SEL     OPEN WHAT IS UNDER THE CURSOR",
    "HOME    THE SONG",
    "ARP     THIS HELP, AT THE SCREEN'S PART",
    "",
    "# SONG",
    "EACH CELL PLAYS A PHRASE (--: A REST).",
    "ROWS PLAY IN TURN ON EVERY TRACK, THEN",
    "BACK TO THE TOP OF THE BLOCK OF ROWS.",
    "K1 THE PHRASE (BELOW 00: EMPTY), K2 BY",
    "16. SEL OR SELECT RIGHT OPENS IT; SEL",
    "ON AN EMPTY CELL MAKES A NEW ONE. PLAY",
    "PLAYS FROM THE CURSOR'S ROW. REC",
    "EMPTIES THE CELL.",
    "",
    "# PHRASE",
    "K1 CHANGES WHAT IS UNDER THE CURSOR.",
    "K2 VOLUME, K3 COMMAND, K4 ITS VALUE,",
    "WHEREVER THE CURSOR IS. INSTRUMENT AND",
    "VOLUME TURNED BELOW 00 ARE EMPTY.",
    "THE KEYS WRITE A NOTE, THEN MOVE DOWN;",
    "OCT- OCT+ MOVE THE KEYBOARD.",
    "REC CLEARS THE FIELD (AN EMPTY NOTE:",
    "OFF). SEL OPENS THE STEP'S INSTRUMENT.",
    "PLAY LOOPS THIS PHRASE. EDIT CHOOSES,",
    "CLONES, COPIES AND PASTES PHRASES.",
    "",
    "# COMMANDS",
    "A COMMAND IS TWO LETTERS AND A VALUE:",
    "TWO HEX DIGITS, XX, OR X AND Y APART.",
    "A STEP IS 6 TICKS; 4 STEPS A BEAT.",
    "",
    "0A XY  ARPEGGIO: THE NOTE, +X, +Y",
    "  SEMITONES, ONE A TICK, OVER AND OVER.",
    "  0A C4 ON C-4: C-4 C-5 E-4 (C = 12:",
    "  AN OCTAVE UP; 4: A MAJOR THIRD UP).",
    "  0A 47: A MAJOR CHORD. 0A 37: MINOR.",
    "0U XX  SLIDE UP XX/16 SEMITONE A TICK",
    "  THIS STEP. 0U 10: A SEMITONE A TICK.",
    "0D XX  SLIDE DOWN, AS 0U.",
    "0G XX  GLIDE FROM THE NOTE BEFORE TO",
    "  THIS ONE, XX/16 SEMITONE A TICK, NO",
    "  NEW ATTACK. 0G 08: HALF A SEMITONE.",
    "0V XY  VIBRATO: X SPEED, Y DEPTH (F:",
    "  ABOUT 2 SEMITONES). 0V 43: GENTLE.",
    "0T XY  TREMOLO: THE LEVEL WOBBLES; X",
    "  SPEED, Y DEPTH. 0T 8F: A FAST PULSE.",
    "0I XX  FADE IN: ON A NEW NOTE, FROM",
    "  SILENCE UP XX A TICK TO FULL (PAST",
    "  THE STEP). 0I 10: FULL IN 16 TICKS.",
    "  WITHOUT A NOTE: UP XX A TICK.",
    "0O XX  FADE OUT: LEVEL DOWN XX A TICK.",
    "  0O 20: SILENT IN 8 TICKS.",
    "0C XY  CUT: LEVEL X/F AT TICK Y (X 0:",
    "  RELEASE). 0C 03: STOP AT TICK 3.",
    "0Q XX  DELAY THE STEP XX TICKS.",
    "  0Q 03: HALF A STEP LATE (SWING).",
    "0R XY  RETRIGGER EVERY Y TICKS, X/16",
    "  QUIETER EACH TIME. 0R 02: A ROLL;",
    "  0R 42: A ROLL THAT DIES AWAY.",
    "0X XX  KILL: RELEASE AT TICK XX AND",
    "  STOP THE STEP'S EFFECTS.",
    "0Y XX  CHANCE: PLAYS XX/FF OF THE",
    "  TIME. 0Y 80: HALF (THE SEED REPEATS",
    "  IT THE SAME EACH PLAY).",
    "",
    "# INSTRUMENT",
    "K1 CHANGES THE FIELD UNDER THE CURSOR.",
    "INS: THE INSTRUMENT; ALGO RIGHT: ITS",
    "NAME, A LETTER AT A TIME. TYPE: THE",
    "ENGINE. WAVES: A PULSE, 8 SHAPES OR 7",
    "NOISES (WAVE). SHARK: A SUPERSAW, 1 TO",
    "9 SAWS (SAWS). TIDAL: FM, TWO SINES",
    "(RATIO: THE SECOND'S PITCH). BREAK: A",
    "SINE BENT INTO 7 SHAPES (SHAPE).",
    "GROVE: A STRUCK BODY (HIT: BY WHAT).",
    "CEPH: A WAVETABLE SYNTH (TABLE).",
    "WINDS: FLUTE, SAX, VIOLIN, CELLO,",
    "GUITAR, PIANO (SOUND: IT SETS UP THE",
    "ENVELOPE AND THE VIBRATO TOO).",
    "DRUMS: FIVE DRUM MACHINES (KIT). A DRUM",
    "A KEY, FROM C: KICK, RIM, SNARE, CLAP,",
    "COWBELL, TOM, HAT, TOM, SHAKER, TOM,",
    "OPEN HAT, CYMBAL; ALGO RIGHT: ONE DRUM",
    "ON EVERY KEY, TUNED.",
    "MIDI OUT (LEFT OF NONE): NO SOUND; ITS",
    "NOTES GO OUT OVER USB, ON ITS CHANNEL.",
    "THE LAST TWO ROWS HAVE FOUR VALUES,",
    "ON K1-K4:",
    "FLT    THE FILTER: MODE, CUTOFF, RESO,",
    "       KEY (HIGHER NOTES BRIGHTER).",
    "PITCH  A DROP OR RISE AT THE START",
    "       (SEMITONES), ITS TIME; GLIDE",
    "       (NOTES SLIDE TO THE NEXT); PAN.",
    "THE KEYS PLAY IT. PLAY LOOPS THE PHRASE",
    "YOU CAME FROM. ITS ENVELOPES: ENV; ITS",
    "LFOS: LFO; ITS ENGINE: THE DTL TAB;",
    "EDIT: THE MATRIX.",
    "",
    "# DETAIL",
    "THE INSTRUMENT'S ENGINE IN DETAIL.",
    "WAVES: OSC, K1-K4 DUTY (A PULSE'S),",
    "SUB (A SQUARE AN OCTAVE DOWN), DETUNE",
    "(A SECOND OSCILLATOR, UP TO A SEMITONE",
    "OFF), FOLD (A WAVEFOLDER).",
    "SHARK: SAWS, K1-K3 DETUNE (THE OUTER",
    "ONES, UP TO A SEMITONE OFF), MIX (THE",
    "SIDE ONES' LEVEL), SPREAD (HOW WIDE).",
    "TIDAL: FM, K1-K4 INDEX (HOW BRIGHT),",
    "FEEDBACK (ROUGHER), DECAY (THE INDEX",
    "DIES AWAY; 00 IT STAYS), FINE (THE",
    "SECOND SINE A LITTLE OFF: IT BEATS).",
    "BREAK: PD, K1-K3 AMOUNT (HOW FAR IT",
    "BENDS), DECAY (THE AMOUNT FALLS; 00 IT",
    "STAYS), FLOOR (HOW MUCH OF IT IS LEFT).",
    "GROVE: BODY, K1-K4 HARD (A SOFT HIT IS",
    "DULL), DAMP (HOW SOON IT DIES AWAY),",
    "MATERIAL (00 STRING, 55 BAR, AA BELL,",
    "FF DRUM), PLACE (WHERE IT IS STRUCK).",
    "CEPH: WT, K1-K3 POSITION (WHERE IN THE",
    "TABLE), WARP (BND BENT, RIP RIPPLED,",
    "SQZ SQUEEZED, SYN SYNCED), AMOUNT (HOW",
    "FAR IT WARPS).",
    "WINDS: WIND, K1-K4 TONE (BRIGHT), MUTE,",
    "BODY (ITS SIZE), PLACE (WHERE IT IS",
    "BOWED OR STRUCK, OR HOW BREATHY).",
    "DRUMS: DRUM, K1-K4 TUNE, DECAY, TONE,",
    "SNAP (CLICK, RATTLE). 80 IS AS IT WAS.",
    "SWEEP: THE PITCH SLIDES. EDIT: THE",
    "MATRIX.",
    "",
    "# MATRIX",
    "EDIT ON INS OR DTL; EDIT AGAIN: BACK.",
    "WHAT MOVES WHAT: SOURCES ACROSS (LFO 1,",
    "LFO 2, ENV 2, KEY: THE NOTE, RAND: NEW",
    "EACH NOTE), DESTINATIONS DOWN (PITCH,",
    "CUTOFF, RESO, VOLUME, PAN, THEN THE",
    "ENGINE'S OWN: WAVES' DUTY AND FOLD,",
    "SHARK'S DETUNE AND SPREAD, TIDAL'S",
    "INDEX AND RATIO, BREAK'S AMOUNT AND",
    "SHAPE, GROVE'S HARD AND DAMP, CEPH'S",
    "POSITION AND WARP, WINDS' TONE AND",
    "MUTE, DRUMS' DECAY AND TONE).",
    "ALGO AND PRESET MOVE; K1 THE AMOUNT,",
    "+/- (THE FIRST CLICK: 40); REC CLEARS",
    "IT. AT +7F: PITCH 12 SEMITONES, CUTOFF",
    "6 OCTAVES, THE REST ALL OF IT.",
    "",
    "# ENV",
    "ENV 1 IS THE VOLUME'S: K1-K4 ATTACK,",
    "DECAY, SUSTAIN, RELEASE. REPEAT CYCLES",
    "ATTACK AND DECAY WHILE A NOTE IS HELD.",
    "ENV 2 MOVES WHAT YOU CHOOSE: TO, K1",
    "WHAT, K2 HOW MUCH. INS: K1 ANOTHER",
    "INSTRUMENT.",
    "",
    "# LFO",
    "AN INSTRUMENT'S TWO LFOS: K1 THE SHAPE,",
    "K2 THE RATE (HZ, OR WITH SYNC A NOTE",
    "VALUE AT THE TEMPO), K3 SYNC. TO: K1",
    "WHAT IT MOVES, K2 HOW MUCH, +/-. TO IS",
    "ITS COLUMN OF THE MATRIX: +1 AFTER IT,",
    "MORE ROUTES THERE. INS: K1 ANOTHER",
    "INSTRUMENT.",
    "",
    "# FX",
    "SELECT THE TRACK, PRESET THE FIELD,",
    "K1 THE VALUE: THE TRACK'S FILTER,",
    "DRIVE AND SEND, THEN THE DELAY THAT",
    "EVERY TRACK SHARES. ALGO RIGHT: THE",
    "EFFECT IN DETAIL, A PICTURE OF IT,",
    "K1-K4 A STEP A CLICK. ALGO LEFT: BACK.",
    "A TRACK IS HEARD IN THE DELAY ONLY AS",
    "IT SENDS: SEND'S FIRST CLICK IS 80.",
    "THE KEYS GO THROUGH THE TRACK'S TOO.",
    "TIME: 20-500 MS; SEL ON IT: A NOTE",
    "VALUE AT THE TEMPO (SYNC). A NEW TIME",
    "GLIDES, AS A TAPE'S WOULD.",
    "",
    "# MIXER",
    "ALGO THE TRACK. K1 VOLUME, K2 PAN,",
    "K3 MUTE, K4 THE MASTER. THE METERS",
    "SHOW EACH TRACK AS IT PLAYS.",
    "",
    "# EDIT",
    "THE PHRASE: CHOOSE IT (K1), CLONE IT",
    "TO A NEW ONE, CLEAR, TRANSPOSE (K1 A",
    "SEMITONE, K2 AN OCTAVE), COPY, PASTE.",
    "SEL DOES THE ROW.",
    "",
    "# PROJECT",
    "NAME, TEMPO, TRANSPOSE, THEME. SLOT",
    "1-4: SEL ON SAVE OR LOAD. THE SAVE",
    "BUTTON SAVES TO THE SLOT AT ONCE. THE",
    "FM-1 OPENS THE SONG SAVED LAST. NEW",
    "SONG KEEPS THE INSTRUMENTS.",
    "",
    "# BUTTONS",
    "FX ENV LFO EDIT  THEIR PAGES; AGAIN:",
    "                 BACK. EDIT ON INS OR",
    "                 DTL: THE MATRIX",
    "GLO PROJECT   SEQ MIXER   ARP HELP",
    "SAVE QUICK SAVE   PLAY PLAY / STOP",
    "HOME SONG   REC CLEAR",
};
enum { HELP_LINES = (int)(sizeof HELP / sizeof HELP[0]) };

/* Where HELP opens from a screen: its part's first line (as far down as the help scrolls). */
static int help_section(int screen)
{
    static const char *const heads[] = {"# SONG",    "# PHRASE", "# INSTRUMENT", "# DETAIL", "# FX",
                                        "# ENV",     "# LFO",    "# EDIT",       "# PROJECT", "",
                                        "# MIXER",   "# MATRIX"};   /* (from HELP: none) */
    const int k = screen - PK_SCR_SONG;
    if (k < 0 || k >= (int)(sizeof heads / sizeof heads[0]) || !heads[k][0])
        return 0;
    for (int i = 0; i < HELP_LINES; i++) {
        int same = 1;
        for (int j = 0; same && (heads[k][j] || HELP[i][j]); j++)
            same = heads[k][j] == HELP[i][j];
        if (same)
            return i < HELP_LINES - 16 ? i : HELP_LINES - 16;
    }
    return 0;
}

/* PROJECT's rows */
enum { PJ_NAME, PJ_TEMPO, PJ_TRANSPOSE, PJ_THEME, PJ_SLOT, PJ_SAVE, PJ_LOAD, PJ_NEW, PJ_ROWS };

static void draw_project_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const int y = c->y0, sel = ui->page_row == i - 1;
    char t[20];
    switch (i - 1) {
    case PJ_NAME: {
        const int vx = text(c, 0, y, "NAME", 2, sel ? PK_C_TEXT : PK_C_LABEL) + 12;
        for (int k = 0; k < PK_SONG_NAME; k++) {
            t[0] = s->name[k] ? s->name[k] : '.';
            t[1] = 0;
            if (sel && k == ui->page_col)
                cursor_text(c, vx + k * 12, y, t, 2);
            else
                text(c, vx + k * 12, y, t, 2, s->name[k] ? PK_C_VALUE : PK_C_EMPTY);
        }
        break;
    }
    case PJ_TEMPO:
        dec3(t, s->tempo);
        field(c, 0, y, "TEMPO", t, PK_C_VALUE, sel);
        break;
    case PJ_TRANSPOSE:
        hex2(t, (uint8_t)s->transpose);
        field(c, 0, y, "TRANSPOSE", t, s->transpose ? PK_C_VALUE : PK_C_EMPTY, sel);
        break;
    case PJ_THEME:
        field(c, 0, y, "THEME", pk_theme_name(s->theme), PK_C_NAME, sel);
        break;
    case PJ_SLOT: {
        t[0] = (char)('1' + ui->slot);
        t[1] = 0;
        field(c, 0, y, "SLOT", t, PK_C_VALUE, sel);
        const int used = ui->slot_used >> ui->slot & 1u;
        text(c, 96, y, used ? (ui->slot_name[ui->slot][0] ? ui->slot_name[ui->slot] : "(NO NAME)") : "EMPTY", 2,
             used ? PK_C_NAME : PK_C_EMPTY);
        break;
    }
    case PJ_SAVE:
        field(c, 0, y, "SAVE", "SEL", PK_C_ACCENT2, sel);
        break;
    case PJ_LOAD:
        field(c, 0, y, "LOAD", "SEL", PK_C_ACCENT2, sel);
        break;
    case PJ_NEW:
        field(c, 0, y, "NEW SONG", "SEL", PK_C_WARN, sel);
        break;
    default:
        if (i == 10)
            text(c, 4, y + 4, "SEL ON A ROW DOES IT. SAVE: QUICK SAVE.", 1, PK_C_LABEL);
        else if (i == 12)
            text(c, 4, y + 4, "THE FM-1 OPENS THE SONG SAVED LAST.", 1, PK_C_LABEL);
        else if (i == 14 && ui->about[0])
            text(c, 4, y + 4, ui->about, 1, PK_C_WARN);
        else if (i == 11)
            text(c, 4, y + 4, "NEW SONG KEEPS THE INSTRUMENTS.", 1, PK_C_LABEL);
        break;
    }
}

/* EDIT's rows */
enum { ED_PHRASE, ED_CLONE, ED_CLEAR, ED_TRANSPOSE, ED_COPY, ED_PASTE, ED_ROWS };

static void draw_edit_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const int y = c->y0, sel = ui->page_row == i - 1;
    char t[8];
    (void)s;
    switch (i - 1) {
    case ED_PHRASE: hex2(t, ui->phrase); field(c, 0, y, "PHRASE", t, PK_C_VALUE, sel); break;
    case ED_CLONE: field(c, 0, y, "CLONE TO NEW", "SEL", PK_C_ACCENT2, sel); break;
    case ED_CLEAR: field(c, 0, y, "CLEAR", "SEL", PK_C_WARN, sel); break;
    case ED_TRANSPOSE: field(c, 0, y, "TRANSPOSE", "K1", PK_C_ACCENT2, sel); break;
    case ED_COPY: field(c, 0, y, "COPY", "SEL", PK_C_ACCENT2, sel); break;
    case ED_PASTE: field(c, 0, y, "PASTE", ui->has_clip ? "SEL" : "--", ui->has_clip ? PK_C_ACCENT2 : PK_C_EMPTY, sel); break;
    default:
        if (i == 9)
            text(c, 4, y + 4, "THE PHRASE ON THE PHRASE TAB.", 1, PK_C_LABEL);
        else if (i == 10)
            text(c, 4, y + 4, "TRANSPOSE: K1 A SEMITONE, K2 AN OCTAVE.", 1, PK_C_LABEL);
        break;
    }
}

/* small text centred on x */
static void text_centred(const Canvas *c, int x, int y, const char *s, int role)
{
    text(c, x - (6 * text_len(s) - 1) / 2, y, s, 1, role);
}

/* a track a column, 14 px wide: its number (a dot of room around it in the cursor's box), its fader, its values */
static void draw_mixer_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const int first = pk_ui_line_y(1), top = first + 20, height = pk_ui_line_y(12) - top, y = c->y0;
    char t[8];
    for (int k = 0; k <= PK_TRACKS; k++) {
        const int x = 4 + k * 26, master = k == PK_TRACKS, sel = ui->page_col == k;
        const uint8_t vol = master ? s->mix.master : s->mix.volume[k];
        const int muted = !master && (s->mix.mute >> k & 1u);
        if (i <= 1) {                                          /* (the number's box reaches into the second line) */
            t[0] = master ? 'M' : (char)('1' + k);
            t[1] = 0;
            if (sel)
                fill_rect(c, x, first, 14, 18, PK_C_CURSOR);
            text(c, x + 2, first + 2, t, 2, sel ? PK_C_CURSOR_TEXT : muted ? PK_C_WARN : PK_C_LABEL);
        }
        if (i >= 1 && i <= 10) {
            /* the fader: its level filled, the meter beside it */
            frame_rect(c, x, top, 14, height, sel ? PK_C_CURSOR : PK_C_GRID);
            const int h = ((int)vol * (height - 8) / 255) & ~1;
            fill_rect(c, x + 4, top + height - 4 - h, 6, h, muted ? PK_C_EMPTY : PK_C_ACCENT);
            if (!master) {
                const int m = ((int)ui->meter[k] * (height - 8) / 255) & ~1;
                fill_rect(c, x + 16, top + height - 4 - m, 4, m, ui->meter[k] > 230 ? PK_C_WARN : PK_C_PLAY);
            }
        } else if (i == 11) {
            hex2(t, vol);
            text_centred(c, x + 7, y + 4, t, PK_C_VALUE);
        } else if (i == 12 && !master) {
            const uint8_t p = s->mix.pan[k];
            if (p == 0x80) {
                t[0] = 'C';
                t[1] = 0;
            } else {
                t[0] = p < 0x80 ? 'L' : 'R';
                hex2(t + 1, (unsigned)(p < 0x80 ? 0x80 - p : p - 0x80));
            }
            text_centred(c, x + 7, y + 4, t, p == 0x80 ? PK_C_EMPTY : PK_C_VALUE);
        } else if (i == 13 && !master) {
            text_centred(c, x + 7, y + 4, muted ? "MUTE" : "", PK_C_WARN);
        } else if (i == 15 && k == 0) {
            text(c, 4, y + 4, "K1 VOLUME K2 PAN K3 MUTE K4 MASTER", 1, PK_C_LABEL);
        }
    }
}

/* v as decimal digits */
static void decn(char *out, unsigned v)
{
    char t[12];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    for (int i = 0; i < n; i++)
        out[i] = t[n - 1 - i];
    out[n] = 0;
}

/* hz with two significant decimals at most: 0.05, 1.25, 12.5, 440, 20000 */
static void hz_text(char *out, float hz)
{
    out[0] = 0;
    if (hz < 10.0f) {
        const unsigned c = (unsigned)(hz * 100.0f + 0.5f);
        decn(out, c / 100u);
        const char frac[4] = {'.', (char)('0' + c / 10u % 10u), (char)('0' + c % 10u), 0};
        cat(out, frac);
    } else if (hz < 100.0f) {
        const unsigned c = (unsigned)(hz * 10.0f + 0.5f);
        decn(out, c / 10u);
        const char frac[3] = {'.', (char)('0' + c % 10u), 0};
        cat(out, frac);
    } else {
        decn(out, (unsigned)(hz + 0.5f));
    }
    cat(out, "HZ");
}

/* "C0 20000HZ": a byte and its unit */
static void byte_and(char *out, uint8_t v, const char *unit)
{
    hex2(out, v);
    cat(out, " ");
    cat(out, unit);
}

/* A label at x 0 and its value at x 120, so the values line up. */
static void row_field(const Canvas *c, const char *label, const char *value, int role, int selected)
{
    text(c, 0, c->y0, label, 2, selected ? PK_C_TEXT : PK_C_LABEL);
    if (selected)
        cursor_text(c, 120, c->y0, value, 2);
    else
        text(c, 120, c->y0, value, 2, role);
}

/* SYNC's note values (LFO 1 and 2, the delay): the desktop's TREMOLO RATE */
static const char *const NOTE_VALUE_NAMES[12] = {"1/1", "1/2", "1/4.", "1/4", "1/8.", "1/4T", "1/8", "1/8T", "1/16",
                                                 "1/16T", "1/32", "1/64"};

/* the delay's time as shown: 250MS, or with SYNC its note value (1/8.) */
static void delay_time_text(char *out, const PkMix *m)
{
    out[0] = 0;
    if (m->delay_sync) {
        cat(out, NOTE_VALUE_NAMES[pk_fx_delay_note(m->delay_time)]);
        return;
    }
    decn(out, (unsigned)(pk_fx_delay_ms(m->delay_time) + 0.5f));
    cat(out, "MS");
}

/* a send as heard: (v/FF)^2 in per cent */
static void send_pct(char *out, uint8_t v)
{
    const float g = (float)v / 255.0f;
    decn(out, (unsigned)(g * g * 100.0f + 0.5f));
    cat(out, "%");
}

/* FX's rows, and the line each is on */
enum { FX_MODE, FX_CUTOFF, FX_RESO, FX_DRIVE, FX_TONE, FX_SEND, FX_TIME, FX_FEEDBACK, FX_DTONE, FX_RETURN, FX_ROWS };
static const uint8_t FX_LINE[FX_ROWS] = {2, 3, 4, 6, 7, 8, 10, 11, 12, 13};
static const char *const FILTER_NAMES[4] = {"OFF", "LOW", "HIGH", "BAND"};

static void draw_fx_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkMix *m = &s->mix;
    const int t = ui->page_col, y = c->y0;
    char v[20];
    if (i == 0) {
        int x = text(c, 0, y, "TRACK", 2, PK_C_LABEL) + 12;
        for (int k = 0; k < PK_TRACKS; k++, x += 18) {
            v[0] = (char)('1' + k);
            v[1] = 0;
            if (k == t)
                cursor_text(c, x, y, v, 2);
            else
                text(c, x, y, v, 2, m->filter[k] || m->drive[k] || m->send[k] ? PK_C_VALUE : PK_C_EMPTY);
        }
        return;
    }
    if (i == 1 || i == 5 || i == 9) {
        text(c, 4, y + 4, i == 1 ? "FILTER" : i == 5 ? "DRIVE" : "DELAY: EVERY TRACK'S SEND", 1, PK_C_TITLE);
        return;
    }
    if (i == 15) {
        text(c, 4, y + 4, ui->page_row == FX_TIME ? "SEL MS / NOTE  K1 TIME  ALGO > DETAIL"
                                                   : "SELECT TRACK  K1 VALUE  ALGO > DETAIL", 1, PK_C_LABEL);
        return;
    }
    int row = -1;
    for (int r = 0; r < FX_ROWS; r++)
        if (FX_LINE[r] == i)
            row = r;
    if (row < 0)
        return;
    const int sel = ui->page_row == row;
    char hz[12];
    switch (row) {
    case FX_MODE:
        row_field(c, "MODE", FILTER_NAMES[m->filter[t] & 3u], m->filter[t] ? PK_C_NAME : PK_C_EMPTY, sel);
        break;
    case FX_CUTOFF:
        hz_text(hz, pk_fx_cutoff_hz(m->cutoff[t]));
        byte_and(v, m->cutoff[t], hz);
        row_field(c, "CUTOFF", v, m->filter[t] ? PK_C_VALUE : PK_C_EMPTY, sel);
        break;
    case FX_RESO:
        hex2(v, m->resonance[t]);
        row_field(c, "RESO", v, m->filter[t] ? PK_C_VALUE : PK_C_EMPTY, sel);
        break;
    case FX_DRIVE:
        if (m->drive[t]) {
            hex2(v, m->drive[t]);
        } else {
            v[0] = 0;
            cat(v, "OFF");
        }
        row_field(c, "DRIVE", v, m->drive[t] ? PK_C_VALUE : PK_C_EMPTY, sel);
        break;
    case FX_TONE:
        hz_text(hz, pk_fx_tone_hz(m->tone[t]));
        byte_and(v, m->tone[t], hz);
        row_field(c, "TONE", v, m->drive[t] ? PK_C_VALUE : PK_C_EMPTY, sel);
        break;
    case FX_SEND: {
        char pct[8];
        send_pct(pct, m->send[t]);
        byte_and(v, m->send[t], pct);
        row_field(c, "SEND", v, m->send[t] ? PK_C_VALUE : PK_C_EMPTY, sel);
        break;
    }
    case FX_TIME: {
        char ms[8];
        delay_time_text(ms, m);
        byte_and(v, m->delay_time, ms);
        row_field(c, m->delay_sync ? "SYNC" : "TIME", v, PK_C_VALUE, sel);
        break;
    }
    case FX_FEEDBACK:
        hex2(v, m->delay_feedback);
        row_field(c, "FEEDBACK", v, PK_C_VALUE, sel);
        break;
    case FX_DTONE:
        hz_text(hz, pk_fx_tone_hz(m->delay_tone));
        byte_and(v, m->delay_tone, hz);
        row_field(c, "TONE", v, PK_C_VALUE, sel);
        break;
    default:
        hex2(v, m->delay_return);
        row_field(c, "RETURN", v, PK_C_VALUE, sel);
        break;
    }
}

/* ---- FX in detail: a picture of the effect, its four settings on K1-K4 ---- */

enum { FXD_NONE, FXD_FILTER, FXD_DRIVE, FXD_DELAY };

static uint8_t fx_effect_of(int row)
{
    return row <= FX_RESO ? FXD_FILTER : row <= FX_TONE ? FXD_DRIVE : FXD_DELAY;
}

/* a short unit: 989HZ, 9.9K, 20K; 233MS; -5.9DB; 13% */
static void short_hz(char *out, float hz)
{
    out[0] = 0;
    if (hz < 1000.0f) {
        decn(out, (unsigned)(hz + 0.5f));
        cat(out, "HZ");
    } else if (hz < 9950.0f) {
        const unsigned c = (unsigned)(hz / 100.0f + 0.5f);
        decn(out, c / 10u);
        const char f[4] = {'.', (char)('0' + c % 10u), 'K', 0};
        cat(out, f);
    } else {
        decn(out, (unsigned)(hz / 1000.0f + 0.5f));
        cat(out, "K");
    }
}

static void short_db(char *out, float db)
{
    out[0] = 0;
    if (db <= -60.0f) {
        cat(out, "OFF");
        return;
    }
    const int tenths = (int)(db < 0.0f ? db * 10.0f - 0.5f : db * 10.0f + 0.5f);
    const unsigned a = (unsigned)(tenths < 0 ? -tenths : tenths);
    if (tenths < 0)
        cat(out, "-");
    char n[8];
    decn(n, a / 10u);
    cat(out, n);
    if (a < 100u) {
        const char f[3] = {'.', (char)('0' + a % 10u), 0};
        cat(out, f);
    }
    cat(out, "DB");
}

static void short_pct(char *out, uint8_t v, float top)
{
    decn(out, (unsigned)((float)v * top / 255.0f + 0.5f));
    cat(out, "%");
}

/* the line of a setting: K1 CUTOFF  90 989HZ */
static void knob_line(const Canvas *c, int k, const char *name, uint8_t v, const char *unit, int on)
{
    const char kn[3] = {'K', (char)('1' + k), 0};
    text(c, 0, c->y0, kn, 2, PK_C_LABEL);
    text(c, 36, c->y0, name, 2, PK_C_TEXT);
    char t[16];
    hex2(t, v);
    cat(t, " ");
    cat(t, unit);
    text(c, 132, c->y0, t, 2, on ? PK_C_VALUE : PK_C_EMPTY);
}

/* the picture's box: lines 2-11, 232 x 140 */
enum { FXP_X = 4, FXP_W = 232, FXP_N = (FXP_W - 8) / 2 };
#define FXP_TOP (pk_ui_line_y(2))
#define FXP_H (10 * PK_UI_LINE_H)

/* The filter's response, 20 Hz .. 20 kHz across, +18 .. -30 dB down (the desktop's state-variable filter: low
 * 1 / D, high x^2 / D, band k x / D, D = |1 - x^2 + j k x|, x = f / cutoff). */
static void draw_filter_picture(const Canvas *c, const PkMix *m, int t)
{
    const int top = FXP_TOP, h = FXP_H, inner = h - 8;
    const float db_top = 18.0f, db_span = 48.0f;
    frame_rect(c, FXP_X, top, FXP_W, h, PK_C_GRID);
    const int zero = (top + 4 + (int)(db_top / db_span * (float)inner)) & ~1;
    fill_rect(c, FXP_X + 2, zero, FXP_W - 4, 2, PK_C_GRID);              /* 0 dB */
    const float fc = pk_fx_cutoff_hz(m->cutoff[t]), k = 2.0f - 1.9f * (float)m->resonance[t] / 255.0f;
    /* the cutoff's place */
    const int cx = (FXP_X + 4 + (int)((float)(2 * FXP_N) * pk_log2f(fc / 20.0f) / 9.9657843f)) & ~1;
    fill_rect(c, cx, top + 2, 2, h - 4, PK_C_GRID);
    int ys[FXP_N];
    for (int i = 0; i < FXP_N; i++) {
        float db = 0.0f;
        if (m->filter[t] != PK_FILTER_OFF) {
            const float f = 20.0f * pk_exp2f(9.9657843f * (float)i / (float)(FXP_N - 1));
            const float x = f / fc, re = 1.0f - x * x, im = k * x;
            const float d2 = re * re + im * im;
            const float num2 = m->filter[t] == PK_FILTER_LOW ? 1.0f : m->filter[t] == PK_FILTER_HIGH ? x * x * x * x
                                                                                                 : im * im;
            db = 3.0103f * pk_log2f((num2 + 1e-12f) / d2);   /* 10 log10(|H|^2) */
        }
        ys[i] = top + 4 + (int)((db_top - db) / db_span * (float)inner);
    }
    draw_curve(c, FXP_X + 4, ys, FXP_N, top + 4, top + h - 4, m->filter[t] ? PK_C_TITLE : PK_C_EMPTY);
}

/* The drive's curve: what comes out for an input from -1 to 1 (the dry and the shaped mixed, then the output), the
 * straight line of no drive behind it. */
static void draw_drive_picture(const Canvas *c, const PkMix *m, int t)
{
    const int top = FXP_TOP, h = FXP_H, inner = h - 8, mid = (top + h / 2) & ~1;
    frame_rect(c, FXP_X, top, FXP_W, h, PK_C_GRID);
    fill_rect(c, FXP_X + 2, mid, FXP_W - 4, 2, PK_C_GRID);
    fill_rect(c, (FXP_X + FXP_W / 2) & ~1, top + 2, 2, h - 4, PK_C_GRID);
    const int on = m->drive[t] != 0;
    const float g = pk_exp2f(36.0f * (float)m->drive[t] / 255.0f * 0.16609640f);
    const float wet = (float)m->drive_mix[t] / 255.0f, out = pk_fx_drive_out(m->drive_out[t]);
    int ys[FXP_N], line[FXP_N];
    for (int i = 0; i < FXP_N; i++) {
        const float x = -1.0f + 2.0f * (float)i / (float)(FXP_N - 1);
        const float y = on ? (x * (1.0f - wet) + pk_tanhf(x * g) * wet) * out : x;
        ys[i] = mid - (int)(y * (float)(inner / 2));
        line[i] = mid - (int)(x * (float)(inner / 2));
    }
    draw_curve(c, FXP_X + 4, line, FXP_N, top + 4, top + h - 4, PK_C_GRID);
    draw_curve(c, FXP_X + 4, ys, FXP_N, top + 4, top + h - 4, on ? PK_C_TITLE : PK_C_EMPTY);
}

/* The delay's echoes over two seconds: the sound, then each echo (feedback times the last, the tone's loss
 * left out) at the return's level, as bars. */
static void draw_delay_picture(const Canvas *c, const PkMix *m, int t, uint16_t tempo)
{
    const int top = FXP_TOP, h = FXP_H, inner = h - 8, base = top + h - 4;
    frame_rect(c, FXP_X, top, FXP_W, h, PK_C_GRID);
    const float ms = pk_fx_delay_time_ms(m, tempo), fb = 0.95f * (float)m->delay_feedback / 255.0f;
    const float ret = pk_volume_gain(m->delay_return), send = pk_volume_gain(m->send[t]);
    const float span = 2000.0f;                       /* ms across */
    fill_rect(c, FXP_X + 4, base - (inner & ~1), 4, inner & ~1, PK_C_GRID);   /* the sound itself */
    float level = ret * (send > 0.0f ? send : 1.0f);
    for (int n = 1; n < 64; n++, level *= fb) {
        const int x = (FXP_X + 4 + (int)((float)(FXP_W - 12) * (ms * (float)n) / span)) & ~1;
        if (x > FXP_X + FXP_W - 8 || level < 0.004f)
            break;
        const int bh = ((int)(level * (float)inner)) & ~1;
        if (bh > 0)
            fill_rect(c, x, base - bh, 4, bh, send > 0.0f ? PK_C_TITLE : PK_C_EMPTY);
    }
}

static void draw_fx_detail_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkMix *m = &s->mix;
    const int t = ui->page_col;
    char u[12], name[24];
    if (i == 0) {
        name[0] = 0;
        cat(name, ui->fx_detail == FXD_FILTER ? "FILTER" : ui->fx_detail == FXD_DRIVE ? "DRIVE" : "DELAY");
        const int x = text(c, 0, c->y0, name, 2, PK_C_TITLE) + 12;
        const char tr[3] = {'T', (char)('1' + t), 0};
        text(c, x, c->y0, tr, 2, PK_C_LABEL);
        return;
    }
    if (i >= 1 && i <= 10) {
        if (ui->fx_detail == FXD_FILTER)
            draw_filter_picture(c, m, t);
        else if (ui->fx_detail == FXD_DRIVE)
            draw_drive_picture(c, m, t);
        else
            draw_delay_picture(c, m, t, s->tempo);
        return;
    }
    const int k = i - 12;                              /* lines 13-16: K1-K4 */
    if (k < 0 || k > 3)
        return;
    if (ui->fx_detail == FXD_FILTER) {
        const int on = m->filter[t] != PK_FILTER_OFF;
        if (k == 0) {
            text(c, 0, c->y0, "K1", 2, PK_C_LABEL);
            text(c, 36, c->y0, "MODE", 2, PK_C_TEXT);
            text(c, 132, c->y0, FILTER_NAMES[m->filter[t] & 3u], 2, on ? PK_C_NAME : PK_C_EMPTY);
        } else if (k == 1) {
            short_hz(u, pk_fx_cutoff_hz(m->cutoff[t]));
            knob_line(c, 1, "CUTOFF", m->cutoff[t], u, on);
        } else if (k == 2) {
            short_pct(u, m->resonance[t], 100.0f);
            knob_line(c, 2, "RESO", m->resonance[t], u, on);
        }
    } else if (ui->fx_detail == FXD_DRIVE) {
        const int on = m->drive[t] != 0;
        if (k == 0) {
            short_db(u, 36.0f * (float)m->drive[t] / 255.0f);
            knob_line(c, 0, "DRIVE", m->drive[t], m->drive[t] ? u : "OFF", on);
        } else if (k == 1) {
            short_hz(u, pk_fx_tone_hz(m->tone[t]));
            knob_line(c, 1, "TONE", m->tone[t], u, on);
        } else if (k == 2) {
            short_pct(u, m->drive_mix[t], 100.0f);
            knob_line(c, 2, "MIX", m->drive_mix[t], u, on);
        } else {
            short_db(u, -24.0f + 24.0f * (float)m->drive_out[t] / 255.0f);
            knob_line(c, 3, "OUTPUT", m->drive_out[t], u, on);
        }
    } else {
        if (k == 0) {                                  /* the track's own; the rest is every track's (RETURN: the overview) */
            send_pct(u, m->send[t]);
            knob_line(c, 0, "SEND", m->send[t], m->send[t] ? u : "OFF", m->send[t] != 0);
        } else if (k == 1) {
            delay_time_text(u, m);
            knob_line(c, 1, m->delay_sync ? "SYNC" : "TIME", m->delay_time, u, 1);
        } else if (k == 2) {
            short_pct(u, m->delay_feedback, 95.0f);
            knob_line(c, 2, "FEEDBK", m->delay_feedback, u, 1);
        } else {
            short_hz(u, pk_fx_tone_hz(m->delay_tone));
            knob_line(c, 3, "TONE", m->delay_tone, u, 1);
        }
    }
}

/* ---- the matrix's destinations, and a source's target and depth (its column of the matrix) ---- */

static const char *const DEST_NAMES[PK_DST_ENG1] = {"PITCH", "CUTOFF", "RESO", "VOLUME", "PAN"};

/* whether the instrument's engine has destination d (the engine's own two may be none) */
static int dest_here(const PkInstrument *in, int d)
{
    return d < PK_DST_ENG1 || (in->type != PK_NONE && pk_engine_dest_name(in->type, d - PK_DST_ENG1));
}

static const char *dest_name(const PkInstrument *in, int d)
{
    const char *n = d < PK_DST_ENG1 ? DEST_NAMES[d] : pk_engine_dest_name(in->type, d - PK_DST_ENG1);
    return n ? n : "--";
}

/* a source's target: the first destination its column moves (-1: none), and how many more it moves */
static int source_target(const PkInstrument *in, int src, int *more)
{
    int first = -1, n = 0;
    for (int d = 0; d < PK_MX_DESTS; d++)
        if (in->matrix[src][d] && dest_here(in, d)) {
            if (first < 0)
                first = d;
            n++;
        }
    if (more)
        *more = n > 1 ? n - 1 : 0;
    return first;
}

/* whether a source moves anything on this instrument */
static int source_used(const PkInstrument *in, int src)
{
    for (int d = 0; d < PK_MX_DESTS; d++)
        if (in->matrix[src][d] && dest_here(in, d))
            return 1;
    return 0;
}

/* The LFO's value at p turns (-1..1), as the voice makes it; RANDOM holds a made-up value a cycle. */
static float lfo_picture(int shape, float p)
{
    const float f = p - pk_floorf(p);
    switch (shape) {
    case 1: return f < 0.5f ? 4.0f * f - 1.0f : 3.0f - 4.0f * f;
    case 2: return f < 0.5f ? 1.0f : -1.0f;
    case 3: return 1.0f - 2.0f * f;
    case 4: {
        static const float held[8] = {0.6f, -0.3f, 0.9f, -0.8f, 0.1f, -0.6f, 0.4f, -0.1f};
        return held[(int)pk_floorf(p) & 7];
    }
    default: return pk_sin_turnf(f);
    }
}

/* ---- the instrument's screens: INSTRUMENT, ENV, LFO, DETAIL, the MATRIX ---- */

static const char *const LFO_SHORT[PK_LFO_SHAPES] = {"SN", "TR", "SQ", "SW", "RN"};

/* +40, -0C: a signed byte in hex */
static void signed_hex(char *out, int v)
{
    out[0] = v < 0 ? '-' : '+';
    hex2(out + 1, (unsigned)(v < 0 ? -v : v));
}

/* C, L20, R20 */
static void pan_text(char *out, int pan)
{
    if (pan == 0) {
        out[0] = 'C';
        out[1] = 0;
        return;
    }
    out[0] = pan < 0 ? 'L' : 'R';
    hex2(out + 1, (unsigned)(pan < 0 ? -pan : pan));
}

/* the voice filter's response, 20 Hz .. 20 kHz, +18 .. -30 dB (BAND: the desktop's v1, a peak of 1/k) */
static void draw_voice_filter(const Canvas *c, const PkInstrument *in, int x0, int top, int w, int h)
{
    const int inner = h - 8, n = (w - 8) / 2;
    const float db_top = 18.0f, db_span = 48.0f;
    frame_rect(c, x0, top, w, h, PK_C_GRID);
    const int zero = (top + 4 + (int)(db_top / db_span * (float)inner)) & ~1;
    fill_rect(c, x0 + 2, zero, w - 4, 2, PK_C_GRID);
    const float fc = 20.0f * pk_exp2f(9.9657843f * (float)in->flt_cutoff / 255.0f);
    const float k = 2.0f - 1.9f * (float)in->flt_reso / 255.0f;
    int ys[116];
    for (int i = 0; i < n && i < 116; i++) {
        float db = 0.0f;
        if (in->flt_mode != PK_FILTER_OFF) {
            const float f = 20.0f * pk_exp2f(9.9657843f * (float)i / (float)(n - 1));
            const float x = f / fc, re = 1.0f - x * x, im = k * x, d2 = re * re + im * im;
            const float num2 = in->flt_mode == PK_FILTER_LOW ? 1.0f : in->flt_mode == PK_FILTER_HIGH ? x * x * x * x : x * x;
            db = 3.0103f * pk_log2f((num2 + 1e-12f) / d2);
        }
        ys[i] = top + 4 + (int)((db_top - db) / db_span * (float)inner);
    }
    draw_curve(c, x0 + 4, ys, n < 116 ? n : 116, top + 4, top + h - 4, in->flt_mode ? PK_C_TITLE : PK_C_EMPTY);
}

/* ENV 2's A D S R as a line in a box: attack, decay and release up to a quarter each, sustain the rest */
static void draw_env2_shape(const Canvas *c, const PkInstrument *in, int x0, int top, int w, int h, int role)
{
    const int n = (w - 8) / 2, inner = h - 8;
    frame_rect(c, x0, top, w, h, PK_C_GRID);
    const int span = n / 4;
    const int wa = 1 + in->env2_a * (span - 1) / 255, wd = 1 + in->env2_d * (span - 1) / 255;
    const int wr = 1 + in->env2_r * (span - 1) / 255, ws = n - wa - wd - wr;
    const float sus = (float)in->env2_s / 255.0f;
    int ys[116];
    for (int i = 0; i < n && i < 116; i++) {
        float lv;
        if (i < wa)
            lv = in->env2_a ? (float)(i + 1) / (float)wa : 1.0f;
        else if (i < wa + wd)
            lv = 1.0f - (1.0f - sus) * (float)(i - wa + 1) / (float)wd;
        else if (i < wa + wd + ws)
            lv = sus;
        else
            lv = sus - sus * (float)(i - wa - wd - ws + 1) / (float)wr;
        ys[i] = top + 4 + (int)((1.0f - lv) * (float)(inner - 2));
    }
    draw_curve(c, x0 + 4, ys, n < 116 ? n : 116, top + 4, top + h - 4, role);
}

/* an LFO's shape over two cycles (RANDOM: six held steps) in a box, at `amp` (0..1) of its height */
static void draw_lfo_shape(const Canvas *c, uint8_t shape, float amp, int x0, int top, int w, int h, int role)
{
    const int n = (w - 8) / 2, mid = (top + h / 2) & ~1;
    frame_rect(c, x0, top, w, h, PK_C_GRID);
    fill_rect(c, x0 + 2, mid, w - 4, 2, PK_C_GRID);
    const float a = (float)(h / 2 - 6) * amp, cycles = shape == 4 ? 6.0f : 2.0f;
    int ys[116];
    for (int i = 0; i < n && i < 116; i++)
        ys[i] = mid - (int)(lfo_picture(shape, cycles * (float)i / (float)n) * a);
    draw_curve(c, x0 + 4, ys, n < 116 ? n : 116, top + 4, top + h - 4, role);
}

/* a row: its label (the cursor on it when it is the row), then text at x */
static void synth_label(const Canvas *c, const char *label, int selected)
{
    if (selected)
        cursor_text(c, 0, c->y0, label, 2);
    else
        text(c, 0, c->y0, label, 2, PK_C_LABEL);
}

/* INS 00 NAME, as a page's first line */
/* An engine's own settings on the screens: its first (engine byte 0) is on INSTRUMENT, the next ones are DTL's first row,
 * K1 on. WAVES has its own way (its first is the kind, its DUTY the instrument's shape). */
typedef struct {
    const char *first, *first_hint, *row, *row_hint;
    uint8_t firsts;                                        /* how many of its first there are (0: it is not just a number) */
    uint8_t knobs;                                         /* how many on DTL's row */
    uint8_t is_signed;                                     /* a bit per knob */
    uint8_t choice, choices;                               /* a knob that chooses by name (1 + which), of how many */
} EngineUi;
static const EngineUi ENGINE_UI[PK_ENGINES] = {
    {"", "", "", "", 0, 0, 0, 0, 0},
    {"WAVE", "K1 WAVE", "OSC", "K1 DUTY  K2 SUB  K3 DETUNE  K4 FOLD", 0, 4, 0, 0, 0},
    {"SAWS", "K1 HOW MANY SAWS", "SAWS", "K1 DETUNE  K2 MIX  K3 SPREAD", 0, 3, 0, 0, 0},
    {"RATIO", "K1 THE MODULATOR'S PITCH", "FM", "K1 INDEX  K2 FEEDBK  K3 DECAY  K4 FINE", PK_TD_RATIOS, 4, 8, 0, 0},
    {"SHAPE", "K1 THE SHAPE IT BENDS TO", "PD", "K1 AMOUNT  K2 DECAY  K3 FLOOR", PK_BR_SHAPES, 3, 0, 0, 0},
    {"HIT", "K1 WHAT STRIKES IT", "BODY", "K1 HARD  K2 DAMP  K3 MATERIAL  K4 PLACE", PK_GV_HITS, 4, 0, 0, 0},
    {"TABLE", "K1 THE WAVETABLE", "WT", "K1 POSITION  K2 WARP  K3 AMOUNT", PK_CP_TABLES, 3, 0, 2, PK_CW_WARPS},
    {"SOUND", "K1 THE INSTRUMENT (SETS IT ALL UP)", "WIND", "K1 TONE  K2 MUTE  K3 BODY  K4 PLACE", PK_WD_SOUNDS, 4, 0, 0, 0},
    {"KIT", "K1 THE DRUM MACHINE  ALGO > ONE DRUM", "DRUM", "K1 TUNE  K2 DECAY  K3 TONE  K4 SNAP", PK_DRUM_KITS, 4, 0, 0, 0},
    {"CHANNEL", "K1 THE MIDI CHANNEL, OVER USB", "", "", PK_MIDI_CHANNELS, 0, 0, 0, 0},
};

/* the engine's first setting as text, and turned */
static void engine_first(char *out, const PkInstrument *in)
{
    if (in->type == PK_SHARK) {
        decn(out, pk_shark_saws(in));
    } else if (in->type == PK_TIDAL) {
        const unsigned r = (unsigned)(pk_tidal_ratio(in) * 100.0f + 0.5f);
        decn(out, r / 100u);
        if (r % 100u) {
            const char f[4] = {'.', (char)('0' + r / 10u % 10u), r % 10u ? (char)('0' + r % 10u) : (char)0, 0};
            cat(out, f);
        }
    } else if (in->type == PK_BREAK) {
        static const char *const names[PK_BR_SHAPES] = {"SAW", "SQUARE", "PULSE", "HALF", "RESO 1", "RESO 2", "RESO 3"};
        out[0] = 0;
        cat(out, names[in->engine[PK_BK_SHAPE] % PK_BR_SHAPES]);
    } else if (in->type == PK_GROVE) {
        static const char *const names[PK_GV_HITS] = {"MALLET", "PLUCK", "BRUSH", "BREATH"};
        out[0] = 0;
        cat(out, names[in->engine[PK_GB_HIT] % PK_GV_HITS]);
    } else if (in->type == PK_CEPH) {
        static const char *const names[PK_CP_TABLES] = {"RISE", "PULSE", "VOWEL", "ORGAN", "GLASS", "TEAR", "FOLD", "COMB"};
        out[0] = 0;
        cat(out, names[in->engine[PK_CP_TABLE] % PK_CP_TABLES]);
    } else if (in->type == PK_WINDS) {
        out[0] = 0;
        cat(out, pk_winds_name(in->engine[PK_WD_SOUND]));
    } else if (in->type == PK_DRUMS) {
        out[0] = 0;
        cat(out, pk_drum_kit_name(in->engine[PK_DM_KIT]));
    } else if (in->type == PK_MIDI) {
        decn(out, 1u + (in->engine[PK_MO_CHANNEL] & 15u));
    } else {
        wave_name(out, in);
    }
}

/* INS 00 NAME, the instrument under K1 */
static void inst_row_line(const Canvas *c, const PkUi *ui, const PkInstrument *in, int selected)
{
    char t[16];
    hex2(t, ui->instrument);
    field(c, 0, c->y0, "INS", t, PK_C_VALUE, selected);
    copy_name(t, in->name, PK_NAME);
    text(c, 96, c->y0, t, 2, PK_C_NAME);
}

static void hint_line(const Canvas *c, const char *hint) { text(c, 4, c->y0 + 4, hint, 1, PK_C_LABEL); }

static void draw_instrument_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkInstrument *in = &s->instruments[ui->instrument];
    const int y = c->y0, row = ui->inst_row, col = ui->inst_col;
    char t[16];
    if ((i >= 1 && in->type == PK_NONE && i != 1) || (in->type == PK_MIDI && i > 2 && i != 6))
        return;
    switch (i) {
    case 0:
        if (row != IR_INS || col == 0) {
            inst_row_line(c, ui, in, row == IR_INS);
            break;
        }
        /* its name, a letter under the cursor */
        hex2(t, ui->instrument);
        field(c, 0, y, "INS", t, PK_C_VALUE, 0);
        for (int k = 0; k < PK_NAME; k++) {
            t[0] = in->name[k] ? in->name[k] : '.';
            t[1] = 0;
            if (k == col - 1)
                cursor_text(c, 96 + 12 * k, y, t, 2);
            else
                text(c, 96 + 12 * k, y, t, 2, in->name[k] ? PK_C_NAME : PK_C_EMPTY);
        }
        break;
    case 1:
        field(c, 0, y, "TYPE", pk_engine_name(pk_engine_of(in->type)), PK_C_NAME, row == IR_TYPE && col == 0);
        if (in->type != PK_NONE) {
            hex2(t, in->volume);
            field(c, in->type == PK_MIDI ? 168 : 144, y, "VOL", t, PK_C_VALUE, row == IR_TYPE && col == 1);   /* (past MIDI OUT) */
        }
        break;
    case 2:
        engine_first(t, in);
        field(c, 0, y, ENGINE_UI[pk_engine_of(in->type)].first, t, in->type == PK_SHARK || in->type == PK_TIDAL ? PK_C_VALUE : PK_C_NAME,
              row == IR_SHAPE && col == 0);
        if (in->type == PK_DRUMS) {
            const int d = in->engine[PK_DM_DRUM];
            const char *const name = d >= 1 && d <= PK_DRUM_SOUNDS ? pk_drum_name(d - 1) : "BY KEY";
            if (row == IR_SHAPE && col == 1)
                cursor_text(c, 144, y, name, 2);
            else
                text(c, 144, y, name, 2, PK_C_NAME);
        }
        break;
    case 3:
        hex2(t, (uint8_t)in->fine);
        field(c, 0, y, "FINE", t, in->fine ? PK_C_VALUE : PK_C_EMPTY, row == IR_FINE && col == 0);
        t[0] = "0123456789ABCDEF"[in->crush & 15u];
        t[1] = 0;
        field(c, 144, y, "CRU", t, in->crush ? PK_C_VALUE : PK_C_EMPTY, row == IR_FINE && col == 1);
        break;
    case 4: {
        static const char *const modes[4] = {"OFF", "LOW", "HIGH", "BAND"};
        const int on = in->flt_mode != PK_FILTER_OFF;
        synth_label(c, "FLT", row == IR_FLT);
        text(c, 60, y, modes[in->flt_mode & 3u], 2, on ? PK_C_NAME : PK_C_EMPTY);
        const uint8_t v[3] = {in->flt_cutoff, in->flt_reso, in->flt_key};
        for (int k = 0; k < 3; k++) {
            hex2(t, v[k]);
            text(c, 120 + 36 * k, y, t, 2, on ? PK_C_VALUE : PK_C_EMPTY);
        }
        break;
    }
    case 5:
        synth_label(c, "PITCH", row == IR_PITCH);
        signed_hex(t, in->pitch_amt);
        text(c, 72, y, t, 2, in->pitch_amt ? PK_C_VALUE : PK_C_EMPTY);
        hex2(t, in->pitch_time);
        text(c, 120, y, t, 2, in->pitch_amt ? PK_C_VALUE : PK_C_EMPTY);
        hex2(t, in->glide);
        text(c, 156, y, t, 2, in->glide ? PK_C_VALUE : PK_C_EMPTY);
        pan_text(t, in->pan);
        text(c, 192, y, t, 2, in->pan ? PK_C_VALUE : PK_C_EMPTY);
        break;
    case 6: {
        static const char *const hints[IR_ROWS] = {
            "K1 INSTRUMENT  ALGO > ITS NAME", "K1 ENGINE  ALGO > VOLUME", "K1 WAVE", "K1 FINE TUNE  ALGO > CRUSH",
            "K1 MODE  K2 CUTOFF  K3 RESO  K4 KEY", "K1 DROP  K2 TIME  K3 GLIDE  K4 PAN"};
        hint_line(c, row == IR_INS && col ? "K1 THE LETTER  ALGO THE NEXT"
                     : row == IR_SHAPE && col ? "K1 A DRUM A KEY, OR JUST THE ONE"
                     : row == IR_SHAPE ? ENGINE_UI[pk_engine_of(in->type)].first_hint
                                       : hints[row % IR_ROWS]);
        break;
    }
    default: break;
    }
    /* the waveform, lines 8-11, above the filter, lines 12-16 */
    if (i >= 7) {
        draw_waveform(c, ui, in, 4, pk_ui_line_y(8), 232, 4 * PK_UI_LINE_H - 2);
        draw_voice_filter(c, in, 4, pk_ui_line_y(12), 232, 5 * PK_UI_LINE_H);
    }
}

/* ENV2 and the LFOs: where the source goes and how much (K1, K2): its column of the matrix */
static void draw_route(const Canvas *c, const PkInstrument *in, int src, int selected)
{
    int more = 0;
    const int t = source_target(in, src, &more);
    char v[16];
    synth_label(c, "TO", selected);
    v[0] = 0;
    cat(v, t < 0 ? "OFF" : dest_name(in, t));
    if (more) {
        const char n[4] = {' ', '+', (char)('0' + more), 0};
        cat(v, n);
    }
    text(c, 48, c->y0, v, 2, t >= 0 ? PK_C_NAME : PK_C_EMPTY);   /* (room for POSITION +1 before the amount) */
    if (t >= 0) {
        signed_hex(v, in->matrix[src][t]);
        text(c, 192, c->y0, v, 2, PK_C_VALUE);
    }
}

static void draw_adsr(const Canvas *c, const char *label, const uint8_t *v, int role, int selected)
{
    char t[4];
    synth_label(c, label, selected);
    for (int k = 0; k < 4; k++) {
        hex2(t, v[k]);
        text(c, 72 + 42 * k, c->y0, t, 2, role);
    }
}

/* ENV's rows: the volume's envelope (ENV 1) and its REPEAT, then ENV 2 and where it goes */
enum { EP_INS, EP_ENV1, EP_REPEAT, EP_ENV2, EP_TO, EP_ROWS };

static void draw_env_page_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkInstrument *in = &s->instruments[ui->instrument];
    const int row = ui->page_row, used = source_used(in, PK_SRC_ENV2);
    switch (i) {
    case 0: inst_row_line(c, ui, in, row == EP_INS); break;
    case 1: {
        const uint8_t v[4] = {in->attack, in->decay, in->sustain, in->release};
        draw_adsr(c, "ENV1", v, PK_C_VALUE, row == EP_ENV1);
        break;
    }
    case 2:
        synth_label(c, "REPEAT", row == EP_REPEAT);
        text(c, 84, c->y0, in->repeat ? "ON" : "OFF", 2, in->repeat ? PK_C_NAME : PK_C_EMPTY);
        break;
    case 8: {
        const uint8_t v[4] = {in->env2_a, in->env2_d, in->env2_s, in->env2_r};
        draw_adsr(c, "ENV2", v, used ? PK_C_VALUE : PK_C_EMPTY, row == EP_ENV2);
        break;
    }
    case 9: draw_route(c, in, PK_SRC_ENV2, row == EP_TO); break;
    case 15: {
        static const char *const hints[EP_ROWS] = {"K1 INSTRUMENT", "K1-K4 ATTACK DECAY SUSTAIN RELEASE",
                                                   "K1 ATTACK AND DECAY CYCLE, HELD",
                                                   "K1-K4 ATTACK DECAY SUSTAIN RELEASE", "K1 WHAT IT MOVES  K2 HOW MUCH"};
        hint_line(c, hints[row % EP_ROWS]);
        break;
    }
    default: break;
    }
    if (i >= 3 && i <= 7)
        draw_envelope(c, in, 4, pk_ui_line_y(4), 232, 5 * PK_UI_LINE_H - 2, 0);
    if (i >= 10 && i <= 14)
        draw_env2_shape(c, in, 4, pk_ui_line_y(11), 232, 5 * PK_UI_LINE_H - 2, used ? PK_C_ACCENT2 : PK_C_EMPTY);
}

/* LFO's rows: each LFO, then where it goes */
enum { LF_INS, LF_LFO1, LF_TO1, LF_LFO2, LF_TO2, LF_ROWS };

static void draw_lfo_row(const Canvas *c, const char *label, uint8_t shape, uint8_t rate, uint8_t sync, int on,
                         int selected)
{
    char unit[10];
    synth_label(c, label, selected);
    text(c, 60, c->y0, LFO_SHORT[shape % PK_LFO_SHAPES], 2, on ? PK_C_NAME : PK_C_EMPTY);
    unit[0] = 0;
    if (sync)
        cat(unit, NOTE_VALUE_NAMES[((int)rate * 22 + 255) / 510]);
    else
        hz_text(unit, 0.05f * pk_exp2f(9.2288187f * (float)rate / 255.0f));
    text(c, 96, c->y0, unit, 2, on ? PK_C_VALUE : PK_C_EMPTY);
    text(c, 180, c->y0, sync ? "SYNC" : "FREE", 2, on ? PK_C_NAME : PK_C_EMPTY);
}

/* an LFO's picture, at its depth when it moves one thing */
static void draw_lfo_box(const Canvas *c, const PkInstrument *in, int src, uint8_t shape, int top)
{
    int more = 0;
    const int t = source_target(in, src, &more), a = t >= 0 ? in->matrix[src][t] : 0;
    const float amp = t < 0 || more ? 1.0f : (float)(a < 0 ? -a : a) / 127.0f;
    draw_lfo_shape(c, shape, amp, 4, top, 232, 5 * PK_UI_LINE_H - 2, t >= 0 ? PK_C_ACCENT2 : PK_C_EMPTY);
}

static void draw_lfo_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkInstrument *in = &s->instruments[ui->instrument];
    const int row = ui->page_row;
    switch (i) {
    case 0: inst_row_line(c, ui, in, row == LF_INS); break;
    case 1:
        draw_lfo_row(c, "LFO1", in->lfo_shape, in->lfo_rate, in->lfo_sync, source_used(in, PK_SRC_LFO1), row == LF_LFO1);
        break;
    case 2: draw_route(c, in, PK_SRC_LFO1, row == LF_TO1); break;
    case 8:
        draw_lfo_row(c, "LFO2", in->lfo2_shape, in->lfo2_rate, in->lfo2_sync, source_used(in, PK_SRC_LFO2),
                     row == LF_LFO2);
        break;
    case 9: draw_route(c, in, PK_SRC_LFO2, row == LF_TO2); break;
    case 15: {
        static const char *const hints[LF_ROWS] = {"K1 INSTRUMENT", "K1 SHAPE  K2 RATE  K3 SYNC",
                                                   "K1 WHAT IT MOVES  K2 HOW MUCH", "K1 SHAPE  K2 RATE  K3 SYNC",
                                                   "K1 WHAT IT MOVES  K2 HOW MUCH"};
        hint_line(c, hints[row % LF_ROWS]);
        break;
    }
    default: break;
    }
    if (i >= 3 && i <= 7)
        draw_lfo_box(c, in, PK_SRC_LFO1, in->lfo_shape, pk_ui_line_y(4));
    if (i >= 10 && i <= 14)
        draw_lfo_box(c, in, PK_SRC_LFO2, in->lfo2_shape, pk_ui_line_y(11));
}

/* ---- DETAIL (DTL): the engine's own settings, and what they do to its wave. No instrument line (the header says
 * which; INS chooses it) ---- */

enum { DT_OSC, DT_SWEEP, DT_ROWS };

static void draw_detail_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkInstrument *in = &s->instruments[ui->instrument];
    const int y = c->y0, row = ui->dtl_row;
    char t[16];
    if (in->type == PK_NONE || in->type == PK_MIDI) {
        if (i == 0)
            hint_line(c, in->type == PK_MIDI ? "MIDI OUT: ITS CHANNEL IS ON INS." : "NO ENGINE: CHOOSE ITS TYPE ON INS.");
        return;
    }
    switch (i) {
    case 0: {
        const EngineUi *const eu = &ENGINE_UI[pk_engine_of(in->type)];
        synth_label(c, eu->row, row == DT_OSC);
        if (pk_engine_of(in->type) != PK_ENG_WAVES) {
            for (int k = 0; k < eu->knobs; k++) {
                const uint8_t b = in->engine[1 + k];
                if (eu->choice == 1 + k) {                         /* (CEPH's WARP) */
                    static const char *const names[PK_CW_WARPS] = {"BND", "RIP", "SQZ", "SYN"};
                    text(c, 72 + 42 * k, y, names[b % PK_CW_WARPS], 2, PK_C_NAME);
                    continue;
                }
                if (eu->is_signed >> k & 1u)
                    signed_hex(t, (int8_t)b);
                else
                    hex2(t, b);
                text(c, 72 + 42 * k, y, t, 2, b ? PK_C_VALUE : PK_C_EMPTY);
            }
            break;
        }
        /* OSC: DUTY (a pulse's), SUB, DETUNE (not a noise's), FOLD */
        const uint8_t v[4] = {in->shape, in->engine[PK_WV_SUB], in->engine[PK_WV_DETUNE], in->engine[PK_WV_FOLD]};
        const int has[4] = {in->type == PK_PULSE, 1, in->type != PK_NOISE, 1};
        for (int k = 0; k < 4; k++) {
            if (has[k])
                hex2(t, v[k]);
            else
                t[0] = '-', t[1] = '-', t[2] = 0;
            text(c, 72 + 42 * k, y, t, 2, has[k] && (k == 0 || v[k]) ? PK_C_VALUE : PK_C_EMPTY);
        }
        break;
    }
    case 1:
        hex2(t, (uint8_t)in->sweep);
        synth_label(c, "SWEEP", row == DT_SWEEP);
        text(c, 72, y, t, 2, in->sweep ? PK_C_VALUE : PK_C_EMPTY);
        break;
    case 2:
        hint_line(c, row != DT_OSC              ? "K1 SWEEP: THE PITCH SLIDES, +/-"
                                            : ENGINE_UI[pk_engine_of(in->type)].row_hint);
        break;
    case 15: hint_line(c, "EDIT: THE MATRIX, WHAT MOVES WHAT."); break;
    default: break;
    }
    if (i >= 3 && i <= 14 && in->type == PK_CEPH)
        draw_wavetable(c, ui, in, 4, pk_ui_line_y(4), 232, 12 * PK_UI_LINE_H - 2);
    else if (i >= 3 && i <= 14)
        draw_waveform(c, ui, in, 4, pk_ui_line_y(4), 232, 12 * PK_UI_LINE_H - 2);
}

/* ---- the MATRIX (EDIT on INSTRUMENT or DTL): sources across, destinations down, an amount in each cell ---- */

enum { MX_X0 = 40, MX_W = 40 };
static const char *const SRC_SHORT[PK_MX_SOURCES] = {"LFO1", "LFO2", "ENV2", "KEY", "RAND"};
static const char *const SRC_LONG[PK_MX_SOURCES] = {"LFO 1", "LFO 2", "ENV 2", "KEY", "RAND"};
static const char *const DST_SHORT[PK_DST_ENG1] = {"PIT", "CUT", "RES", "VOL", "PAN"};

/* +1.5: one decimal, signed */
static void dec1_signed(char *out, float v)
{
    out[0] = v < 0.0f ? '-' : '+';
    const unsigned t = (unsigned)((v < 0.0f ? -v : v) * 10.0f + 0.5f);
    decn(out + 1, t / 10u);
    const char frac[3] = {'.', (char)('0' + t % 10u), 0};
    cat(out, frac);
}

/* what an amount does at the source's top: +3.0 ST, +2.0 OCT, +50% */
static void amount_effect(char *out, int d, int amount)
{
    const float a = (float)amount / 127.0f;
    if (d == PK_DST_PITCH) {
        dec1_signed(out, 12.0f * a * (a < 0.0f ? -a : a));
        cat(out, " ST");
    } else if (d == PK_DST_CUTOFF) {
        dec1_signed(out, 6.0f * a);
        cat(out, " OCT");
    } else {
        out[0] = amount < 0 ? '-' : '+';
        decn(out + 1, (unsigned)((a < 0.0f ? -a : a) * 100.0f + 0.5f));
        cat(out, "%");
    }
}

static void draw_matrix_line(const Canvas *c, const PkUi *ui, const PkSong *s, int i)
{
    const PkInstrument *in = &s->instruments[ui->instrument];
    const int y = c->y0, mr = ui->mx_row, mc = ui->mx_col;
    char t[24];
    i += 1;                                             /* (no instrument line: the grid from the top) */
    if (i == 1) {
        for (int k = 0; k < PK_MX_SOURCES; k++) {
            const int x = MX_X0 + k * MX_W + (MX_W - 6 * text_len(SRC_SHORT[k])) / 2;
            text(c, x, y + 2, SRC_SHORT[k], 1, k == mc ? PK_C_TEXT : PK_C_LABEL);
        }
        fill_rect(c, 0, y + 12, PK_UI_W, 2, PK_C_GRID);
    } else if (i >= 2 && i < 2 + PK_MX_DESTS) {
        const int d = i - 2, here = dest_here(in, d);
        if (d < PK_DST_ENG1) {
            t[0] = 0;
            cat(t, DST_SHORT[d]);
        } else {
            const char *n = here ? dest_name(in, d) : "--";
            int k = 0;
            for (; k < 3 && n[k]; k++)
                t[k] = n[k];
            t[k] = 0;
        }
        text(c, 0, y, t, 2, d == mr ? PK_C_TEXT : here ? PK_C_LABEL : PK_C_EMPTY);
        if (!here)
            return;
        for (int k = 0; k < PK_MX_SOURCES; k++) {
            const int a = in->matrix[k][d], x = MX_X0 + k * MX_W + 10, sel = d == mr && k == mc;
            const int role = a > 0 ? PK_C_VALUE : PK_C_ACCENT;
            if (a == 0) {
                t[0] = '-', t[1] = '-', t[2] = 0;
            } else {
                hex2(t, (unsigned)(a < 0 ? -a : a));
                text(c, x - 8, y + 4, a < 0 ? "-" : "+", 1, sel ? PK_C_TEXT : role);
            }
            if (sel)
                cursor_text(c, x, y, t, 2);
            else
                text(c, x, y, t, 2, a ? role : PK_C_EMPTY);
        }
    } else if (i == 10) {
        t[0] = 0;
        cat(t, SRC_LONG[mc % PK_MX_SOURCES]);
        cat(t, " > ");
        cat(t, dest_name(in, mr % PK_MX_DESTS));
        text(c, 0, y, t, 2, PK_C_NAME);
    } else if (i == 11) {
        const int a = in->matrix[mc % PK_MX_SOURCES][mr % PK_MX_DESTS];
        if (!a) {
            text(c, 0, y, "--", 2, PK_C_EMPTY);
            return;
        }
        signed_hex(t, a);
        const int x = text(c, 0, y, t, 2, PK_C_VALUE) + 12;
        amount_effect(t, mr, a);
        text(c, x, y, t, 2, PK_C_TEXT);
    } else if (i == 12) {
        if ((mr == PK_DST_CUTOFF || mr == PK_DST_RESO) && in->flt_mode == PK_FILTER_OFF)
            text(c, 4, y + 4, "THE FILTER IS OFF: FLT, ON INS.", 1, PK_C_WARN);
        else if (mc == PK_SRC_ENV2)
            text(c, 4, y + 4, "ITS A D S R: ON THE ENV PAGE.", 1, PK_C_LABEL);
        else if (mc == PK_SRC_LFO1 || mc == PK_SRC_LFO2)
            text(c, 4, y + 4, "ITS SHAPE AND RATE: ON THE LFO PAGE.", 1, PK_C_LABEL);
        else if (mc == PK_SRC_KEY)
            text(c, 4, y + 4, "THE NOTE PLAYED: + ABOVE C-5, - BELOW.", 1, PK_C_LABEL);
        else
            text(c, 4, y + 4, "A NEW VALUE EACH NOTE.", 1, PK_C_LABEL);
    } else if (i == 15) {
        text(c, 4, y + 4, "K1 AMOUNT  REC CLEAR  EDIT BACK", 1, PK_C_LABEL);
    }
}

void pk_ui_draw_line(const PkUi *ui, const PkSong *song, const PkSeq *seq, int line, uint16_t *buf)
{
    const Canvas c = {buf, pk_ui_line_y(line), pk_ui_line_h(line), ui->colour[song->theme % PK_THEMES], ui};
    fill_rect(&c, 0, c.y0, PK_UI_W, c.h, PK_C_PANEL);
    if (line == 0) {
        draw_header(&c, ui, song, seq);
        return;
    }
    const int i = line - 1;
    switch (ui->screen) {
    case PK_SCR_SONG: draw_song_line(&c, ui, song, seq, i); break;
    case PK_SCR_PHRASE: draw_phrase_line(&c, ui, song, seq, i); break;
    case PK_SCR_INSTRUMENT: draw_instrument_line(&c, ui, song, i); break;
    case PK_PG_ENV: draw_env_page_line(&c, ui, song, i); break;
    case PK_PG_EDIT: draw_edit_line(&c, ui, song, i); break;
    case PK_PG_PROJECT: draw_project_line(&c, ui, song, i); break;
    case PK_PG_HELP: draw_text_page_line(&c, HELP, HELP_LINES, ui->help_top, i); break;
    case PK_PG_MIXER: draw_mixer_line(&c, ui, song, i); break;
    case PK_SCR_DETAIL: draw_detail_line(&c, ui, song, i); break;
    case PK_PG_MATRIX: draw_matrix_line(&c, ui, song, i); break;
    case PK_PG_FX:
        if (ui->fx_detail)
            draw_fx_detail_line(&c, ui, song, i);
        else
            draw_fx_line(&c, ui, song, i);
        break;
    default: draw_lfo_line(&c, ui, song, i); break;
    }
}

/* ------------------------------------------------------------------ input --- */

/* A quick turn moves further: two detents in a frame count double, three or more eight times. */
static int accel(int d)
{
    const int a = d < 0 ? -d : d;
    return a >= 3 ? d * 8 : a == 2 ? d * 2 : d;
}

void pk_ui_say(PkUi *ui, const char *m)
{
    copy_name(ui->message, m, 20);
    ui->message_frames = 90;              /* 1.5 s at 60 frames a second */
}

void pk_ui_tick(PkUi *ui)
{
    if (ui->message_frames)
        ui->message_frames--;
}

static int phrase_empty(const PkSong *s, int p)
{
    for (int i = 0; i < PK_STEPS; i++) {
        const PkStep *st = &s->phrases[p].steps[i];
        if (st->note != PK_NOTE_EMPTY || st->instrument != PK_EMPTY || st->flags || st->cmd)
            return 0;
    }
    return 1;
}

/* The first phrase nothing uses and nothing is in, or -1. */
static int new_phrase(const PkSong *s)
{
    for (int p = 0; p < PK_PHRASES; p++) {
        int used = !phrase_empty(s, p);
        for (int r = 0; r < PK_ROWS && !used; r++)
            for (int t = 0; t < PK_TRACKS && !used; t++)
                used = s->rows[r][t] == p;
        if (!used)
            return p;
    }
    return -1;
}

/* An id turned by d: empty takes the last one used, else it moves, kept in 0..max-1. */
static uint8_t turn_id(uint8_t v, int d, uint8_t last, int max)
{
    if (v >= max)
        return last < max ? last : 0;
    return (uint8_t)ui_clamp(v + d, 0, max - 1);
}

static int page_rows(int screen)
{
    switch (screen) {
    case PK_PG_ENV: return EP_ROWS;
    case PK_PG_EDIT: return ED_ROWS;
    case PK_PG_PROJECT: return PJ_ROWS;
    case PK_PG_FX: return FX_ROWS;
    case PK_PG_LFO: return LF_ROWS;
    default: return 1;
    }
}

static void move_cursor(PkUi *ui, const PkSong *s, int rows, int cols)
{
    switch (ui->screen) {
    case PK_SCR_SONG:
        ui->song_row = (uint8_t)ui_clamp(ui->song_row + rows, 0, PK_ROWS - 1);
        ui->song_track = (uint8_t)ui_clamp(ui->song_track + cols, 0, PK_TRACKS - 1);
        if (ui->song_row < ui->song_top)
            ui->song_top = ui->song_row;
        if (ui->song_row > ui->song_top + 15)
            ui->song_top = (uint8_t)(ui->song_row - 15);
        break;
    case PK_SCR_PHRASE:
        ui->phrase_row = (uint8_t)ui_clamp(ui->phrase_row + rows, 0, PK_STEPS - 1);
        ui->phrase_col = (uint8_t)ui_clamp(ui->phrase_col + cols, 0, PH_COLS - 1);
        break;
    case PK_SCR_INSTRUMENT: {
        const PkInstrument *in = &s->instruments[ui->instrument];
        int row = ui->inst_row;
        const int dir = rows > 0 ? 1 : -1;
        for (int n = rows < 0 ? -rows : rows; n > 0; n--) {
            int next = row + dir;
            while (next >= 0 && next < IR_ROWS && !inst_row_valid(in, next))
                next += dir;
            if (next >= 0 && next < IR_ROWS)
                row = next;
        }
        if (row != ui->inst_row && row == IR_INS)
            ui->inst_col = 0;                    /* back to the instrument, not into its name */
        ui->inst_row = (uint8_t)row;
        ui->inst_col = (uint8_t)ui_clamp(ui->inst_col + cols, 0, (in->type == PK_NONE && row == IR_TYPE ? 1 : inst_cols(in, row)) - 1);
        break;
    }
    case PK_SCR_DETAIL: ui->dtl_row = (uint8_t)ui_clamp(ui->dtl_row + rows, 0, DT_ROWS - 1); break;
    case PK_PG_MATRIX: {
        const PkInstrument *in = &s->instruments[ui->instrument];
        int row = ui->mx_row;
        const int dir = rows > 0 ? 1 : -1;
        for (int n = rows < 0 ? -rows : rows; n > 0; n--) {
            int next = row + dir;
            while (next >= 0 && next < PK_MX_DESTS && !dest_here(in, next))
                next += dir;
            if (next >= 0 && next < PK_MX_DESTS)
                row = next;
        }
        ui->mx_row = (uint8_t)row;
        ui->mx_col = (uint8_t)ui_clamp(ui->mx_col + cols, 0, PK_MX_SOURCES - 1);
        break;
    }
    case PK_PG_HELP:
        ui->help_top = (uint8_t)ui_clamp(ui->help_top + rows, 0, HELP_LINES > 16 ? HELP_LINES - 16 : 0);
        break;
    case PK_PG_MIXER:
        ui->page_col = (uint8_t)ui_clamp(ui->page_col + cols, 0, PK_TRACKS);
        break;
    case PK_PG_FX:
        /* PRESET: the field (the overview's); ALGO: into the field's effect and out again */
        if (!ui->fx_detail)
            ui->page_row = (uint8_t)ui_clamp(ui->page_row + rows, 0, FX_ROWS - 1);
        if (cols > 0 && !ui->fx_detail)
            ui->fx_detail = fx_effect_of(ui->page_row);
        else if (cols < 0)
            ui->fx_detail = FXD_NONE;
        break;
    case PK_PG_PROJECT:
        ui->page_row = (uint8_t)ui_clamp(ui->page_row + rows, 0, PJ_ROWS - 1);
        if (ui->page_row == PJ_NAME)
            ui->page_col = (uint8_t)ui_clamp(ui->page_col + cols, 0, PK_SONG_NAME - 1);
        break;
    default:
        ui->page_row = (uint8_t)ui_clamp(ui->page_row + rows, 0, page_rows(ui->screen) - 1);
        break;
    }
}

static uint8_t clamp_byte(int v) { return (uint8_t)ui_clamp(v, 0, 255); }

/* The envelope from K1..K4. */
static int turn_envelope(PkInstrument *in, const int8_t *enc)
{
    int any = 0;
    if (enc[PK_E_K1]) in->attack = clamp_byte(in->attack + accel(enc[PK_E_K1])), any = 1;
    if (enc[PK_E_K2]) in->decay = clamp_byte(in->decay + accel(enc[PK_E_K2])), any = 1;
    if (enc[PK_E_K3]) in->sustain = clamp_byte(in->sustain + accel(enc[PK_E_K3])), any = 1;
    if (enc[PK_E_K4]) in->release = clamp_byte(in->release + accel(enc[PK_E_K4])), any = 1;
    return any;
}

/* INSTRUMENT's filter and pitch rows: K1-K4 the row's four values */
static int turn_shared(PkInstrument *in, int row, const int8_t *enc)
{
    const int k1 = enc[PK_E_K1], k2 = enc[PK_E_K2], k3 = enc[PK_E_K3], k4 = enc[PK_E_K4];
    switch (row) {
    case IR_FLT:
        if (k1) in->flt_mode = (uint8_t)ui_clamp(in->flt_mode + k1, PK_FILTER_OFF, PK_FILTER_BAND);
        if (k2) in->flt_cutoff = clamp_byte(in->flt_cutoff + accel(k2));
        if (k3) in->flt_reso = clamp_byte(in->flt_reso + accel(k3));
        if (k4) in->flt_key = clamp_byte(in->flt_key + accel(k4));
        return 1;
    default:
        if (k1) in->pitch_amt = (int8_t)ui_clamp(in->pitch_amt + k1, -48, 48);   /* a semitone a click */
        if (k2) in->pitch_time = clamp_byte(in->pitch_time + accel(k2));
        if (k3) in->glide = clamp_byte(in->glide + accel(k3));
        if (k4) in->pan = (int8_t)ui_clamp(in->pan + accel(k4), -127, 127);
        return 1;
    }
}

/* an LFO's rate turned: free a byte a click (`by`), synced a note value a click */
static uint8_t turn_lfo_rate(uint8_t rate, uint8_t sync, int clicks, int by)
{
    if (!sync)
        return clamp_byte(rate + by);
    const int note = ui_clamp(((int)rate * 22 + 255) / 510 + clicks, 0, 11);
    return (uint8_t)((note * 255 + 5) / 11);
}

/* DTL: the row's knobs */
static int turn_detail(PkUi *ui, PkSong *s, const int8_t *enc)
{
    const int k1 = enc[PK_E_K1], k2 = enc[PK_E_K2], k3 = enc[PK_E_K3], k4 = enc[PK_E_K4];
    PkInstrument *in = &s->instruments[ui->instrument];
    if (in->type == PK_NONE || in->type == PK_MIDI)
        return 0;
    switch (ui->dtl_row) {
    case DT_OSC:
        if (pk_engine_of(in->type) != PK_ENG_WAVES) {
            const EngineUi *const eu = &ENGINE_UI[pk_engine_of(in->type)];
            int any = 0;
            for (int k = 0; k < eu->knobs; k++) {
                const int d = enc[PK_E_K1 + k];
                uint8_t *const b = &in->engine[1 + k];
                if (d && eu->choice == 1 + k)
                    *b = (uint8_t)ui_clamp(*b + d, 0, eu->choices - 1);
                else if (d)
                    *b = eu->is_signed >> k & 1u ? (uint8_t)(int8_t)ui_clamp((int8_t)*b + accel(d), -127, 127) : clamp_byte(*b + accel(d));
                any |= d;
            }
            return any != 0;
        }
        if (k1 && in->type == PK_PULSE)
            in->shape = (uint8_t)ui_clamp(in->shape + accel(k1), 1, 255);
        if (k2) in->engine[PK_WV_SUB] = clamp_byte(in->engine[PK_WV_SUB] + accel(k2));
        if (k3) in->engine[PK_WV_DETUNE] = clamp_byte(in->engine[PK_WV_DETUNE] + accel(k3));
        if (k4) in->engine[PK_WV_FOLD] = clamp_byte(in->engine[PK_WV_FOLD] + accel(k4));
        return 1;
    default:
        if (k1) in->sweep = (int8_t)ui_clamp(in->sweep + accel(k1), -128, 127);
        return k1 != 0;
    }
}

/* the matrix's cell under the cursor: from nothing the first click is +/-40 (something to hear at once) */
static int turn_matrix(const PkUi *ui, PkInstrument *in, int k1)
{
    if (!k1 || !dest_here(in, ui->mx_row))
        return 0;
    int8_t *cell = &in->matrix[ui->mx_col][ui->mx_row];
    *cell = (int8_t)(*cell == 0 ? (k1 > 0 ? 0x40 : -0x40) : ui_clamp(*cell + accel(k1), -127, 127));
    return 1;
}

/* a source's target turned: its amount moves to the next destination the engine has (OFF: none, the amount gone) */
static void turn_target(PkInstrument *in, int src, int clicks)
{
    const int from = source_target(in, src, 0);
    const int amount = from >= 0 ? in->matrix[src][from] : 0x40;
    int to = from;
    const int dir = clicks > 0 ? 1 : -1;
    for (int n = clicks < 0 ? -clicks : clicks; n > 0; n--) {
        int next = to + dir;
        while (next >= 0 && next < PK_MX_DESTS && !dest_here(in, next))
            next += dir;
        if (next >= 0 && next < PK_MX_DESTS && next != from && in->matrix[src][next])
            break;                                         /* one it moves already: no further (past it, TO would show that one) */
        if (next >= -1 && next < PK_MX_DESTS)
            to = next;
    }
    if (to == from)
        return;
    if (from >= 0)
        in->matrix[src][from] = 0;
    if (to >= 0)
        in->matrix[src][to] = (int8_t)amount;
}

/* a source's TO row: K1 what it moves, K2 how much (with no target there is nothing to set) */
static int turn_route(PkInstrument *in, int src, int k1, int k2)
{
    if (k1)
        turn_target(in, src, k1);
    const int t = source_target(in, src, 0);
    if (k2 && t >= 0) {                                    /* (past 0, which would be no target: OFF is K1's) */
        const int a = ui_clamp(in->matrix[src][t] + accel(k2), -127, 127);
        in->matrix[src][t] = (int8_t)(a ? a : k2 > 0 ? 1 : -1);
    }
    return k1 || (k2 && t >= 0);
}

/* an LFO's row: K1 its shape, K2 its rate, K3 free or synced */
static int turn_lfo(uint8_t *shape, uint8_t *rate, uint8_t *sync, int k1, int k2, int k3)
{
    if (k1) *shape = (uint8_t)ui_clamp(*shape + k1, 0, PK_LFO_SHAPES - 1);
    if (k2) *rate = turn_lfo_rate(*rate, *sync, k2, accel(k2));
    if (k3) *sync = (uint8_t)(k3 > 0);
    return k1 || k2 || k3;
}

/* the instrument's number, where a screen has its row */
static int turn_instrument(PkUi *ui, int k1)
{
    ui->instrument = (uint8_t)ui_clamp(ui->instrument + k1, 0, PK_INSTRUMENTS - 1);
    ui->last_instrument = ui->instrument;
    return 0;
}

/* the delay's TIME turned: in ms a byte a click (`by`); with SYNC a note value a click */
static uint8_t turn_delay_time(const PkMix *m, int clicks, int by)
{
    if (!m->delay_sync)
        return clamp_byte(m->delay_time + by);
    const int note = ui_clamp(pk_fx_delay_note(m->delay_time) + clicks, 0, 11);
    return (uint8_t)((note * 255 + 5) / 11);
}

/* a SEND turned: from 00 the first click up is 80 (under ~60 it is hardly heard) */
static uint8_t turn_send(uint8_t send, int clicks, int by) { return send == 0 && clicks > 0 ? 0x80 : clamp_byte(send + by); }

static int command_index(uint8_t cmd)
{
    for (int i = 0; i < PK_COMMANDS; i++)
        if (PK_COMMAND_ORDER[i] == cmd)
            return i;
    return 0;
}

static const char NAME_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";

/* a name's letter turned (the empty ones before it become spaces, those at its end are dropped) */
static void turn_letter(char *name, int n, int at, int clicks)
{
    for (int i = 0; i < at; i++)
        if (!name[i])
            name[i] = ' ';
    const char now = name[at] ? name[at] : ' ';
    int idx = 0;
    for (int i = 0; NAME_CHARS[i]; i++)
        if (NAME_CHARS[i] == now)
            idx = i;
    name[at] = NAME_CHARS[ui_clamp(idx + clicks, 0, (int)sizeof NAME_CHARS - 2)];
    for (int i = n - 1; i >= 0 && (name[i] == ' ' || !name[i]); i--)
        name[i] = 0;
}

/* The knobs K1..K4 on the screen they are turned on. Returns 1 if the song changed. */
static int knobs(PkUi *ui, PkSong *s, const int8_t *enc)
{
    const int k1 = enc[PK_E_K1], k2 = enc[PK_E_K2], k3 = enc[PK_E_K3], k4 = enc[PK_E_K4];
    if (!k1 && !k2 && !k3 && !k4)
        return 0;
    switch (ui->screen) {
    case PK_SCR_SONG: {
        uint8_t *cellp = &s->rows[ui->song_row][ui->song_track];
        const int d = k1 + k2 * 16;
        if (!d)
            return 0;
        if (*cellp < PK_PHRASES && *cellp + d < 0)
            *cellp = PK_EMPTY;                   /* below 00: the cell empty again */
        else
            *cellp = turn_id(*cellp, d, ui->last_phrase, PK_PHRASES);
        if (*cellp < PK_PHRASES)
            ui->last_phrase = *cellp;
        return 1;
    }
    case PK_SCR_PHRASE: {
        PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
        /* K1 the field under the cursor; K2 the volume, K3 the command, K4 its value, wherever it is. An empty field takes
         * the value used last; the instrument or the volume turned below 00 is empty again */
        const int col = ui->phrase_col;
        const int vol = k2 + (col == PH_VOL ? k1 : 0), cmd = k3 + (col == PH_CMD ? k1 : 0), val = k4 + (col == PH_VAL ? k1 : 0);
        if (k1 && col == PH_NOTE) {
            st->note = st->note < PK_NOTES ? (uint8_t)ui_clamp(st->note + k1, 0, PK_NOTES - 1) : ui->last_note;
            ui->last_note = st->note;
            if (st->instrument >= PK_INSTRUMENTS)
                st->instrument = ui->last_instrument;
        }
        if (k1 && col == PH_INST) {
            if (st->instrument < PK_INSTRUMENTS && st->instrument + k1 < 0) {
                st->instrument = PK_EMPTY;
            } else {
                st->instrument = turn_id(st->instrument, k1, ui->last_instrument, PK_INSTRUMENTS);
                ui->last_instrument = st->instrument;
            }
        }
        if (vol) {
            if ((st->flags & PK_HAS_VOLUME) && st->volume + accel(vol) < 0) {
                st->flags &= (uint8_t)~PK_HAS_VOLUME;
                st->volume = 0;
            } else {
                st->volume = (st->flags & PK_HAS_VOLUME) ? clamp_byte(st->volume + accel(vol)) : ui->last_volume;
                st->flags |= PK_HAS_VOLUME;
                ui->last_volume = st->volume;
            }
        }
        if (cmd) {
            const int i = ui_clamp(command_index(st->cmd) + cmd, 0, PK_COMMANDS - 1);
            st->cmd = PK_COMMAND_ORDER[i];
            if (st->cmd)
                ui->last_cmd = st->cmd;
            else
                st->cmd_value = 0;
        }
        if (val) {
            if (!st->cmd)
                st->cmd = ui->last_cmd;
            st->cmd_value = clamp_byte(st->cmd_value + accel(val));
        }
        return 1;
    }
    case PK_SCR_INSTRUMENT: {
        PkInstrument *in = &s->instruments[ui->instrument];
        if (!inst_row_valid(in, ui->inst_row))
            ui->inst_row = IR_INS, ui->inst_col = 0;       /* (an instrument without an engine, chosen elsewhere) */
        if (ui->inst_row == IR_FLT || ui->inst_row == IR_PITCH)
            return turn_shared(in, ui->inst_row, enc);
        if (!k1)
            return 0;
        switch (ui->inst_row) {
        case IR_INS:
            if (!ui->inst_col)
                return turn_instrument(ui, k1);
            turn_letter(in->name, PK_NAME, ui->inst_col - 1, k1);
            return 1;
        case IR_TYPE:
            if (ui->inst_col == 1) {
                in->volume = clamp_byte(in->volume + accel(k1));
            } else {
                /* MIDI OUT comes before NONE: the last of them, shown as if it were -1 */
                const int at = pk_engine_of(in->type) == PK_ENG_MIDI ? -1 : pk_engine_of(in->type);
                const int to = ui_clamp(at + k1, -1, PK_ENG_MIDI - 1), eng = to < 0 ? PK_ENG_MIDI : to;
                if (eng != pk_engine_of(in->type)) {
                    const uint8_t type = pk_engine_type((uint8_t)eng);
                    /* a new engine starts from its defaults: its own settings and the matrix's engine rows; what
                     * every engine shares (envelope, filter, LFOs, the matrix's other rows) and the name stay */
                    const PkInstrument fresh = pk_instrument(type, 0);
                    if (in->type == PK_WINDS)
                        pk_winds_shared(in, 0);
                    in->type = type;
                    in->shape = fresh.shape;
                    in->sweep = 0;
                    for (int i = 0; i < PK_ENGINE_BYTES; i++)
                        in->engine[i] = fresh.engine[i];
                    for (int k = 0; k < PK_MX_SOURCES; k++)
                        in->matrix[k][PK_DST_ENG1] = in->matrix[k][PK_DST_ENG2] = 0;
                    pk_instrument_fill(in);            /* (an empty slot: those at their defaults too) */
                    if (type == PK_WINDS)
                        pk_winds_shared(in, 1);
                }
            }
            return 1;
        case IR_SHAPE:
            if (in->type == PK_SHARK) {
                in->engine[PK_SH_SAWS] = (uint8_t)ui_clamp(pk_shark_saws(in) + 2 * k1, 1, PK_SH_MAX);
                return 1;
            }
            if (in->type == PK_DRUMS && ui->inst_col == 1) {
                in->engine[PK_DM_DRUM] = (uint8_t)ui_clamp(in->engine[PK_DM_DRUM] + k1, 0, PK_DRUM_SOUNDS);
                return 1;
            }
            if (ENGINE_UI[pk_engine_of(in->type)].firsts) {
                const int last = ENGINE_UI[pk_engine_of(in->type)].firsts - 1;
                const uint8_t was = in->engine[0];
                in->engine[0] = (uint8_t)ui_clamp(ui_clamp(in->engine[0], 0, last) + k1, 0, last);
                if (in->type == PK_WINDS && in->engine[0] != was)
                    pk_winds_sound(in, in->engine[0]);
                return 1;
            }
            set_wave(in, ui_clamp(wave_index(in) + k1, 0, WAVES_WAVES - 1));
            return 1;
        case IR_FINE:
            if (ui->inst_col == 0)
                in->fine = (int8_t)ui_clamp(in->fine + accel(k1), -128, 127);
            else
                in->crush = (uint8_t)ui_clamp(in->crush + k1, 0, 15);
            return 1;
        default: return 0;
        }
    }
    case PK_PG_ENV: {
        PkInstrument *in = &s->instruments[ui->instrument];
        switch (ui->page_row) {
        case EP_INS: return turn_instrument(ui, k1);
        case EP_ENV1: return turn_envelope(in, enc);
        case EP_REPEAT:
            if (k1)
                in->repeat = (uint8_t)(k1 > 0);
            return k1 != 0;
        case EP_ENV2:
            in->env2_a = clamp_byte(in->env2_a + accel(k1));
            in->env2_d = clamp_byte(in->env2_d + accel(k2));
            in->env2_s = clamp_byte(in->env2_s + accel(k3));
            in->env2_r = clamp_byte(in->env2_r + accel(k4));
            return 1;
        default: return turn_route(in, PK_SRC_ENV2, k1, k2);
        }
    }
    case PK_PG_MIXER: {
        const int t = ui->page_col;
        if (t < PK_TRACKS) {
            if (k1) s->mix.volume[t] = clamp_byte(s->mix.volume[t] + accel(k1));
            if (k2) s->mix.pan[t] = clamp_byte(s->mix.pan[t] + accel(k2));
            if (k3) s->mix.mute = (uint8_t)(k3 > 0 ? s->mix.mute | (1u << t) : s->mix.mute & ~(1u << t));
        } else if (k1) {
            s->mix.master = clamp_byte(s->mix.master + accel(k1));
        }
        if (k4)
            s->mix.master = clamp_byte(s->mix.master + accel(k4));
        return 1;
    }
    case PK_PG_FX: {
        PkMix *m = &s->mix;
        const int t = ui->page_col;
        if (ui->fx_detail == FXD_FILTER) {          /* a click a step */
            m->filter[t] = (uint8_t)ui_clamp(m->filter[t] + k1, PK_FILTER_OFF, PK_FILTER_BAND);
            m->cutoff[t] = clamp_byte(m->cutoff[t] + k2);
            m->resonance[t] = clamp_byte(m->resonance[t] + k3);
            return 1;
        }
        if (ui->fx_detail == FXD_DRIVE) {
            m->drive[t] = clamp_byte(m->drive[t] + k1);
            m->tone[t] = clamp_byte(m->tone[t] + k2);
            m->drive_mix[t] = clamp_byte(m->drive_mix[t] + k3);
            m->drive_out[t] = clamp_byte(m->drive_out[t] + k4);
            return 1;
        }
        if (ui->fx_detail == FXD_DELAY) {
            m->send[t] = turn_send(m->send[t], k1, k1);
            m->delay_time = turn_delay_time(m, k2, k2);
            m->delay_feedback = clamp_byte(m->delay_feedback + k3);
            m->delay_tone = clamp_byte(m->delay_tone + k4);
            return 1;
        }
        if (!k1)
            return 0;
        switch (ui->page_row) {
        case FX_MODE: m->filter[t] = (uint8_t)ui_clamp(m->filter[t] + k1, PK_FILTER_OFF, PK_FILTER_BAND); break;
        case FX_CUTOFF: m->cutoff[t] = clamp_byte(m->cutoff[t] + accel(k1)); break;
        case FX_RESO: m->resonance[t] = clamp_byte(m->resonance[t] + accel(k1)); break;
        case FX_DRIVE: m->drive[t] = clamp_byte(m->drive[t] + accel(k1)); break;
        case FX_TONE: m->tone[t] = clamp_byte(m->tone[t] + accel(k1)); break;
        case FX_SEND: m->send[t] = turn_send(m->send[t], k1, accel(k1)); break;
        case FX_TIME: m->delay_time = turn_delay_time(m, k1, accel(k1)); break;
        case FX_FEEDBACK: m->delay_feedback = clamp_byte(m->delay_feedback + accel(k1)); break;
        case FX_DTONE: m->delay_tone = clamp_byte(m->delay_tone + accel(k1)); break;
        default: m->delay_return = clamp_byte(m->delay_return + accel(k1)); break;
        }
        return 1;
    }
    case PK_PG_LFO: {
        PkInstrument *in = &s->instruments[ui->instrument];
        switch (ui->page_row) {
        case LF_INS: return turn_instrument(ui, k1);
        case LF_LFO1: return turn_lfo(&in->lfo_shape, &in->lfo_rate, &in->lfo_sync, k1, k2, k3);
        case LF_TO1: return turn_route(in, PK_SRC_LFO1, k1, k2);
        case LF_LFO2: return turn_lfo(&in->lfo2_shape, &in->lfo2_rate, &in->lfo2_sync, k1, k2, k3);
        default: return turn_route(in, PK_SRC_LFO2, k1, k2);
        }
    }
    case PK_PG_PROJECT:
        if (!k1 && !k2)
            return 0;
        switch (ui->page_row) {
        case PJ_NAME: turn_letter(s->name, PK_SONG_NAME, ui->page_col, k1); return 1;
        case PJ_TEMPO: s->tempo = (uint16_t)ui_clamp(s->tempo + k1 + k2 * 10, PK_MIN_TEMPO, PK_MAX_TEMPO); return 1;
        case PJ_TRANSPOSE: s->transpose = (int8_t)ui_clamp(s->transpose + k1 + k2 * 12, -128, 127); return 1;
        case PJ_THEME: s->theme = (uint8_t)ui_clamp(s->theme + k1, 0, PK_THEMES - 1); return 1;
        case PJ_SLOT: ui->slot = (uint8_t)ui_clamp(ui->slot + k1, 0, PK_SLOTS - 1); return 0;
        default: return 0;
        }
    case PK_SCR_DETAIL: return turn_detail(ui, s, enc);
    case PK_PG_MATRIX: return turn_matrix(ui, &s->instruments[ui->instrument], k1);
    case PK_PG_EDIT:
        if (ui->page_row == ED_PHRASE && k1) {
            ui->phrase = (uint8_t)ui_clamp(ui->phrase + k1, 0, PK_PHRASES - 1);
            return 0;
        }
        if (ui->page_row == ED_TRANSPOSE && (k1 || k2)) {
            for (int i = 0; i < PK_STEPS; i++) {
                PkStep *st = &s->phrases[ui->phrase].steps[i];
                if (st->note < PK_NOTES)
                    st->note = (uint8_t)ui_clamp(st->note + k1 + k2 * 12, 0, PK_NOTES - 1);
            }
            return 1;
        }
        return 0;
    default: return 0;
    }
}

/* REC: the field under the cursor emptied (an empty note: OFF). */
static int clear(PkUi *ui, PkSong *s)
{
    switch (ui->screen) {
    case PK_SCR_SONG: s->rows[ui->song_row][ui->song_track] = PK_EMPTY; return 1;
    case PK_SCR_PHRASE: {
        PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
        switch (ui->phrase_col) {
        case PH_NOTE: st->note = st->note == PK_NOTE_EMPTY ? PK_NOTE_OFF : PK_NOTE_EMPTY; break;
        case PH_INST: st->instrument = PK_EMPTY; break;
        case PH_VOL: st->flags &= (uint8_t)~PK_HAS_VOLUME; st->volume = 0; break;
        default: st->cmd = PK_CMD_NONE; st->cmd_value = 0; break;
        }
        return 1;
    }
    case PK_PG_MATRIX: {
        PkInstrument *in = &s->instruments[ui->instrument];
        const int was = in->matrix[ui->mx_col][ui->mx_row];
        in->matrix[ui->mx_col][ui->mx_row] = 0;
        return was != 0;
    }
    default: return 0;
    }
}

static void open_page(PkUi *ui, int page)
{
    if (ui->screen == page) {
        ui->screen = ui->tab;                    /* pressed again: back to the tab */
        return;
    }
    if (ui->screen < PK_TABS)
        ui->tab = ui->screen;
    ui->screen = (uint8_t)page;
    ui->page_col = 0;
    ui->page_row = page == PK_PG_ENV ? EP_ENV1 : page == PK_PG_LFO ? LF_LFO1 : 0;   /* (past the instrument's row) */
    ui->fx_detail = FXD_NONE;
    if (page == PK_PG_FX)
        ui->page_col = ui->tab == PK_SCR_SONG ? ui->song_track : ui->track;
}

static void go_tab(PkUi *ui, int tab)
{
    ui->screen = (uint8_t)tab;
    ui->tab = (uint8_t)tab;
}

/* SEL: open what is under the cursor, or do the page row's action. */
static void select_button(PkUi *ui, PkSong *s, PkUiOut *out)
{
    switch (ui->screen) {
    case PK_SCR_SONG: {
        uint8_t *cellp = &s->rows[ui->song_row][ui->song_track];
        if (*cellp >= PK_PHRASES) {
            const int p = new_phrase(s);
            if (p < 0) {
                pk_ui_say(ui, "NO FREE PHRASE");
                return;
            }
            *cellp = (uint8_t)p;
            out->edited = 1;
        }
        ui->phrase = *cellp;
        ui->last_phrase = *cellp;
        ui->track = ui->song_track;
        ui->phrase_row = 0;
        go_tab(ui, PK_SCR_PHRASE);
        break;
    }
    case PK_SCR_PHRASE: {
        const PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
        ui->instrument = st->instrument < PK_INSTRUMENTS ? st->instrument : ui->last_instrument;
        ui->inst_row = IR_INS;
        go_tab(ui, PK_SCR_INSTRUMENT);
        break;
    }
    case PK_PG_PROJECT:
        if (ui->page_row == PJ_SAVE)
            out->save = (uint8_t)(1 + ui->slot);
        else if (ui->page_row == PJ_LOAD)
            out->load = (uint8_t)(1 + ui->slot);
        else if (ui->page_row == PJ_NEW)
            out->clear = 1;
        break;
    case PK_PG_FX:
        if (ui->fx_detail == FXD_DELAY || (!ui->fx_detail && ui->page_row == FX_TIME)) {
            s->mix.delay_sync = (uint8_t)!s->mix.delay_sync;   /* SEL: ms <-> a note value at the tempo */
            out->edited = 1;
        }
        break;
    case PK_PG_EDIT: {
        PkPhrase *ph = &s->phrases[ui->phrase];
        if (ui->page_row == ED_CLONE) {
            const int p = new_phrase(s);
            if (p < 0) {
                pk_ui_say(ui, "NO FREE PHRASE");
                return;
            }
            s->phrases[p] = *ph;
            /* the song cell that opened it now plays the clone */
            if (s->rows[ui->song_row][ui->song_track] == ui->phrase)
                s->rows[ui->song_row][ui->song_track] = (uint8_t)p;
            ui->phrase = (uint8_t)p;
            out->edited = 1;
            pk_ui_say(ui, "CLONED");
        } else if (ui->page_row == ED_CLEAR) {
            for (int i = 0; i < PK_STEPS; i++) {
                pk_zero(&ph->steps[i], sizeof ph->steps[i]);
                ph->steps[i].note = PK_NOTE_EMPTY;
                ph->steps[i].instrument = PK_EMPTY;
            }
            out->edited = 1;
            pk_ui_say(ui, "CLEARED");
        } else if (ui->page_row == ED_COPY) {
            ui->clip = *ph;
            ui->has_clip = 1;
            pk_ui_say(ui, "COPIED");
        } else if (ui->page_row == ED_PASTE && ui->has_clip) {
            *ph = ui->clip;
            out->edited = 1;
            pk_ui_say(ui, "PASTED");
        }
        break;
    }
    default: break;
    }
}

/* What PLAY plays: the tab the screen belongs to (a page: the tab it was opened from; HELP: the screen under it).
 * SONG plays the song; PHRASE and INSTRUMENT loop the phrase. */
static int play_target(const PkUi *ui)
{
    int from = ui->screen == PK_PG_HELP ? ui->help_from : ui->screen;
    if (from >= PK_TABS)
        from = ui->tab;
    return from == PK_SCR_SONG ? PK_SCR_SONG : PK_SCR_PHRASE;
}

/* the track a key's note is heard through: the one the screen is about */
static uint8_t key_track(const PkUi *ui)
{
    if ((ui->screen == PK_PG_FX || ui->screen == PK_PG_MIXER) && ui->page_col < PK_TRACKS)
        return ui->page_col;
    return ui->tab == PK_SCR_SONG ? ui->song_track : ui->track;
}

PkUiOut pk_ui_input(PkUi *ui, PkSong *s, const PkSeq *seq, const PkInput *in)
{
    PkUiOut out;
    pk_zero(&out, sizeof out);
    out.note = -1;
    const uint32_t p = in->pressed;

    /* SELECT knob: the tabs (from a page, back to them) */
    if (in->enc[PK_E_TAB] && ui->screen == PK_PG_FX) {
        ui->page_col = (uint8_t)ui_clamp(ui->page_col + in->enc[PK_E_TAB], 0, PK_TRACKS - 1);   /* FX: the track */
    } else if (in->enc[PK_E_TAB]) {
        const int to = ui->screen < PK_TABS ? ((ui->screen + in->enc[PK_E_TAB]) % PK_TABS + PK_TABS) % PK_TABS
                                            : ui->tab;
        /* SONG -> PHRASE, however many clicks it took: the phrase under the song's cursor, as SEL would (an empty
         * cell: the phrase shown before) */
        const uint8_t cell = s->rows[ui->song_row][ui->song_track];
        if (ui->screen == PK_SCR_SONG && to == PK_SCR_PHRASE && cell < PK_PHRASES) {
            if (cell != ui->phrase)
                ui->phrase_row = 0;
            ui->phrase = cell;
            ui->last_phrase = cell;
            ui->track = ui->song_track;
        }
        if (ui->screen < PK_TABS)
            go_tab(ui, to);
        else
            go_tab(ui, ui->tab);
    }
    if (in->enc[PK_E_ROW] || in->enc[PK_E_COL])
        move_cursor(ui, s, in->enc[PK_E_ROW], in->enc[PK_E_COL]);
    out.edited |= (uint8_t)knobs(ui, s, in->enc);

    if (p & (1u << PK_B_SEL))
        select_button(ui, s, &out);
    if (p & (1u << PK_B_HOME))
        go_tab(ui, PK_SCR_SONG);
    if (p & (1u << PK_B_GLO))
        open_page(ui, PK_PG_PROJECT);
    if (p & (1u << PK_B_FX))
        open_page(ui, PK_PG_FX);
    if (p & (1u << PK_B_ENV))
        open_page(ui, PK_PG_ENV);
    if (p & (1u << PK_B_LFO))
        open_page(ui, PK_PG_LFO);
    if (p & (1u << PK_B_EDIT))
        open_page(ui, ui->screen == PK_SCR_INSTRUMENT || ui->screen == PK_SCR_DETAIL || ui->screen == PK_PG_MATRIX
                          ? PK_PG_MATRIX : PK_PG_EDIT);
    if (p & (1u << PK_B_ARP)) {
        /* HELP over any screen, at the part about it; ARP again: that screen, its cursor as it was */
        if (ui->screen == PK_PG_HELP) {
            ui->screen = ui->help_from;
        } else {
            ui->help_from = ui->screen;
            ui->help_top = (uint8_t)help_section(ui->screen);
            ui->screen = PK_PG_HELP;
        }
    }
    if (p & (1u << PK_B_SEQ))
        open_page(ui, PK_PG_MIXER);
    if (p & (1u << PK_B_SAVE))
        out.save = (uint8_t)(1 + ui->slot);
    if (p & (1u << PK_B_REC))
        out.edited |= (uint8_t)clear(ui, s);
    if (p & (1u << PK_B_OCTDN))
        ui->octave = (int8_t)ui_clamp(ui->octave - 1, 0, 8);
    if (p & (1u << PK_B_OCTUP))
        ui->octave = (int8_t)ui_clamp(ui->octave + 1, 0, 8);

    if (p & (1u << PK_B_PLAY)) {
        if (seq && pk_seq_playing(seq)) {
            out.play = PK_DO_STOP;
        } else if (play_target(ui) != PK_SCR_SONG) {
            out.play = PK_DO_PHRASE;
            out.track = ui->track;
            out.id = ui->phrase;
        } else {
            out.play = PK_DO_SONG;
            out.id = ui->song_row;
        }
    }

    /* the sounding key let go (whatever else this frame did): its note released, before any new one starts */
    if (ui->sounding_key >= 0 && (in->keys_up >> ui->sounding_key & 1u)) {
        out.release = 1;
        ui->sounding_key = -1;
    }
    if (in->key_down >= 0) {
        const int note = ui_clamp(ui->octave * 12 + 5 + in->key_down, 0, PK_NOTES - 1);
        uint8_t inst = ui->screen == PK_SCR_INSTRUMENT || ui->screen == PK_PG_ENV || ui->screen == PK_PG_LFO ||
                       ui->screen == PK_SCR_DETAIL || ui->screen == PK_PG_MATRIX
                           ? ui->instrument : ui->last_instrument;
        if (ui->screen == PK_SCR_PHRASE) {
            PkStep *st = &s->phrases[ui->phrase].steps[ui->phrase_row];
            st->note = (uint8_t)note;
            if (st->instrument >= PK_INSTRUMENTS)
                st->instrument = ui->last_instrument;
            inst = st->instrument;
            ui->phrase_row = (uint8_t)((ui->phrase_row + 1) % PK_STEPS);
            out.edited = 1;
        }
        ui->last_note = (uint8_t)note;
        out.note = (int16_t)note;
        out.instrument = inst;
        out.note_track = key_track(ui);
        ui->sounding_key = in->key_down;
    }
    return out;
}
