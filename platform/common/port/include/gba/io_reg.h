/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * SURCOUCHE GÉNÉRÉE — ne pas modifier à la main.
 * Source : Refs/pokepinballrs/include/gba/io_reg.h
 * Régénérer : python3 platform/tools/gen_port_io_reg.py
 *
 * Les accesseurs REG_* sont redirigés vers la mémoire I/O logicielle
 * gIoMem (voir platform/common/port/gba_mem.c).
 *
 * Les adresses REG_ADDR_* sont AUSSI redirigées vers gIoMem, et non
 * laissées à 0x04000000. En effet, le décompilation utilise REG_ADDR_*
 * comme pointeur brut dans trois fichiers :
 *
 *   - src/m4a.c     : `*(vu8 *)REG_ADDR_VCOUNT`, `(vu8 *)REG_ADDR_NR10`...
 *   - src/link.c   : `*(vu32 *)REG_ADDR_SIOCNT`, `*((u64 *)REG_ADDR_SIOMULTI0)`
 *   - src/gbplayer.c : `(vu32 *)REG_ADDR_DMA3`
 *
 * Sur 3DS, 0x04000000 n'est pas mappable par l'application (c'est la
 * plage des registres du systeme). Il faut donc que ces pointeurs
 * bruts pointent dans gIoMem, qui est la memoire I/O simulee.
 *
 * Consequence : REG_ADDR_X et REG_X designent le meme octet. C'est
 * coherent, et c'est exactement le comportement de la GBA ou tous les
 * registres sont dans une fenetre contigue.
 */

#ifndef GUARD_GBA_IO_REG_H
#define GUARD_GBA_IO_REG_H

#ifndef __ASSEMBLER__ /* data .s : pas de C inline (2026-10-30) */
#include "port/gba_mem.h"
#endif
#define REG_BASE 0x4000000 // I/O register base address

// I/O register offsets

#define REG_OFFSET_DISPCNT     0x0
#define REG_OFFSET_DISPSTAT    0x4
#define REG_OFFSET_VCOUNT      0x6
#define REG_OFFSET_BG0CNT      0x8
#define REG_OFFSET_BG1CNT      0xa
#define REG_OFFSET_BG2CNT      0xc
#define REG_OFFSET_BG3CNT      0xe
#define REG_OFFSET_BG0HOFS     0x10
#define REG_OFFSET_BG0VOFS     0x12
#define REG_OFFSET_BG1HOFS     0x14
#define REG_OFFSET_BG1VOFS     0x16
#define REG_OFFSET_BG2HOFS     0x18
#define REG_OFFSET_BG2VOFS     0x1a
#define REG_OFFSET_BG3HOFS     0x1c
#define REG_OFFSET_BG3VOFS     0x1e
#define REG_OFFSET_BG2PA       0x20
#define REG_OFFSET_BG2PB       0x22
#define REG_OFFSET_BG2PC       0x24
#define REG_OFFSET_BG2PD       0x26
#define REG_OFFSET_BG2X        0x28
#define REG_OFFSET_BG2X_L      0x28
#define REG_OFFSET_BG2X_H      0x2a
#define REG_OFFSET_BG2Y        0x2c
#define REG_OFFSET_BG2Y_L      0x2c
#define REG_OFFSET_BG2Y_H      0x2e
#define REG_OFFSET_BG3PA       0x30
#define REG_OFFSET_BG3PB       0x32
#define REG_OFFSET_BG3PC       0x34
#define REG_OFFSET_BG3PD       0x36
#define REG_OFFSET_BG3X        0x38
#define REG_OFFSET_BG3X_L      0x38
#define REG_OFFSET_BG3X_H      0x3a
#define REG_OFFSET_BG3Y        0x3c
#define REG_OFFSET_BG3Y_L      0x3c
#define REG_OFFSET_BG3Y_H      0x3e
#define REG_OFFSET_WIN0H       0x40
#define REG_OFFSET_WIN1H       0x42
#define REG_OFFSET_WIN0V       0x44
#define REG_OFFSET_WIN1V       0x46
#define REG_OFFSET_WININ       0x48
#define REG_OFFSET_WINOUT      0x4a
#define REG_OFFSET_MOSAIC      0x4c
#define REG_OFFSET_BLDCNT      0x50
#define REG_OFFSET_BLDALPHA    0x52
#define REG_OFFSET_BLDY        0x54

#define REG_OFFSET_SOUND1CNT_L 0x60
#define REG_OFFSET_NR10        0x60
#define REG_OFFSET_SOUND1CNT_H 0x62
#define REG_OFFSET_NR11        0x62
#define REG_OFFSET_NR12        0x63
#define REG_OFFSET_SOUND1CNT_X 0x64
#define REG_OFFSET_NR13        0x64
#define REG_OFFSET_NR14        0x65
#define REG_OFFSET_SOUND2CNT_L 0x68
#define REG_OFFSET_NR21        0x68
#define REG_OFFSET_NR22        0x69
#define REG_OFFSET_SOUND2CNT_H 0x6c
#define REG_OFFSET_NR23        0x6c
#define REG_OFFSET_NR24        0x6d
#define REG_OFFSET_SOUND3CNT_L 0x70
#define REG_OFFSET_NR30        0x70
#define REG_OFFSET_SOUND3CNT_H 0x72
#define REG_OFFSET_NR31        0x72
#define REG_OFFSET_NR32        0x73
#define REG_OFFSET_SOUND3CNT_X 0x74
#define REG_OFFSET_NR33        0x74
#define REG_OFFSET_NR34        0x75
#define REG_OFFSET_SOUND4CNT_L 0x78
#define REG_OFFSET_NR41        0x78
#define REG_OFFSET_NR42        0x79
#define REG_OFFSET_SOUND4CNT_H 0x7c
#define REG_OFFSET_NR43        0x7c
#define REG_OFFSET_NR44        0x7d
#define REG_OFFSET_SOUNDCNT_L  0x80
#define REG_OFFSET_NR50        0x80
#define REG_OFFSET_NR51        0x81
#define REG_OFFSET_SOUNDCNT_H  0x82
#define REG_OFFSET_SOUNDCNT_X  0x84
#define REG_OFFSET_NR52        0x84
#define REG_OFFSET_SOUNDBIAS   0x88
#define REG_OFFSET_SOUNDBIAS_L 0x88
#define REG_OFFSET_SOUNDBIAS_H 0x89
#define REG_OFFSET_WAVE_RAM0   0x90
#define REG_OFFSET_WAVE_RAM1   0x94
#define REG_OFFSET_WAVE_RAM2   0x98
#define REG_OFFSET_WAVE_RAM3   0x9c
#define REG_OFFSET_FIFO_A      0xa0
#define REG_OFFSET_FIFO_B      0xa4

