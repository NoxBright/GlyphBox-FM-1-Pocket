/* SPDX-License-Identifier: MIT */
/* GlyphBox for the M-VAVE FM-1, on fm1-base: the Pocket engine (fm1/core) and its screens (fm1/ui). The main loop
 * reads the controls into the screens and draws the lines that changed; the audio interrupt runs the engine and
 * takes the screens' requests (play, stop, a note to hear) from a queue (core/pk_queue.h: STOP and a key's release
 * never lost).
 * Part of fm1-base's unity build, after the platform (plat.h, gfx.c's RGB, lcd_blit and lcd_sync are in scope). */
#include "torrent.inc"                   /* TORRENT[95][7], from assets/torrent_6x7.h (fm1.toml gen) */
#include "banner.inc"                    /* BANNER, from assets/glyphbox-banner.png (fm1.toml gen) */
#include "waves.inc"                     /* WAVES: the WAVE shapes' tables, read from the flash (fm1.toml gen) */
#include "ceph.inc"                      /* CEPH: its wavetables, the same */
#include "../core/pocket.h"
#include "../ui/pk_ui.h"
#include "../core/pk_file.h"
#include "../core/pk_queue.h"
#include "../core/pk_song.c"
#include "../core/pk_file.c"
#include "../ui/pk_ui.c"

/* ----------------------------------------------------------------- engine --- */
static PkSong song;
static PkEngine engine;
static PkVoice audition;                         /* the keys' note */
static uint8_t audition_instrument;
_Static_assert(sizeof CEPH == 2u * PK_CEPH_LEN, "tools/gen_ceph.py makes the voice's tables");
_Static_assert(sizeof WAVES == 2u * PK_WAVES_LEN, "tools/gen_waves.py makes the engine's tables");
static int16_t delay_line[2 * PK_DELAY_FRAMES(44100)] PLAT_POOL;   /* the delay bus (500 ms, stereo) */
static float mix[2u * APP_BLOCK];
static PkUi ui;

static PkQueue gb_requests;                      /* main loop -> audio interrupt */

/* The audio interrupt: every request waiting, in order, at the start of a block. */
static void take_requests(void)
{
    PkRequest r;
    while (pk_queue_take(&gb_requests, &r)) {
        if (pk_queue_stale(&gb_requests, &r))
            continue;                            /* for the song before a LOAD or NEW SONG */
        switch (r.kind) {
        case PK_REQ_STOP: pk_seq_stop(&engine.seq); break;
        case PK_REQ_SONG: pk_seq_play(&engine.seq, &song, r.id); break;
        case PK_REQ_PHRASE: pk_seq_play_phrase(&engine.seq, &song, r.track, r.id); break;
        case PK_REQ_NOTE:
            if (r.note >= 0 && r.note < PK_NOTES && r.instrument < PK_INSTRUMENTS) {
                audition_instrument = r.instrument;
                pk_voice_restart(&audition, &song.instruments[r.instrument], (uint8_t)r.note, pk_volume_gain(0xC0),
                                 44100u, WAVES, 44100.0f * 60.0f / (float)song.tempo);
            }
            break;
        case PK_REQ_RELEASE: pk_voice_release(&audition); break;
        default: break;
        }
    }
}

