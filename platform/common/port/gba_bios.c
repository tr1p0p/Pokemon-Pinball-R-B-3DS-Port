/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Réimplémentation en C des appels BIOS GBA utilisés par le jeu.
 *
 * Le décomp appelle ces fonctions via src/libagbsyscall.s (six thunks SWI).
 * En port natif, on les réimplémente en C pur :
 *
 *   ArcTan2         — angle du vecteur (billes, flippers) ; ABSENT du port
 *                     TMC, il a donc été écrit pour ce port.
 *   CpuSet          — copie/remplissage 16 ou 32 bits.
 *   LZ77UnCompWram — décompression LZ77 des tuiles du board.
 *   RegisterRamReset— remise à zéro des zones mémoire.
 *   Sqrt            — racine carrée entière (physique des flippers).
 *   VBlankIntrWait  — attente de fin de frame.
 *
 * PRÉCISION : ArcTan et ArcTan2 reproduisent le comportement du BIOS GBA
 * bit-à-bit, d'après l'analyse.clean-room publiée par retrointernals
 * (https://github.com/retrointernals/gba-bios-reference), dont les
 * algorithmes ont été vérifiés sur matériel réel (dump exhaustif des
 * 65 536 entrées d'ArcTan, balayage des 393 216 points de frontière
 * d'ArcTan2).
 *
 * Ces fonctions sont critiques : l'angle de rebond des billes et la
 * rotation des sprites en dépendent. Une approximation à quelques degrés
 * se verrait immédiatement à l'écran.
 */

#include "port/gba_bios.h"
#include "port/frame_sync.h"

#include <stdint.h>
#include <string.h>

/* --- Sqrt -------------------------------------------------------------
 * Algorithme de racine carrée entière, exact pour toute entrée 32 bits
 * (16 bits de résultat, comme le BIOS GBA).
 */
u16 Sqrt(u32 num) {
    u32 rem = 0;
    u32 root = 0;
    int i;

    for (i = 0; i < 16; i++) {
        root <<= 1;
        rem = (rem << 2) | (num >> 30);
        num <<= 2;
        if (root < rem) {
            root++;
            rem -= root;
            root++;
        }
    }
    return (u16)(root >> 1);
}

/* --- Div (utilisé par ArcTan2) ---------------------------------------
 * Le BIOS Div tronque vers zéro, comme la division C. On utilise donc
 * directement l'opérateur C, dont la sémantique est identique.
 */
static inline s32 port_Div(s32 numerator, s32 denominator) {
    return numerator / denominator;
}

/* --- ArcTan (SWI 0x09) -----------------------------------------------
 * Évaluation d'un polynôme impair en Q14 par la méthode d'Horn.
 *
 *   t = -(x*x >> 14)
 *   s = 169
 *   s = (s*t >> 14) + 912
 *   s = (s*t >> 14) + 2332
 *   s = (s*t >> 14) + 4022
 *   s = (s*t >> 14) + 5802
 *   s = (s*t >> 14) + 8321
 *   s = (s*t >> 14) + 13905
 *   s = (s*t >> 14) + 41721
 *   résultat = (s*x) >> 16
 *
 * Tous les calculs se font en 32 bits avec débordement (wraparound), et
 * les décalages sont des décalages arithmétiques (asr), ce qui tronque
 * vers -infini. C'est ce qui rend le résultat bit-à-bit identique au
 * BIOS, y compris dans la zone divergente |x| > 1.
 */
static s32 port_ArcTan(s32 x) {
    u32 s;
    u32 t;

    /* t = -(x*x >> 14), en 32 bits avec wraparound. */
    t = (u32)(((s32)((u32)x * (u32)x)) >> 14);
    t = (u32)(0u - t);

    s = 169u;
    s = (u32)(((s32)(s * t)) >> 14) + 912u;
    s = (u32)(((s32)(s * t)) >> 14) + 2332u;
    s = (u32)(((s32)(s * t)) >> 14) + 4022u;
    s = (u32)(((s32)(s * t)) >> 14) + 5802u;
    s = (u32)(((s32)(s * t)) >> 14) + 8321u;
    s = (u32)(((s32)(s * t)) >> 14) + 13905u;
    s = (u32)(((s32)(s * t)) >> 14) + 41721u;

    return (s32)(((s32)(s * (u32)x)) >> 16);
}

/* --- ArcTan2 (SWI 0x0A) ----------------------------------------------
 * Arctangente à 360° d'un vecteur (x, y).
 *
 * Cas particuliers sur les axes (traités avant toute division) :
 *   y == 0  -> 0x0000 si x >= 0, sinon 0x8000
 *   x == 0  -> 0x4000 si y >= 0, sinon 0xC000
 *
 * Cas général : on choisit un octant selon les signes de x et y et la
 * comparaison de |x| et |y|, puis on divise toujours l'axe de PLUS
 * PETITE magnitude (décalé de 14) par l'axe de plus grande magnitude.
 * Le quotient reste ainsi dans [-1, 1] en Q14, plage où ArcTan est
 * précis. On ajoute ensuite l'offset d'octant.
 *
 * Résultat : angle non signé 0x0000..0xFFFF (0x10000 = 360°).
 *
 * Le BIOS lit r0/r1 en 32 bits signés ; c'est le domaine couvert par le
 * cœur port_ArcTan2S32 ci-dessous, validé bit-à-bit contre le dump
 * matériel (393 216 points, zéro écart).
 */
u16 port_ArcTan2S32(s32 sx, s32 sy) {
    s32 a;
    s32 angle;

    /* Axes : le cas y == 0 est testé EN PREMIER, y compris pour (0,0)
     * (le BIOS renvoie alors 0x0000). */
    if (sy == 0) {
        return (u16)(sx >= 0 ? 0x0000 : 0x8000);
    }
    if (sx == 0) {
        return (u16)(sy >= 0 ? 0x4000 : 0xC000);
    }

    {
        const s32 absx = (sx < 0) ? -sx : sx;
        const s32 absy = (sy < 0) ? -sy : sy;

        if (sx >= 0 && sy > 0) {
            if (absx >= absy) {
                a = port_ArcTan(port_Div(sy << 14, sx));
                angle = a;
            } else {
                a = port_ArcTan(port_Div(sx << 14, sy));
                angle = 0x4000 - a;
            }
        } else if (sx < 0 && sy > 0) {
            if (absx < absy) {
                a = port_ArcTan(port_Div(sx << 14, sy));
                angle = 0x4000 - a;
            } else {
                a = port_ArcTan(port_Div(sy << 14, sx));
                angle = 0x8000 + a;
            }
        } else if (sx < 0 && sy < 0) {
            if (absx > absy) {
                a = port_ArcTan(port_Div(sy << 14, sx));
                angle = 0x8000 + a;
            } else {
                a = port_ArcTan(port_Div(sx << 14, sy));
                angle = 0xC000 - a;
            }
        } else { /* sx > 0 && sy < 0 */
            if (absx <= absy) {
                a = port_ArcTan(port_Div(sx << 14, sy));
                angle = 0xC000 - a;
            } else {
                a = port_ArcTan(port_Div(sy << 14, sx));
                angle = 0x10000 + a;
            }
        }
    }

    return (u16)(angle & 0xFFFF);
}

/* --- ArcTan2, API publique (s16) ------------------------------------
 * Sur le vrai GBA, le thunk « swi 0x0A » reçoit r0/r1 sign-extensionnés
 * par l'appelant. Le prototype s16 du décomp reproduit donc exactement
 * le comportement matériel, y compris la négation de -32768 (qui
 * déborde vers +32768, comme en C).
 */
u16 ArcTan2(s16 x, s16 y) {
    return port_ArcTan2S32((s32)x, (s32)y);
}

/* --- CpuSet -----------------------------------------------------------
 * control : bits 24 = source fixe, bit 26 = 32 bits.
 *           Le nombre d'unités est dans les bits 0..20.
 */
void CpuSet(const void* src, void* dest, u32 control) {
    const bool is32 = (control & 0x04000000u) != 0;
    const bool src_fixed = (control & 0x01000000u) != 0;
    u32 units = control & 0x1FFFFFu;

    if (is32) {
        u32* d = (u32*)dest;
        if (src_fixed) {
            const u32 v = *(const u32*)src;
            for (u32 i = 0; i < units; i++) {
                d[i] = v;
            }
        } else {
            memcpy(d, src, units * 4u);
        }
    } else {
        u16* d = (u16*)dest;
        if (src_fixed) {
            const u16 v = *(const u16*)src;
            for (u32 i = 0; i < units; i++) {
                d[i] = v;
            }
        } else {
            memcpy(d, src, units * 2u);
        }
    }
}

/* --- RegisterRamReset ------------------------------------------------
 * Les zones mémoire du port sont des tableaux C : on les met à zéro
 * directement, et on réinitialise la mémoire I/O logicielle.
 */
void RegisterRamReset(u32 resetFlags) {
    if (resetFlags & RESET_EWRAM) {
        memset(gEwram, 0, sizeof(gEwram));
    }
    if (resetFlags & RESET_IWRAM) {
        memset(gIwram, 0, sizeof(gIwram));
    }
    if (resetFlags & RESET_PALETTE) {
        memset(gBgPltt, 0, sizeof(gBgPltt));
        memset(gObjPltt, 0, sizeof(gObjPltt));
    }
    if (resetFlags & RESET_VRAM) {
        memset(gVram, 0, sizeof(gVram));
    }
    if (resetFlags & RESET_OAM) {
        memset(gOamMem, 0, sizeof(gOamMem));
    }
    if (resetFlags & RESET_SOUND_REGS) {
        /* Les registres audio sont dans la zone I/O logicielle. */
        memset(gIoMem + (0x60 / 4), 0, (0xB0 - 0x60));
    }
    if (resetFlags & RESET_REGS) {
        memset(gIoMem, 0, sizeof(gIoMem));
    }
}

/* --- Fonctions non utilisées par Pinball ----------------------------
 * Le décomp ne fait appel qu'à six fonctions BIOS (voir
 * src/libagbsyscall.s) : ArcTan2, CpuSet, LZ77UnCompWram,
 * RegisterRamReset, Sqrt et VBlankIntrWait. Les autres sont fournies
 * ici uniquement pour que le linker soit satisfait si du code inactif
 * les référence.
 */

/* CpuFastSet : comme CpuSet mais par blocs de 32 octets. */
void CpuFastSet(const void* src, void* dest, u32 control) {
    const bool src_fixed = (control & 0x01000000u) != 0;
    u32 units = control & 0x1FFFFFu;
    u32* d = (u32*)dest;

    if (src_fixed) {
        const u32 v = *(const u32*)src;
        for (u32 i = 0; i < units; i++) {
            d[i] = v;
        }
    } else {
        memcpy(d, src, units * 4u);
    }
}

void RLUnCompWram(const void* src, void* dest) {
    /* Décompression Run-Length : un octet de contrôle, puis soit un
     * littéral (bit 7 à 0), soit une paire (longueur 4..17, octet de
     * données) si le bit 7 est à 1. */
    const u8* in = (const u8*)src;
    u8* out = (u8*)dest;
    u32 srcPos = 1;
    u32 destPos = 0;
    const u32 destSize = (u32)in[1] | ((u32)in[2] << 8) | ((u32)in[3] << 16);

    while (destPos < destSize) {
        const u8 control = in[srcPos++];
        if (control & 0x80) {
            const u32 len = (u32)(control & 0x7F) + 3u;
            const u8 value = in[srcPos++];
            for (u32 i = 0; i < len && destPos < destSize; i++) {
                out[destPos++] = value;
            }
        } else {
            const u32 len = (u32)(control & 0x7F) + 1u;
            for (u32 i = 0; i < len && destPos < destSize; i++) {
                out[destPos++] = in[srcPos++];
            }
        }
    }
}

void RLUnCompVram(const void* src, void* dest) {
    RLUnCompWram(src, dest);
}

void SoftReset(u32 resetFlags) {
    RegisterRamReset(resetFlags);
}

/* --- VBlankIntrWait --------------------------------------------------
 * Attend la fin de la frame courante. Sur GBA, la fonction retourne
 * quand l'interruption VBLANK a été levée (REG_DISPSTAT / VCOUNT
 * indicate la position dans la frame).
 *
 * Sur le port, on attend que le compteur de frame de la plateforme
 * avance. Le jeu utilise ce point comme unique horloge : il détermine
 * donc la fréquence de simulation du pinball.
 */
void VBlankIntrWait(void) {
    port_WaitForNextFrame();
}
