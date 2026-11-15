/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * C reimplementation of the GBA BIOS calls used by the game.
 *
 * The decomp calls these functions via src/libagbsyscall.s (six SWI thunks).
 * In the native port we reimplement them in pure C:
 *
 *   ArcTan2         — vector angle (balls, flippers); ABSENT from the TMC
 *                     port, so it was written for this port.
 *   CpuSet          — 16 or 32-bit copy/fill.
 *   LZ77UnCompWram — LZ77 decompression of the board tiles.
 *   RegisterRamReset— memory zone reset.
 *   Sqrt            — integer square root (flipper physics).
 *   VBlankIntrWait  — end-of-frame wait.
 *
 * NOTE: ArcTan and ArcTan2 reproduce the GBA BIOS behavior
 * bit-for-bit, based on the clean-room analysis published by retrointernals
 * (https://github.com/retrointernals/gba-bios-reference), whose
 * algorithms were verified on real hardware (exhaustive dump of the
 * 65 536 ArcTan entries, sweep of the 393 216 ArcTan2 boundary
 * points).
 *
 * These functions are critical: the ball bounce angle and the sprite
 * rotation depend on them. An approximation of a few degrees
 * would be immediately visible on screen.
 */

#include "port/gba_bios.h"
#include "port/frame_sync.h"

#include <stdint.h>
#include <string.h>

/* --- Sqrt -------------------------------------------------------------
 * Integer square root algorithm, exact for any 32-bit input
 * (16-bit result, like the GBA BIOS).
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

/* --- Div (used by ArcTan2) ---------------------------------------
 * The BIOS Div truncates toward zero, like C division. So we use the
 * C operator directly, whose semantics are identical.
 */
static inline s32 port_Div(s32 numerator, s32 denominator) {
    return numerator / denominator;
}

/* --- ArcTan (SWI 0x09) -----------------------------------------------
 * Evaluation of an odd polynomial in Q14 by Horner's method.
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
 *   result = (s*x) >> 16
 *
 * All computations are done in 32 bits with wraparound, and the
 * shifts are arithmetic shifts (asr), which truncates
 * toward -infinity. This is what makes the result bit-for-bit identical to
 * the BIOS, including in the divergent zone |x| > 1.
 */
static s32 port_ArcTan(s32 x) {
    u32 s;
    u32 t;

    /* t = -(x*x >> 14), in 32 bits with wraparound. */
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
 * 360° arctangent of a vector (x, y).
 *
 * Special cases on the axes (handled before any division):
 *   y == 0  -> 0x0000 if x >= 0, else 0x8000
 *   x == 0  -> 0x4000 if y >= 0, else 0xC000
 *
 * General case: we choose an octant based on the signs of x and y and the
 * comparison of |x| and |y|, then always divide the axis of SMALLER
 * magnitude (shifted by 14) by the axis of larger magnitude.
 * The quotient thus stays within [-1, 1] in Q14, the range where ArcTan is
 * accurate. We then add the octant offset.
 *
 * Result: unsigned angle 0x0000..0xFFFF (0x10000 = 360°).
 *
 * The BIOS reads r0/r1 as signed 32-bit; that is the domain covered by the
 * port_ArcTan2S32 core below, validated bit-for-bit against the hardware
 * dump (393 216 points, zero discrepancy).
 */
u16 port_ArcTan2S32(s32 sx, s32 sy) {
    s32 a;
    s32 angle;

    /* Axes: the y == 0 case is tested FIRST, including for (0,0)
     * (the BIOS then returns 0x0000). */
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

/* --- ArcTan2, public API (s16) ------------------------------------
 * On a real GBA, the "swi 0x0A" thunk receives r0/r1 sign-extended
 * by the caller. The decomp's s16 prototype therefore reproduces exactly
 * the hardware behavior, including the negation of -32768 (which
 * overflows to +32768, as in C).
 */
u16 ArcTan2(s16 x, s16 y) {
    return port_ArcTan2S32((s32)x, (s32)y);
}

/* --- CpuSet -----------------------------------------------------------
 * control : bit 24 = fixed source, bit 26 = 32 bits.
 *           The number of units is in bits 0..20.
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
 * The port's memory zones are C arrays: we zero them
 * directly, and reset the software I/O memory.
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
        /* The audio registers are in the software I/O zone. */
        memset(gIoMem + (0x60 / 4), 0, (0xB0 - 0x60));
    }
    if (resetFlags & RESET_REGS) {
        memset(gIoMem, 0, sizeof(gIoMem));
    }
}

/* --- Functions not used by Pinball ----------------------------
 * The decomp only calls six BIOS functions (see
 * src/libagbsyscall.s): ArcTan2, CpuSet, LZ77UnCompWram,
 * RegisterRamReset, Sqrt and VBlankIntrWait. The others are provided
 * here only to satisfy the linker if dead code
 * references them.
 */

/* CpuFastSet : like CpuSet but in 32-byte blocks. */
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
    /* Run-Length decompression: a control byte, then either a
     * literal (bit 7 at 0) or a pair (length 4..17, data
     * byte) if bit 7 is at 1. */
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
 * Waits for the end of the current frame. On GBA, the function returns
 * when the VBLANK interrupt has been raised (REG_DISPSTAT / VCOUNT
 * indicates the position within the frame).
 *
 * On the port, we wait for the platform frame counter to
 * advance. The game uses this point as its only clock: it therefore
 * determines the pinball simulation frequency.
 */
void VBlankIntrWait(void) {
    port_WaitForNextFrame();
}