#define REG_OFFSET_DMA0        0xb0
#define REG_OFFSET_DMA0SAD     0xb0
#define REG_OFFSET_DMA0SAD_L   0xb0
#define REG_OFFSET_DMA0SAD_H   0xb2
#define REG_OFFSET_DMA0DAD     0xb4
#define REG_OFFSET_DMA0DAD_L   0xb4
#define REG_OFFSET_DMA0DAD_H   0xb6
#define REG_OFFSET_DMA0CNT     0xb8
#define REG_OFFSET_DMA0CNT_L   0xb8
#define REG_OFFSET_DMA0CNT_H   0xba
#define REG_OFFSET_DMA1        0xbc
#define REG_OFFSET_DMA1SAD     0xbc
#define REG_OFFSET_DMA1SAD_L   0xbc
#define REG_OFFSET_DMA1SAD_H   0xbe
#define REG_OFFSET_DMA1DAD     0xc0
#define REG_OFFSET_DMA1DAD_L   0xc0
#define REG_OFFSET_DMA1DAD_H   0xc2
#define REG_OFFSET_DMA1CNT     0xc4
#define REG_OFFSET_DMA1CNT_L   0xc4
#define REG_OFFSET_DMA1CNT_H   0xc6
#define REG_OFFSET_DMA2        0xc8
#define REG_OFFSET_DMA2SAD     0xc8
#define REG_OFFSET_DMA2SAD_L   0xc8
#define REG_OFFSET_DMA2SAD_H   0xca
#define REG_OFFSET_DMA2DAD     0xcc
#define REG_OFFSET_DMA2DAD_L   0xcc
#define REG_OFFSET_DMA2DAD_H   0xce
#define REG_OFFSET_DMA2CNT     0xd0
#define REG_OFFSET_DMA2CNT_L   0xd0
#define REG_OFFSET_DMA2CNT_H   0xd2
#define REG_OFFSET_DMA3        0xd4
#define REG_OFFSET_DMA3SAD     0xd4
#define REG_OFFSET_DMA3SAD_L   0xd4
#define REG_OFFSET_DMA3SAD_H   0xd6
#define REG_OFFSET_DMA3DAD     0xd8
#define REG_OFFSET_DMA3DAD_L   0xd8
#define REG_OFFSET_DMA3DAD_H   0xda
#define REG_OFFSET_DMA3CNT     0xdc
#define REG_OFFSET_DMA3CNT_L   0xdc
#define REG_OFFSET_DMA3CNT_H   0xde

#define REG_OFFSET_TMCNT       0x100
#define REG_OFFSET_TMCNT_L     0x100
#define REG_OFFSET_TMCNT_H     0x102
#define REG_OFFSET_TM0CNT      0x100
#define REG_OFFSET_TM0CNT_L    0x100
#define REG_OFFSET_TM0CNT_H    0x102
#define REG_OFFSET_TM1CNT      0x104
#define REG_OFFSET_TM1CNT_L    0x104
#define REG_OFFSET_TM1CNT_H    0x106
#define REG_OFFSET_TM2CNT      0x108
#define REG_OFFSET_TM2CNT_L    0x108
#define REG_OFFSET_TM2CNT_H    0x10a
#define REG_OFFSET_TM3CNT      0x10c
#define REG_OFFSET_TM3CNT_L    0x10c
#define REG_OFFSET_TM3CNT_H    0x10e

#define REG_OFFSET_SIOCNT      0x128
#define REG_OFFSET_SIODATA8    0x12a
#define REG_OFFSET_SIODATA32   0x120
#define REG_OFFSET_SIOMLT_SEND 0x12a
#define REG_OFFSET_SIOMLT_RECV 0x120
#define REG_OFFSET_SIOMULTI0   0x120
#define REG_OFFSET_SIOMULTI1   0x122
#define REG_OFFSET_SIOMULTI2   0x124
#define REG_OFFSET_SIOMULTI3   0x126

#define REG_OFFSET_KEYINPUT    0x130
#define REG_OFFSET_KEYCNT      0x132

#define REG_OFFSET_RCNT        0x134

#define REG_OFFSET_JOYCNT      0x140
#define REG_OFFSET_JOYSTAT     0x158
#define REG_OFFSET_JOY_RECV    0x150
#define REG_OFFSET_JOY_RECV_L  0x150
#define REG_OFFSET_JOY_RECV_H  0x152
#define REG_OFFSET_JOY_TRANS   0x154
#define REG_OFFSET_JOY_TRANS_L 0x154
#define REG_OFFSET_JOY_TRANS_H 0x156

#define REG_OFFSET_IME         0x208
#define REG_OFFSET_IE          0x200
#define REG_OFFSET_IF          0x202

#define REG_OFFSET_WAITCNT     0x204

// I/O register addresses

