/* lang_data.c — buffers de langue, repli anglais embarqué, chargeur de pack.
 * Couture B2b (docs/arch/06 §5.2, contrat platform/tools/README_lang_packs.md).
 *
 * Principe : chaque symbole de données linguistique du décomp (redirigé vers
 * un buffer ci-dessous par lang_data_redirect.h) est initialisé au boot :
 *   1. repli  : copie des octets US embarqués (les .incbin du décomp) ;
 *   2. pack   : le fichier correspondant de romfs:/<lang>/ remplace la tête
 *               du buffer (jamais au-delà de sa taille annoncée).
 * Sans pack, l'étape 2 échoue silencieusement et le comportement est
 * strictement celui du build actuel.
 *
 * Tailles : buffer = max(span de lecture US, fichier pack).
 *   - `fallback_size` = span US RÉELLEMENT LU par le code (parfois plus grand
 *     que le symbole : over-reads historiques reproduits bit-exact, ex.
 *     gTitlescreenBg_Gfx lit 0xA000 pour 0x8000 de données) ;
 *   - `pack_size` = taille du fichier dans le pack (vérifiée à l'extraction,
 *     revérifiée au build par extract_lang_packs.py --verify) ;
 *   - la queue buffer > pack_size garde les octets du repli.
 * shortcut: pas de CRC à l'exécution (romfs immuable = les packs voyagent
 * dans le .3dsx, le CRC est vérifié au build), quand le transport passe au
 * SD/.pak rebrancher la vérif crc32 du manifest ici.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "constants/species.h"
#include "lang_data.h"

/* Les symboles US d'origine (rom_1.s / rom_2.s / *.inc) servent de source de
 * repli anglais. NB : NE PAS inclure lang_data_redirect.h ici. */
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
/* board : récap, phrase, fonte (types réels : s8[7][3][20], s16[10], fonte) */
extern const uint8_t gBonusSummaryTextTemplates[];
extern const uint8_t gCaughtTextChars[];
extern const uint8_t gAlphabetTilesGfx[];

/* --- Buffers lang_data (voir lang_data_redirect.h pour les macros) ------ */
#define LANG_DEX_ENTRY_SIZE 0x23C          /* struct PokedexEntry (pokedex.c) */
#define LANG_DEX_PACK_COUNT 205            /* le pack ne couvre pas les espèces de mods */

uint8_t gLangDexEntries[NUM_SPECIES * LANG_DEX_ENTRY_SIZE];
uint8_t gLangSpeciesInfo[205 * 24];        /* gSpeciesInfo (data.c) : name[10] traduit */
uint8_t gLangPokedexGlyphSheet[20448];     /* feuille EU : US 16416 + accents */
uint8_t gLangPokedexBgGfx[0x1400];
uint8_t gLangPokedexInfoWindowTm[0x800];
uint8_t gLangTitlescreenBgTm[0x800];
uint8_t gLangTitlescreenBgGfx[0xA000];     /* DMA 0xA000 pour 0x8000 de données */
uint8_t gLangTitlescreenBgPals[0x200];
uint8_t gLangTitlescreenSpritesNoSaved[0x7000];
uint8_t gLangTitlescreenSpritesSaved[0x7000];
uint8_t gLangHighScoreTextGfx[0x7800];     /* fonte EU ; DMA US = 0x7200 */
uint8_t gLangHighScoreTableTm[0x1000];
uint8_t gLangHighScoreBgPals[0x200];
uint8_t gLangFieldSelectWindowGfx[0x4000]; /* DMA bonus = 0x4000 pour 0x1400 */
uint8_t gLangFieldSelectFrameShadowTm[0x800];
uint8_t gLangBonusFieldSelectBg1Tm[0x800];
uint8_t gLangEobChars[0x620];              /* 49 tuiles lues, 48 fournies */
uint8_t gLangCatchTileBurstPal[0x200];
uint8_t gLangZigzagoonIndicator[0x400];
/* bandeau MODE CAPTURE : 2 frames × 0x21C0 (DMA frame0=0x2400, frame1+used=0x4420) */
uint8_t gLangCatchModeBanner[0x4420];
/* récap fin de ball : 7 phases × 3 lignes × 20 chars (s8) — EU = 5×0x1A4 */
int8_t gLangEobSummaryText[7][3][20];
/* phrase was-caught : s16 ; EU = 11 codes stamps (US 10) — design EU decode */
int16_t gLangCaughtText[13];
/* fonte board EU : 52 entrées US + 32 accents appendus (catégorie spéciale) */
uint8_t gLangAlphabetTiles[84][64];

/* --- Table fichier <-> buffer ------------------------------------------ */
typedef struct {
    const char *path;        /* chemin relatif dans le pack (chemins décomp) */
    uint8_t *buf;
    uint32_t buf_size;
    const uint8_t *fallback; /* données anglaises embarquées */
    uint32_t fallback_size;  /* span US réellement lu par le code */
    uint32_t pack_size;      /* taille du fichier dans le pack */
} LangFile;

#ifdef PORT_BASE_EU
/* Base EU (S3, 2026-11-09) : cette couche est l'OUTILLAGE US des packs
 * romfs. L'EU gère le multilingue NATIVEMENT (LANG5_SWITCH + symboles
 * _En/_Fr/… ; redirections sautées dans patches.json — arch/07 §0) : la
 * table des fichiers, les replis anglais et le chargeur n'ont plus de
 * cible (les symboles US n'existent pas en arbre EU). Stub inchangé
 * côté signature. Les buffers gLang* ci-dessus restent définis (inertes). */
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

/* Racine des packs : romfs embarqué dans le .3dsx (build.sh : 3dsxtool
 * --romfs=build/lang_packs). Futur SD/.pak = changer cette constante. */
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

    /* Repli d'abord : en cas d'échec en cours de route, les buffers sont
     * déjà cohérents anglais (pack atomique, 06 §5.1). */
    Lang_FillFallback();

    /* EN = la décompilation US prime : aucun pack lu, les buffers gardent
     * les données embarquées natives (bit-exact US). */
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
            fprintf(stderr, "[lang] pack %s absent (%s) — repli anglais\n",
                    sLangNames[lang_index], path);
            goto fail;
        }
        size_t n = fread(e->buf, 1, e->pack_size, f);
        int extra = fgetc(f);   /* fichier plus grand que prévu = dérive */
        fclose(f);
        if (n != e->pack_size || extra != EOF) {
            fprintf(stderr, "[lang] %s: taille %zu+1 != 0x%x — repli anglais\n",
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

/* Valeurs CFG_LANGUAGE_* (libctru) : JP=0 EN=1 FR=2 DE=3 IT=4 ES=5. */
int Port_LangIndexFromSystem(int cfg_language) {
    switch (cfg_language) {
    case 2: return LANG_FR;
    case 3: return LANG_DE;
    case 4: return LANG_IT;
    case 5: return LANG_ES;
    default: return LANG_EN;
    }
}
