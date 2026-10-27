/*
 * Part of the The Minish Cap PC port — GPL-3.0-or-later.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Software GBA PPU, vendored as first-party port source. Derived from
 * VirtuaPPU by Mathéo Vignaud (https://github.com/MatheoVignaud/VirtuaPPU,
 * commit 5cf5e99) and incorporating this project's 15 accuracy/portability
 * patches (formerly port/patches/viruappu-*.patch; preserved in git history).
 * Maintained here directly — not kept in sync with upstream.
 */

#pragma once

#include <stdint.h>

#include "ppu_memory.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    /* PORT PINBALL : tailles console SANS condition de compilation.
     *
     * Le TMC choisissait entre console (TMC_N64/TMC_3DS) et backend PC
     * (1280x360, 4 Mo de VRAM). Ce port n'a pas de backend PC : rendre le
     * choix inconditionnel garantit que TOUS les TU voient les memes valeurs
     * (une enum qui change selon les flags de compilation d'un TU est une
     * source silencieuse d'incompatibilite entre objets).
     *
     * Mode 1 lie la VRAM GBA reelle (gVram) : virtuappu_vram et
     * virtuappu_frame_buffer ne sont que des tampons de repli "fail closed"
     * (voir mode1.c, virtuappu_mode1_set_frame_geometry).
     */
    VIRTUAPPU_MAX_FRAME_WIDTH = 240,
    VIRTUAPPU_MAX_FRAME_HEIGHT = 160,
    VIRTUAPPU_VRAM_SIZE = 0x18000,
    VIRTUAPPU_FRAME_BUFFER_SIZE = VIRTUAPPU_MAX_FRAME_WIDTH * VIRTUAPPU_MAX_FRAME_HEIGHT
};

extern uint32_t virtuappu_frame_buffer[VIRTUAPPU_FRAME_BUFFER_SIZE];
extern uint8_t virtuappu_vram[VIRTUAPPU_VRAM_SIZE];
extern PPUMemory virtuappu_registers;

void virtuappu_reset(void);
void virtuappu_render_frame(void);
uint32_t* virtuappu_get_frame_buffer(void);
uint8_t* virtuappu_get_vram(void);
PPUMemory* virtuappu_get_registers(void);

#ifdef __cplusplus
}
#endif
