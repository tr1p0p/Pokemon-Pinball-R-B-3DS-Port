/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * GBA memory objects that the decompilation defines in its linker
 * script rather than in the C code.
 *
 * CONTEXT
 * -------
 * On GBA, the linker script (ld_script.txt) places the "extern"
 * variables at fixed addresses:
 *
 *   - sym_ewram.ld  : 556 symbols, including gMain, gPinballGameState,
 *                      gMain_spriteGroups*, gMain_saveData_*...
 *   - sym_bss.ld    : gTempGfxBuffer, gEReaderTextTileBuffer,
 *                      gTextTilemapBuffer, gOamBuffer, IntrMain_Buffer,
 *                      gBG0TilemapBuffer
 *   - sym_common.ld : gSoundInfo, gMPlayInfo_*, gMPlayTrack_*...
 *
 * agbcc emitted these variables in COMMON (no section), so the
 * linker could place them at a mandated address. With modern GCC, a
 * variable declared `extern` without a definition is simply absent: the
 * link fails.
 *
 * PORT CHOICE
 * -----------
 * No raw GBA address is used by the game's C code (verified:
 * zero occurrences of 0x02xxxxx / 0x05xxxxxx / 0x06xxxxxx / 0x07xxxxxx
 * in src/). The EWRAM/IWRAM addresses therefore have NO semantics for
 * the port: only the SIZE and ALIGNMENT of the objects matter.
 *
 * We can therefore provide these objects here, in C, with their exact size
 * and the EXACT TYPE declared by the game — a type mismatch would cause
 * a compilation error in the game code, or worse a
 * different layout.
 *
 * Two exceptions:
 *
 *   1. gMain_spriteGroups and its 69 aliases must be
 *      &gMain.spriteGroups[N]. gMain being a member of struct Main
 *      (offset 0x2F8 for the spriteGroups array), we cannot define them
 *      here: they are defined in the port's linker script
 *      (platform/tools/link_port.ld), which knows how to compute
 *      gMain + 0x2F8 + N * 0xB8.
 *
 *   2. gMPlayTrack_BGM / SE1 / SE2 / SE3 are referenced by
 *      data/sound_data.s (the `music_player` macro). They are defined
 *      here so the link succeeds; their content will be replaced by
 *      the MP2K player on axis 7.
 */

#include "gba/types.h"
#include "types.h"
#include "main.h"
#include <stddef.h>

/* --- Layout invariants (P4, 2026-10-27) ----------------------------
 * data/rom_2.s (macro spriteGroupAddrs) builds the group pointers
 * with a LITERAL stride of 0xB8, and the alias script
 * (platform/tools/spritegroup_aliases.ld, generated) sets
 * gMain_spriteGroups = gMain + 0x2F8 (US) / 0x2FC (EU). If GCC moved a
 * field, the asm tables would point into the middle of neighboring groups →
 * sprite "mix" (e.g. ball displayed as a Pokéball icon).
 * These asserts fail the build rather than render wrongly. */
/* EU base (build.sh -DPORT_BASE_EU, S3 2026-11-09): struct SaveData EU
 * adds `u8 language` → sizeof(SaveData) 0x274 → 0x278 → all the fields
 * after saveData in struct Main shift by +4 (measured, offsetof probe). */
#ifdef PORT_BASE_EU
#define PORT_MAIN_SPRITEGROUPS_OFFSET 0x2FC
#else
#define PORT_MAIN_SPRITEGROUPS_OFFSET 0x2F8
#endif
_Static_assert(sizeof(struct OamDataSimple) == 8,
               "OamDataSimple must be 8 o (stride of the game's tables)");
_Static_assert(offsetof(struct SpriteGroup, oam) == 0x08,
               "SpriteGroup.oam at 0x08 (decomp offset note)");
_Static_assert(sizeof(struct SpriteGroup) == 0xB8,
               "stride SpriteGroup = 0xB8 (literal step in data/rom_2.s)");
_Static_assert(offsetof(struct Main, spriteGroups) == PORT_MAIN_SPRITEGROUPS_OFFSET,
               "offset spriteGroups != PORT_MAIN_SPRITEGROUPS_OFFSET (alias gMain_spriteGroups_N)");

