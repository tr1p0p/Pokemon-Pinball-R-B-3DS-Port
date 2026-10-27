/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stubs du lecteur audio GBA (m4a) pour le port 3DS/DS.
 *
 * POURQUOI
 * --------
 * Sur GBA, le son est produit par le PSG (4 oscillateurs + 2 FIFO DMA)
 * pilote par deux fichiers :
 *
 *   - src/m4a.c     : la logique (C), qui ecrit directement dans les
 *                     registres REG_NR10..REG_NR52, REG_FIFO_A/B,
 *                     REG_SOUNDCNT_*, REG_DMA1/2...
 *   - src/m4a_1.s   : le lecteur de commandes en assembleur ARM/Thumb
 *                     (SoundMain, SoundMainRAM, MPlayMain, ply_*),
 *                     qui pilote le DMA audio.
 *
 * Aucun des deux n'est utilisable sur 3DS : le son 3DS passe par le
 * DSP (service dsp::DSP, cf. Refs/3dbrew/content/DSP_*.md), pas par un
 * PSG. De plus m4a_1.s utilise des adresses GBA brutes (0x04000000+)
 * qui ne sont pas mappables par une application 3DS.
 *
 * L'axe 7 (son) remplacera ces stubs par un adaptateur vers le DSP
 * 3DS, en s'appuyant si possible sur le lecteur MP2K de
 * Refs/zelda-tmc-3ds/src/third_party/agbplay_core (LGPL-3.0), qui
 * parle le meme format de musique que les 249 fichiers du dossier
 * sound/songs.
 *
 * En attendant, ce fichier fournit les symboles pour que le lien
 * aboutisse ET pour que le jeu demarre. Le silence est assume.
 *
 * L'API PUBLIQUE (m4aMPlay*, m4aSongNum*, m4aSound*) reste fournie par
 * src/m4a.c : elle est appelee 421 fois (m4aSongNumStart) par le jeu.
 * Ces fonctions manipulent les structures MusicPlayerInfo, qui sont
 * conservees telles quelles ; seule la production du son est absente.
 */

#include "gba/m4a_internal.h"

/* --- Constantes de configuration : SYMBOLES ABSOLUS ---------------------
 * Sur GBA, gMaxLines et gNumMusicPlayers ne sont PAS des variables mais
 * des symboles absolus definis par le script de liaison
 * (ld_script.txt:149-150, bloc « m4a parameters ») :
 *     gMaxLines = 0x3C;           (60 lignes de mixage par VBlank)
 *     gNumMusicPlayers = 0x4;     (4 lecteurs simultanes)
 * m4a.c lit leur valeur en castant le NOM (le tableau decade en pointeur) :
 *     #define NUM_MUSIC_PLAYERS ((u16)gNumMusicPlayers)   -> 4
 *     #define MAX_LINES         ((u32)gMaxLines)          -> 60
 * Donc l'ADRESSE du symbole DOIT valoir 0x4 / 0x3C.
 *
 * Piege paye : les definir ici comme vraies donnees (char[1]) donnait
 * bound = (u16)&tableau = 0xD000 (=53248) -> boucle m4aSoundInit hors
 * limites sur gMPlayTable -> MPlayOpen(., track=NULL, .) -> ecritures
 * a l'adresse 0 (erreur Azahar en rafale, app qui meurt).
 * Ils sont fournis par platform/tools/link_port.ld (comme le dec). */

/* --- Tampon du lecteur en RAM ------------------------------------------
 * Sur GBA, SoundMainRAM est une copie du code du lecteur placee en
 * IWRAM pour l'executer en Thumb. Ici, le lecteur n'est pas execute :
 * on fournit un tampon de la meme taille (0x800 octets) pour que
 * m4a.c (qui le copie) ne plante pas.
 */
char SoundMainRAM[0x800];

/* --- Fonctions du lecteur ----------------------------------------------
 * Signatures prises dans include/gba/m4a_internal.h.
 */

u32 umul3232H32(u32 multiplier, u32 multiplicand)
{
    return multiplier * multiplicand;
}

