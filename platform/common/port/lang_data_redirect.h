/* lang_data_redirect.h — redirection des symboles de données linguistiques
 * vers les buffers lang_data.
 *
 * Inclus EN PREMIER (avant global.h) par les fichiers consommateurs du
 * décomp, via les inserts de patches.json. Chaque macro renomme le symbole
 * .incbin du décomp vers le buffer RAM équivalent : les expressions des
 * consommateurs ne changent pas, seule la cible des lectures bouge.
 *
 * Les définitions des buffers et le chargeur sont dans lang_data.c.
 * NE PAS inclure ce fichier dans lang_data.c : les sources de repli y
 * référencent les noms US d'origine.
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
/* divers (all_board_mode_change_and_debug_menu.c, main_board_catch_tile_logic.c,
 * sapphire_pond_and_zigzagoon.c) */
#define gEobBonusSummaryCharTiles       gLangEobChars
#define gCatchTile_BurstStart_Pal       gLangCatchTileBurstPal
#define gZigzagoonShockWallIndicator_Gfx gLangZigzagoonIndicator
/* board : récap fin de ball, phrase was-caught, fonte board accentuée
 * (all_board_mode_change_and_debug_menu.c, main_board_to_be_split.c,
 * save_and_restore_game.c) */
#define gBonusSummaryTextTemplates      gLangEobSummaryText
#define gCaughtTextChars                gLangCaughtText
#define gAlphabetTilesGfx               gLangAlphabetTiles

#endif /* PORT_LANG_DATA_REDIRECT_H */