/* --- IWRAM (0x03000000) ------------------------------------------------
 * Sizes taken from sym_bss.ld:
 *   gTempGfxBuffer          . += 0x1800
 *   gEReaderTextTileBuffer  . += 0x0B00
 *   gTextTilemapBuffer      . += 0x2D00
 *   gOamBuffer              . += 0x0400
 *   IntrMain_Buffer         . += 0x0800
 *   gBG0TilemapBuffer       . += 0x1000
 */

/* `extern IWRAM_DATA u16 gTempGfxBuffer[];` — flexible size. We fix the
 * sym_bss.ld size (0x1800 bytes). */
u16 gTempGfxBuffer[0x1800 / 2];

/* `extern IWRAM_DATA u8 gEReaderTextTileBuffer[3][0x800];` */
u8 gEReaderTextTileBuffer[3][0x800];

/* `extern IWRAM_DATA u16 gTextTilemapBuffer[];` — 0x2D00 bytes. */
u16 gTextTilemapBuffer[0x2D00 / 2];

/* `extern IWRAM_DATA struct OamData gOamBuffer[128];`
 *
 * PORT A4: with camera culling removed, LoadSpriteSets loads the
 * ~84 SpriteSets of the field = ~364 entries. The VBlank DMA only copies
 * OAM_SIZE (128 entries) to gOamMem, and the per-band restaging
 * (board_split.c) repacks ≤ 128 itself per pass — this buffer no longer has
 * the GBA hardware constraint. */
#define GBA_OAM_BUFFER_SLOTS 512
struct OamData gOamBuffer[GBA_OAM_BUFFER_SLOTS];

/* `extern IWRAM_DATA u32 IntrMain_Buffer[0x200];` — 0x800 bytes. */
u32 IntrMain_Buffer[0x200];

/* `extern IWRAM_DATA u16 gBG0TilemapBuffer[32 * 0x40];` — 0x1000 bytes. */
u16 gBG0TilemapBuffer[32 * 0x40];

/* --- EWRAM (0x02000000) ----------------------------------------------- */

/* `extern EWRAM_DATA s16 gMain_saveData_customButtonConfig[][2];`
 * sym_ewram.ld : `. += 0x14` -> 5 entries of 2 s16. */
s16 gMain_saveData_customButtonConfig[5][2];

/* --- COMMON (m4a) -----------------------------------------------------
 * Sizes taken from sym_common.ld and sym_ewram.ld.
 *
 * These blocks only serve to make the link succeed as long as axis 7
 * (sound via the 3DS DSP) is not handled. They will then be replaced
 * by the MP2K player.
 */

/* sym_ewram.ld : gDpcmSampleBuffer . += 0x1000 */
u8 gDpcmSampleBuffer[0x1000];

/* music_player gMPlayInfo_BGM, gMPlayTrack_BGM, ... (data/sound_data.s)
 * Sizes: BGM 0x320, SE1 0x0F0, SE2 0x0F0, SE3 0x0A0. */
u8 gMPlayTrack_BGM[0x320];
u8 gMPlayTrack_SE1[0x0F0];
u8 gMPlayTrack_SE2[0x0F0];
u8 gMPlayTrack_SE3[0x0A0];

/* sym_common.ld : gMPlayInfo_SE3 . += 0x40, aligned on 16. */
u8 gMPlayInfo_SE3[0x40] __attribute__((aligned(16)));

/* --- GBA SRAM (0x0E000000) ---------------------------------------------
 * The physical SRAM is not mappable natively on 3DS. agb_sram.h
 * (patch patches.json) does: #define SRAM ((u32)gPortSram) — all the
 * save reads/writes (save.c, save_and_restore_game.c,
 * titlescreen.c) therefore land here.
 * 64 KB = max size of a GBA cartridge (Pinball only uses ~0x800).
 * The FIRST 0x8000 bytes are persistent (lane R7-P1: flushed to
 * sdmc:/3ds/pinball.sav by PortSramFlush); the rest stays in RAM. */
u8 gPortSram[0x10000];

/* Save write guard (lane D): != 0 → no flush of sdmc:/3ds/
 * pinball.sav. Set by trainer.c at the training warp ("nothing is saved
 * in training mode"); the R7 flush tests it before writing. The guard is
 * the keeper of this symbol in non-DEBUG builds — only the training guard
 * writes it today (arch/11, lane R7 — P1). */
int gPortSramGuard = 0;
