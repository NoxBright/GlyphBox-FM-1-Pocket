// SPDX-License-Identifier: MIT
// GlyphBox for the M-VAVE FM-1: the key matrix (HARDWARE.md, Keys). TIMER5 ticks at 10 kHz; each tick reads the
// rows of the column latched on the tick before, then latches the next column and lights its LEDs. Eleven
// ticks make a frame (1.1 ms), on which keys are debounced and encoders decoded.
#include "keys.h"
#include "board.h"
#include "regs.h"

#define COLUMNS 11
#define ROWS 6
#define DEBOUNCE_FRAMES 8  // a key must read the same for this many frames to change
#define REST_FRAMES 23     // about 25 ms still: a position an encoder rests in

// Key id at (row, column), -1 = none. Rows are PA0, PA5, PA6, PA7, PA8, PB7. (fm1-emu, MIT)
static const int8_t keymap[ROWS][COLUMNS] = {
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
    {5, 11, 4, 10, 3, 9, 2, 8, -1, -1, -1},
    {34, 35, 36, 37, 38, 40, 39, 13, 7, 6, 12},
    {23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33},
    {0, 1, 15, 14, 17, 16, 19, 18, 20, 21, 22},
    {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},
};
// Encoder: contact A at (column, row), B at (column, row). (fm1-emu, MIT)
static const uint8_t encmap[ENC_COUNT][4] = {
    {0, 0, 1, 0}, {2, 0, 3, 0}, {8, 1, 9, 1}, {8, 0, 9, 0}, {6, 0, 7, 0}, {4, 0, 5, 0}, {0, 5, 1, 5},
};

typedef struct {
    uint8_t state;  // 0..3, the place in the quadrature sequence
    uint8_t rest;   // a bit per state the encoder has been seen resting in
    uint8_t still;  // frames since the state last changed
    int8_t net;     // transitions since the last step
    int16_t steps;  // clicks not yet taken
} Encoder;

static volatile uint64_t held, pressed, released;
static volatile uint64_t led_on;
static uint8_t frame_rows[COLUMNS]; // a bit per row: closed
static uint8_t column;              // the column latched now
static uint8_t debounce[KEY_COUNT];
static Encoder enc[ENC_COUNT];
static int enc_ready;

static uint8_t read_rows(void)
{
    const uint32_t a = PORT(PA, P_IN);
    const uint32_t b = PORT(PB, P_IN);
    // low = closed
    return (uint8_t)((!(a & 1u)) | (!(a & (1u << 5))) << 1 | (!(a & (1u << 6))) << 2 | (!(a & (1u << 7))) << 3 |
                     (!(a & (1u << 8))) << 4 | (!(b & (1u << 7))) << 5);
}

// Shifts 16 bits into the 595 chain, MSB first, and latches them: bit c low selects column c.
static void latch_column(unsigned c)
{
    const uint32_t bits = 0xFFFFu & ~(1u << c);
    uint32_t out = PORT(PA, P_OUT) & ~((1u << 1) | (1u << 3) | (1u << 4));
    for (int i = 15; i >= 0; --i) {
        const uint32_t ser = ((bits >> i) & 1u) << 4;
        PORT(PA, P_OUT) = out | ser;
        PORT(PA, P_OUT) = out | ser | (1u << 3); // SRCLK rises
    }
    PORT(PA, P_OUT) = out;
    PORT(PA, P_OUT) = out | (1u << 1); // RCLK rises
    PORT(PA, P_OUT) = out;
}

// The LED lines for column c: rows PA5, PA6, PA7, PA8 are lit by PA9, PA10, PH6, PH9.
static void light_column(unsigned c)
{
    const uint64_t on = led_on;
    uint32_t a = PORT(PA, P_OUT) & ~((1u << 9) | (1u << 10));
    uint32_t h = PORT(PH, P_OUT) & ~((1u << 6) | (1u << 9));
    static const uint8_t line_bit[5] = {0, 9, 10, 6, 9};
    for (unsigned row = 1; row <= 4; ++row) {
        const int id = keymap[row][c];
        if (id < 0 || !((on >> id) & 1u)) continue;
        if (row <= 2) {
            a |= 1u << line_bit[row];
        } else {
            h |= 1u << line_bit[row];
        }
    }
    PORT(PA, P_OUT) = a;
    PORT(PH, P_OUT) = h;
}

