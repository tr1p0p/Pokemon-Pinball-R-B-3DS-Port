/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * m4a parameters — COMPLEMENTARY linker script.
 *
 * Reproduces ld_script.txt:149-150 of the decomp (the
 * « m4a parameters » block):
 *
 *     gMaxLines = 0x3C;
 *     gNumMusicPlayers = 0x4;
 *
 * These are NOT variables: they are absolute symbols whose
 * address IS the value. src/m4a.c reads the value by casting the name
 * (the `char[]` array decays to a pointer, the cast yields the address):
 *
 *     #define NUM_MUSIC_PLAYERS ((u16)gNumMusicPlayers)  -> 4
 *     #define MAX_LINES         ((u32)gMaxLines)         -> 60
 *
 * TRAP ALREADY PAID (2026-10-27): defining them as real data (a
 * `char[1]` in audio_stubs.c) gave
 *     bound = (u16)&table = (u16)0x007CD000 = 0xD000 (53248)
 * in m4aSoundInit → out-of-bounds loop over gMPlayTable →
 * MPlayOpen(., track=NULL, .) → burst of writes to address 0 →
 * Azahar crash. The symbol's address MUST therefore be 0x4 / 0x3C.
 *
 * Passed to the link as the 3rd -T (see build.sh, function link_elf).
 */
gMaxLines = 0x3C;
gNumMusicPlayers = 0x4;

/* GBA palette (audit D2, 2026-10-27): storage is a SINGLE
 * uint16_t gPltt[512] block in hardware order (BG 0x05000000 then OBJ
 * 0x05000200, contiguous) — the order of two separate .bss arrays
 * was not guaranteed and a DMA of PLTT_SIZE=0x400 overflowed into IWRAM
 * without ever touching the OBJ palette. These aliases make the header's
 * externs gBgPltt/gObjPltt usable (size/indexing intact,
 * sizeof = 0x200). */
gBgPltt = gPltt;
gObjPltt = gPltt + 0x200;
