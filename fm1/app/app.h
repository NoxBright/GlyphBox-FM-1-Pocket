/* SPDX-License-Identifier: MIT */
/* GlyphBox for the M-VAVE FM-1: the app's half of the contract with fm1-base (its device/unity.c and
 * host/plat_host.c include app.c after the platform). */
#pragma once
#include <stdint.h>
#include "plat.h"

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
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
