/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Symboles du son que le lecteur C en C ne fournit pas.
 *
 * Depuis la session 2026-11-07 (P2), le lecteur m4a complet tourne via
 * platform/common/audio/m4a_port.c (origine JVPPBPort, CC0) + audio.c
 * (mixage GBA → NDSP). Ce fichier se réduit au seul symbole que
 * m4a_port.c ne définit PAS :
 *
 *   - SoundMainRAM : m4a.c (m4aSoundInit) recopie ce tampon de 0x800 o
 *     dans son SoundMainRAM_Buffer. Sur GBA c'était le CODE du lecteur en
 *     IWRAM ; ici le lecteur est C (m4a_port.c : SoundMain) et personne
 *     n'exécute ce tampon — seule l'existence du symbole compte (l'adresse
 *     source d'une copie, remplie de zéros).
 *   - gDpcmSampleBuffer est déjà fourni par gba_ram.c (miroir EWRAM).
 *
 * Historique (ne pas réintroduire) : les anciens stubs muets fourniient
 * SoundMain, MPlayMain, ply_*, TrackStop, RealClearChain, umul3232H32,
 * MPlayJumpTableCopy et m4aSoundVSync — TOUS sont maintenant dans
 * m4a_port.c ; les redéfinir donnerait un conflit de symboles au lien.
 * MPlayJumpTableCopy réel + les 16 ply_* ont d'abord été les stubs du
 * crash « PC = 0 » (2026-10-27, cf. TODO) ; le lecteur C les remplace.
 *
 * Les symboles ABSOLUS gMaxLines / gNumMusicPlayers (leur ADRESSE vaut la
 * valeur : m4a.c caste le nom de tableau en entier) restent fournis par
 * platform/tools/m4a_params.ld — les définir ici en données réelles
 * donnait (u16)&symbole = 0xD000 → boucle m4aSoundInit hors limites.
 */

#include "gba/m4a_internal.h"

/* Pin de layout (patch include/gba/m4a_internal.h) : la union ToneData
 * (enveloppe | keySplitTable) doit rester 12 o en ARM32 — au-delà, les
 * tables de voix indexées par struct dérivent. */
_Static_assert(sizeof(struct ToneData) == 12, "ToneData layout");

char SoundMainRAM[0x800];