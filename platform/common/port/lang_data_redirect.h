/* lang_data_redirect.h — redirection of the linguistic data symbols
 * toward the lang_data buffers.
 *
 * Included FIRST (before global.h) by the decomp consumer files, via
 * the inserts of patches.json. Each macro renames the decomp .incbin
 * symbol to the equivalent RAM buffer: the consumers' expressions do
 * not change, only the target of the reads moves.
 *
 * The buffer definitions and the loader are in lang_data.c.
 * Do NOT include this file in lang_data.c: the fallback sources there
 * reference the original US names.
 */
#ifndef PORT_LANG_DATA_REDIRECT_H
#define PORT_LANG_DATA_REDIRECT_H

/* dex (pokedex.c) */
#define gPokedexEntries                 gLangDexEntries
#define gSpeciesInfo                    gLangSpeciesInfo
#define gPokedexTextGlyphs_Gfx          gLangPokedexGlyphSheet
#define gPokedexBg_Gfx                  gLangPokedexBgGfx
#define gPokedexInfoWindowTilemap       gLangPokedexInfoWindowTm
/* titlescreen (titlescreen.c) */
#define gTitlescreenBgTilemap           gLangTitlescreenBgTm
#define gTitlescreenBg_Gfx              gLangTitlescreenBgGfx
#define gTitlescreenBg_Pals             gLangTitlescreenBgPals
#define gTitlescreenSpritesNoSavedGame_Gfx gLangTitlescreenSpritesNoSaved
#define gTitlescreenSpritesSavedGame_Gfx   gLangTitlescreenSpritesSaved
/* high score (high_scores.c) */
#define gHighScoreText_Gfx              gLangHighScoreTextGfx
#define gHighScoreScoreTable_Tilemap    gLangHighScoreTableTm
#define gHighScoreBG_Pals               gLangHighScoreBgPals
/* field select (field_select.c, bonus_field_select.c) */
#define gFieldSelectWindow_Gfx          gLangFieldSelectWindowGfx
#define gFieldSelectFrameShadowTilemap  gLangFieldSelectFrameShadowTm
#define gBonusFieldSelectBg1_Tilemap    gLangBonusFieldSelectBg1Tm
/* misc (all_board_mode_change_and_debug_menu.c, main_board_catch_tile_logic.c,
 * sapphire_pond_and_zigzagoon.c) */
#define gEobBonusSummaryCharTiles       gLangEobChars
#define gCatchTile_BurstStart_Pal       gLangCatchTileBurstPal
#define gZigzagoonShockWallIndicator_Gfx gLangZigzagoonIndicator
/* board : end-of-ball summary, was-caught phrase, accented board font
 * (all_board_mode_change_and_debug_menu.c, main_board_to_be_split.c,
 * save_and_restore_game.c) */
#define gBonusSummaryTextTemplates      gLangEobSummaryText
#define gCaughtTextChars                gLangCaughtText
#define gAlphabetTilesGfx               gLangAlphabetTiles

#endif /* PORT_LANG_DATA_REDIRECT_H */