static void gb_send(uint8_t kind, uint8_t track, uint8_t id, int16_t note, uint8_t instrument)
{
    PkRequest r;
    r.kind = kind, r.track = track, r.id = id, r.note = note, r.instrument = instrument;
    pk_queue_send(&gb_requests, &r);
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

void app_overload(void) { pk_engine_overload(&engine); }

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
    pk_queue_new_song(&gb_requests);             /* a play or note still queued was for the old song */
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

#if GB_TEST
/* the flash part's JEDEC ID, read once (the platform's own reader, interrupts off as it calls it), for the identity
 * reply (OTA_FLASH_ID, app.h) and PROJECT */
static uint32_t gb_flash;
uint32_t gb_flash_id(void) { return gb_flash; }
#endif

void app_init(void)
{
#if GB_TEST
    {
        const uint32_t f = irq_save();
        gb_flash = FL_FAR(fl_jedec_ram)();
        irq_restore(f);
    }
#endif
    if (GB_RELEASE)
        pk_song_starter(&song);                  /* a release: an empty song, four instruments to start with */
    else
        pk_song_demo(&song);                     /* a dev build: the demo */
    pk_ceph_tables(CEPH);
    pk_engine_init(&engine, 44100u, WAVES);
    pk_engine_set_delay(&engine, delay_line, PK_DELAY_FRAMES(44100));
    /* the saved song is read in app_boot, not here: app_init runs before fm1-base's power-on checks (REC held: the
     * update mode), so nothing that reads the flash's songs may stand between a player and that way out */
}

static uint8_t boot_skipped;                     /* HOME held at power-on: the demo, the saved songs left alone */

void app_boot(void)
{
    if (plat_buttons() & (1u << B_HOME)) {
        boot_skipped = 1;                        /* a way past a saved song that would not open */
        return;
    }
    const int last = pk_store_latest(&flash, SONGS_BASE);   /* the song saved last, else the demo */
    if (last >= 0)
        load_slot(last);
}

/* --------------------------------------------------------------------- UI --- */
static uint16_t line_px[PK_UI_W * PK_UI_HEADER_H];

static uint16_t gb_swap16(uint16_t v) { return (uint16_t)(v >> 8 | v << 8); }   /* the panel takes big-endian RGB565 */

/* The boot screen (fm1-base's APP_SPLASH, before app_init): the banner at 2x, POCKET TRACKER in Torrent at 2x
 * below it, on GlyphBox's panel colour, everything on the 2 px grid. Drawn 16 rows at a time through line_px. */
void app_splash(void)
{
    const uint16_t bg = gb_swap16(BANNER_BG);
    const int bx = ((PK_UI_W - 2 * BANNER_W) / 2) & ~1, by = 88;
    lcd_fill(0, 0, 240, 240, BANNER_BG);
    for (int strip = 0; strip < 2 * BANNER_H; strip += PK_UI_HEADER_H) {
        for (int r = 0; r < PK_UI_HEADER_H; r++) {
            uint16_t *row = line_px + r * PK_UI_W;
            const int sy = (strip + r) / 2;
            for (int x = 0; x < PK_UI_W; x++)
                row[x] = bg;
            if (sy < BANNER_H)
                for (int i = 0; i < BANNER_W; i++)
                    row[bx + 2 * i] = row[bx + 2 * i + 1] = gb_swap16(BANNER[sy][i]);
        }
        lcd_blit(0, (uint32_t)(by + strip), PK_UI_W, PK_UI_HEADER_H, line_px);
        lcd_sync();                              /* the strip is drawn again next: its DMA done first */
    }
    static const char tag[] = "POCKET TRACKER";
    const int n = (int)sizeof tag - 1, tx = ((PK_UI_W - n * 12) / 2) & ~1;
    const uint16_t ink = rgb565(THEMES[0][PK_C_LABEL], 1);
    for (int r = 0; r < 14; r++) {
        uint16_t *row = line_px + r * PK_UI_W;
        for (int x = 0; x < PK_UI_W; x++)
            row[x] = bg;
        for (int c = 0; c < n; c++) {
            const uint8_t bits = TORRENT[tag[c] - 0x20][r / 2];
            for (int b = 0; b < 6; b++)
                if (bits & (0x80u >> b))
                    row[tx + c * 12 + 2 * b] = row[tx + c * 12 + 2 * b + 1] = ink;
        }
    }
    lcd_blit(0, (uint32_t)(by + 2 * BANNER_H + 16), PK_UI_W, 14, line_px);
    lcd_sync();
}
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
    in.key_down = -1;
    pk_queue_flush(&gb_requests);                /* a STOP or release held for room, first */
    const uint32_t keys = plat_keys(), buttons = plat_buttons();
    in.pressed = buttons & ~held_buttons;
    for (int i = 0; i < PK_E_COUNT && i < NE; i++) {
        const int32_t d = plat_enc(i);
        in.enc[i] = (int8_t)(d > 100 ? 100 : d < -100 ? -100 : d);
    }
    const uint32_t down = keys & ~held_keys, up = held_keys & ~keys;
    for (int k = 0; k < NKEYS; k++)
        if (in.key_down < 0 && (down >> k & 1u))
            in.key_down = (int8_t)k;
    in.keys_up = up;                             /* every key let go: the sounding one is found among them */
    held_keys = keys;
    held_buttons = buttons;
    /* the screens change the song with the interrupt kept out, so it sees each edit whole (a note and its
     * instrument, a pasted phrase): tens of microseconds, well inside an audio block */
    uint32_t f = plat_lock();
    const PkUiOut out = pk_ui_input(&ui, &song, &engine.seq, &in);
    plat_unlock(f);
    int replaced = 0;                            /* the song replaced this poll: nothing of this poll plays on it */
    if (out.save)
        save_slot(out.save - 1);
    if (out.load) {
        char m[21] = "LOADED SLOT 1";
        m[12] = (char)('1' + out.load - 1);
        if (load_slot(out.load - 1) == 0) {
            replaced = 1;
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
        replaced = 1;
        f = plat_lock();                         /* the interrupt kept out while the song changes */
        pk_seq_stop(&engine.seq);
        pk_engine_panic(&engine);                /* the old song's notes and echoes gone */
        audition.active = 0;
        pk_queue_new_song(&gb_requests);         /* a play or note still queued was for the old song */
        pk_song_clear(&song);
        for (int i = 0; i < PK_INSTRUMENTS; i++)
            song.instruments[i] = keep[i];
        plat_unlock(f);
        pk_ui_say(&ui, "NEW SONG");
    }
    /* in this order: a key let go, the transport, a note to hear */
    if (out.release)
        gb_send(PK_REQ_RELEASE, 0, 0, -1, 0);
    if (out.play == PK_DO_STOP)
        gb_send(PK_REQ_STOP, 0, 0, -1, 0);
    else if (out.play == PK_DO_SONG && !replaced)
        gb_send(PK_REQ_SONG, 0, out.id, -1, 0);
    else if (out.play == PK_DO_PHRASE && !replaced)
        gb_send(PK_REQ_PHRASE, out.track, out.id, -1, 0);
    if (out.note >= 0 && !replaced)
        gb_send(PK_REQ_NOTE, 0, 0, out.note, out.instrument);
    plat_leds(buttons | (pk_seq_playing(&engine.seq) ? 1u << B_PLAY : 0u), keys);
}

void app_input_only(void) { input(); }

void app_ui_init(void)
{
    pk_ui_init(&ui, TORRENT, WAVES, 1);          /* the panel takes big-endian RGB565 */
    ui.slot = (uint8_t)song_slot;
    refresh_slots();
    if (boot_skipped)
        pk_ui_say(&ui, GB_RELEASE ? "HOME HELD: NEW SONG" : "HOME HELD: THE DEMO");
#if GB_TEST
    {
        static const char hexd[] = "0123456789ABCDEF";
        const char *part = gb_flash == 0x856014u ? "P25Q80 (FIRST FM-1)" : gb_flash == 0xB36014u ? "UC25HQ80 (NEWER)"
                                                                                                    : "UNKNOWN PART";
        char m[40] = "TEST  FLASH ";
        int n = 12;
        for (int k = 5; k >= 0; k--)
            m[n++] = hexd[(gb_flash >> (4 * k)) & 15u];
        m[n++] = ' ';
        for (int k = 0; part[k] && n < 39; k++)
            m[n++] = part[k];
        m[n] = 0;
        for (int k = 0; k <= n; k++)
            ui.about[k] = m[k];
    }
#endif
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
    const int key = audition_instrument == ui.instrument ? pk_voice_position(&audition) : -1;   /* the keys' note first */
    ui.position = (uint16_t)(1 + (key >= 0 ? key : pk_engine_position(&engine, ui.instrument)));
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
