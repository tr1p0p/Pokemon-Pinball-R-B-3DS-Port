/* lang_data.c — language buffers, embedded English fallback, pack loader.
 * Stitching B2b (docs/arch/06 §5.2, contract platform/tools/README_lang_packs.md).
 *
 * Principle: each linguistic data symbol of the decomp (redirected to a
 * buffer below by lang_data_redirect.h) is initialized at boot:
 *   1. fallback: copy of the embedded US bytes (the decomp .incbin files) ;
 *   2. pack:     the matching file of romfs:/<lang>/ replaces the head
 *               of the buffer (never beyond its announced size).
 * Without a pack, step 2 fails silently and the behavior is strictly
 * that of the current build.
 *
 * Sizes: buffer = max(US read span, pack file).
 *   - `fallback_size` = US span ACTUALLY READ by the code (sometimes larger
 *     than the symbol: historical over-reads reproduced bit-exact, e.g.
 *     gTitlescreenBg_Gfx reads 0xA000 for 0x8000 of data) ;
 *   - `pack_size` = size of the file in the pack (checked at extraction,
 *     re-checked at build by extract_lang_packs.py --verify) ;
 *   - the buffer tail > pack_size keeps the fallback bytes.
 * shortcut: no CRC at runtime (immutable romfs = the packs travel
 * inside the .3dsx, the CRC is checked at build), when the transport moves to
 * SD/.pak, reconnect the manifest crc32 check here.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "constants/species.h"
#include "lang_data.h"

/* The original US symbols (rom_1.s / rom_2.s / *.inc) serve as the
 * English fallback source. NB : do NOT include lang_data_redirect.h here. */
extern const uint8_t gPokedexEntries[];
extern const uint8_t gSpeciesInfo[];
extern const uint8_t gPokedexTextGlyphs_Gfx[];
extern const uint8_t gPokedexBg_Gfx[];
extern const uint8_t gPokedexInfoWindowTilemap[];
extern const uint8_t gTitlescreenBgTilemap[];
extern const uint8_t gTitlescreenBg_Gfx[];
extern const uint8_t gTitlescreenBg_Pals[];
extern const uint8_t gTitlescreenSpritesNoSavedGame_Gfx[];
extern const uint8_t gTitlescreenSpritesSavedGame_Gfx[];
extern const uint8_t gHighScoreText_Gfx[];
extern const uint8_t gHighScoreScoreTable_Tilemap[];
extern const uint8_t gHighScoreBG_Pals[];
extern const uint8_t gFieldSelectWindow_Gfx[];
extern const uint8_t gFieldSelectFrameShadowTilemap[];
extern const uint8_t gBonusFieldSelectBg1_Tilemap[];
extern const uint8_t gEobBonusSummaryCharTiles[];
extern const uint8_t gCatchTile_BurstStart_Pal[];
extern const uint8_t gZigzagoonShockWallIndicator_Gfx[];
extern const uint8_t gMainCatchModeBanner_Gfx[];
/* board : summary, phrase, font (real types : s8[7][3][20], s16[10], font) */
extern const uint8_t gBonusSummaryTextTemplates[];
extern const uint8_t gCaughtTextChars[];
extern const uint8_t gAlphabetTilesGfx[];

/* --- lang_data buffers (see lang_data_redirect.h for the macros) ------ */
#define LANG_DEX_ENTRY_SIZE 0x23C          /* struct PokedexEntry (pokedex.c) */
#define LANG_DEX_PACK_COUNT 205            /* the pack does not cover mod species */

uint8_t gLangDexEntries[NUM_SPECIES * LANG_DEX_ENTRY_SIZE];
uint8_t gLangSpeciesInfo[205 * 24];        /* gSpeciesInfo (data.c) : name[10] translated */
uint8_t gLangPokedexGlyphSheet[20448];     /* EU sheet : US 16416 + accents */
uint8_t gLangPokedexBgGfx[0x1400];
uint8_t gLangPokedexInfoWindowTm[0x800];
uint8_t gLangTitlescreenBgTm[0x800];
uint8_t gLangTitlescreenBgGfx[0xA000];     /* DMA 0xA000 for 0x8000 of data */
uint8_t gLangTitlescreenBgPals[0x200];
uint8_t gLangTitlescreenSpritesNoSaved[0x7000];
uint8_t gLangTitlescreenSpritesSaved[0x7000];
uint8_t gLangHighScoreTextGfx[0x7800];     /* EU font ; US DMA = 0x7200 */
uint8_t gLangHighScoreTableTm[0x1000];
uint8_t gLangHighScoreBgPals[0x200];
uint8_t gLangFieldSelectWindowGfx[0x4000]; /* bonus DMA = 0x4000 for 0x1400 */
uint8_t gLangFieldSelectFrameShadowTm[0x800];
uint8_t gLangBonusFieldSelectBg1Tm[0x800];
uint8_t gLangEobChars[0x620];              /* 49 tiles read, 48 provided */
uint8_t gLangCatchTileBurstPal[0x200];
uint8_t gLangZigzagoonIndicator[0x400];
/* CATCH MODE banner : 2 frames × 0x21C0 (DMA frame0=0x2400, frame1+used=0x4420) */
uint8_t gLangCatchModeBanner[0x4420];
/* end-of-ball summary : 7 phases × 3 lines × 20 chars (s8) — EU = 5×0x1A4 */
int8_t gLangEobSummaryText[7][3][20];
/* was-caught phrase : s16 ; EU = 11 stamp codes (US 10) — design EU decode */
int16_t gLangCaughtText[13];
/* EU board font : 52 US entries + 32 accents appended (special category) */
uint8_t gLangAlphabetTiles[84][64];

