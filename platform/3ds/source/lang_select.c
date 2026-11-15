/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * lang_select.c — pre-game language selection screen (citro2d).
 *
 * Shown on every boot, BEFORE the intro and the game (main_3ds.c): the player
 * picks the language, then Port_LangDataLoad() loads the pack (EN = native US
 * fallback, no pack — the US decompilation wins).
 *
 * SELF-CONTAINED citro2d cycle: C3D_Init/C2D_Init here, C2D_Fini/C3D_Fini on
 * exit. The presenter does its own lazy gpuInit on the first
 * frame (presenter_3ds.c) — no double init, the field is clear.
 * Rendering: system font (C2D_TextParse, NULL font = system font) — the
 * accents (ç, ñ, é) are covered; the screen does NOT use the game's glyph
 * sheet (fixed non-localized labels, native language names).
 */

#include <3ds.h>
#include <citro2d.h>

#include "lang_select.h"
#include "port/lang_data.h"

#define TOP_W 400.0f
#define BOT_W 320.0f

/* Palette: navy + "Pokéball" red — understated, readable in all 5 languages. */
#define COL_BG_TOP    C2D_Color32(0x10, 0x1B, 0x2E, 0xFF)
#define COL_BG_BOT    C2D_Color32(0x0B, 0x12, 0x20, 0xFF)
#define COL_PANEL     C2D_Color32(0x1A, 0x27, 0x40, 0xFF)
#define COL_ACCENT    C2D_Color32(0xE8, 0x45, 0x3C, 0xFF)
#define COL_TEXT      C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF)
#define COL_TEXT_DIM  C2D_Color32(0x9F, 0xB0, 0xC8, 0xFF)
#define COL_HINT      C2D_Color32(0x80, 0x90, 0xA8, 0xFF)

static const char *const kLangNames[LANG_COUNT] = {
    "English (US)", "Français", "Deutsch", "Italiano", "Español",
};

int LangSelect_Run(int initial) {
    if (initial < 0 || initial >= LANG_COUNT)
        initial = LANG_EN;

    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE))
        return initial;
    if (!C2D_Init(C2D_DEFAULT_MAX_OBJECTS)) {
        C3D_Fini();
        return initial;
    }
    C2D_Prepare();

    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    C2D_TextBuf buf = C2D_TextBufNew(512);
    C2D_Text title, subtitle, hint, brand, foot, langs[LANG_COUNT];
    C2D_TextParse(&title, buf, "SELECT LANGUAGE");
    C2D_TextParse(&subtitle, buf, "CHOOSE A LANGUAGE");
    C2D_TextParse(&hint, buf, "A : OK      UP/DOWN : SELECT");
    C2D_TextParse(&brand, buf, "Pokemon Pinball Ruby & Sapphire");
    C2D_TextParse(&foot, buf, "3DS port — language packs");
    for (int i = 0; i < LANG_COUNT; i++)
        C2D_TextParse(&langs[i], buf, kLangNames[i]);

    int sel = initial;
    u32 padPrev = 0;
    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown();

        /* Circle pad: same directions as the D-Pad (digital threshold +
         * edge detection — the analog state is held). */
        circlePosition pos;
        hidCircleRead(&pos);
        u32 pad = 0;
        if (pos.dx > 20) pad |= KEY_DRIGHT;
        if (pos.dx < -20) pad |= KEY_DLEFT;
        if (pos.dy > 20) pad |= KEY_DUP;
        if (pos.dy < -20) pad |= KEY_DDOWN;
        down |= pad & ~padPrev;
        padPrev = pad;

        if (down & (KEY_DUP | KEY_DLEFT | KEY_LEFT))
            sel = (sel + LANG_COUNT - 1) % LANG_COUNT;
        if (down & (KEY_DDOWN | KEY_DRIGHT | KEY_RIGHT))
            sel = (sel + 1) % LANG_COUNT;
        if (down & KEY_A)
            break;

        C3D_FrameBegin(0);

        /* --- Top screen: the selector ------------------------------- */
        C2D_SceneBegin(top);
        C2D_TargetClear(top, COL_BG_TOP);

        C2D_DrawRectSolid(0, 72, 0.3f, TOP_W, 3, COL_ACCENT);
        C2D_DrawText(&title, C2D_WithColor | C2D_AlignCenter,
                     TOP_W / 2, 18, 0.6f, 0.75f, 0.75f, COL_TEXT);
        C2D_DrawText(&subtitle, C2D_WithColor | C2D_AlignCenter,
                     TOP_W / 2, 48, 0.6f, 0.45f, 0.45f, COL_TEXT_DIM);

        C2D_DrawRectSolid(52, 84, 0.3f, 296, 5 * 24 + 12, COL_PANEL);
        for (int i = 0; i < LANG_COUNT; i++) {
            float rowY = 90 + i * 24;
            if (i == sel)
                C2D_DrawRectSolid(60, rowY - 3, 0.4f, 280, 22, COL_ACCENT);
            C2D_DrawText(&langs[i], C2D_WithColor | C2D_AlignCenter,
                         TOP_W / 2, rowY, 0.6f, 0.55f, 0.55f,
                         i == sel ? COL_TEXT : COL_TEXT_DIM);
        }

        C2D_DrawText(&hint, C2D_WithColor | C2D_AlignCenter,
                     TOP_W / 2, 214, 0.6f, 0.45f, 0.45f, COL_HINT);

        /* --- Bottom screen: brand banner --------------------------- */
        C2D_SceneBegin(bot);
        C2D_TargetClear(bot, COL_BG_BOT);
        C2D_DrawRectSolid(0, 0, 0.3f, BOT_W, 3, COL_ACCENT);
        C2D_DrawText(&brand, C2D_WithColor | C2D_AlignCenter,
                     BOT_W / 2, 102, 0.6f, 0.55f, 0.55f, COL_TEXT);
        C2D_DrawText(&foot, C2D_WithColor | C2D_AlignCenter,
                     BOT_W / 2, 130, 0.6f, 0.45f, 0.45f, COL_TEXT_DIM);

        C3D_FrameEnd(0);
        gspWaitForVBlank();
    }

    C2D_TextBufDelete(buf);
    C2D_Fini();
    C3D_Fini();
    return sel;
}
