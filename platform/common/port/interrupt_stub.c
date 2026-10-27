/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stub du dispatcher d'interruptions GBA (IntrMain).
 *
 * SUR GBA
 * -------
 * src/crt0.s fournit IntrMain, un handler ARM qui :
 *   - lit REG_IE / REG_IF,
 *   - cherche le bit d'interruption le plus prioritaire,
 *   - efface le drapeau dans REG_IF,
 *   - appelle gIntrTable[slot] via une branche Thumb.
 *
 * AgbMain() fait ensuite :
 *   DmaCopy32(3, IntrMain, IntrMain_Buffer, sizeof(IntrMain_Buffer));
 *   INTR_VECTOR = IntrMain_Buffer;
 * ce qui recopie le handler dans le vecteur d'interruption à 0x03007FFC.
 *
 * SUR 3DS / DS
 * ------------
 * Il n'y a pas d'interruption GBA : le VBlank est simulé par
 * port_WaitForNextFrame() (platform/common/port/frame_sync.h), qui attend
 * que le compteur de frame de la plateforme avance.
 *
 * Conséquences :
 *   - REG_IE / REG_IF / REG_IME sont sans effet : les écritures du jeu
 *     (EnableVBlankInterrupts, DisableVBlankInterrupts) restent sans effet
 *     de bord, ce qui est correct ;
 *   - les gestionnaires de la table gIntrTable (VBlankIntr, VCountIntr,
 *     SerialIntr, Timer3Intr) ne sont jamais appelés par le hardware.
 *
 * Le jeu en a besoin de deux :
 *   - VBlankIntr   : appelle m4aSoundVSync() et positionne INTR_CHECK.
 *     Sans elle, INTR_CHECK ne serait jamais armé — mais INTR_CHECK n'est
 *     lu que par src/link.c (câble link), inactif en mode solo ;
 *   - VCountIntr   : gere le panneau de magasin (shop panel) et arme
 *     REG_DISPSTAT pour la synchronisation VCOUNT.
 *
 * On les appelle donc DIRECTEMENT au bon moment du cycle, depuis la
 * couche port :
 *   - VBlankIntr  : immediatement apres port_WaitForNextFrame() rend la
 *     main, c'est-a-dire juste apres le VBlank simule ;
 *   - VCountIntr  : elle attend `while (!(REG_DISPSTAT & DISPSTAT_HBLANK))`,
 *     une attente de position dans la frame GBA. Sur le port, on neutralise
 *     cette attente et on l'appelle une fois par frame.
 *
 * Le tableau gIntrTable lui-meme reste celui du jeu (data/rom_2.s fournit
 * gIntrTableTemplate, copie dans gIntrTable par InitIntrHandlers).
 *
 * INTR_MAIN_STUB_SIZE
 * -------------------
 * AgbMain() copie sizeof(IntrMain_Buffer) = 0x800 octets depuis IntrMain.
 * Il faut donc que le tableau soit au moins aussi grand, sinon la copie
 * lit hors du symbole (le stub doit donc etre correctement dimensionne).
 * On le remplit de zeros : le contenu n'est jamais execute.
 */

#include "port/gba_mem.h"
#include "port/interrupt_stub.h"

#include <string.h>

/* Table d'interruptions du jeu (main.h). Remplie par InitIntrHandlers(). */
typedef void (*IntrFunc)(void);
extern IntrFunc gIntrTable[14];

/* Table de 0x800 mots, comme IntrMain_Buffer. */
uint32_t IntrMain[INTR_MAIN_STUB_SIZE / sizeof(uint32_t)];

/* Drapeau arme par le handler VBlank (equivalent de INTR_CHECK). */
volatile uint16_t gPortVBlankFlag;

void Port_IntrMain_Reset(void)
{
    memset(IntrMain, 0, sizeof(IntrMain));
    gPortVBlankFlag = 0;
}

/*
 * Place le port dans la phase VBlank de la frame simulee.
 *
 * REG_DISPSTAT : bit HBLANK positionne (VCountIntr boucle dessus) et
 * bit VBLANK positionne (indique au jeu qu'on est en VBlank).
 *
 * REG_VCOUNT : 160 est le debut du VBlank sur GBA (la frame compte 228
 * lignes, dont les 68 dernieres en VBlank). Le jeu s'en sert pour
 * attendre la fin du VBlank.
 */
void Port_IntrMain_BeginFrame(void)
{
    uint16_t *dispstat = &((uint16_t*)gIoMem)[PORT_IO_DISPSTAT >> 1];
    uint16_t *vcount = &((uint16_t*)gIoMem)[PORT_IO_VCOUNT >> 1];

    *dispstat |= (uint16_t)(PORT_DISPSTAT_HBLANK | PORT_DISPSTAT_VBLANK);
    *vcount = 160;
}

/*
 * Appelle le gestionnaire VBlank du jeu (gIntrTable[2]).
 *
 * gIntrTable est un tableau EWRAM de 14 IntrFunc, rempli par
 * InitIntrHandlers() a partir de gIntrTableTemplate (data/rom_2.s) :
 *   [0] SerialIntr  [1] Timer3Intr  [2] VBlankIntr  [3] IntrDummy
 *   [4] VCountIntr  [5..13] IntrDummy
 *
 * Le port appelle directement VBlankIntr() et VCountIntr() plutot que de
 * passer par gIntrTable : le jeu peut ainsi remplacer ces gestionnaires
 * (SetVBlankIntrFunc) et le port continue de suivre.
 */
void Port_IntrMain_CallVBlank(void)
{
    void (*handler)(void);
    gPortVBlankFlag = 1;
    handler = gIntrTable[2];
    if (handler != 0) {
        handler();
    }
}

void Port_IntrMain_CallVCount(void)
{
    void (*handler)(void);
    handler = gIntrTable[4];
    if (handler != 0) {
        handler();
    }
}