/* --- Table file <-> buffer ------------------------------------------ */
typedef struct {
    const char *path;        /* relative path in the pack (decomp paths) */
    uint8_t *buf;
    uint32_t buf_size;
    const uint8_t *fallback; /* embedded English data */
    uint32_t fallback_size;  /* US span actually read by the code */
    uint32_t pack_size;      /* size of the file in the pack */
} LangFile;

#ifdef PORT_BASE_EU
/* EU base (S3, 2026-11-09) : this layer is the US TOOLING of the romfs
 * packs. The EU handles multilingual NATIVELY (LANG5_SWITCH + symbols
 * _En/_Fr/… ; redirects skipped in patches.json — arch/07 §0) : the
 * file table, the English fallbacks and the loader no longer have a
 * target (the US symbols do not exist in the EU tree). Stub unchanged
 * as far as the signature goes. The gLang* buffers above stay defined (inert). */
int Port_LangDataLoad(int lang_index) { (void)lang_index; return LANG_EN; }
#else
static const LangFile sLangFiles[] = {
    { "data/pokedex_entries/gPokedexEntries.bin",
      gLangDexEntries, sizeof(gLangDexEntries),
      gPokedexEntries, NUM_SPECIES * LANG_DEX_ENTRY_SIZE,
      LANG_DEX_PACK_COUNT * LANG_DEX_ENTRY_SIZE },
    { "data/species/gSpeciesInfo.bin",
      gLangSpeciesInfo, sizeof(gLangSpeciesInfo),
      gSpeciesInfo, sizeof(gLangSpeciesInfo), sizeof(gLangSpeciesInfo) },
    { "graphics/pokedex/text_glyphs.4bpp",
      gLangPokedexGlyphSheet, sizeof(gLangPokedexGlyphSheet),
      gPokedexTextGlyphs_Gfx, 16416, 20448 },
    { "graphics/pokedex/bg.4bpp",
      gLangPokedexBgGfx, sizeof(gLangPokedexBgGfx),
      gPokedexBg_Gfx, 0x1400, 0x1400 },
    { "graphics/pokedex/info_window_tilemap.bin",
      gLangPokedexInfoWindowTm, sizeof(gLangPokedexInfoWindowTm),
      gPokedexInfoWindowTilemap, 0x800, 0x800 },
    { "graphics/titlescreen/titlescreen_bg_tilemap.bin",
      gLangTitlescreenBgTm, sizeof(gLangTitlescreenBgTm),
      gTitlescreenBgTilemap, 0x800, 0x800 },
    { "graphics/titlescreen/titlescreen_bg.8bpp",
      gLangTitlescreenBgGfx, sizeof(gLangTitlescreenBgGfx),
      gTitlescreenBg_Gfx, 0xA000, 0x8000 },
    { "graphics/titlescreen/titlescreen_bg.gbapal",
      gLangTitlescreenBgPals, sizeof(gLangTitlescreenBgPals),
      gTitlescreenBg_Pals, 0x200, 0x200 },
    { "graphics/titlescreen/sprites_no_saved_game.4bpp",
      gLangTitlescreenSpritesNoSaved, sizeof(gLangTitlescreenSpritesNoSaved),
      gTitlescreenSpritesNoSavedGame_Gfx, 0x7000, 0x7000 },
    { "graphics/titlescreen/sprites_saved_game.4bpp",
      gLangTitlescreenSpritesSaved, sizeof(gLangTitlescreenSpritesSaved),
      gTitlescreenSpritesSavedGame_Gfx, 0x7000, 0x7000 },
    { "graphics/high_score/text.4bpp",
      gLangHighScoreTextGfx, sizeof(gLangHighScoreTextGfx),
      gHighScoreText_Gfx, 0x7200, 0x7800 },
    { "graphics/high_score/high_score_table_text_tilemap.bin",
      gLangHighScoreTableTm, sizeof(gLangHighScoreTableTm),
      gHighScoreScoreTable_Tilemap, 0x1000, 0x1000 },
    { "graphics/high_score/bg.gbapal",
      gLangHighScoreBgPals, sizeof(gLangHighScoreBgPals),
      gHighScoreBG_Pals, 0x200, 0x200 },
    { "graphics/field_select/window_tiles.4bpp",
      gLangFieldSelectWindowGfx, sizeof(gLangFieldSelectWindowGfx),
      gFieldSelectWindow_Gfx, 0x4000, 0x1400 },
    { "graphics/field_select/frame_shadow_tilemap.bin",
      gLangFieldSelectFrameShadowTm, sizeof(gLangFieldSelectFrameShadowTm),
      gFieldSelectFrameShadowTilemap, 0x800, 0x800 },
    { "graphics/field_select/bonus_field_select_bg1_tilemap.bin",
      gLangBonusFieldSelectBg1Tm, sizeof(gLangBonusFieldSelectBg1Tm),
      gBonusFieldSelectBg1_Tilemap, 0x800, 0x800 },
    { "graphics/stage/misc/end_of_ball_summary_text_chars.4bpp",
      gLangEobChars, sizeof(gLangEobChars),
      gEobBonusSummaryCharTiles, 0x620, 0x600 },
    { "graphics/stage/main/catch_tile_burst_start.gbapal",
      gLangCatchTileBurstPal, sizeof(gLangCatchTileBurstPal),
      gCatchTile_BurstStart_Pal, 0x200, 0x200 },
    { "graphics/stage/sapphire/zigzagoon_press_button_indicator.4bpp",
      gLangZigzagoonIndicator, sizeof(gLangZigzagoonIndicator),
      gZigzagoonShockWallIndicator_Gfx, 0x400, 0x400 },
    { "graphics/stage/main/catch_mode_banner.4bpp",
      gLangCatchModeBanner, sizeof(gLangCatchModeBanner),
      gMainCatchModeBanner_Gfx, 0x4420, 0x4420 },
    { "data/board_data/gBonusSummaryTextTemplates.bin",
      (uint8_t*)gLangEobSummaryText, sizeof(gLangEobSummaryText),
      gBonusSummaryTextTemplates, 0x1A4, 0x1A4 },
    { "data/board_data/gCaughtTextChars.bin",
      (uint8_t*)gLangCaughtText, sizeof(gLangCaughtText),
      gCaughtTextChars, 20, 22 },
    { "data/board_data/gAlphabetTilesGfx.bin",
      (uint8_t*)gLangAlphabetTiles, sizeof(gLangAlphabetTiles),
      gAlphabetTilesGfx, 0xD00, sizeof(gLangAlphabetTiles) },
};

