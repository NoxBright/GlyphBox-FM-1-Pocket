// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1, milestone P0: proves the board layer. Colour bars and the Torrent font on the
// screen, the keys and encoders as they are read, each held key's LED lit, and a tone on each note key.
#include "board/audio.h"
#include "board/board.h"
#include "board/keys.h"
#include "board/lcd.h"
#include "font.inc" // kTorrentGlyphs[95][7], generated from assets/fonts/torrent_6x7.h

static uint16_t fb[LCD_W * LCD_H];

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t c)
{
    for (unsigned j = y; j < y + h && j < LCD_H; ++j) {
        for (unsigned i = x; i < x + w && i < LCD_W; ++i) fb[j * LCD_W + i] = c;
    }
}

// Text in Torrent, each font pixel drawn scale x scale.
static void text(unsigned x, unsigned y, const char *s, unsigned scale, uint16_t c)
{
    for (; *s; ++s, x += 6 * scale) {
        const unsigned ch = (unsigned char)*s;
        if (ch < 0x20 || ch > 0x7E) continue;
        const uint8_t *g = kTorrentGlyphs[ch - 0x20];
        for (unsigned row = 0; row < 7; ++row) {
            for (unsigned col = 0; col < 6; ++col) {
                if (g[row] & (0x80u >> col)) fill(x + col * scale, y + row * scale, scale, scale, c);
            }
        }
    }
}

static void hex(char *out, uint32_t v, unsigned digits)
{
    for (unsigned i = 0; i < digits; ++i) out[digits - 1 - i] = "0123456789ABCDEF"[(v >> (4 * i)) & 15u];
    out[digits] = 0;
}

// The tone: a triangle at the pitch of the lowest note key held.
static volatile uint32_t phase_inc;
static uint32_t phase;
// Phase steps for F3 (MIDI 53) to G5: f / 44100 * 2^32, f = 440 * 2^((m - 69) / 12).
static const uint32_t note_inc[KEY_COUNT - KEY_NOTE0] = {
    17005939u, 18017165u, 19088521u, 20223584u, 21426141u, 22700205u, 24050030u, 25480119u, 26995246u,
    28600467u, 30301139u, 32102938u, 34011878u, 36034330u, 38177043u, 40447168u, 42852281u, 45400411u,
    48100060u, 50960238u, 53990491u, 57200933u, 60602278u, 64205876u, 68023757u, 72068660u, 76354085u,
};

static unsigned bits(uint64_t v)
{
    unsigned n = 0;
    for (; v; v &= v - 1) ++n;
    return n;
}

static void FAST_TEXT render(int32_t *out, unsigned frames)
{
    const uint32_t inc = phase_inc;
    for (unsigned i = 0; i < frames; ++i) {
        int32_t v = 0;
        if (inc) {
            phase += inc;
            const int32_t tri = (int32_t)(phase >> 8);         // 0..2^24
            v = (tri < (1 << 23) ? tri : (1 << 24) - tri) - (1 << 22); // -2^22..2^22
            v /= 2;                                            // about -12 dB
        }
        out[2 * i] = v;
        out[2 * i + 1] = v;
    }
}

int main(void)
{
    lcd_init();
    audio_start(render);
    keys_init();
    irq_on();

    static const uint8_t bars[8][3] = {
        {255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0},
        {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0},
    };
    const uint16_t bg = lcd_rgb(16, 20, 28), ink = lcd_rgb(236, 236, 236), accent = lcd_rgb(80, 200, 255);
    fill(0, 0, LCD_W, LCD_H, bg);
    for (unsigned i = 0; i < 8; ++i) fill(i * 30, 0, 30, 40, lcd_rgb(bars[i][0], bars[i][1], bars[i][2]));
    text(12, 52, "GLYPHBOX FM-1", 3, accent);
    text(12, 80, "P0 BOARD TEST", 2, ink);
    lcd_push(fb, 0, LCD_H - 1);

    int enc_total[ENC_COUNT] = {0};
    uint32_t presses = 0;
    for (;;) {
        presses += bits(keys_take_pressed());
        keys_take_released();
        for (unsigned i = 0; i < ENC_COUNT; ++i) enc_total[i] += keys_take_steps(i);
        const uint64_t held = keys_held();
        leds_set(held);

        uint32_t inc = 0;
        for (unsigned i = KEY_NOTE0; i < KEY_COUNT; ++i) {
            if ((held >> i) & 1u) {
                inc = note_inc[i - KEY_NOTE0];
                break;
            }
        }
        phase_inc = inc;

        char buf[24];
        fill(0, 104, LCD_W, 136, bg);
        text(12, 108, "HELD", 2, ink);
        hex(buf, (uint32_t)(held >> 32), 3);
        text(72, 108, buf, 2, accent);
        hex(buf, (uint32_t)held, 8);
        text(108, 108, buf, 2, accent);
        text(12, 132, "PRESSES", 2, ink);
        hex(buf, presses, 4);
        text(108, 132, buf, 2, accent);
        for (unsigned i = 0; i < ENC_COUNT; ++i) {
            const int v = enc_total[i];
            buf[0] = (char)('0' + i);
            buf[1] = v < 0 ? '-' : '+';
            hex(buf + 2, (uint32_t)(v < 0 ? -v : v) & 0xFFu, 2);
            text(12 + (i % 4) * 56, 160 + (i / 4) * 18, buf, 2, ink);
        }
        text(12, 204, "AUDIO", 2, ink);
        hex(buf, audio_refills(), 6);
        text(84, 204, buf, 2, inc ? lcd_rgb(120, 255, 120) : accent);
        lcd_push(fb, 104, LCD_H - 1);
    }
}
