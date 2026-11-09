/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Objets de la mémoire GBA que la décompilation définit dans son script
 * de liaison et non dans le code C.
 *
 * CONTEXTE
 * --------
 * Sur GBA, le script de liaison (ld_script.txt) place les variables
 * "extern" à des adresses fixes :
 *
 *   - sym_ewram.ld  : 556 symboles, dont gMain, gPinballGameState,
 *                      gMain_spriteGroups*, gMain_saveData_*...
 *   - sym_bss.ld    : gTempGfxBuffer, gEReaderTextTileBuffer,
 *                      gTextTilemapBuffer, gOamBuffer, IntrMain_Buffer,
 *                      gBG0TilemapBuffer
 *   - sym_common.ld : gSoundInfo, gMPlayInfo_*, gMPlayTrack_*...
 *
 * agbcc émettait ces variables en COMMON (pas de section), si bien que le
 * linker pouvait les placer à une adresse imposée. Avec GCC moderne, une
 * variable déclarée `extern` sans définition est simplement absente : le
 * lien échoue.
 *
 * CHOIX DU PORT
 * -------------
 * Aucune adresse GBA brute n'est utilisée par le code C du jeu (vérifié :
 * zéro occurrence de 0x02xxxxx / 0x05xxxxxx / 0x06xxxxxx / 0x07xxxxxx
 * dans src/). Les adresses EWRAM/IWRAM n'ont donc AUCUNE sémantique pour
 * le port : seule la TAILLE et l'ALIGNEMENT des objets comptent.
 *
 * On peut donc fournir ces objets ici, en C, avec leur taille exacte et
 * le TYPE EXACT déclaré par le jeu — un mismatch de type provoquerait
 * une erreur de compilation dans le code du jeu, ou pire un layout
 * différent.
 *
 * Deux exceptions :
 *
 *   1. gMain_spriteGroups et ses 69 alias doivent valoir
 *      &gMain.spriteGroups[N]. gMain étant un membre de struct Main
 *      (offset 0x2F8 pour le tableau spriteGroups), on ne peut pas les
 *      définir ici : ils sont définis dans le script de liaison du port
 *      (platform/tools/link_port.ld), qui sait calculer
 *      gMain + 0x2F8 + N * 0xB8.
 *
 *   2. gMPlayTrack_BGM / SE1 / SE2 / SE3 sont référencées par
 *      data/sound_data.s (la macro `music_player`). Elles sont définies
 *      ici pour que le lien aboutisse ; leur contenu sera remplacé par
 *      le lecteur MP2K de l'axe 7.
 */

#include "gba/types.h"
#include "types.h"
#include "main.h"
#include <stddef.h>

/* --- Invariants de layout (P4, 2026-10-27) ----------------------------
 * data/rom_2.s (macro spriteGroupAddrs) forme les pointeurs de groupes
 * avec un pas LITTÉRAL 0xB8, et le script d'alias
 * (platform/tools/spritegroup_aliases.ld, généré) pose
 * gMain_spriteGroups = gMain + 0x2F8 (US) / 0x2FC (EU). Si GCC déplaçait
 * un champ, les tables asm pointeraient au milieu des groupes voisins →
 * « mix » de sprites (ex. bille affichée comme icône Pokéball).
 * Ces asserts font échouer le build plutôt que de rendre faux. */
/* Base EU (build.sh -DPORT_BASE_EU, S3 2026-11-09) : struct SaveData EU
 * ajoute `u8 language` → sizeof(SaveData) 0x274 → 0x278 → tous les champs
 * post-saveData de struct Main décalent de +4 (mesuré, probe offsetof). */
#ifdef PORT_BASE_EU
#define PORT_MAIN_SPRITEGROUPS_OFFSET 0x2FC
#else
#define PORT_MAIN_SPRITEGROUPS_OFFSET 0x2F8
#endif
_Static_assert(sizeof(struct OamDataSimple) == 8,
               "OamDataSimple doit faire 8 o (stride des tables du jeu)");
_Static_assert(offsetof(struct SpriteGroup, oam) == 0x08,
               "SpriteGroup.oam à 0x08 (note d'offset du décomp)");
_Static_assert(sizeof(struct SpriteGroup) == 0xB8,
               "stride SpriteGroup = 0xB8 (pas littéral dans data/rom_2.s)");
_Static_assert(offsetof(struct Main, spriteGroups) == PORT_MAIN_SPRITEGROUPS_OFFSET,
               "offset spriteGroups != PORT_MAIN_SPRITEGROUPS_OFFSET (alias gMain_spriteGroups_N)");

