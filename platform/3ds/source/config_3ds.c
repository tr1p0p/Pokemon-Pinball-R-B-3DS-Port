/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * config_3ds.c — persistent 3DS options (lane R2, step 2).
 *
 * File: sdmc:/3ds/pinball.cfg, `key=value` lines (one key per
 * line, leading `#` = comment — same format as the trainer's
 * pinball_debug.cfg, CfgLookup model). Loaded at boot
 * BEFORE Platform_Init (presentation settled from frame 1); in debug
 * builds, pinball_debug.cfg stays authoritative (Port_DebugBoot is
 * called later, after InitGame()).
 *
 * Project rule: absent from the file = defaults (view=1 PIXEL-PERFECT,
 * all other options 0 = exact vanilla behavior). These options touch
 * ONLY 3DS presentation, never gameplay. Atomic write (.tmp + rename,
 * JVPPBPort sram.c WriteAndVerifySramFast model): a power cut mid-way
 * never leaves a half-written file.
 */

#include <3ds.h>            /* archiveMountSdmc (fs services) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config_3ds.h"
#include "port/platform.h"

struct PortConfig gPortConfig = { 1 }; /* view=1 PIXEL-PERFECT; others 0 = vanilla */

/* Looks up `key=value` at line start; 1 if found (mirror of
 * trainer.c CfgLookup — copies deliberately kept separate: the trainer
 * is inert outside PORT_DEBUG). */
static int cfgLookup(const char *buf, const char *key, char *out,
                     size_t outSize) {
    size_t klen = strlen(key);

    while (*buf) {
        const char *eol = strchr(buf, '\n');
        size_t len = eol ? (size_t)(eol - buf) : strlen(buf);

        if (len > klen && strncmp(buf, key, klen) == 0 && buf[klen] == '=') {
            len -= klen + 1;
            if (len >= outSize)
                len = outSize - 1;
            memcpy(out, buf + klen + 1, len);
            while (len && (out[len - 1] == '\r' || out[len - 1] == ' '
                           || out[len - 1] == '\t'))
                len--;
            out[len] = '\0';
            return 1;
        }
        if (!eol)
            break;
        buf = eol + 1;
    }
    return 0;
}

#define CFG_PATH "sdmc:/3ds/pinball.cfg"

/* Load at boot. Return = number of recognized keys (stdout diagnostic). */
int Config3DS_Load(void) {
    char buf[512], val[32];
    FILE *f;
    size_t n;
    int keys = 0, viewChanged = 0;
    extern volatile int gPortView; /* presenter_3ds.c */

    archiveMountSdmc(); /* sdmc: must be mounted (no-op if already mounted) */
    /* The presenter reads the probe, not the struct: bridge the default
     * (1) even when there is no file or no view= key. */
    gPortView = gPortConfig.view;
    f = fopen(CFG_PATH, "rb");
    if (f == NULL)
        return 0; /* absent = defaults (view=1), silent */
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    /* view= presentation of non-split scenes: the presenter reads the
     * gPortView probe (not the struct) — direct bridge. Only 1..3 are
     * selectable now; the legacy 0 (and any out-of-range value) is
     * migrated to 1 and the file rewritten after all keys are loaded. */
    if (cfgLookup(buf, "view", val, sizeof(val))) {
        gPortConfig.view = (int)strtol(val, NULL, 0);
        if (gPortConfig.view < 1 || gPortConfig.view > 3) {
            gPortConfig.view = 1;
            viewChanged = 1;
        }
        gPortView = gPortConfig.view;
        keys++;
    }
    if (cfgLookup(buf, "filter", val, sizeof(val))) {
        gPortConfig.filter = (int)strtol(val, NULL, 0);
        if (gPortConfig.filter < 0 || gPortConfig.filter > 2)
            gPortConfig.filter = 0;
        keys++;
    }
    if (cfgLookup(buf, "gyro", val, sizeof(val))) {
        gPortConfig.gyro = (strtol(val, NULL, 0) != 0);
        keys++;
    }
    if (cfgLookup(buf, "interpolate", val, sizeof(val))) {
        gPortConfig.interpolate = (strtol(val, NULL, 0) != 0) ? 1 : 0;
        keys++;
    }
    if (cfgLookup(buf, "rumble", val, sizeof(val))) {
        gPortConfig.rumble = (strtol(val, NULL, 0) != 0);
        keys++;
    }
    if (cfgLookup(buf, "showfps", val, sizeof(val))) {
        gPortConfig.showfps = (strtol(val, NULL, 0) != 0);
        keys++;
    }

    /* Other keys added along the steps that consume them — nothing
     * unused here (all of them are read by the panel/presenter). */
    if (keys)
        printf("cfg: %d key(s) loaded (view=%d)\n", keys,
               gPortConfig.view);
    /* Rewrite only after every key is loaded, so the other settings keep
     * their saved values when the legacy view=0 is migrated. */
    if (viewChanged)
        Config3DS_Save();
    return keys;
}

/* Atomic write: pinball.cfg.tmp then rename. Used for persistence
 * when the game's Options screen applies a change (step 3). */
void Config3DS_Save(void) {
    char tmp[64];
    FILE *f;

    snprintf(tmp, sizeof(tmp), CFG_PATH ".tmp");
    f = fopen(tmp, "wb");
    if (f == NULL) {
        printf("cfg: cannot write %s\n", tmp);
        return;
    }
    fprintf(f, "# Pokemon Pinball 3DS - presentation options (view "
               "1=pixel-perfect 2=stretched 3=gba+, filter 0=net 1=lineaire "
               "2=grille, interpolate 0=exact 1=smoothed)\n");
    /* view = live source gPortView (pinball.cfg AND the debug knob write
     * this probe — we persist what is displayed). */
    extern volatile int gPortView; /* presenter_3ds.c */
    gPortConfig.view = gPortView;
    fprintf(f, "view=%d\n", gPortConfig.view);
    fprintf(f, "filter=%d\n", gPortConfig.filter);
    fprintf(f, "gyro=%d\n", gPortConfig.gyro);
    fprintf(f, "rumble=%d\n", gPortConfig.rumble);
    fprintf(f, "showfps=%d\n", gPortConfig.showfps);
    fprintf(f, "interpolate=%d\n", gPortConfig.interpolate);
    fclose(f);
    if (rename(tmp, CFG_PATH) != 0) {
        /* Le FS 3DS refuse un rename par-dessus une cible existante (le .cfg
         * final de la session précédente) : on l'efface puis on réessaie. */
        remove(CFG_PATH);
        if (rename(tmp, CFG_PATH) != 0)
            printf("cfg: cannot rename %s -> %s\n", tmp, CFG_PATH);
    }
}
