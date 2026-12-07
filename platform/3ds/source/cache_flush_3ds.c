/*
 * Pokémon Pinball RS — 3DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * L2b (optimisation FPS, session 2026-12-07) : flush du cache de données SANS
 * aller-retour au service GSP.
 *
 * POURQUOI
 * --------
 * Citro3D vide TOUT le tas linéaire à chaque C3D_FrameEnd(0) via
 * GSPGPU_FlushDataCache, et citro2d le rappelle à chaque switch de texture.
 * GSPGPU_FlushDataCache est une REQUÊTE AU SERVICE GSP : le GSP tourne sur le
 * cœur système, donc chaque appel est un aller-retour inter-cœurs (~330 µs sur
 * Old 3DS, docs/doc_eng/parity-notes.md). Le noyau offre le MÊME travail
 * (clean + invalidate du cache de données du processus) en appel direct, via
 * svcFlushProcessDataCache, sans le service ni le passage par l'autre cœur.
 *
 * COMMENT
 * -------
 * Le link passe ce TU à travers -Wl,--wrap=GSPGPU_FlushDataCache (build.sh) :
 * tout appel à GSPGPU_FlushDataCache devient __wrap_GSPGPU_FlushDataCache, et
 * __real_GSPGPU_FlushDataCache pointe sur la vraie fonction libctru. On tente
 * le SVC noyau ; si le noyau le refuse (une fois pour toutes), on bascule
 * définitivement sur le service GSP d'origine. Recette transcritée d'
 * upstream/emerald-3ds/3ds_port/src/3ds_video.c:79-128 (même toolchain).
 *
 * Les compteurs ci-dessous sont lus par LOTUS (resolve_symbol) et rejoués dans
 * le log PERF de presenter_3ds.c ; ils prouvent que le chemin noyau est bien
 * celui qui tourne (gPortFlushDirect > 0, gPortFlushSvc == 0).
 */

#include <3ds.h> /* svcFlushProcessDataCache, CUR_PROCESS_HANDLE, Result */

extern u32 __ctru_linear_heap;       /* base du tas linéaire (libctru)   */
extern u32 __ctru_linear_heap_size; /* taille du tas linéaire (libctru) */

/* Le vrai GSPGPU_FlushDataCache, fourni par le linker grâce à --wrap. */
Result __real_GSPGPU_FlushDataCache(const void *adr, u32 size);

/* Compteurs de vérification (voir en-tête). volatile : écritures non mises en
 * cache, et conservés malgré --gc-sections (référencés par le log PERF). */
volatile u32 gPortFlushDirect = 0; /* flushs réussis par le SVC noyau        */
volatile u32 gPortFlushSvc    = 0; /* flushs passés par le service GSP       */
volatile u32 gPortFlushLinear = 0; /* dont flushs du tas linéaire complet    */

/* 0 dès que le noyau a refusé le SVC : on n'essaie plus, on uses le service. */
static int sFlushDirect = 1;

Result __wrap_GSPGPU_FlushDataCache(const void *adr, u32 size)
{
    Result rc;

    if (!sFlushDirect) {
        gPortFlushSvc++;
        return __real_GSPGPU_FlushDataCache(adr, size);
    }

    rc = svcFlushProcessDataCache(CUR_PROCESS_HANDLE, (u32)adr, size);
    if (R_FAILED(rc)) {
        /* Le noyau refuse (build non supporté, région spécial…) : repli
         * définitif sur le service GSP, comme avant ce changement. */
        sFlushDirect = 0;
        gPortFlushSvc++;
        return __real_GSPGPU_FlushDataCache(adr, size);
    }

    gPortFlushDirect++;
    if (adr == (const void *)__ctru_linear_heap && size == __ctru_linear_heap_size)
        gPortFlushLinear++;
    return rc;
}