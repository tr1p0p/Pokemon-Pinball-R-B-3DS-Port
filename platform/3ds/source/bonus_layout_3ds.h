/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * bonus_layout_3ds.h — lane R3a deliverable 3: presentation of the BONUS boards.
 *
 * Model: JVPPBPort upstream/jvppbport/JVPPBPort/src/layouts.c L1031-1048
 * (BONUS_X 8 / BONUS_Y 254 / BONUS_DIM 77/256, BONUS_FRAME 0xFFE6E6E6,
 * sBonusPieces + sBonusLayout) + MakeBonusImage L1067 (2 px frame) +
 * dispatch L1123-1130 (STATE_GAME_MAIN/IDLE + selectedField >=
 * FIELD_BONUS_START → sBonusLayout).
 *
 * Adaptation to 2 screens (the reference composes on ONE 256×448 canvas):
 * the table is TRANSCRIBED verbatim onto the canvas, the layout engine
 * (layout_engine_3ds) cuts it into the 2 screens (ox 72 / 32) —
 *   table photo dimmed 77/256 over the whole canvas (fallback: black,
 *   like the pre-filled sBonusImage), then the piece = 240×160 GBA screen
 *   at (8, 254) entirely on the BOTTOM screen, with its 2 px frame.
 *
 * Pure CONSUMER module of the photo: neither target nor capture here —
 * TablePhoto_Get(TablePhoto_LastMainField(), …) on the table_photo_3ds.c
 * side (the field select thumbnails, R3b, will consume the same API).
 *
 * Unlike title_layout_3ds (game-side hooks → state consumed by the
 * presenter), everything happens INSIDE the C3D frame: the presenter calls
 * BonusLayout_Active() then BonusLayout_Draw() in the native chain.
 */
#ifndef BONUS_LAYOUT_3DS_H
#define BONUS_LAYOUT_3DS_H

#include <citro3d.h>
#include <stdbool.h>

/* 1 = bonus frame: (STATE_GAME_MAIN || STATE_GAME_IDLE) &&
 * selectedField >= FIELD_BONUS_START — same gate as the dispatch
 * jvppbport L1125. Also serves as guard for the photo capture (never any
 * refresh during the bonus). */
int BonusLayout_Active(void);

/* Composes the full canvas (dimmed photo + frame + piece) onto the 2
 * targets. To be called inside the C3D frame, after GpuRender_BeginFrame()/
 * C2D_Prepare(). false = OOM → the presenter falls back to the vanilla
 * scene (no draw took place). */
bool BonusLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

#endif /* BONUS_LAYOUT_3DS_H */