#define REG_ADDR_DISPCNT ((u8 *)gIoMem + 0x0)
#define REG_ADDR_DISPSTAT ((u8 *)gIoMem + 0x4)
#define REG_ADDR_VCOUNT ((u8 *)gIoMem + 0x6)
#define REG_ADDR_BG0CNT ((u8 *)gIoMem + 0x8)
#define REG_ADDR_BG1CNT ((u8 *)gIoMem + 0xa)
#define REG_ADDR_BG2CNT ((u8 *)gIoMem + 0xc)
#define REG_ADDR_BG3CNT ((u8 *)gIoMem + 0xe)
#define REG_ADDR_BG0HOFS ((u8 *)gIoMem + 0x10)
#define REG_ADDR_BG0VOFS ((u8 *)gIoMem + 0x12)
#define REG_ADDR_BG1HOFS ((u8 *)gIoMem + 0x14)
#define REG_ADDR_BG1VOFS ((u8 *)gIoMem + 0x16)
#define REG_ADDR_BG2HOFS ((u8 *)gIoMem + 0x18)
#define REG_ADDR_BG2VOFS ((u8 *)gIoMem + 0x1a)
#define REG_ADDR_BG3HOFS ((u8 *)gIoMem + 0x1c)
#define REG_ADDR_BG3VOFS ((u8 *)gIoMem + 0x1e)
#define REG_ADDR_BG2PA ((u8 *)gIoMem + 0x20)
#define REG_ADDR_BG2PB ((u8 *)gIoMem + 0x22)
#define REG_ADDR_BG2PC ((u8 *)gIoMem + 0x24)
#define REG_ADDR_BG2PD ((u8 *)gIoMem + 0x26)
#define REG_ADDR_BG2X ((u8 *)gIoMem + 0x28)
#define REG_ADDR_BG2X_L ((u8 *)gIoMem + 0x28)
#define REG_ADDR_BG2X_H ((u8 *)gIoMem + 0x2a)
#define REG_ADDR_BG2Y ((u8 *)gIoMem + 0x2c)
#define REG_ADDR_BG2Y_L ((u8 *)gIoMem + 0x2c)
#define REG_ADDR_BG2Y_H ((u8 *)gIoMem + 0x2e)
#define REG_ADDR_BG3PA ((u8 *)gIoMem + 0x30)
#define REG_ADDR_BG3PB ((u8 *)gIoMem + 0x32)
#define REG_ADDR_BG3PC ((u8 *)gIoMem + 0x34)
#define REG_ADDR_BG3PD ((u8 *)gIoMem + 0x36)
#define REG_ADDR_BG3X ((u8 *)gIoMem + 0x38)
#define REG_ADDR_BG3X_L ((u8 *)gIoMem + 0x38)
#define REG_ADDR_BG3X_H ((u8 *)gIoMem + 0x3a)
#define REG_ADDR_BG3Y ((u8 *)gIoMem + 0x3c)
#define REG_ADDR_BG3Y_L ((u8 *)gIoMem + 0x3c)
#define REG_ADDR_BG3Y_H ((u8 *)gIoMem + 0x3e)
#define REG_ADDR_WIN0H ((u8 *)gIoMem + 0x40)
#define REG_ADDR_WIN1H ((u8 *)gIoMem + 0x42)
#define REG_ADDR_WIN0V ((u8 *)gIoMem + 0x44)
#define REG_ADDR_WIN1V ((u8 *)gIoMem + 0x46)
#define REG_ADDR_WININ ((u8 *)gIoMem + 0x48)
#define REG_ADDR_WINOUT ((u8 *)gIoMem + 0x4a)
#define REG_ADDR_MOSAIC ((u8 *)gIoMem + 0x4c)
#define REG_ADDR_BLDCNT ((u8 *)gIoMem + 0x50)
#define REG_ADDR_BLDALPHA ((u8 *)gIoMem + 0x52)
#define REG_ADDR_BLDY ((u8 *)gIoMem + 0x54)

#define REG_ADDR_SOUND1CNT_L ((u8 *)gIoMem + 0x60)
#define REG_ADDR_NR10 ((u8 *)gIoMem + 0x60)
#define REG_ADDR_SOUND1CNT_H ((u8 *)gIoMem + 0x62)
#define REG_ADDR_NR11 ((u8 *)gIoMem + 0x62)
#define REG_ADDR_NR12 ((u8 *)gIoMem + 0x63)
#define REG_ADDR_SOUND1CNT_X ((u8 *)gIoMem + 0x64)
#define REG_ADDR_NR13 ((u8 *)gIoMem + 0x64)
#define REG_ADDR_NR14 ((u8 *)gIoMem + 0x65)
#define REG_ADDR_SOUND2CNT_L ((u8 *)gIoMem + 0x68)
#define REG_ADDR_NR21 ((u8 *)gIoMem + 0x68)
#define REG_ADDR_NR22 ((u8 *)gIoMem + 0x69)
#define REG_ADDR_SOUND2CNT_H ((u8 *)gIoMem + 0x6c)
#define REG_ADDR_NR23 ((u8 *)gIoMem + 0x6c)
#define REG_ADDR_NR24 ((u8 *)gIoMem + 0x6d)
#define REG_ADDR_SOUND3CNT_L ((u8 *)gIoMem + 0x70)
#define REG_ADDR_NR30 ((u8 *)gIoMem + 0x70)
#define REG_ADDR_SOUND3CNT_H ((u8 *)gIoMem + 0x72)
#define REG_ADDR_NR31 ((u8 *)gIoMem + 0x72)
#define REG_ADDR_NR32 ((u8 *)gIoMem + 0x73)
#define REG_ADDR_SOUND3CNT_X ((u8 *)gIoMem + 0x74)
#define REG_ADDR_NR33 ((u8 *)gIoMem + 0x74)
#define REG_ADDR_NR34 ((u8 *)gIoMem + 0x75)
#define REG_ADDR_SOUND4CNT_L ((u8 *)gIoMem + 0x78)
#define REG_ADDR_NR41 ((u8 *)gIoMem + 0x78)
#define REG_ADDR_NR42 ((u8 *)gIoMem + 0x79)
#define REG_ADDR_SOUND4CNT_H ((u8 *)gIoMem + 0x7c)
#define REG_ADDR_NR43 ((u8 *)gIoMem + 0x7c)
#define REG_ADDR_NR44 ((u8 *)gIoMem + 0x7d)
#define REG_ADDR_SOUNDCNT_L ((u8 *)gIoMem + 0x80)
#define REG_ADDR_NR50 ((u8 *)gIoMem + 0x80)
#define REG_ADDR_NR51 ((u8 *)gIoMem + 0x81)
#define REG_ADDR_SOUNDCNT_H ((u8 *)gIoMem + 0x82)
#define REG_ADDR_SOUNDCNT_X ((u8 *)gIoMem + 0x84)
#define REG_ADDR_NR52 ((u8 *)gIoMem + 0x84)
#define REG_ADDR_SOUNDBIAS ((u8 *)gIoMem + 0x88)
#define REG_ADDR_SOUNDBIAS_L ((u8 *)gIoMem + 0x88)
#define REG_ADDR_SOUNDBIAS_H ((u8 *)gIoMem + 0x89)
#define REG_ADDR_WAVE_RAM0 ((u8 *)gIoMem + 0x90)
#define REG_ADDR_WAVE_RAM1 ((u8 *)gIoMem + 0x94)
#define REG_ADDR_WAVE_RAM2 ((u8 *)gIoMem + 0x98)
#define REG_ADDR_WAVE_RAM3 ((u8 *)gIoMem + 0x9c)
#define REG_ADDR_FIFO_A ((u8 *)gIoMem + 0xa0)
#define REG_ADDR_FIFO_B ((u8 *)gIoMem + 0xa4)

