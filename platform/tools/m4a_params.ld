/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Paramètres m4a — script de liaison COMPLÉMENTAIRE.
 *
 * Reproduit ld_script.txt:149-150 du décompilation (bloc
 * « m4a parameters ») :
 *
 *     gMaxLines = 0x3C;
 *     gNumMusicPlayers = 0x4;
 *
 * Ce ne sont PAS des variables : ce sont des symboles ABSOLUS dont
 * l'adresse EST la valeur. src/m4a.c lit la valeur en castant le nom
 * (le tableau `char[]` décade en pointeur, le cast donne l'adresse) :
 *
 *     #define NUM_MUSIC_PLAYERS ((u16)gNumMusicPlayers)  -> 4
 *     #define MAX_LINES         ((u32)gMaxLines)         -> 60
 *
 * PIÈGE PAYÉ (2026-10-27) : les définir comme vraies données (un
 * `char[1]` dans audio_stubs.c) donnait
 *     bound = (u16)&tableau = (u16)0x007CD000 = 0xD000 (53248)
 * dans m4aSoundInit → boucle hors limites sur gMPlayTable →
 * MPlayOpen(., track=NULL, .) → rafale d'écritures à l'adresse 0 →
 * Azahar mort. L'adresse du symbole DOIT donc valoir 0x4 / 0x3C.
 *
 * Passé au lien en 3e -T (voir build.sh, fonction link_elf).
 */
gMaxLines = 0x3C;
gNumMusicPlayers = 0x4;

/* Palette GBA (audit D2, 2026-10-27) : le stockage est un SEUL bloc
 * uint16_t gPltt[512] dans l'ordre matériel (BG 0x05000000 puis OBJ
 * 0x05000200, contigus) — l'ordre de deux tableaux séparés en .bss
 * n'était pas garanti et un DMA de PLTT_SIZE=0x400 débordait en IWRAM
 * sans jamais toucher la palette OBJ. Ces alias rendent les externs
 * gBgPltt/gObjPltt du header opérationnels (taille/indexation intactes,
 * sizeof = 0x200). */
gBgPltt = gPltt;
gObjPltt = gPltt + 0x200;
