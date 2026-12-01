/* SPDX-License-Identifier: MIT */
/* GlyphBox for the M-VAVE FM-1, on fm1-base: the Pocket engine (fm1/core) playing a demo song. PLAY starts and stops
 * it; the note keys audition the lead; the screen shows the controls and where the song is.
 * Part of fm1-base's unity build, after the platform (plat.h, gfx.c's RGB and lcd_blit are in scope). */
#include "torrent.inc"                   /* TORRENT[95][7], from assets/fonts/torrent_6x7.h (fm1.toml gen) */
#include "../core/pocket.h"
#include "../core/pk_song.c"
#include "../core/pk_seq.c"
#include "../core/pk_voice.c"
#include "../core/pk_engine.c"

/* ----------------------------------------------------------------- engine --- */
static PkSong song;
static PkEngine engine;
static PkVoice audition;
static int16_t waves[PK_WAVES_LEN] PLAT_POOL;   /* the WAVE instrument's tables, built at boot */
static float mix[2u * APP_BLOCK];

/* requests from the main loop, taken by the audio interrupt */
static volatile uint8_t req_play;               /* toggle play */
static volatile int32_t req_note = -1;          /* the audition: a note, or -1 */
static int32_t note_now = -1;

static void demo_song(PkSong *s)
{
    static const uint8_t lead[16] = {72, PK_NOTE_EMPTY, 75, PK_NOTE_EMPTY, 79, PK_NOTE_EMPTY, 77, 75,
                                     PK_NOTE_EMPTY, 72, PK_NOTE_EMPTY, 70, 72, PK_NOTE_EMPTY, PK_NOTE_OFF, PK_NOTE_EMPTY};
    static const uint8_t bass[16] = {36, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 36, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 43,
                                     PK_NOTE_EMPTY, 34, PK_NOTE_EMPTY, PK_NOTE_EMPTY, 34, PK_NOTE_EMPTY, 41,
                                     PK_NOTE_EMPTY, 43};
    pk_song_clear(s);
    s->tempo = 140;
    s->instruments[0] = pk_instrument(PK_PULSE, "LEAD");
    s->instruments[0].shape = 0x40;
    s->instruments[0].decay = 0x50;
    s->instruments[0].sustain = 0xA0;
    s->instruments[1] = pk_instrument(PK_PULSE, "BASS");
    s->instruments[2] = pk_instrument(PK_NOISE, "HAT");
    s->instruments[2].shape = PK_NOISE_SHORT;
    s->instruments[2].decay = 0x18;
    s->instruments[2].sustain = 0x00;
    s->instruments[2].volume = 0x90;
    s->instruments[3] = pk_instrument(PK_WAVE, "PAD");
    s->instruments[3].shape = 1;
    s->instruments[3].attack = 0x40;
    s->instruments[3].release = 0x60;
    s->instruments[3].volume = 0x80;
    for (int i = 0; i < 16; i++) {
        s->phrases[0].steps[i].note = lead[i];
        s->phrases[1].steps[i].note = bass[i];
        s->phrases[2].steps[i].note = (i & 1) ? PK_NOTE_EMPTY : 72;
    }
    s->phrases[0].steps[0].instrument = 0;
    s->phrases[1].steps[0].instrument = 1;
    s->phrases[2].steps[0].instrument = 2;
    s->phrases[3].steps[0].note = 55;
    s->phrases[3].steps[0].instrument = 3;
    s->phrases[3].steps[8].note = PK_NOTE_OFF;
    s->chains[0].steps[0].phrase = 0;            /* each part, then again a fifth up */
    s->chains[0].steps[1].phrase = 0;
    s->chains[0].steps[1].transpose = 7;
    s->chains[1].steps[0].phrase = 1;
    s->chains[1].steps[1].phrase = 1;
    s->chains[1].steps[1].transpose = 7;
    s->chains[2].steps[0].phrase = 2;
    s->chains[3].steps[0].phrase = 3;
    s->chains[3].steps[1].phrase = 3;
    s->chains[3].steps[1].transpose = 7;
    for (int t = 0; t < 4; t++)
        s->rows[0][t] = (uint8_t)t;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    if (req_play) {
        req_play = 0;
        if (pk_seq_playing(&engine.seq))
            pk_seq_stop(&engine.seq);
        else
            pk_seq_play(&engine.seq, &song, 0);
    }
    const int32_t note = req_note;
    if (note != note_now) {
        if (note >= 0)
            pk_voice_start(&audition, &song.instruments[0], (uint8_t)note, pk_volume_gain(0xC0), 44100u, waves);
        else
            pk_voice_release(&audition);
        note_now = note;
    }
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    pk_engine_render(&engine, &song, mix, n);
    pk_voice_render(&audition, mix, n);
    const float gain = (float)master_q12 / 4096.0f * 8388607.0f;   /* 1.0 is 24-bit full scale */
    for (uint32_t i = 0; i < 2u * n; i++) {
        float v = mix[i] * gain;
        v = v > 8388607.0f ? 8388607.0f : v < -8388607.0f ? -8388607.0f : v;
        lr[i] = (int32_t)v;
    }
}