#define REG_ADDR_DMA0 ((u8 *)gIoMem + 0xb0)
#define REG_ADDR_DMA0SAD ((u8 *)gIoMem + 0xb0)
#define REG_ADDR_DMA0DAD ((u8 *)gIoMem + 0xb4)
#define REG_ADDR_DMA0CNT ((u8 *)gIoMem + 0xb8)
#define REG_ADDR_DMA0CNT_L ((u8 *)gIoMem + 0xb8)
#define REG_ADDR_DMA0CNT_H ((u8 *)gIoMem + 0xba)
#define REG_ADDR_DMA1 ((u8 *)gIoMem + 0xbc)
#define REG_ADDR_DMA1SAD ((u8 *)gIoMem + 0xbc)
#define REG_ADDR_DMA1DAD ((u8 *)gIoMem + 0xc0)
#define REG_ADDR_DMA1CNT ((u8 *)gIoMem + 0xc4)
#define REG_ADDR_DMA1CNT_L ((u8 *)gIoMem + 0xc4)
#define REG_ADDR_DMA1CNT_H ((u8 *)gIoMem + 0xc6)
#define REG_ADDR_DMA2 ((u8 *)gIoMem + 0xc8)
#define REG_ADDR_DMA2SAD ((u8 *)gIoMem + 0xc8)
#define REG_ADDR_DMA2DAD ((u8 *)gIoMem + 0xcc)
#define REG_ADDR_DMA2CNT ((u8 *)gIoMem + 0xd0)
#define REG_ADDR_DMA2CNT_L ((u8 *)gIoMem + 0xd0)
#define REG_ADDR_DMA2CNT_H ((u8 *)gIoMem + 0xd2)
#define REG_ADDR_DMA3 ((u8 *)gIoMem + 0xd4)
#define REG_ADDR_DMA3SAD ((u8 *)gIoMem + 0xd4)
#define REG_ADDR_DMA3DAD ((u8 *)gIoMem + 0xd8)
#define REG_ADDR_DMA3CNT ((u8 *)gIoMem + 0xdc)
#define REG_ADDR_DMA3CNT_L ((u8 *)gIoMem + 0xdc)
#define REG_ADDR_DMA3CNT_H ((u8 *)gIoMem + 0xde)

#define REG_ADDR_TMCNT ((u8 *)gIoMem + 0x100)
#define REG_ADDR_TMCNT_L ((u8 *)gIoMem + 0x100)
#define REG_ADDR_TMCNT_H ((u8 *)gIoMem + 0x102)
#define REG_ADDR_TM0CNT ((u8 *)gIoMem + 0x100)
#define REG_ADDR_TM0CNT_L ((u8 *)gIoMem + 0x100)
#define REG_ADDR_TM0CNT_H ((u8 *)gIoMem + 0x102)
#define REG_ADDR_TM1CNT ((u8 *)gIoMem + 0x104)
#define REG_ADDR_TM1CNT_L ((u8 *)gIoMem + 0x104)
#define REG_ADDR_TM1CNT_H ((u8 *)gIoMem + 0x106)
#define REG_ADDR_TM2CNT ((u8 *)gIoMem + 0x108)
#define REG_ADDR_TM2CNT_L ((u8 *)gIoMem + 0x108)
#define REG_ADDR_TM2CNT_H ((u8 *)gIoMem + 0x10a)
#define REG_ADDR_TM3CNT ((u8 *)gIoMem + 0x10c)
#define REG_ADDR_TM3CNT_L ((u8 *)gIoMem + 0x10c)
#define REG_ADDR_TM3CNT_H ((u8 *)gIoMem + 0x10e)

#define REG_ADDR_SIOCNT ((u8 *)gIoMem + 0x128)
#define REG_ADDR_SIODATA8 ((u8 *)gIoMem + 0x12a)
#define REG_ADDR_SIODATA32 ((u8 *)gIoMem + 0x120)
#define REG_ADDR_SIOMLT_SEND ((u8 *)gIoMem + 0x12a)
#define REG_ADDR_SIOMLT_RECV ((u8 *)gIoMem + 0x120)
#define REG_ADDR_SIOMULTI0 ((u8 *)gIoMem + 0x120)
#define REG_ADDR_SIOMULTI1 ((u8 *)gIoMem + 0x122)
#define REG_ADDR_SIOMULTI2 ((u8 *)gIoMem + 0x124)
#define REG_ADDR_SIOMULTI3 ((u8 *)gIoMem + 0x126)

#define REG_ADDR_KEYINPUT ((u8 *)gIoMem + 0x130)
#define REG_ADDR_KEYCNT ((u8 *)gIoMem + 0x132)

#define REG_ADDR_RCNT ((u8 *)gIoMem + 0x134)

#define REG_ADDR_JOYCNT ((u8 *)gIoMem + 0x140)
#define REG_ADDR_JOYSTAT ((u8 *)gIoMem + 0x158)
#define REG_ADDR_JOY_RECV ((u8 *)gIoMem + 0x150)
#define REG_ADDR_JOY_RECV_L ((u8 *)gIoMem + 0x150)
#define REG_ADDR_JOY_RECV_H ((u8 *)gIoMem + 0x152)
#define REG_ADDR_JOY_TRANS ((u8 *)gIoMem + 0x154)
#define REG_ADDR_JOY_TRANS_L ((u8 *)gIoMem + 0x154)
#define REG_ADDR_JOY_TRANS_H ((u8 *)gIoMem + 0x156)

