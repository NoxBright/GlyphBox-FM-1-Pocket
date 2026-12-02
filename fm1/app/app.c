/* SPDX-License-Identifier: MIT */
/* GlyphBox for the M-VAVE FM-1, on fm1-base: the Pocket engine (fm1/core) and its screens (fm1/ui). The main loop
 * reads the controls into the screens and draws the lines that changed; the audio interrupt runs the engine and
 * takes the screens' requests (play, stop, a note to hear) from a mailbox.
 * Part of fm1-base's unity build, after the platform (plat.h, gfx.c's RGB, lcd_blit and lcd_sync are in scope). */
#include "torrent.inc"                   /* TORRENT[95][7], from assets/fonts/torrent_6x7.h (fm1.toml gen) */
#include "../core/pocket.h"
#include "../ui/pk_ui.h"
#include "../core/pk_file.h"
#include "../core/pk_song.c"
#include "../core/pk_seq.c"
#include "../core/pk_voice.c"
#include "../core/pk_engine.c"
#include "../core/pk_file.c"
#include "../ui/pk_ui.c"

/* ----------------------------------------------------------------- engine --- */
static PkSong song;
static PkEngine engine;
static PkVoice audition;
static int16_t waves[PK_WAVES_LEN] PLAT_POOL;   /* the WAVE instrument's tables, built at boot */
static int16_t delay_line[2 * PK_DELAY_FRAMES(44100)] PLAT_POOL;   /* the delay bus (500 ms, stereo) */
static float mix[2u * APP_BLOCK];
static PkUi ui;

/* The mailbox: the main loop fills it, the audio interrupt takes it (a request is whole once `seq` moves). */
static volatile struct {
    uint8_t play, play_track, play_id;           /* PK_DO_* */
    int16_t note;                                /* a note to hear, or -1 */
    uint8_t note_instrument;
    uint8_t release;
    uint32_t seq;
} req;
static uint32_t req_taken;