/* --- IWRAM (0x03000000) ------------------------------------------------
 * Tailles issues de sym_bss.ld :
 *   gTempGfxBuffer          . += 0x1800
 *   gEReaderTextTileBuffer  . += 0x0B00
 *   gTextTilemapBuffer      . += 0x2D00
 *   gOamBuffer              . += 0x0400
 *   IntrMain_Buffer         . += 0x0800
 *   gBG0TilemapBuffer       . += 0x1000
 */

/* `extern IWRAM_DATA u16 gTempGfxBuffer[];` — taille flexible. On fixe
 * la taille du sym_bss.ld (0x1800 octets). */
u16 gTempGfxBuffer[0x1800 / 2];

/* `extern IWRAM_DATA u8 gEReaderTextTileBuffer[3][0x800];` */
u8 gEReaderTextTileBuffer[3][0x800];

/* `extern IWRAM_DATA u16 gTextTilemapBuffer[];` — 0x2D00 octets. */
u16 gTextTilemapBuffer[0x2D00 / 2];

/* `extern IWRAM_DATA struct OamData gOamBuffer[128];`
 *
 * PORT A4 : avec le culling caméra supprimé, LoadSpriteSets charge les
 * ~84 SpriteSets du field = ~364 entrées. Le DMA VBlank ne copie que
 * OAM_SIZE (128 entrées) vers gOamMem, et le restage par bande
 * (board_split.c) repacke lui-même ≤ 128 par passe — ce tampon n'a plus
 * la contrainte matérielle GBA. */
#define GBA_OAM_BUFFER_SLOTS 512
struct OamData gOamBuffer[GBA_OAM_BUFFER_SLOTS];

/* `extern IWRAM_DATA u32 IntrMain_Buffer[0x200];` — 0x800 octets. */
u32 IntrMain_Buffer[0x200];

/* `extern IWRAM_DATA u16 gBG0TilemapBuffer[32 * 0x40];` — 0x1000 octets. */
u16 gBG0TilemapBuffer[32 * 0x40];

/* --- EWRAM (0x02000000) ----------------------------------------------- */

/* `extern EWRAM_DATA s16 gMain_saveData_customButtonConfig[][2];`
 * sym_ewram.ld : `. += 0x14` -> 5 entrees de 2 s16. */
s16 gMain_saveData_customButtonConfig[5][2];

/* --- COMMON (m4a) -----------------------------------------------------
 * Tailles issues de sym_common.ld et sym_ewram.ld.
 *
 * Ces blocs ne servent qu'a faire aboutir le lien tant que l'axe 7
 * (son via le DSP 3DS) n'est pas traite. Ils seront alors remplaces
 * par le lecteur MP2K.
 */

/* sym_ewram.ld : gDpcmSampleBuffer . += 0x1000 */
u8 gDpcmSampleBuffer[0x1000];

/* music_player gMPlayInfo_BGM, gMPlayTrack_BGM, ... (data/sound_data.s)
 * Tailles : BGM 0x320, SE1 0x0F0, SE2 0x0F0, SE3 0x0A0. */
u8 gMPlayTrack_BGM[0x320];
u8 gMPlayTrack_SE1[0x0F0];
u8 gMPlayTrack_SE2[0x0F0];
u8 gMPlayTrack_SE3[0x0A0];

/* sym_common.ld : gMPlayInfo_SE3 . += 0x40, aligné sur 16. */
u8 gMPlayInfo_SE3[0x40] __attribute__((aligned(16)));

/* --- SRAM GBA (0x0E000000) ---------------------------------------------
 * La SRAM physique n'est pas mappable en natif sur 3DS. agb_sram.h
 * (patch patches.json) fait : #define SRAM ((u32)gPortSram) — toutes les
 * lectures/écritures de sauvegarde (save.c, save_and_restore_game.c,
 * titlescreen.c) atterrissent donc ici.
 * 64 Ko = taille max d'une cartouche GBA (Pinball n'utilise que ~0x800).
 * Actuellement non persistant (RAM seule) : les sauvegardes vivent le
 * temps de la session — persistance = axe 8 (packaging, archives FS). */
u8 gPortSram[0x10000];

/* Garde d'écriture save (lane D) : != 0 → aucun flush de sdmc:/3ds/
 * pinball.sav. Posée par trainer.c au warp training (« rien n'est sauvegardé
 * en mode training ») ; le flush R7 doit tester ce drapeau avant d'écrire
 * (arch/11, lane R7 — P1). */
int gPortSramGuard = 0;