#define REG_ADDR_IME ((u8 *)gIoMem + 0x208)
#define REG_ADDR_IE ((u8 *)gIoMem + 0x200)
#define REG_ADDR_IF ((u8 *)gIoMem + 0x202)

#define REG_ADDR_WAITCNT ((u8 *)gIoMem + 0x204)

// I/O registers

#define REG_DISPCNT (*port_Reg16(0x0))
#define REG_DISPSTAT (*port_Reg16(0x4))
#define REG_VCOUNT (*port_Reg16(0x6))
#define REG_BG0CNT (*port_Reg16(0x8))
#define REG_BG1CNT (*port_Reg16(0xa))
#define REG_BG2CNT (*port_Reg16(0xc))
#define REG_BG3CNT (*port_Reg16(0xe))
#define REG_BG0HOFS (*port_Reg16(0x10))
#define REG_BG0VOFS (*port_Reg16(0x12))
#define REG_BG1HOFS (*port_Reg16(0x14))
#define REG_BG1VOFS (*port_Reg16(0x16))
#define REG_BG2HOFS (*port_Reg16(0x18))
#define REG_BG2VOFS (*port_Reg16(0x1a))
#define REG_BG3HOFS (*port_Reg16(0x1c))
#define REG_BG3VOFS (*port_Reg16(0x1e))
#define REG_BG2PA (*port_Reg16(0x20))
#define REG_BG2PB (*port_Reg16(0x22))
#define REG_BG2PC (*port_Reg16(0x24))
#define REG_BG2PD (*port_Reg16(0x26))
#define REG_BG2X (*port_Reg32(0x28))
#define REG_BG2X_L (*port_Reg16(0x28))
#define REG_BG2X_H (*port_Reg16(0x2a))
#define REG_BG2Y (*port_Reg32(0x2c))
#define REG_BG2Y_L (*port_Reg16(0x2c))
#define REG_BG2Y_H (*port_Reg16(0x2e))
#define REG_BG3PA (*port_Reg16(0x30))
#define REG_BG3PB (*port_Reg16(0x32))
#define REG_BG3PC (*port_Reg16(0x34))
#define REG_BG3PD (*port_Reg16(0x36))
#define REG_BG3X (*port_Reg32(0x38))
#define REG_BG3X_L (*port_Reg16(0x38))
#define REG_BG3X_H (*port_Reg16(0x3a))
#define REG_BG3Y (*port_Reg32(0x3c))
#define REG_BG3Y_L (*port_Reg16(0x3c))
#define REG_BG3Y_H (*port_Reg16(0x3e))
#define REG_WIN0H (*port_Reg16(0x40))
#define REG_WIN1H (*port_Reg16(0x42))
#define REG_WIN0V (*port_Reg16(0x44))
#define REG_WIN1V (*port_Reg16(0x46))
#define REG_WININ (*port_Reg16(0x48))
#define REG_WINOUT (*port_Reg16(0x4a))
#define REG_MOSAIC (*port_Reg16(0x4c))
#define REG_BLDCNT (*port_Reg16(0x50))
#define REG_BLDALPHA (*port_Reg16(0x52))
#define REG_BLDY (*port_Reg16(0x54))

#define REG_SOUND1CNT_L (*port_Reg16(0x60))
#define REG_NR10 (*port_Reg8(0x60))
#define REG_SOUND1CNT_H (*port_Reg16(0x62))
#define REG_NR11 (*port_Reg8(0x62))
#define REG_NR12 (*port_Reg8(0x63))
#define REG_SOUND1CNT_X (*port_Reg16(0x64))
#define REG_NR13 (*port_Reg8(0x64))
#define REG_NR14 (*port_Reg8(0x65))
#define REG_SOUND2CNT_L (*port_Reg16(0x68))
#define REG_NR21 (*port_Reg8(0x68))
#define REG_NR22 (*port_Reg8(0x69))
#define REG_SOUND2CNT_H (*port_Reg16(0x6c))
#define REG_NR23 (*port_Reg8(0x6c))
#define REG_NR24 (*port_Reg8(0x6d))
#define REG_SOUND3CNT_L (*port_Reg16(0x70))
#define REG_NR30 (*port_Reg8(0x70))
#define REG_SOUND3CNT_H (*port_Reg16(0x72))
#define REG_NR31 (*port_Reg8(0x72))
#define REG_NR32 (*port_Reg8(0x73))
#define REG_SOUND3CNT_X (*port_Reg16(0x74))
#define REG_NR33 (*port_Reg8(0x74))
#define REG_NR34 (*port_Reg8(0x75))
#define REG_SOUND4CNT_L (*port_Reg16(0x78))
#define REG_NR41 (*port_Reg8(0x78))
#define REG_NR42 (*port_Reg8(0x79))
#define REG_SOUND4CNT_H (*port_Reg16(0x7c))
#define REG_NR43 (*port_Reg8(0x7c))
#define REG_NR44 (*port_Reg8(0x7d))
#define REG_SOUNDCNT_L (*port_Reg16(0x80))
#define REG_NR50 (*port_Reg8(0x80))
#define REG_NR51 (*port_Reg8(0x81))
#define REG_SOUNDCNT_H (*port_Reg16(0x82))
#define REG_SOUNDCNT_X (*port_Reg16(0x84))
#define REG_NR52 (*port_Reg8(0x84))
#define REG_SOUNDBIAS (*port_Reg16(0x88))
#define REG_SOUNDBIAS_L (*port_Reg8(0x88))
#define REG_SOUNDBIAS_H (*port_Reg8(0x89))
#define REG_WAVE_RAM0 (*port_Reg32(0x90))
#define REG_WAVE_RAM1 (*port_Reg32(0x94))
#define REG_WAVE_RAM2 (*port_Reg32(0x98))
#define REG_WAVE_RAM3 (*port_Reg32(0x9c))
#define REG_FIFO_A (*port_Reg32(0xa0))
#define REG_FIFO_B (*port_Reg32(0xa4))

