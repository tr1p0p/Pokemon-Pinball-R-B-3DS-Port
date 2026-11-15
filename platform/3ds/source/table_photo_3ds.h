/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * table_photo_3ds.h — lane R3a deliverable 4: table photo (option A)
 * ; R3b fix: the photo contains BOTH bands = the whole table
 * (portrait), not only band 0.
 *
 * Model: JVPPBPort layouts.c MakeBonusImage reads gPortTablePictures
 * (on PC: offline captures, PORT_TABLE 256×448 = the whole table)
 * — here there is NO CPU buffer to copy (direct composition in GPU
 * quads). The photo is therefore a C3D_RenderTarget in VRAM, repainted
 * by the presenter from the split branch (the only place where
 * ruby/sapphire is rendered), 2 passes per tick (band 0 then band 1,
 * aligned on a single oxPhoto) and NEVER in bonus; its color serves as
 * the photo.
 *
 * Two consumers:
 *   - the dimmed background of the bonus board (bonus_layout_3ds,
 *     deliverable 4): ImageOf returns the TOP BAND 400×240 — the R3a
 *     contract, which displays it 1:1 on the top screen, stays
 *     pixel-identical;
 *   - the 2 field select thumbnails (R3b): the full content is
 *     rebuilt from the TABLE_PHOTO_* constants below.
 * Photos live PER FIELD (0 = ruby, 1 = sapphire) — API:
 * 0 photo = documented "no photo" fallback (e.g. warp debug straight into
 * bonus: no board split played → flat background).
 */
#ifndef TABLE_PHOTO_3DS_H
#define TABLE_PHOTO_3DS_H

#include <stdbool.h>

#include <citro3d.h>
#include <citro2d.h>

/* --- Photo geometry (single source for presenter + thumbnails)
 *
 * Target: pow2 VRAM texture 512×512 (C3D_TexInitVRAM requires pow2);
 * useful region TABLE_PHOTO_W × TABLE_PHOTO_H = 400 × 464:
 *   band 0 at y 0    (height 232 · VIEW_K = 240),
 *   band 1 at y 240  (height 216 · VIEW_K = 222.4) → 462.4 ≤ 464.
 * CONTENT = the whole table, the 2 bands ALIGNED (single oxPhoto):
 *   CW = TABLE_W 256 · VIEW_K 240/232 = 264.83,
 *   CH = (232 + 216) · VIEW_K = 462.41,
 *   OX = (400 − CW)/2 = 67.59 — and NOT VIEW_BOT_OX: the 2 screens are
 *   centred on the shell (different ox ON-SCREEN, 67.6 / 27.6), but
 *   the photo must form ONE continuous table at the seam. */
#define TABLE_PHOTO_TEX_W 512
#define TABLE_PHOTO_TEX_H 512
#define TABLE_PHOTO_W 400                       /* target width */
#define TABLE_PHOTO_H 464                       /* useful height (2 bands) */
#define TABLE_PHOTO_CW (256.0f * 240.0f / 232.0f)          /* 264.83 */
#define TABLE_PHOTO_CH ((232.0f + 216.0f) * 240.0f / 232.0f) /* 462.41 */
#define TABLE_PHOTO_OX (((float)TABLE_PHOTO_W - TABLE_PHOTO_CW) * 0.5f) /* 67.59 */
#define TABLE_PHOTO_OY1 (232.0f * 240.0f / 232.0f)         /* 240.0 */

/* Lazy capture (the field's target is created on the 1st call, in
 * VRAM) — PASS 0 (band 0): performs the C2D_TargetClear of the target.
 * CONTRACT: on exit, the current target IS the photo —
 * the caller draws into it immediately (its 2nd band 0 pass) then
 * must switch back its own target (C2D_SceneBegin): the order matters, the
 * rest of the frame starts from the right target.
 * Rejection: field outside 0..1 (bonus field) ⇒ false. It is the
 * structural guard "never any refresh in bonus", same predicate
 * as the dim on the bonus_layout side (a target outside 0..1 does not
 * exist). */
bool TablePhoto_Capture(int field);

/* PASS 1 (band 1, R3b): SAME target, WITHOUT clear (band 0 cleaned at the
 * current tick, writing the lower half at y TABLE_PHOTO_OY1).
 * Same target contract. false = nothing to do: field outside 0..1, or
 * missing target (pass 0 of THIS tick failed/was skipped). */
bool TablePhoto_CaptureBand1(int field);

/* false = no photo yet for this field (clean fallback: the caller keeps
 * its flat background). */
bool TablePhoto_Get(int field, C3D_RenderTarget **out);

/* Last captured non-bonus field (0 or 1): the bonus reads the photo of
 * the table the ball comes from, while gMain.selectedField already holds
 * a bonus field. */
int TablePhoto_LastMainField(void);

/* C3D_RenderTarget does NOT carry the C3D_Tex (citro3d struct = frameBuf
 * only, cf. c3d/renderqueue.h): the image to sample is derived
 * here, from the target returned by Get.
 * WARNING (R3b): the returned sub-texture remains the TOP BAND
 * 400×240 — the contract consumed by bonus_layout_3ds (1:1 top screen,
 * unchanged). The full content (TABLE_PHOTO_OX/CW/CH) is rebuilt on the
 * consumer side (field_select_layout_3ds) on img.tex. */
bool TablePhoto_ImageOf(const C3D_RenderTarget *target, C2D_Image *out);

#endif /* TABLE_PHOTO_3DS_H */