void app_panic(void)
{
    pk_seq_stop(&engine.seq);
    pk_engine_panic(&engine);
    audition.active = 0;
}

void app_init(void)
{
    pk_waves_build(waves);
    demo_song(&song);
    pk_engine_init(&engine, 44100u, waves);
}

/* ----------------------------------------------------------------- drawing --- */
/* A strip of the screen, drawn into and sent whole: 240 x 32 pixels, byte-swapped RGB565 as the panel takes it. */
#define STRIP_H 32u
static uint16_t strip[240u * STRIP_H];

static uint16_t col(uint8_t r, uint8_t g, uint8_t b)
{
    const uint16_t c = RGB(r, g, b);
    return (uint16_t)((c >> 8) | (c << 8));
}

static void strip_fill(uint16_t c)
{
    lcd_sync();                          /* the last strip's DMA may still be reading it: wait before drawing over it */
    for (uint32_t i = 0; i < 240u * STRIP_H; i++)
        strip[i] = c;
}

static void strip_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    for (uint32_t j = y; j < y + h && j < STRIP_H; j++)
        for (uint32_t i = x; i < x + w && i < 240u; i++)
            strip[j * 240u + i] = c;
}

/* Torrent text at scale s (each font pixel s x s), its top-left at (x, y) in the strip; returns the x after it. */
static uint32_t strip_text(uint32_t x, uint32_t y, const char *t, uint32_t s, uint16_t c)
{
    for (; *t; t++, x += 6u * s) {
        const uint32_t ch = (uint8_t)*t;
        if (ch < 0x20u || ch > 0x7Eu)
            continue;
        const uint8_t *g = TORRENT[ch - 0x20u];
        for (uint32_t row = 0; row < 7u; row++)
            for (uint32_t bit = 0; bit < 6u; bit++)
                if (g[row] & (0x80u >> bit))
                    strip_rect(x + bit * s, y + row * s, s, s, c);
    }
    return x;
}

static void strip_send(uint32_t y) { lcd_blit(0, y, 240, STRIP_H, strip); }

static void hex(char *out, uint32_t v, uint32_t digits)
{
    for (uint32_t i = 0; i < digits; i++)
        out[digits - 1u - i] = "0123456789ABCDEF"[(v >> (4u * i)) & 15u];
    out[digits] = 0;
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    uint32_t keys, buttons, buttons_before;
    int32_t turns[NE];
    uint32_t presses;
    char msg[2][24];
    uint32_t msg_until;
    uint8_t redraw;
} ui;

static uint16_t c_bg, c_ink, c_accent, c_dim, c_play;

static void input(void)
{
    const uint32_t keys = plat_keys(), buttons = plat_buttons();
    for (uint32_t i = 0; i < (uint32_t)NE; i++) {
        const int32_t d = plat_enc((int)i);
        if (d) {
            ui.turns[i] += d;
            ui.redraw = 1;
        }
    }
    if (keys != ui.keys || buttons != ui.buttons) {
        ui.presses += (uint32_t)__builtin_popcount((keys & ~ui.keys)) + (uint32_t)__builtin_popcount(buttons & ~ui.buttons);
        ui.keys = keys;
        ui.buttons = buttons;
        ui.redraw = 1;
        int32_t note = -1;
        for (uint32_t k = 0; k < NKEYS; k++)
            if (keys & (1u << k)) {
                note = 41 + (int32_t)k;  /* key 0 is F3: GlyphBox's note 41 (C-0 = 0, A-4 = 57) */
                break;
            }
        if ((buttons & ~ui.buttons_before) & (1u << B_PLAY))
            req_play = 1;
        ui.buttons_before = buttons;
        req_note = note;
        plat_leds(buttons, keys);
    }
}