#define REG_DMA0SAD (*port_Reg32(0xb0))
#define REG_DMA0DAD (*port_Reg32(0xb4))
#define REG_DMA0CNT (*port_Reg32(0xb8))
#define REG_DMA0CNT_L (*port_Reg16(0xb8))
#define REG_DMA0CNT_H (*port_Reg16(0xba))

#define REG_DMA1SAD (*port_Reg32(0xbc))
#define REG_DMA1DAD (*port_Reg32(0xc0))
#define REG_DMA1CNT (*port_Reg32(0xc4))
#define REG_DMA1CNT_L (*port_Reg16(0xc4))
#define REG_DMA1CNT_H (*port_Reg16(0xc6))

#define REG_DMA2SAD (*port_Reg32(0xc8))
#define REG_DMA2DAD (*port_Reg32(0xcc))
#define REG_DMA2CNT (*port_Reg32(0xd0))
#define REG_DMA2CNT_L (*port_Reg16(0xd0))
#define REG_DMA2CNT_H (*port_Reg16(0xd2))

#define REG_DMA3SAD (*port_Reg32(0xd4))
#define REG_DMA3DAD (*port_Reg32(0xd8))
#define REG_DMA3CNT (*port_Reg32(0xdc))
#define REG_DMA3CNT_L (*port_Reg16(0xdc))
#define REG_DMA3CNT_H (*port_Reg16(0xde))

#define REG_TMCNT(n)    (*(vu16 *)(REG_ADDR_TMCNT + ((n) * 4)))
#define REG_TMCNT_L(n)  (*(vu16 *)(REG_ADDR_TMCNT_L + ((n) * 4)))
#define REG_TMCNT_H(n)  (*(vu16 *)(REG_ADDR_TMCNT_H + ((n) * 4)))
#define REG_TM0CNT (*port_Reg32(0x100))
#define REG_TM0CNT_L (*port_Reg16(0x100))
#define REG_TM0CNT_H (*port_Reg16(0x102))
#define REG_TM1CNT (*port_Reg32(0x104))
#define REG_TM1CNT_L (*port_Reg16(0x104))
#define REG_TM1CNT_H (*port_Reg16(0x106))
#define REG_TM2CNT (*port_Reg32(0x108))
#define REG_TM2CNT_L (*port_Reg16(0x108))
#define REG_TM2CNT_H (*port_Reg16(0x10a))
#define REG_TM3CNT (*port_Reg32(0x10c))
#define REG_TM3CNT_L (*port_Reg16(0x10c))
#define REG_TM3CNT_H (*port_Reg16(0x10e))

#define REG_SIOCNT_L    (*(vs8 *)REG_ADDR_SIOCNT)
#define REG_SIOCNT (*port_Reg16(0x128))
#define REG_SIODATA8 (*port_Reg16(0x12a))
#define REG_SIODATA32 (*port_Reg32(0x120))
#define REG_SIOMLT_SEND (*port_Reg16(0x12a))
#define REG_SIOMLT_RECV (*port_Reg64(0x120))
#define REG_SIOMULTI0 (*port_Reg16(0x120))
#define REG_SIOMULTI1 (*port_Reg16(0x122))
#define REG_SIOMULTI2 (*port_Reg16(0x124))
#define REG_SIOMULTI3 (*port_Reg16(0x126))

#define REG_KEYINPUT (*port_Reg16(0x130))
#define REG_KEYCNT (*port_Reg16(0x132))

#define REG_RCNT (*port_Reg16(0x134))

#define REG_IME (*port_Reg16(0x208))
#define REG_IE (*port_Reg16(0x200))
#define REG_IF (*port_Reg16(0x202))

#define REG_WAITCNT (*port_Reg16(0x204))

// I/O register fields

// DISPCNT
#define DISPCNT_MODE_0          0x0000 // BG0: text, BG1: text, BG2: text,   BG3: text
#define DISPCNT_MODE_1          0x0001 // BG0: text, BG1: text, BG2: affine, BG3: off
#define DISPCNT_MODE_2          0x0002 // BG0: off,  BG1: off,  BG2: affine, BG3: affine
#define DISPCNT_MODE_3          0x0003 // Bitmap mode, 240x160, BGR555 color
#define DISPCNT_MODE_4          0x0004 // Bitmap mode, 240x160, 256 color palette
#define DISPCNT_MODE_5          0x0005 // Bitmap mode, 160x128, BGR555 color
#define DISPCNT_HBLANK_INTERVAL 0x0020 // Allow access to OAM during H-Blank
#define DISPCNT_OBJ_1D_MAP      0x0040
#define DISPCNT_FORCED_BLANK    0x0080
#define DISPCNT_BG0_ON          0x0100
#define DISPCNT_BG1_ON          0x0200
#define DISPCNT_BG2_ON          0x0400
#define DISPCNT_BG3_ON          0x0800
#define DISPCNT_BG_ALL_ON       0x0F00
#define DISPCNT_OBJ_ON          0x1000
#define DISPCNT_WIN0_ON         0x2000
#define DISPCNT_WIN1_ON         0x4000
#define DISPCNT_OBJWIN_ON       0x8000

// DISPSTAT
#define DISPSTAT_VBLANK      0x0001 // in V-Blank
#define DISPSTAT_HBLANK      0x0002 // in H-Blank
#define DISPSTAT_VCOUNT      0x0004 // V-Count match
#define DISPSTAT_VBLANK_INTR 0x0008 // V-Blank interrupt enabled
#define DISPSTAT_HBLANK_INTR 0x0010 // H-Blank interrupt enabled
#define DISPSTAT_VCOUNT_INTR 0x0020 // V-Count interrupt enabled

// BGCNT
#define BGCNT_PRIORITY(n)          (n) // Values 0 - 3. Lower priority BGs will be drawn on top of higher priority BGs.
#define BGCNT_CHARBASE(n)   ((n) << 2) // Values 0 - 3. Base block for tile pixel data.
#define BGCNT_MOSAIC            0x0040
#define BGCNT_16COLOR           0x0000 // 4 bits per pixel
#define BGCNT_256COLOR          0x0080 // 8 bits per pixel
#define BGCNT_SCREENBASE(n) ((n) << 8) // Values 0 - 31. Base block for tile map.
#define BGCNT_WRAP              0x2000 // Only affects affine BGs. Text BGs wrap by default.
#define BGCNT_TXT256x256        0x0000 // Internal screen size size of text mode BG in pixels.
#define BGCNT_TXT512x256        0x4000
#define BGCNT_TXT256x512        0x8000
#define BGCNT_TXT512x512        0xC000
#define BGCNT_AFF128x128        0x0000 // Internal screen size size of affine mode BG in pixels.
#define BGCNT_AFF256x256        0x4000
#define BGCNT_AFF512x512        0x8000
#define BGCNT_AFF1024x1024      0xC000