static void take_requests(void)
{
    if (req.seq == req_taken)
        return;
    req_taken = req.seq;
    switch (req.play) {
    case PK_DO_STOP: pk_seq_stop(&engine.seq); break;
    case PK_DO_SONG: pk_seq_play(&engine.seq, &song, req.play_id); break;
    case PK_DO_PHRASE: pk_seq_play_phrase(&engine.seq, &song, req.play_track, req.play_id); break;
    default: break;
    }
    if (req.note >= 0)
        pk_voice_start(&audition, &song.instruments[req.note_instrument], (uint8_t)req.note, pk_volume_gain(0xC0),
                       44100u, waves, 44100.0f * 60.0f / (float)song.tempo);
    else if (req.release)
        pk_voice_release(&audition);
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    take_requests();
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

/* ------------------------------------------------------------------ songs --- */
/* Four slots in the flash's data area from its start, two 16 KiB copies each (pk_file.h): 0x97000..0xB6FFF, below
 * fm1-base's store objects (APP_STORE_MAP, 0xDC000). */
#define SONGS_BASE 0x97000u
_Static_assert(SONGS_BASE >= PLAT_DATA_LO && SONGS_BASE + PK_STORE_BYTES <= 0xDC000u, "the songs' slots");
_Static_assert(PK_STORE_SLOTS == PK_SLOTS, "a slot on the screens is a slot in the flash");
static const PkFlash flash = {plat_data, plat_data_erase, plat_data_write};
static int song_slot;                            /* the slot the song came from (or SAVE goes to) */

/* the slot's song into `song` (the audio interrupt kept out while it changes): 0, or -1 if none */
static int load_slot(int slot)
{
    uint32_t n = 0;
    const uint8_t *bytes = pk_store_song(&flash, SONGS_BASE, slot, &n);
    if (!bytes)
        return -1;
    const uint32_t f = plat_lock();
    pk_seq_stop(&engine.seq);
    pk_engine_panic(&engine);
    audition.active = 0;
    const int rc = pk_song_read(&song, bytes, n);
    plat_unlock(f);
    if (rc == 0)
        song_slot = slot;
    return rc;
}

static void refresh_slots(void)
{
    ui.slot_used = 0;
    for (int i = 0; i < PK_SLOTS; i++) {
        uint32_t n = 0;
        const uint8_t *bytes = pk_store_song(&flash, SONGS_BASE, i, &n);
        ui.slot_name[i][0] = 0;
        if (bytes && pk_song_read_name(bytes, n, ui.slot_name[i]) == 0)
            ui.slot_used |= (uint8_t)(1u << i);
    }
}

static void save_slot(int slot)
{
    char m[21] = "SAVED TO SLOT 1";
    if (pk_store_save(&flash, SONGS_BASE, slot, &song) == 0) {
        song_slot = slot;
        m[14] = (char)('1' + slot);
        pk_ui_say(&ui, m);
    } else {
        pk_ui_say(&ui, "SAVE FAILED");
    }
    refresh_slots();
}

void app_init(void)
{
    pk_waves_build(waves);
    pk_song_demo(&song);
    pk_engine_init(&engine, 44100u, waves);
    pk_engine_set_delay(&engine, delay_line, PK_DELAY_FRAMES(44100));
    const int last = pk_store_latest(&flash, SONGS_BASE);   /* the song saved last, else the demo */
    if (last >= 0)
        load_slot(last);
}

/* --------------------------------------------------------------------- UI --- */
static uint16_t line_px[PK_UI_W * PK_UI_HEADER_H];
static uint32_t line_hash[PK_UI_LINES];
static uint32_t held_keys, held_buttons;

void app_say(const char *a, const char *b)       /* the platform's messages: in the header for a moment */
{
    char m[21];
    int i = 0;
    for (; i < 20 && a && a[i]; i++)
        m[i] = a[i];
    if (b && b[0] && i < 19)
        m[i++] = ' ';
    for (int j = 0; i < 20 && b && b[j]; j++)
        m[i++] = b[j];
    m[i] = 0;
    pk_ui_say(&ui, m);
}

static void input(void)
{
    PkInput in;
    pk_zero(&in, sizeof in);
    in.key_down = in.key_up = -1;
    const uint32_t keys = plat_keys(), buttons = plat_buttons();
    in.pressed = buttons & ~held_buttons;
    for (int i = 0; i < PK_E_COUNT && i < NE; i++) {
        const int32_t d = plat_enc(i);
        in.enc[i] = (int8_t)(d > 100 ? 100 : d < -100 ? -100 : d);
    }
    const uint32_t down = keys & ~held_keys, up = held_keys & ~keys;
    for (int k = 0; k < NKEYS; k++) {
        if (in.key_down < 0 && (down >> k & 1u))
            in.key_down = (int8_t)k;
        if (in.key_up < 0 && (up >> k & 1u))
            in.key_up = (int8_t)k;
    }
    held_keys = keys;
    held_buttons = buttons;
    const PkUiOut out = pk_ui_input(&ui, &song, &engine.seq, &in);
    if (out.save)
        save_slot(out.save - 1);
    if (out.load) {
        char m[21] = "LOADED SLOT 1";
        m[12] = (char)('1' + out.load - 1);
        if (load_slot(out.load - 1) == 0) {
            pk_ui_say(&ui, m);
        } else {
            pk_ui_say(&ui, "THAT SLOT IS EMPTY");   /* (or its copies are both damaged: no song to read) */
        }
    }
    if (out.clear) {
        /* a new song keeps the instruments; nothing plays on */
        static PkInstrument keep[PK_INSTRUMENTS];
        for (int i = 0; i < PK_INSTRUMENTS; i++)
            keep[i] = song.instruments[i];
        req.play = PK_DO_STOP;
        req.note = -1;
        req.release = 1;
        req.seq++;
        pk_song_clear(&song);
        for (int i = 0; i < PK_INSTRUMENTS; i++)
            song.instruments[i] = keep[i];
        pk_ui_say(&ui, "NEW SONG");
    }
    if (out.play || out.note >= 0 || out.release) {
        req.play = out.play;
        req.play_track = out.track;
        req.play_id = out.id;
        req.note = out.note;
        req.note_instrument = out.instrument;
        req.release = out.release;
        req.seq++;                               /* whole now: the interrupt may take it */
    }
    plat_leds(buttons | (pk_seq_playing(&engine.seq) ? 1u << B_PLAY : 0u), keys);
}

void app_input_only(void) { input(); }

void app_ui_init(void)
{
    pk_ui_init(&ui, TORRENT, waves, 1);          /* the panel takes big-endian RGB565 */
    ui.slot = (uint8_t)song_slot;
    refresh_slots();
    for (int i = 0; i < PK_UI_LINES; i++)
        line_hash[i] = 0xFFFFFFFFu;              /* everything is drawn the first time */
    lcd_fill(0, 0, 240, 240, RGB(14, 22, 25));
    plat_leds(0, 0);
}

static uint32_t hash_line(const uint16_t *px, int n)
{
    uint32_t h = 2166136261u;                    /* FNV-1a over the pixels */
    for (int i = 0; i < n; i++)
        h = (h ^ px[i]) * 16777619u;
    return h;
}

void app_frame(void)
{
    input();
    pk_ui_tick(&ui);
    /* the mixer's meters: each track's peak, falling back slowly */
    for (int t = 0; t < PK_TRACKS; t++) {
        const int fall = ui.meter[t] > 6 ? ui.meter[t] - 6 : 0;
        const int peak = engine.peak[t];
        engine.peak[t] = 0;
        ui.meter[t] = (uint8_t)(peak > fall ? peak : fall);
    }
    /* every line drawn into the strip, sent only when its pixels changed (a whole screen takes ~80 ms on the SPI) */
    for (int line = 0; line < PK_UI_LINES; line++) {
        const int h = pk_ui_line_h(line);
        lcd_sync();                              /* the last line's DMA may still be reading the strip */
        pk_ui_draw_line(&ui, &song, &engine.seq, line, line_px);
        const uint32_t hash = hash_line(line_px, PK_UI_W * h);
        if (hash != line_hash[line]) {
            line_hash[line] = hash;
            lcd_blit(0, (uint32_t)pk_ui_line_y(line), PK_UI_W, (uint32_t)h, line_px);
        }
    }
}