void app_input_only(void) { input(); }

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1500u;
    ui.redraw = 1;
}

static void draw_header(void)
{
    static const uint8_t bars[8][3] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0},
                                       {255, 0, 255},   {255, 0, 0},   {0, 0, 255},   {0, 0, 0}};
    strip_fill(c_bg);
    for (uint32_t i = 0; i < 8u; i++)
        strip_rect(i * 30u, 0, 30, STRIP_H, col(bars[i][0], bars[i][1], bars[i][2]));
    strip_send(0);
    strip_fill(c_bg);
    strip_text(12, 6, "GLYPHBOX FM-1", 3, c_accent);
    strip_send(40);
    strip_fill(c_bg);
    strip_text(12, 8, "POCKET ENGINE", 2, c_ink);
    strip_send(72);
}

static void draw_body(void)
{
    char t[16];
    uint32_t x;

    strip_fill(c_bg);                     /* the keys and buttons held */
    x = strip_text(12, 2, "KEYS ", 2, c_ink);
    hex(t, ui.keys, 7);
    strip_text(x, 2, t, 2, c_accent);
    x = strip_text(12, 18, "BTNS ", 2, c_ink);
    hex(t, ui.buttons, 4);
    x = strip_text(x, 18, t, 2, c_accent);
    x = strip_text(x + 12, 18, "N ", 2, c_ink);
    hex(t, ui.presses, 4);
    strip_text(x, 18, t, 2, c_accent);
    strip_send(108);

    strip_fill(c_bg);                     /* the encoders: number, sign, count */
    for (uint32_t i = 0; i < (uint32_t)NE; i++) {
        const int32_t v = ui.turns[i];
        t[0] = (char)('0' + i);
        t[1] = v < 0 ? '-' : '+';
        hex(t + 2, (uint32_t)(v < 0 ? -v : v) & 0xFFu, 2);
        strip_text(12 + (i % 4u) * 56u, (i / 4u) * 16u + 2u, t, 2, ui.turns[i] ? c_ink : c_dim);
    }
    strip_send(144);

    strip_fill(c_bg);                     /* the tone, or the platform's last message */
    if (ui.msg_until) {
        x = strip_text(12, 8, ui.msg[0], 2, c_play);
        strip_text(x + 12, 8, ui.msg[1], 2, c_ink);
    } else if (pk_seq_playing(&engine.seq)) {
        const PkTrack *tr = &engine.seq.tracks[0];
        x = strip_text(12, 8, "ROW ", 2, c_ink);
        hex(t, tr->row, 2);
        x = strip_text(x, 8, t, 2, c_play);
        x = strip_text(x + 12, 8, "STEP ", 2, c_ink);
        hex(t, tr->phrase_step, 1);
        strip_text(x, 8, t, 2, c_play);
    } else if (req_note >= 0) {
        static const char *const names[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
        const int32_t nn = req_note;
        x = strip_text(12, 8, "NOTE ", 2, c_ink);
        x = strip_text(x, 8, names[nn % 12], 2, c_play);
        t[0] = (char)('0' + nn / 12);
        t[1] = 0;
        strip_text(x, 8, t, 2, c_play);
    } else {
        strip_text(12, 8, "PLAY: THE DEMO", 2, c_dim);
    }
    strip_send(184);
}

void app_ui_init(void)
{
    c_bg = col(16, 20, 28);
    c_ink = col(236, 236, 236);
    c_accent = col(80, 200, 255);
    c_dim = col(90, 96, 110);
    c_play = col(120, 255, 120);
    lcd_fill(0, 0, 240, 240, RGB(16, 20, 28));   /* (lcd_fill takes plain RGB565 and swaps it itself) */
    draw_header();
    plat_leds(0, 0);
    ui.redraw = 1;
}

void app_frame(void)
{
    input();
    if (ui.msg_until && plat_ms() >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }
    static uint32_t last_pos = 0xFFFFFFFFu;
    const uint32_t pos = pk_seq_playing(&engine.seq)
                             ? (uint32_t)engine.seq.tracks[0].row << 8 | engine.seq.tracks[0].phrase_step
                             : 0xFFFFFFFEu;
    if (pos != last_pos) {
        last_pos = pos;
        ui.redraw = 1;
    }
    if (ui.redraw) {
        ui.redraw = 0;
        draw_body();
    }
}