#define LANG_FILE_COUNT (sizeof(sLangFiles) / sizeof(sLangFiles[0]))

/* Root of the packs : romfs embedded in the .3dsx (build.sh : 3dsxtool
 * --romfs=build/lang_packs). Future SD/.pak = change this constant. */
#define LANG_PACK_ROOT "romfs:/"

static const char *const sLangNames[LANG_COUNT] = { "en", "fr", "de", "it", "es" };

static void Lang_FillFallback(void) {
    for (uint32_t i = 0; i < LANG_FILE_COUNT; i++) {
        const LangFile *e = &sLangFiles[i];
        memcpy(e->buf, e->fallback, e->fallback_size);
        if (e->fallback_size < e->buf_size)
            memset(e->buf + e->fallback_size, 0, e->buf_size - e->fallback_size);
    }
}

int Port_LangDataLoad(int lang_index) {
    if (lang_index < 0 || lang_index >= LANG_COUNT)
        lang_index = LANG_EN;

    /* Fallback first : on a failure midway, the buffers are already
     * consistent English (atomic pack, 06 §5.1). */
    Lang_FillFallback();

    /* EN = the US decompilation wins : no pack read, the buffers keep the
     * native embedded data (bit-exact US). */
    if (lang_index == LANG_EN)
        return LANG_EN;

    for (uint32_t i = 0; i < LANG_FILE_COUNT; i++) {
        const LangFile *e = &sLangFiles[i];
        char path[256];
        if (e->pack_size > e->buf_size) {
            fprintf(stderr, "[lang] %s: pack_size 0x%x > buffer 0x%x\n",
                    e->path, e->pack_size, e->buf_size);
            goto fail;
        }
        snprintf(path, sizeof(path), "%s%s/%s",
                 LANG_PACK_ROOT, sLangNames[lang_index], e->path);
        FILE *f = fopen(path, "rb");
        if (f == NULL) {
            fprintf(stderr, "[lang] pack %s missing (%s) — English fallback\n",
                    sLangNames[lang_index], path);
            goto fail;
        }
        size_t n = fread(e->buf, 1, e->pack_size, f);
        int extra = fgetc(f);   /* file bigger than expected = drift */
        fclose(f);
        if (n != e->pack_size || extra != EOF) {
            fprintf(stderr, "[lang] %s: size %zu+1 != 0x%x — English fallback\n",
                    path, n, e->pack_size);
            goto fail;
        }
    }
    return lang_index;

fail:
    Lang_FillFallback();
    return LANG_EN;
}
#endif /* !PORT_BASE_EU */

/* CFG_LANGUAGE_* (libctru) values : JP=0 EN=1 FR=2 DE=3 IT=4 ES=5. */
int Port_LangIndexFromSystem(int cfg_language) {
    switch (cfg_language) {
    case 2: return LANG_FR;
    case 3: return LANG_DE;
    case 4: return LANG_IT;
    case 5: return LANG_ES;
    default: return LANG_EN;
    }
}