// WININ/OUT
#define WININ_WIN0_BG0      (1 << 0)
#define WININ_WIN0_BG1      (1 << 1)
#define WININ_WIN0_BG2      (1 << 2)
#define WININ_WIN0_BG3      (1 << 3)
#define WININ_WIN0_BG_ALL   (WININ_WIN0_BG0 | WININ_WIN0_BG1 | WININ_WIN0_BG2 | WININ_WIN0_BG3)
#define WININ_WIN0_OBJ      (1 << 4)
#define WININ_WIN0_CLR      (1 << 5)
#define WININ_WIN1_BG0      (1 << 8)
#define WININ_WIN1_BG1      (1 << 9)
#define WININ_WIN1_BG2      (1 << 10)
#define WININ_WIN1_BG3      (1 << 11)
#define WININ_WIN1_BG_ALL   (WININ_WIN1_BG0 | WININ_WIN1_BG1 | WININ_WIN1_BG2 | WININ_WIN1_BG3)
#define WININ_WIN1_OBJ      (1 << 12)
#define WININ_WIN1_CLR      (1 << 13)

#define WINOUT_WIN01_BG0    (1 << 0)
#define WINOUT_WIN01_BG1    (1 << 1)
#define WINOUT_WIN01_BG2    (1 << 2)
#define WINOUT_WIN01_BG3    (1 << 3)
#define WINOUT_WIN01_OBJ    (1 << 4)
#define WINOUT_WIN01_CLR    (1 << 5)
#define WINOUT_WINOBJ_BG0   (1 << 8)
#define WINOUT_WINOBJ_BG1   (1 << 9)
#define WINOUT_WINOBJ_BG2   (1 << 10)
#define WINOUT_WINOBJ_BG3   (1 << 11)
#define WINOUT_WINOBJ_OBJ   (1 << 12)
#define WINOUT_WINOBJ_CLR   (1 << 13)

// BLDCNT
// Bits 0-5 select layers for the 1st target
#define BLDCNT_TGT1_BG0      (1 << 0)
#define BLDCNT_TGT1_BG1      (1 << 1)
#define BLDCNT_TGT1_BG2      (1 << 2)
#define BLDCNT_TGT1_BG3      (1 << 3)
#define BLDCNT_TGT1_OBJ      (1 << 4)
#define BLDCNT_TGT1_BD       (1 << 5)
#define BLDCNT_TGT1_ALL      (BLDCNT_TGT1_BG0 | BLDCNT_TGT1_BG1 | BLDCNT_TGT1_BG2 | BLDCNT_TGT1_BG3 | BLDCNT_TGT1_OBJ | BLDCNT_TGT1_BD)
// Bits 6-7 select the special effect
#define BLDCNT_EFFECT_NONE      (0 << 6)   // no special effect
#define BLDCNT_EFFECT_BLEND     (1 << 6)   // 1st+2nd targets mixed (controlled by BLDALPHA)
#define BLDCNT_EFFECT_LIGHTEN   (2 << 6)   // 1st target becomes whiter (controlled by BLDY)
#define BLDCNT_EFFECT_DARKEN    (3 << 6)   // 1st target becomes blacker (controlled by BLDY)
// Bits 8-13 select layers for the 2nd target
#define BLDCNT_TGT2_BG0      (1 << 8)
#define BLDCNT_TGT2_BG1      (1 << 9)
#define BLDCNT_TGT2_BG2      (1 << 10)
#define BLDCNT_TGT2_BG3      (1 << 11)
#define BLDCNT_TGT2_OBJ      (1 << 12)
#define BLDCNT_TGT2_BD       (1 << 13)
#define BLDCNT_TGT2_ALL      (BLDCNT_TGT2_BG0 | BLDCNT_TGT2_BG1 | BLDCNT_TGT2_BG2 | BLDCNT_TGT2_BG3 | BLDCNT_TGT2_OBJ | BLDCNT_TGT2_BD)

// BLDALPHA
#define BLDALPHA_BLEND(target1, target2) (((target2) << 8) | (target1))

// SOUNDCNT_H
#define SOUND_CGB_MIX_QUARTER 0x0000
#define SOUND_CGB_MIX_HALF    0x0001
#define SOUND_CGB_MIX_FULL    0x0002
#define SOUND_A_MIX_HALF      0x0000
#define SOUND_A_MIX_FULL      0x0004
#define SOUND_B_MIX_HALF      0x0000
#define SOUND_B_MIX_FULL      0x0008
#define SOUND_ALL_MIX_FULL    0x000E
#define SOUND_A_RIGHT_OUTPUT  0x0100
#define SOUND_A_LEFT_OUTPUT   0x0200
#define SOUND_A_TIMER_0       0x0000
#define SOUND_A_TIMER_1       0x0400
#define SOUND_A_FIFO_RESET    0x0800
#define SOUND_B_RIGHT_OUTPUT  0x1000
#define SOUND_B_LEFT_OUTPUT   0x2000
#define SOUND_B_TIMER_0       0x0000
#define SOUND_B_TIMER_1       0x4000
#define SOUND_B_FIFO_RESET    0x8000

// SOUNDCNT_X
#define SOUND_1_ON          0x0001
#define SOUND_2_ON          0x0002
#define SOUND_3_ON          0x0004
#define SOUND_4_ON          0x0008
#define SOUND_MASTER_ENABLE 0x0080

