/* SPDX-License-Identifier: MIT */
/* GlyphBox for the M-VAVE FM-1: the app's half of the contract with fm1-base (its device/unity.c and
 * host/plat_host.c include app.c after the platform). */
#pragma once
#include <stdint.h>
#include "plat.h"
#include "gb_build.h"                    /* GB_TEST: a test firmware (fm1/build.sh --test; tools/gen_build.py) */

/* A release: only tools/build.py --release passes APP_VERSION (fm1-base's "DEV" default comes after this file). */
#ifdef APP_VERSION
#define GB_RELEASE 1
#else
#define GB_RELEASE 0
#endif

/* A test firmware tells its flash part (the FM-1's model: Puya P25Q80 on the first units, UC25HQ80 on the newer) in
 * the identity reply's bytes 24..26, as felucca-bsp's ota.c allows. Only there: The Firmware Hub's installer takes a
 * reply with it for no FM-1 at all (device/unity.c), so a release leaves it out. */
#if GB_TEST
uint32_t gb_flash_id(void);
#define OTA_FLASH_ID() gb_flash_id()
#endif

#define APP_NAME "GLYPHBOX"
#define APP_SPLASH_RGB RGB(80, 200, 255)
#define APP_SPLASH                       /* app_splash: the banner (assets/icons/glyphbox-banner.png) at boot */
void app_splash(void);
#define APP_TAGLINE "POCKET TRACKER"
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_BLE_AT_BOOT 0
#define FM1B_ERASE_SLICED 1             /* a save erases in ~1 ms windows, the sound going on between them */

/* the store: the platform's panel calibration and Bluetooth record, and their flash offsets (fm1-base's) */
enum { OBJ_PANEL, OBJ_BLE, OBJ_NOBJ };
#define APP_STORE_MAP {0xDC000u, 0xDE000u}

/* the contract: the platform calls these */
void app_init(void);
#define APP_BOOT                         /* app_boot: the saved song, after the platform's power-on checks */
void app_boot(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* audio interrupt: n stereo frames, 24-bit */
#define APP_OVERLOAD                     /* app_overload: a block took over 90 % of its time (the audio interrupt) */
void app_overload(void);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