static void frame_keys(void)
{
    uint64_t now = held;
    for (unsigned row = 0; row < ROWS; ++row) {
        for (unsigned c = 0; c < COLUMNS; ++c) {
            const int id = keymap[row][c];
            if (id < 0) continue;
            const int down = (frame_rows[c] >> row) & 1;
            const int was = (int)((now >> id) & 1u);
            if (down == was) {
                debounce[id] = 0;
            } else if (++debounce[id] >= DEBOUNCE_FRAMES) {
                debounce[id] = 0;
                now ^= 1ull << id;
                if (down) {
                    pressed |= 1ull << id;
                } else {
                    released |= 1ull << id;
                }
            }
        }
    }
    held = now;
}

static void frame_encoders(void)
{
    for (unsigned i = 0; i < ENC_COUNT; ++i) {
        const uint8_t *m = encmap[i];
        const unsigned a = (frame_rows[m[0]] >> m[1]) & 1u;
        const unsigned b = (frame_rows[m[2]] >> m[3]) & 1u;
        // the quadrature sequence: (0,0) (1,0) (1,1) (0,1)
        const uint8_t s = (uint8_t)(a ? (b ? 2 : 1) : (b ? 3 : 0));
        Encoder *e = &enc[i];
        if (!enc_ready) {
            e->state = s;
            e->rest = (uint8_t)(1u << s);
            continue;
        }
        if (s != e->state) {
            const unsigned d = (s - e->state) & 3u;
            if (d == 1) e->net++;
            if (d == 3) e->net--;
            e->state = s;
            e->still = 0;
        } else if (e->still < 255) {
            if (++e->still == REST_FRAMES) e->rest |= (uint8_t)(1u << s);
        }
        // A click ends on a resting position after at least two transitions. Clockwise runs the sequence
        // backwards.
        if (((e->rest >> s) & 1u) && (e->net >= 2 || e->net <= -2)) {
            e->steps += e->net > 0 ? -1 : 1;
            e->net = 0;
        }
    }
    enc_ready = 1;
}

static void ISR timer5_isr(void)
{
    T5_CON |= 1u << 14;
    frame_rows[column] = read_rows();
    if (++column == COLUMNS) {
        column = 0;
        frame_keys();
        frame_encoders();
    }
    latch_column(column);
    light_column(column);
}

void keys_init(void)
{
    // Rows in with pull-ups (PA0, PA5..PA8, PB7); 595 lines PA1, PA3, PA4 and LED lines PA9, PA10, PH6, PH9 out.
    PORT(PA, P_DIR) = (PORT(PA, P_DIR) | 0x1E1u) & ~((1u << 1) | (1u << 3) | (1u << 4) | (1u << 9) | (1u << 10));
    PORT(PA, P_PU) |= 0x1E1u;
    PORT(PA, P_DIE) |= 0x7FBu;
    PORT(PA, P_HD0) |= 0x600u;
    PORT(PA, P_HD) |= 0x600u;
    PORT(PB, P_DIR) |= 1u << 7;
    PORT(PB, P_PU) |= 1u << 7;
    PORT(PB, P_DIE) |= 1u << 7;
    PORT(PH, P_DIR) &= ~((1u << 6) | (1u << 9));
    PORT(PH, P_HD0) |= 0x240u;
    PORT(PH, P_HD) |= 0x240u;

    column = 0;
    latch_column(0);
    T5_CON = 1u << 14;
    T5_CNT = 0;
    T5_PRD = 600; // 6 MHz / 600 = 10 kHz
    irq_install(IRQ_TIMER5, timer5_isr, 4);
    T5_CON = 0x4019;
}

uint64_t keys_held(void) { return held; }

uint64_t keys_take_pressed(void)
{
    irq_off();
    const uint64_t p = pressed;
    pressed = 0;
    irq_on();
    return p;
}

uint64_t keys_take_released(void)
{
    irq_off();
    const uint64_t r = released;
    released = 0;
    irq_on();
    return r;
}

int keys_take_steps(unsigned i)
{
    if (i >= ENC_COUNT) return 0;
    irq_off();
    const int s = enc[i].steps;
    enc[i].steps = 0;
    irq_on();
    return s;
}

void leds_set(uint64_t on) { led_on = on; }
