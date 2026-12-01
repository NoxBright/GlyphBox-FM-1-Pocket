/* SPDX-License-Identifier: MIT */
/* GlyphBox for the M-VAVE FM-1, on fm1-base: the board test, now on the platform. Colour bars and the Torrent font
 * on the screen, every control as it is read, each held key and button lit, a tone on the lowest note key held.
 * Part of fm1-base's unity build, after the platform (plat.h, gfx.c's RGB and lcd_blit are in scope). */
#include "fastmath.h"
#include "torrent.inc"                   /* TORRENT[95][7], from assets/fonts/torrent_6x7.h (fm1.toml gen) */

/* ------------------------------------------------------------------ voice --- */
static volatile int32_t voice_note = -1; /* MIDI note, -1 = none */
static float voice_phase, voice_level, gain_now;

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    const int32_t note = voice_note;
    const float target = note >= 0 ? 0.25f : 0.0f;
    const float inc = note >= 0 ? 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / 44100.0f : 0.0f;
    const float gain = (float)master_q12 / 4096.0f * 8300000.0f;   /* 24-bit full scale, MASTER's share */
    for (uint32_t i = 0; i < n; i++) {
        voice_level += (target - voice_level) * 0.002f;            /* ~10 ms in and out: no clicks */
        gain_now += (gain - gain_now) * 0.004f;
        voice_phase += inc;
        if (voice_phase >= 1.0f)
            voice_phase -= 1.0f;
        const float s = (4.0f * fm_fabsf(voice_phase - 0.5f) - 1.0f) * voice_level * gain_now;   /* triangle */
        lr[2 * i] = (int32_t)s;
        lr[2 * i + 1] = (int32_t)s;
    }
}

void app_panic(void)
{
    voice_note = -1;
    voice_level = 0.0f;
}

void app_init(void) {}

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
    uint32_t keys, buttons;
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
                note = 53 + (int32_t)k;  /* key 0 is F3, MIDI 53 */
                break;
            }
        voice_note = note;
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
    strip_text(12, 8, "ON FM1-BASE", 2, c_ink);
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
    } else if (voice_note >= 0) {
        static const char *const names[12] = {"C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"};
        x = strip_text(12, 8, "TONE ", 2, c_ink);
        x = strip_text(x, 8, names[voice_note % 12], 2, c_play);
        t[0] = (char)('0' + voice_note / 12 - 1);
        t[1] = 0;
        strip_text(x, 8, t, 2, c_play);
    } else {
        strip_text(12, 8, "PLAY A KEY", 2, c_dim);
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
    if (ui.redraw) {
        ui.redraw = 0;
        draw_body();
    }
}