// DMA
#define DMA_DEST_INC      0x0000
#define DMA_DEST_DEC      0x0020
#define DMA_DEST_FIXED    0x0040
#define DMA_DEST_RELOAD   0x0060
#define DMA_SRC_INC       0x0000
#define DMA_SRC_DEC       0x0080
#define DMA_SRC_FIXED     0x0100
#define DMA_REPEAT        0x0200
#define DMA_16BIT         0x0000
#define DMA_32BIT         0x0400
#define DMA_DREQ_ON       0x0800
#define DMA_START_NOW     0x0000
#define DMA_START_VBLANK  0x1000
#define DMA_START_HBLANK  0x2000
#define DMA_START_SPECIAL 0x3000
#define DMA_START_MASK    0x3000
#define DMA_INTR_ENABLE   0x4000
#define DMA_ENABLE        0x8000

// timer
#define TIMER_1CLK        0x00
#define TIMER_64CLK       0x01
#define TIMER_256CLK      0x02
#define TIMER_1024CLK     0x03
#define TIMER_INTR_ENABLE 0x40
#define TIMER_ENABLE      0x80

// serial
#define SIO_ID             0x0030 // Communication ID

#define SIO_8BIT_MODE      0x0000 // Normal 8-bit communication mode
#define SIO_32BIT_MODE     0x1000 // Normal 32-bit communication mode
#define SIO_MULTI_MODE     0x2000 // Multi-player communication mode
#define SIO_UART_MODE      0x3000 // UART communication mode

#define SIO_9600_BPS       0x0000 // baud rate   9600 bps
#define SIO_38400_BPS      0x0001 //            38400 bps
#define SIO_57600_BPS      0x0002 //            57600 bps
#define SIO_115200_BPS     0x0003 //           115200 bps

#define SIO_MULTI_SI       0x0004 // Multi-player communication SI terminal
#define SIO_MULTI_SD       0x0008 //                            SD terminal
#define SIO_MULTI_BUSY     0x0080

#define SIO_ERROR          0x0040 // Detect error
#define SIO_START          0x0080 // Start transfer
#define SIO_ENABLE         0x0080 // Enable SIO

#define SIO_INTR_ENABLE    0x4000

#define SIO_MULTI_SI_SHIFT 2
#define SIO_MULTI_SI_MASK  0x1
#define SIO_MULTI_DI_SHIFT 3
#define SIO_MULTI_DI_MASK  0x1

// keys
#define A_BUTTON        0x0001
#define B_BUTTON        0x0002
#define SELECT_BUTTON   0x0004
#define START_BUTTON    0x0008
#define DPAD_RIGHT      0x0010
#define DPAD_LEFT       0x0020
#define DPAD_UP         0x0040
#define DPAD_DOWN       0x0080
#define R_BUTTON        0x0100
#define L_BUTTON        0x0200
#define KEYS_MASK       0x03FF
#define KEY_INTR_ENABLE 0x4000
#define KEY_OR_INTR     0x0000
#define KEY_AND_INTR    0x8000
#define DPAD_ANY        ((DPAD_RIGHT | DPAD_LEFT | DPAD_UP | DPAD_DOWN))
#define JOY_EXCL_LR     (KEYS_MASK & ~(R_BUTTON | L_BUTTON))
#define JOY_EXCL_DPAD   (KEYS_MASK & ~(DPAD_ANY))

// interrupt flags
#define INTR_FLAG_VBLANK  (1 <<  0)
#define INTR_FLAG_HBLANK  (1 <<  1)
#define INTR_FLAG_VCOUNT  (1 <<  2)
#define INTR_FLAG_TIMER0  (1 <<  3)
#define INTR_FLAG_TIMER1  (1 <<  4)
#define INTR_FLAG_TIMER2  (1 <<  5)
#define INTR_FLAG_TIMER3  (1 <<  6)
#define INTR_FLAG_SERIAL  (1 <<  7)
#define INTR_FLAG_DMA0    (1 <<  8)
#define INTR_FLAG_DMA1    (1 <<  9)
#define INTR_FLAG_DMA2    (1 << 10)
#define INTR_FLAG_DMA3    (1 << 11)
#define INTR_FLAG_KEYPAD  (1 << 12)
#define INTR_FLAG_GAMEPAK (1 << 13)

// WAITCNT
#define WAITCNT_SRAM_4          (0 << 0)
#define WAITCNT_SRAM_3          (1 << 0)
#define WAITCNT_SRAM_2          (2 << 0)
#define WAITCNT_SRAM_8          (3 << 0)
#define WAITCNT_SRAM_MASK       (3 << 0)

#define WAITCNT_WS0_N_4         (0 << 2)
#define WAITCNT_WS0_N_3         (1 << 2)
#define WAITCNT_WS0_N_2         (2 << 2)
#define WAITCNT_WS0_N_8         (3 << 2)
#define WAITCNT_WS0_N_MASK      (3 << 2)

#define WAITCNT_WS0_S_2         (0 << 4)
#define WAITCNT_WS0_S_1         (1 << 4)

#define WAITCNT_WS1_N_4         (0 << 5)
#define WAITCNT_WS1_N_3         (1 << 5)
#define WAITCNT_WS1_N_2         (2 << 5)
#define WAITCNT_WS1_N_8         (3 << 5)
#define WAITCNT_WS1_N_MASK      (3 << 5)

#define WAITCNT_WS1_S_4         (0 << 7)
#define WAITCNT_WS1_S_1         (1 << 7)

#define WAITCNT_WS2_N_4         (0 << 8)
#define WAITCNT_WS2_N_3         (1 << 8)
#define WAITCNT_WS2_N_2         (2 << 8)
#define WAITCNT_WS2_N_8         (3 << 8)
#define WAITCNT_WS2_N_MASK      (3 << 8)

#define WAITCNT_WS2_S_8         (0 << 10)
#define WAITCNT_WS2_S_1         (1 << 10)

#define WAITCNT_PHI_OUT_NONE    (0 << 11)
#define WAITCNT_PHI_OUT_4MHZ    (1 << 11)
#define WAITCNT_PHI_OUT_8MHZ    (2 << 11)
#define WAITCNT_PHI_OUT_16MHZ   (3 << 11)
#define WAITCNT_PHI_OUT_MASK    (3 << 11)

#define WAITCNT_PREFETCH_ENABLE (1 << 14)

#define WAITCNT_AGB (0 << 15)
#define WAITCNT_CGB (1 << 15)

#endif /* GUARD_GBA_IO_REG_H */
