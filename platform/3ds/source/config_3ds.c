/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * config_3ds.c — options 3DS persistantes (lane R2, step 2).
 *
 * Fichier : sdmc:/3ds/pinball.cfg, lignes `cle=valeur` (une clé par
 * ligne, `#` en tête de ligne = commentaire — même format que le
 * pinball_debug.cfg du trainer, modèle CfgLookup). Lecture au boot
 * AVANT Platform_Init (présentation posée dès la 1re frame) ; en build
 * debug, pinball_debug.cfg reste prioritaire (Port_DebugBoot est appelé
 * plus tard, après InitGame()).
 *
 * Règle projet : absent du fichier = défauts = comportement vanilla
 * exact. Ces options ne touchent QUE la présentation 3DS, jamais le
 * gameplay. Écriture atomique (.tmp + rename, modèle JVPPBPort
 * sram.c WriteAndVerifySramFast) : une coupure au milieu ne laisse
 * jamais un fichier à moitié écrit.
 */

#include <3ds.h>            /* archiveMountSdmc (fs services) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config_3ds.h"
#include "port/platform.h"

struct PortConfig gPortConfig; /* défauts 0 = vanilla */

/* Cherche `key=valeur` en début de ligne ; 1 si trouvé (miroir
 * trainer.c CfgLookup — copies volontairement séparées : trainer est
 * inerte hors PORT_DEBUG). */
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

/* Lecture au boot. Retour = nb de clés reconnues (diagnostic stdout). */
int Config3DS_Load(void) {
    char buf[512], val[32];
    FILE *f;
    size_t n;
    int keys = 0;

    archiveMountSdmc(); /* sdmc: doit être monté (no-op si déjà monté) */
    f = fopen(CFG_PATH, "rb");
    if (f == NULL)
        return 0; /* absent = défauts vanilla, silencieux */
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    /* view= présentation des scènes non-split : le presenter lit le
     * probe gPortView (pas la struct) — pont direct. */
    if (cfgLookup(buf, "view", val, sizeof(val))) {
        extern volatile int gPortView; /* presenter_3ds.c */
        gPortConfig.view = (int)strtol(val, NULL, 0);
        if (gPortConfig.view < 0 || gPortConfig.view > 2)
            gPortConfig.view = 0;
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
    if (cfgLookup(buf, "rumble", val, sizeof(val))) {
        gPortConfig.rumble = (strtol(val, NULL, 0) != 0);
        keys++;
    }
    if (cfgLookup(buf, "showfps", val, sizeof(val))) {
        gPortConfig.showfps = (strtol(val, NULL, 0) != 0);
        keys++;
    }

    /* Autres clés ajoutées au fil des steps qui les consomment — rien
     * d'inutilisé ici (toutes sont lues par le panneau/présentateur). */
    if (keys)
        printf("cfg: %d cle(s) chargees (view=%d)\n", keys,
               gPortConfig.view);
    return keys;
}

/* Écriture atomique : pinball.cfg.tmp puis rename. Sert à la persistance
 * quand l'écran Options du jeu appliquera un changement (step 3). */
void Config3DS_Save(void) {
    char tmp[64];
    FILE *f;

    snprintf(tmp, sizeof(tmp), CFG_PATH ".tmp");
    f = fopen(tmp, "wb");
    if (f == NULL) {
        printf("cfg: ecriture %s impossible\n", tmp);
        return;
    }
    fprintf(f, "# Pokemon Pinball 3DS - options presentation (view 0=upscale "
               "1=pixel-perfect 2=stretched, filter 0=net 1=lineaire "
               "2=grille)\n");
    /* view = source live gPortView (pinball.cfg ET knob debug écrivent
     * ce probe — on persiste ce qui est affiché). */
    extern volatile int gPortView; /* presenter_3ds.c */
    gPortConfig.view = gPortView;
    fprintf(f, "view=%d\n", gPortConfig.view);
    fprintf(f, "filter=%d\n", gPortConfig.filter);
    fprintf(f, "gyro=%d\n", gPortConfig.gyro);
    fprintf(f, "rumble=%d\n", gPortConfig.rumble);
    fprintf(f, "showfps=%d\n", gPortConfig.showfps);
    fclose(f);
    if (rename(tmp, CFG_PATH) != 0)
        printf("cfg: rename %s -> %s impossible\n", tmp, CFG_PATH);
}