void SoundMain(void)
{
    /* Sans lecteur, il n'y a rien a mixer. */
}

void SoundMainBTM(void)
{
}

void MPlayMain(void)
{
    /* Sans lecteur, les lecteurs ne progressent pas. */
}

void RealClearChain(void *x)
{
    (void)x;
}

/* Copie de la table de saut du lecteur : 36 entrees (0x24, cf.
 * MPlayJumpTableCopy dans m4a_1.s).
 *
 * Sur GBA, cette routine (assembleur) copie gMPlayJumpTableTemplate
 * (src/m4a_tables.c) vers gMPlayJumpTable, avec un filtre qui refuse
 * les adresses situees dans le BIOS (inutile ici : le template est en
 * .rodata natif).
 *
 * SANS CETTE COPIE, gMPlayJumpTable[34] et [35] restent nuls :
 * ClearChain() et Clear64byte() font `func = gMPlayJumpTable[35]; func(x)`
 * → saut a l'adresse 0. C'etait le crash Azahar du 2026-10-27
 * (PC = 0, LR = 0x001274C8 = MPlayOpen.part.0, via
 * m4aSoundInit → MPlayOpen → Clear64byte, dans InitGame()).
 *
 * Cette reference empeche egalement --gc-sections d'eliminer le
 * template, dont depend gMPlayJumpTableTemplate[]. */
#define MPLAY_JUMP_TABLE_SIZE 36

extern void *const gMPlayJumpTableTemplate[MPLAY_JUMP_TABLE_SIZE];

void MPlayJumpTableCopy(void **mplayJumpTable)
{
    unsigned int i;

    for (i = 0; i < MPLAY_JUMP_TABLE_SIZE; i++)
        mplayJumpTable[i] = gMPlayJumpTableTemplate[i];
}

/* m4aSoundVSync est appele par le jeu (main.c, link.c) pour
 * synchroniser le mixage audio sur la VBlank. */
void m4aSoundVSync(void)
{
}

/* --- Commandes de piste ------------------------------------------------
 * Ces fonctions sont referencees par le code C de m4a.c pour remplir la
 * table de saut gMPlayJumpTable. Sans lecteur, elles ne font rien.
 */

void TrackStop(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;
    (void)track;
}

void ply_lfos(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;
    (void)track;
}

void ply_mod(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;
    (void)track;
}

void ply_modt(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;
    (void)track;
}

void ply_endtie(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;
    (void)track;
}

void ply_note(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;
    (void)track;
}

/* Commandes de piste fournies uniquement par m4a_1.s (non lie sur le
 * port). Le lecteur (SoundMain) est un stub : ces commandes ne sont
 * jamais executees. Elles doivent cependant EXISTAR car
 * gMPlayJumpTableTemplate (src/m4a_tables.c) les reference — sans elles,
 * le lien echoue des que MPlayJumpTableCopy reference le template. */

#define PLY_STUB(name)                                                  \
    void name(struct MusicPlayerInfo *mplayInfo,                        \
              struct MusicPlayerTrack *track)                           \
    {                                                                   \
        (void)mplayInfo;                                                \
        (void)track;                                                    \
    }

PLY_STUB(ply_fine)
PLY_STUB(ply_goto)
PLY_STUB(ply_patt)
PLY_STUB(ply_pend)
PLY_STUB(ply_rept)
PLY_STUB(ply_prio)
PLY_STUB(ply_tempo)
PLY_STUB(ply_keysh)
PLY_STUB(ply_voice)
PLY_STUB(ply_vol)
PLY_STUB(ply_pan)
PLY_STUB(ply_bend)
PLY_STUB(ply_bendr)
PLY_STUB(ply_lfodl)
PLY_STUB(ply_tune)
PLY_STUB(ply_port)

#undef PLY_STUB

/* ply_memacc, ply_xcmd et les autres existent deja en C dans m4a.c :
 * on ne les redefinit pas ici pour eviter une definition multiple.
 */
