/*
 * pokedex_layout_3ds.c — pokédex pleine hauteur (lane R3d, arch/11 §3,
 * jalon 0.7).
 *
 * MIROIR de JVPPBPort `src/pokedex.c` L2575-2793 (captures) et
 * `JVPPBPort/src/layouts.c` L729-1029 (DexLayout), adapté au canvas
 * 240×447 de la 3DS (haut 0..239 + bas 240..447 à travers la charnière,
 * modèle SCORES_CANVAS_H presenter_3ds.c L87).
 *
 * Deux temps :
 *   1. Port_DexCapturePages(int) — appelée PAR LE JEU à l'init (hook
 *      patches.json, gate PORT_R3_TITLE_EXIT), HORS frame C3D : REJOUE le
 *      code d'impression du jeu EU tel quel (PrintDexNumbersFromListPosition
 *      / PrintString) puis RESTAURE la VRAM et les tampons du jeu
 *      (save/restore strict, mécanisme PortCaptureSecondPage jvppbport
 *      L2588-2626). AUCUN rendu ici : le hook n'a pas le droit de toucher
 *      à C3D — les pages sont rendues par PokedexLayout_Draw, qui rejoue,
 *      rend, puis restaure (la replay ne fait que RAM/VRAM).
 *   2. PokedexLayout_Draw — DANS la frame C3D : REND les régions GBA
 *      voulues dans des cibles hors écran (recette du port :
 *      C3D_TexInitVRAM pow2 + C3D_RenderTargetCreateFromTex — cf.
 *      table_photo_3ds.c / layout_engine_3ds.c), puis recompose le fond des
 *      deux écrans (en-tête vivant, rangées 36 px avec
 *      portraits, Seen/Own en bas, barre longue + molette, curseur,
 *      tiroir). Les « captures » sont donc des rendus GPU de la scène avec
 *      les bons calques : plus de décodeur pixel maison (l'ancien dexPixel
 *      lisait une palette périmée et rendait sList à zéro).
 *      La couche OBJ du jeu (portrait d'en-tête, popups, flèches)
 *      est repeinte par le présentateur par-dessus (HOOKS_R3D.md) : ici
 *      seuls le curseur et la molette du jeu sont gés (garés hors champ
 *      via attr0 affine=2 — voir dexParkGroup), leur position GBA ne
 *      correspondant plus aux rangées 36 px.
 *
 * Conventions citro2d reprises du présentateur (high_scores_layout_3ds.c) :
 * cibles de capture en VRAM pow2 (RGBA8, sous-textures « top > bottom »
 * comme table_photo_3ds : le contenu dessiné en (0,0,w,h) occupe la bande
 * haute de la texture), portraits seuls en heap linéaire (u32 0xAARRGGBB,
 * ordre PICA comme PortCaptureBgMap R3c), svcStoreProcessDataCache avant
 * chaque upload de portraits, quads C2D_DrawImageAt / RectSolid en
 * coordonnées canvas. Aucune allocation par frame.
 *
 * Base EU : rien n'est recopié des feuilles de glyphes ni des textes —
 * tout passe par les fonctions du jeu EU. Capture de fond : rendu GPU de
 * la région GBA demandée (calques masqués dans DISPCNT), y0 = ligne écran
 * de départ.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>

#include "pokedex_layout_3ds.h"

#include "port/gba_mem.h"   /* gIoMem, gVram, gOamMem */
#include "global.h"         /* SPECIES_DEX_*, STATE_POKEDEX */
#include "types.h"           /* struct SpriteGroup, OamDataSimple */
#include "main.h"            /* gMain, gOamBuffer, spriteGroups, gBG0TilemapBuffer */
#include "gpu_render_3ds.h"  /* GpuRender_DrawScene + gPortSceneBackdrop */
#include "bg_cook_3ds.h"     /* gPortCooked : cuisson coupée pendant nos rendus */
#include "constants/characters.h"
#include "constants/mem_layout/pokedex.h"

/* --- API jeu (le jeu n'expose pas tout ; cf. src/pokedex.c) -------------- */

extern void PrintDexNumbersFromListPosition(s16 listPosition);
extern void PrintDexDescription(s16 species, u32 page);
extern const u16 gDexInfoWindowEmptyTextRowTiles[];
extern const u16 gDexInfoWindowMiddleRowTiles[];
extern const u16 gDexInfoWindowBottomRowTiles[];
extern const u8 *gMonPortraitGroupGfx[];
typedef u16 DexPalette[16];
extern const DexPalette *gMonPortraitGroupPals[];

extern s16 gPokedexFlags[232];            /* src/pokedex.c L102 */
extern s16 gPokedexListPosition;
extern s16 gPokedexSelectedMon;
extern s16 gPokedexCursorOffset;
extern s16 gPokedexListEntryCount;
extern s16 gPokedexInfoWindowSlideStep;
extern s16 gPokedexNumSeen;
extern s16 gPokedexNumOwned;
extern s8 gPokedexDescriptionPage;
extern u16 gPokedexVramBuffer[0x400];     /* miroir map BG2 du jeu */

/* Enum local de pokedex.c (PokedexStates) : valeurs non exposées. */
#define DEX_ST_LOAD   0   /* LoadPokedexGraphics en cours */
#define DEX_ST_3      3   /* tiroir qui s'ouvre */
#define DEX_ST_4      4   /* tiroir qui se ferme */
#define DEX_ST_5      5   /* tiroir ouvert */
/* États où la liste se browse (layouts.c L766) : 0,1,2,12. */
#define DEX_LIST_STATES ((1 << 0) | (1 << 1) | (1 << 2) | (1 << 12))
/* Jeu : ENTRIES_SHOWN_COUNT / DEX_TEXT_PAGES (src/pokedex.c L15-17). */
#define DEX_ENTRIES 5
#define DEX_TEXT_PAGES_MAX 2

#define DEX_VRAM_OFF(addr) ((unsigned)((addr) - 0x06000000u))
#define DEX_MAP_SIZE MEM_SIZE_OF_TILEMAP_256_BY_256

/* --- État de capture -----------------------------------------------------
 * Les tampons pixels ont disparu avec dexPixel : le contenu vit dans les
 * cibles VRAM (sTex*), rendues dans PokedexLayout_Draw. Seul reste ici le
 * compte de lignes du tiroir (géométrie). */

static int sDrawerH = DEX_DRAWER_TEXT_H + DEX_DRAWER_END;

/* Sauvegardes VRAM/RAM pour les rejeux (save/restore strict). */
static u16 sSaveMap1[0x400];                 /* map BG1 (0x800 o) */
static u16 sSaveMap2[0x400];                 /* map BG2 (0x800 o) */
static u16 sSaveBg0[32 * 0x40];              /* gBG0TilemapBuffer */
static u8 sSaveTiles[SIZE_OF_VRAM_POKEDEX_TEXT_TILES]; /* charblock 1 */

/* --- État de capture ----------------------------------------------------- */

static int sBackValid;
static int sHeadValid;
static s16 sPagesPos = -1;
static s16 sHeadMon = -1;
static s16 sHeadSeen = -1;
static s16 sHeadOwned = -1;
static s16 sDrawerMon = -1;
static unsigned sNs;   /* espace de noms atlas de la frame (voir dexRender) */

/* --- Textures (VRAM pour les cibles de rendu, heap linéaire pour les
 * portraits) ---------------------------------------------------------------- */

typedef struct DexTex
{
    C3D_Tex tex;
    C3D_RenderTarget *tgt;   /* cible hors écran ; NULL = tas linéaire */
    uint32_t *px;            /* tas linéaire (portraits seulement) */
    int w, h;
    int ready;
} DexTex;

static DexTex sTexBack;    /* 256×128 : fond 240×80 */
static DexTex sTexList;    /* 256×128 : liste 240×80 */
static DexTex sTexPages;   /* 256×128 : pages 1+ (160×80 empilées) */
static DexTex sTexHead;    /* 256×128 : en-tête 240×80 */
static DexTex sTexWhole;   /* 256×128 : écran GBA entier 240×80 */
static DexTex sTexDrawer;  /* 256×128 : tiroir 240×112 */
static DexTex sTexPort;    /* 64×512 : portraits 48×32 empilés */
static int sInited, sFailed;
static int sTexDrawerPic = -1;   /* 0 = vide, 1 = texte */

/* La cible doit tenir tout le contenu empilé (sinon rognage silencieux). */
_Static_assert(DEX_PAGE_H * (DEX_PAGES - 1) <= 128, "sTexPages trop petite");
_Static_assert(DEX_DRAWER_MAX_H <= 128, "sTexDrawer trop petite");

/* --- Portraits : cache par (rangée, marque) ----------------------------- */

typedef struct DexPort
{
    s16 entry;   /* -1 = rien à afficher */
    s16 mark;    /* gPokedexFlags[entry] au décodage */
    uint32_t px[DEX_PORTRAIT_W * DEX_PORTRAIT_H];
} DexPort;

static DexPort sPorts[DEX_ROWS];

/* --- Fenêtre de composition (écran courant) ----------------------------- */

static int sWinX, sWinY0, sWinY1;

/* ======================================================================== */
/* Capture : rendu GPU hors écran (remplace dexPixel/dexCapture — le        */
/* décodeur maison lisait une palette périmée ; la scène rendue fait foi).  */
/* ======================================================================== */

/* Espaces de noms d'atlas : la clé de slot est ((addr>>5)*2 + page)*PAL_IDS
 * + palId. Deux namespaces écartés de DEX_NS_STRIDE (0x1000) ne peuvent se
 * recouvrir que sur des tuiles distantes de 16*0x1000 = 64 Ko, soit plus
 * que l'adressespace BG (0..0x10000) : chaque capture de la frame a donc
 * SES slots. Sans ça, deux états de VRAM rendus dans la même frame se
 * réécrivent — le GPU lit l'atlas en fin de frame, dernier état gagne sur
 * TOUS les quads déjà soumis (les pages de la liste se remplaceraient). */
#define DEX_NS_STRIDE 0x1000

/*
 * Rend la région GBA [y0, y0+h) des couches `mask` (bit n = BGn, bit 4 =
 * OBJ) dans la cible hors écran, posée à la ligne `dstY` de la texture
 * (`clear` = effacer la cible d'abord : pièces successives d'une même
 * texture). Recette des branches du présentateur / lvRender
 * (layout_engine_3ds.c L77-101) :
 *   DISPCNT filtré aux calques voulus → fond masqué (le rect backdrop
 *   recouvrirait sinon) → clear → draw → RESTAURATION IMMÉDIATE.
 * La cuisson BG est coupée le temps du rendu : sa texture est partagée par
 * (vue, fenêtre) sans notion de frame, elle serait ré-écrite entre deux
 * états de VRAM — le repli par-tuile est pixel-identique (bg_cook_3ds.h).
 */
static void dexRender(DexTex *t, unsigned mask, int y0, int h, int w,
                      int dstY, int clear)
{
    u16 *io = (u16 *)gIoMem;
    u16 saved = io[0];
    int savedBackdrop = gPortSceneBackdrop;
    int savedCooked = gPortCooked;

    if (!t->ready || !t->tgt)
        return;
    sNs += DEX_NS_STRIDE;
    gPortCooked = 0;
    io[0] = (u16)((saved & ~0x1F00u) | ((mask & 0x1Fu) << 8));
    gPortSceneBackdrop = 0;
    if (clear)
        C2D_TargetClear(t->tgt, 0);
    C2D_SceneBegin(t->tgt);
    /* Fenêtre monde [0, y0+h) décalée de dstY − y0 : la ligne y0 tombe en
     * dstY, tout ce qui est au-dessus sort de la vue (rogné). */
    GpuRender_DrawScene(-1, y0 + h, w, 1.0f, 1.0f, 0.0f,
                        (float)(dstY - y0), (int)sNs);
    io[0] = saved;
    gPortSceneBackdrop = savedBackdrop;
    gPortCooked = savedCooked;
}

static void dexPushMap1(void)
{
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           gBG0TilemapBuffer, DEX_MAP_SIZE);
}

static void dexPushMap2(void)
{
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP),
           gPokedexVramBuffer, DEX_MAP_SIZE);
}

/* ======================================================================== */
/* Captures : rendus hors écran (tout restore ce qu'ils touchent)           */
/* ======================================================================== */

/* Fond BG3 (rayures, filigrane, cadre, barre GBA) : lignes 80..159, rendu
 * une fois — le fond du dex est statique. La barre en est lue en blit
 * (colonnes 12..15, lignes 5..75) et sa colonne effacée par un blit de
 * rayures (voir dexCompose étapes 1b/6). */
static void dexCaptureBackdrop(void)
{
    dexRender(&sTexBack, 1u << 3, DEX_HEADER_H, DEX_PAGE_H, DEX_CANVAS_W, 0,
              1);
    sBackValid = 1;
}

/* Rejeu des pages de la liste (PortCaptureSecondPage) : position +5k,
 * réimpression par le jeu EU, (rendu BG1), restauration. Page 0 = 240 de
 * large (elle contient aussi Seen/Own, colonnes 160..239) ; les suivantes
 * 160 de large, empilées dans sTexPages.
 *
 * render = 0 : HORS frame (hook du jeu) — pur échange RAM/VRAM, aucun appel
 * C3D ; render = 1 : DANS la frame, chaque page est rendue dans sa cible
 * avant la restauration (c'est la seule façon d'avoir la map imprimée sous
 * les yeux du moteur). */
static void dexReplayPages(int render)
{
    int pos = gPokedexListPosition, page, i;

    if (pos < 0)
        pos = 0;
    memcpy(sSaveBg0, gBG0TilemapBuffer, sizeof(sSaveBg0));
    memcpy(sSaveMap1, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           DEX_MAP_SIZE);
    memcpy(sSaveTiles, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           SIZE_OF_VRAM_POKEDEX_TEXT_TILES);

    for (page = 0; page < DEX_PAGES; page++)
    {
        int p = pos + page * DEX_ENTRIES;

        if (page > 0 && p >= gPokedexListEntryCount)
            break;   /* plus rien à afficher au-delà */
        gPokedexListPosition = p;
        PrintDexNumbersFromListPosition(p);
        /* PrintCaughtBallFromListPosition est static dans le jeu : on refait
         * sa ligne unique via PrintString (display.c), identique EU. */
        for (i = 0; i < DEX_ENTRIES; i++)
            PrintString(gPokedexFlags[p + i] == SPECIES_DEX_CAUGHT
                                ? CHAR_BALL_CAUGHT : CHAR_BALL_NOT_CAUGHT,
                        1, 4, 10 + i * 2, 2, 2);
        dexPushMap1();
        if (render)
        {
            if (page == 0)
                dexRender(&sTexList, 1u << 1, DEX_HEADER_H, DEX_PAGE_H,
                          DEX_CANVAS_W, 0, 1);
            else
                dexRender(&sTexPages, 1u << 1, DEX_HEADER_H, DEX_PAGE_H,
                          DEX_PAGE_W, (page - 1) * DEX_PAGE_H, page == 1);
        }
    }

    gPokedexListPosition = pos;
    memcpy(gBG0TilemapBuffer, sSaveBg0, sizeof(sSaveBg0));
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           sSaveMap1, DEX_MAP_SIZE);
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           sSaveTiles, SIZE_OF_VRAM_POKEDEX_TEXT_TILES);
    if (render)
        sPagesPos = pos;
}

/* Tiroir : lignes 10..17 posées dans les deux maps = cadre du tiroir vide
 * (modèle PortCaptureDrawer jvppbport L2663-2705). */
static void dexDrawerFrame(void)
{
    uint16_t *bg1 = (uint16_t *)(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP));
    uint16_t *bg2 = (uint16_t *)(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP));
    int y, i;

    for (y = 10; y <= 17; y++)
    {
        for (i = 0; i < 0x20; i++)
        {
            bg1[0x20 * y + i] = gDexInfoWindowEmptyTextRowTiles[i];
            bg2[0x20 * y + i] = y < 17 ? gDexInfoWindowMiddleRowTiles[i]
                                       : gDexInfoWindowBottomRowTiles[i];
        }
    }
}

/* Contenu du tiroir à afficher : vide pendant la glisse d'ouverture,
 * texte ensuite (ancien dexUploadDrawer). */
static int dexDrawerPic(void)
{
    return gMain.subState == DEX_ST_3 ? 0 : 1;
}

/* Tiroir : cadre vide puis texte page par page via PrintDexDescription
 * (PortCaptureDrawerText L2709-2721), rendu dans sTexDrawer. pic = contenu
 * rendu (0 = vide pendant la glisse, 1 = texte) : la texture est refaite
 * quand (mon, pic) change. */
static void dexCaptureDrawer(int mon, int pic)
{
    int pages = mon < BONUS_SPECIES_START ? DEX_TEXT_PAGES_MAX : 1;
    int endY = DEX_HEADER_H + DEX_DRAWER_TEXT_H;   /* ligne 16 de map = 128 */
    int i;

    /* Le jeu n'a pas toujours poussé ses tampons (hook d'init) : on pousse
     * avant de sauvegarder, la restauration rend donc l'état du jeu. */
    dexPushMap1();
    dexPushMap2();
    memcpy(sSaveMap1, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           DEX_MAP_SIZE);
    memcpy(sSaveMap2, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP),
           DEX_MAP_SIZE);
    memcpy(sSaveTiles, gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           SIZE_OF_VRAM_POKEDEX_TEXT_TILES);

    dexDrawerFrame();
    sDrawerH = pages * DEX_DRAWER_TEXT_H + DEX_DRAWER_END;

    if (pic)
    {
        /* Texte : une page de 48 lignes empilée, puis la bande basse (16)
         * reprise de l'état VIDE — comme la référence (sDrawer = copie de
         * sDrawerEmpty, seules les pages sont écrasées). La bande est
         * rendue en DERNIER : son rendu recouvre d'éventuels débords de tuile
         * des pages précédentes. */
        for (i = 0; i < pages; i++)
        {
            PrintDexDescription(mon, i);
            dexRender(&sTexDrawer, (1u << 1) | (1u << 2), DEX_HEADER_H,
                      DEX_DRAWER_TEXT_H, DEX_CANVAS_W, i * DEX_DRAWER_TEXT_H,
                      i == 0);
        }
        dexDrawerFrame();
        dexRender(&sTexDrawer, (1u << 1) | (1u << 2), endY, DEX_DRAWER_END,
                  DEX_CANVAS_W, pages * DEX_DRAWER_TEXT_H, 0);
    }
    else
    {
        /* Vide : la même page 48 répétée `pages` fois, puis la bande. */
        for (i = 0; i < pages; i++)
            dexRender(&sTexDrawer, (1u << 1) | (1u << 2), DEX_HEADER_H,
                      DEX_DRAWER_TEXT_H, DEX_CANVAS_W, i * DEX_DRAWER_TEXT_H,
                      i == 0);
        dexRender(&sTexDrawer, (1u << 1) | (1u << 2), endY, DEX_DRAWER_END,
                  DEX_CANVAS_W, pages * DEX_DRAWER_TEXT_H, 0);
    }

    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG1_TILEMAP),
           sSaveMap1, DEX_MAP_SIZE);
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_BG2_TILEMAP),
           sSaveMap2, DEX_MAP_SIZE);
    memcpy(gVram + DEX_VRAM_OFF(BG_VRAM_ADDR_POKEDEX_TEXT_TILES),
           sSaveTiles, SIZE_OF_VRAM_POKEDEX_TEXT_TILES);
    /* L'état du jeu (page courante du tiroir) est réimprimé par-dessus la
     * restauration : le jeu ne doit rien voir changer. */
    PrintDexDescription(mon, gPokedexDescriptionPage);

    sDrawerMon = mon;
    sTexDrawerPic = pic;
}

/* En-tête vivant : lignes 0..79, BG1|BG2|BG3. */
static void dexCaptureHead(void)
{
    dexRender(&sTexHead, (1u << 1) | (1u << 2) | (1u << 3), 0, DEX_HEADER_H,
              DEX_CANVAS_W, 0, 1);
    sHeadMon = gPokedexSelectedMon;
    sHeadSeen = gPokedexNumSeen;
    sHeadOwned = gPokedexNumOwned;
    sHeadValid = 1;
}

/* Mode fenêtre (popups) : l'écran GBA entier, sans BG3 (barre/fond courts
 * remplacés par la barre longue du port) — rendu à chaque frame, le contenu
 * est vivant. */
static void dexCaptureWhole(void)
{
    dexRender(&sTexWhole, (1u << 1) | (1u << 2), DEX_HEADER_H, DEX_PAGE_H,
              DEX_CANVAS_W, 0, 1);
}

/* ======================================================================== */
/* Portraits (PortDexPortrait jvppbport L2746-2793)                          */
/* ======================================================================== */

static void dexDecodePortrait(int entry, int state, uint32_t *out)
{
    uint32_t argb[16];
    const u16 *pal;
    const u8 *gfx;
    int i, x, y;

    gfx = gMonPortraitGroupGfx[entry / 15] + (entry % 15) * 0x300;
    pal = state == SPECIES_DEX_SEEN ? gMonPortraitGroupPals[0][15]
                                    : gMonPortraitGroupPals[entry / 15][entry % 15];
    for (i = 0; i < 16; i++)
    {
        u32 r = pal[i] & 31, g = (pal[i] >> 5) & 31, b = (pal[i] >> 10) & 31;

        if (state == SPECIES_DEX_SHARED || state == SPECIES_DEX_SHARED_AND_SEEN)
        {
            /* Assombrissement DarkenPalette(..., 0xE). */
            r -= (r * 0xE) >> 5;
            g -= (g * 0xE) >> 5;
            b -= (b * 0xE) >> 5;
        }
        argb[i] = 0xFF000000u | (((r << 3) | (r >> 2)) << 16)
                | (((g << 3) | (g >> 2)) << 8) | ((b << 3) | (b >> 2));
    }
    /* 48×32 px en blocs 16×16 de 2×2 tuiles, 3 blocs de large. */
    for (y = 0; y < DEX_PORTRAIT_H; y++)
    {
        for (x = 0; x < DEX_PORTRAIT_W; x++)
        {
            int tile = (y / 16 * 3 + x / 16) * 4 + (y / 8 % 2) * 2 + x / 8 % 2;
            u8 pair = gfx[tile * 32 + (y % 8) * 4 + (x % 8) / 2];
            int c = x % 2 ? pair >> 4 : pair & 15;

            out[y * DEX_PORTRAIT_W + x] = c ? argb[c] : 0;
        }
    }
}

/* Décodage paresseux des portraits visibles, invalidé par (entrée, marque). */
static void dexPortraits(void)
{
    int row, pos = gPokedexListPosition, dirty = 0;

    for (row = 0; row < DEX_ROWS; row++)
    {
        int e = pos + row, st;
        DexPort *p = &sPorts[row];

        if (e < 0 || e >= gPokedexListEntryCount || e >= 232)
        {
            if (p->entry != -1)
            {
                p->entry = -1;
                dirty = 1;
            }
            continue;
        }
        st = gPokedexFlags[e];
        if (st == SPECIES_DEX_UNSEEN)
        {
            if (p->entry != -1)
            {
                p->entry = -1;
                dirty = 1;
            }
            continue;
        }
        if (p->entry == e && p->mark == st)
            continue;
        dexDecodePortrait(e, st, p->px);
        p->entry = e;
        p->mark = st;
        dirty = 1;
    }
    if (!dirty || !sTexPort.ready)
        return;
    for (row = 0; row < DEX_ROWS; row++)
    {
        DexPort *p = &sPorts[row];
        int r;

        if (p->entry < 0)
            continue;
        for (r = 0; r < DEX_PORTRAIT_H; r++)
            memcpy(sTexPort.px + (row * DEX_PORTRAIT_H + r) * sTexPort.w,
                   p->px + r * DEX_PORTRAIT_W, DEX_PORTRAIT_W * 4);
    }
    svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (uintptr_t)sTexPort.px,
                             DEX_ROWS * DEX_PORTRAIT_H * sTexPort.w * 4);
}

/* ======================================================================== */
/* État du jeu → géométrie (miroir layouts.c)                               */
/* ======================================================================== */

static int dexDrawerOpen(void)
{
    return gMain.subState >= DEX_ST_3 && gMain.subState <= DEX_ST_5;
}

/* Popups (transmission, suppression...) : l'écran GBA entier, 16 lignes par
 * rangée, sans portraits (layouts.c L800-808 + branche whole L930-944). */
static int dexWhole(void)
{
    return ((DEX_LIST_STATES >> (gMain.subState & 31)) & 1) == 0
            && !dexDrawerOpen();
}

static int dexTrackH(void)
{
    return DEX_ROWS * DEX_ROW_H - 2 * DEX_BAR_TOP - 2;
}

/* Haut de la molette depuis le canvas (layouts.c L854-859). */
static int dexKnobOffset(void)
{
    int last = gPokedexListEntryCount > 1 ? gPokedexListEntryCount - 1 : 1;
    int sel = gPokedexSelectedMon;

    if (sel < 0)
        sel = 0;
    if (sel > last)
        sel = last;
    return DEX_BAR_TOP + 1 + (dexTrackH() - 3) * sel / last;
}

/* Curseur gare = le jeu ne doit pas l'afficher à sa position GBA
 * (PortDexCursorParked layouts.c L905-908, sans le cas offset>=5 — le jeu
 * ne dépasse jamais 4 ici). */
static int dexCursorParked(void)
{
    return !dexWhole() || gPokedexCursorOffset >= 5;
}

/* Molette gare = elle doit suivre la barre longue (PortDexKnobLine L864-869) :
 * dans la fenêtre GBA seule elle reste à sa place d'origine. */
static int dexKnobParked(void)
{
    return !(dexWhole() && 80 + dexKnobOffset() + 8 <= 240);
}

/* Hauteur affichée du tiroir pendant la glisse (layouts.c L819-835). */
static int dexDrawerShown(void)
{
    int end, shown;

    switch (gMain.subState)
    {
    case DEX_ST_3:
        end = (gPokedexInfoWindowSlideStep + 10) * 8;
        break;
    case DEX_ST_4:
        end = gPokedexInfoWindowSlideStep < 1 ? 144
                                              : (19 - gPokedexInfoWindowSlideStep) * 8;
        break;
    default:
        return sDrawerH;
    }
    shown = (end - 80) * sDrawerH / 64;
    return shown < 0 ? 0 : shown > sDrawerH ? sDrawerH : shown;
}

/* Garde d'un sprite du jeu : attr0 bits 8-9 = mode affine 2 → non affiché
 * (drawOneObj gpu_render_3ds.c). Écrit dans gOamMem (chemin legacy lu par
 * l'overlay OBJ) ET gOamBuffer (le DMA vblank ne le défait pas). */
static void dexParkGroup(int grp, int park)
{
    u16 id;

    if (!park)
        return;
    id = gMain.spriteGroups[grp].oam[0].oamId;
    if (id >= 512)
        return;
    if (id < 128)
        gOamMem[id * 4] |= 0x0200;
    ((u16 *)&gOamBuffer[id])[0] |= 0x0200;
}

/* ======================================================================== */
/* Textures                                                                  */
/* ======================================================================== */

/* Texture tas linéaire (CPU → GPU) : portraits décodés par le jeu. */
static int dexTexMake(DexTex *t, int w, int h)
{
    if (!C3D_TexInit(&t->tex, (u16)w, (u16)h, GPU_RGBA8))
        return 0;
    C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&t->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    t->px = (uint32_t *)linearMemAlign((size_t)w * (size_t)h * 4, 128);
    if (!t->px)
    {
        C3D_TexDelete(&t->tex);
        return 0;
    }
    memset(t->px, 0, (size_t)w * (size_t)h * 4);   /* jamais de heap cru affiché */
    t->tgt = NULL;
    t->w = w;
    t->h = h;
    t->ready = 1;
    return 1;
}

/* Cible de rendu hors écran : VRAM pow2 (C3D_TexInitVRAM impose du pow2) +
 * RenderTarget sans depth buffer (le présentateur natif tourne avec
 * C3D_DepthTest(false, ...) → inutile). Même recette que table_photo_3ds.c
 * L47-70 et layout_engine_3ds.c L29-42 ; le contenu dessiné par C2D en
 * (0,0,w,h) occupe la bande haute de la texture (sous-texture top = 1). */
static int dexTexTarget(DexTex *t, int w, int h)
{
    if (!C3D_TexInitVRAM(&t->tex, (u16)w, (u16)h, GPU_RGBA8))
        return 0;
    C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&t->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    t->tgt = C3D_RenderTargetCreateFromTex(&t->tex, GPU_TEXFACE_2D, 0, -1);
    if (!t->tgt)
    {
        C3D_TexDelete(&t->tex);
        return 0;
    }
    t->px = NULL;
    t->w = w;
    t->h = h;
    t->ready = 1;
    return 1;
}

static int dexTexInit(void)
{
    if (sInited)
        return 1;
    if (!dexTexTarget(&sTexBack, 256, 128) || !dexTexTarget(&sTexList, 256, 128)
        || !dexTexTarget(&sTexPages, 256, 128) || !dexTexTarget(&sTexHead, 256, 128)
        || !dexTexTarget(&sTexWhole, 256, 128) || !dexTexTarget(&sTexDrawer, 256, 128)
        || !dexTexMake(&sTexPort, 64, 512))
    {
        sFailed = 1;   /* OOM (VRAM ou tas) → Active() = 0 → scènes classiques */
        return 0;
    }
    sInited = 1;
    return 1;
}

/* ======================================================================== */
/* Composition                                                               */
/* ======================================================================== */

/* Panneau unie : un seul texel du fond étiré sur toute la fenêtre (c'est
 * l'ancien sBack[0] en quad). UV dégénéré au centre du texel : avec le
 * filtre LINEAR, une extension réelle mélangerait le voisin du texel sur
 * la moitié droite du panneau. */
static void dexTint(const DexTex *t, int sx, int sy, int dx, int dy, int dw,
                    int dh, float z)
{
    Tex3DS_SubTexture sub;
    C2D_Image img;
    float u, v;
    int vy0, vy1;

    if (!t->ready)
        return;
    vy0 = dy < sWinY0 ? sWinY0 : dy;
    vy1 = dy + dh > sWinY1 ? sWinY1 : dy + dh;
    if (vy1 <= vy0)
        return;
    u = ((float)sx + 0.5f) / (float)t->w;
    v = 1.0f - ((float)sy + 0.5f) / (float)t->h;
    sub = (Tex3DS_SubTexture){1, 1, u, v, u, v};
    img.tex = (C3D_Tex *)&t->tex;
    img.subtex = &sub;
    C2D_DrawImageAt(img, (float)(sWinX + dx), (float)(vy0 - sWinY0), z, NULL,
                    (float)dw, (float)(vy1 - vy0));
}

/* Image avec coupe verticale sur la fenêtre de l'écran courant. */
static void dexImg(const DexTex *t, int sx, int sy, int sw, int sh,
                   int dx, int dy, int dw, int dh, float z)
{
    int vy0, vy1, vsy, vsh;
    C2D_Image img;
    Tex3DS_SubTexture sub;

    if (!t->ready)
        return;
    vy0 = dy < sWinY0 ? sWinY0 : dy;
    vy1 = dy + dh > sWinY1 ? sWinY1 : dy + dh;
    if (vy1 <= vy0)
        return;
    /* coupe source proportionnelle (exacte quand sh == dh) */
    vsy = sy + (vy0 - dy) * sh / dh;
    vsh = sy + (vy1 - dy) * sh / dh - vsy;
    if (vsh < 1)
        vsh = 1;
    if (vsy + vsh > t->h)
        vsh = t->h - vsy;
    if (vsh < 1)
        return;
    sub = (Tex3DS_SubTexture){
        (u16)sw, (u16)vsh,
        (float)sx / (float)t->w,
        1.0f - (float)vsy / (float)t->h,
        (float)(sx + sw) / (float)t->w,
        1.0f - (float)(vsy + vsh) / (float)t->h,
    };
    img.tex = (C3D_Tex *)&t->tex;
    img.subtex = &sub;
    C2D_DrawImageAt(img, (float)(sWinX + dx), (float)(vy0 - sWinY0), z, NULL,
                    (float)dw / (float)sw, (float)(vy1 - vy0) / (float)vsh);
}

static void dexRect(int x, int y, int w, int h, u32 c2dColor, float z)
{
    int vy0 = y < sWinY0 ? sWinY0 : y;
    int vy1 = y + h > sWinY1 ? sWinY1 : y + h;

    if (vy1 <= vy0)
        return;
    C2D_DrawRectSolid((float)(sWinX + x), (float)(vy0 - sWinY0), z,
                      (float)w, (float)(vy1 - vy0), c2dColor);
}

/* Une fenêtre écran (ox = marge horizontale, [y0,y1) en coordonnées canvas). */
static void dexCompose(int ox, int y0, int y1)
{
    int whole = dexWhole(), pos = gPokedexListPosition, row, page;
    int entryCount = gPokedexListEntryCount;
    int trackY = 80 + DEX_BAR_TOP + 1, trackH = dexTrackH();
    int sel = gPokedexCursorOffset;

    sWinX = ox;
    sWinY0 = y0;
    sWinY1 = y1;

    /* 0. panneau unie : couleur du coin du fond (modèle images[1]/[2]). */
    dexTint(&sTexBack, 0, 0, 0, 0, DEX_CANVAS_W, DEX_CANVAS_H, 0.05f);

    /* 1. fond du jeu : 80 dernières lignes du canvas. */
    dexImg(&sTexBack, 0, 0, 240, DEX_PAGE_H, 0, DEX_CANVAS_H - DEX_PAGE_H,
           240, DEX_PAGE_H, 0.10f);

    /* 1b. colonne de la barre GBA effacée (l'ancienne copie pixel de
     * dexCaptureBackdrop) : la bande de rayures adjacente (x 17..22) est
     * reportée sur x 11..16 — source et dest font 6 → texel à texel. */
    dexImg(&sTexBack, 17, 0, 6, DEX_PAGE_H, 11, DEX_CANVAS_H - DEX_PAGE_H,
           6, DEX_PAGE_H, 0.11f);

    /* 2. arêtes du cadre (colonnes BG3) étirées du haut de la liste au bas. */
    dexImg(&sTexBack, 0, 0, 5, 1, 0, 80, 5, DEX_CANVAS_H - 80, 0.15f);
    dexImg(&sTexBack, 235, 0, 5, 1, 235, 80, 5, DEX_CANVAS_H - 80, 0.15f);

    /* 3. en-tête vivant (lignes GBA 0..79) — les sprites d'en-tête du jeu
     * (portrait, animation, icônes) arrivent par l'overlay OBJ à la même
     * place. */
    dexImg(&sTexHead, 0, 0, 240, DEX_HEADER_H, 0, 0, 240, DEX_HEADER_H, 0.20f);

    if (sel < 0)
        sel = 0;
    if (sel >= DEX_ROWS)
        sel = DEX_ROWS - 1;

    if (whole)
    {
        /* 4a. mode fenêtre : l'écran GBA entier (sans BG3), puis les pages
         * suivantes à 16 lignes par rangée (layouts.c L930-944). */
        dexImg(&sTexWhole, 0, 0, 240, DEX_PAGE_H, 0, 80, 240, DEX_PAGE_H, 0.30f);
        for (page = 1; page < DEX_PAGES; page++)
        {
            int avail = entryCount - (pos + page * DEX_ENTRIES);
            int h;

            if (avail <= 0)
                break;
            h = (DEX_ROWS - page * DEX_ENTRIES) * DEX_LINE_H;
            if (h > DEX_PAGE_H)
                h = DEX_PAGE_H;
            if (h > avail * DEX_LINE_H)
                h = avail * DEX_LINE_H;
            dexImg(&sTexPages, 0, (page - 1) * DEX_PAGE_H, DEX_PAGE_W, h,
                   0, 80 + page * DEX_PAGE_H, DEX_PAGE_W, h, 0.30f);
        }
    }
    else
    {
        /* 4b. rangées 36 px : texte des pages capturées (page 0 vivante via
         * sList — recapturée à chaque défilement), portraits à droite. */
        for (row = 0; row < DEX_ROWS; row++)
        {
            int e = pos + row;
            int dy = 80 + row * DEX_ROW_H + DEX_TEXT_Y;

            if (e < 0 || e >= entryCount)
                break;
            if (row < DEX_ENTRIES)
                dexImg(&sTexList, 0, row * DEX_LINE_H, DEX_PAGE_W, DEX_LINE_H,
                       0, dy, DEX_PAGE_W, DEX_LINE_H, 0.30f);
            else
            {
                page = row / DEX_ENTRIES;
                dexImg(&sTexPages,
                       0, (row % DEX_ENTRIES) * DEX_LINE_H
                              + (page - 1) * DEX_PAGE_H,
                       DEX_PAGE_W, DEX_LINE_H, 0, dy, DEX_PAGE_W, DEX_LINE_H,
                       0.30f);
            }
        }
        /* portraits : ombre portée puis image (silhouette si vu non pris) */
        for (row = 0; row < DEX_ROWS; row++)
        {
            int e = pos + row;
            int dy = 80 + row * DEX_ROW_H + DEX_PORTRAIT_Y;

            if (sPorts[row].entry < 0 || e >= entryCount)
                continue;
            dexRect(DEX_PORTRAIT_X + DEX_SHADOW, dy + DEX_SHADOW,
                    DEX_PORTRAIT_W, DEX_PORTRAIT_H, C2D_Color32(0, 0, 0, 0x70),
                    0.34f);
            dexImg(&sTexPort, 0, row * DEX_PORTRAIT_H, DEX_PORTRAIT_W,
                   DEX_PORTRAIT_H, DEX_PORTRAIT_X, dy, DEX_PORTRAIT_W,
                   DEX_PORTRAIT_H, 0.35f);
        }
        /* curseur : le jeu garde sa main à ses coordonnées GBA, qui ne
         * suivent pas les rangées 36 px — marqueur maison à sa place. */
        if (dexCursorParked())
        {
            int cy = 80 + sel * DEX_ROW_H + DEX_TEXT_Y;

            if (!(dexDrawerOpen() && cy < 80 + dexDrawerShown()))
            {
                C2D_DrawTriangle(sWinX + 3.0f, (float)(cy - sWinY0),
                                 C2D_Color32(0, 0, 0, 0x90),
                                 sWinX + 3.0f, (float)(cy + DEX_LINE_H - sWinY0),
                                 C2D_Color32(0, 0, 0, 0x90),
                                 sWinX + 14.0f,
                                 (float)(cy + DEX_LINE_H / 2 - sWinY0),
                                 C2D_Color32(0, 0, 0, 0x90), 0.50f);
                C2D_DrawTriangle(sWinX + 3.0f, (float)(cy + 1 - sWinY0),
                                 C2D_Color32(255, 255, 255, 255),
                                 sWinX + 3.0f,
                                 (float)(cy + DEX_LINE_H - 1 - sWinY0),
                                 C2D_Color32(255, 255, 255, 255),
                                 sWinX + 13.0f,
                                 (float)(cy + DEX_LINE_H / 2 - sWinY0),
                                 C2D_Color32(255, 255, 255, 255), 0.51f);
            }
        }
    }

    /* 5. Seen/Own (bas du canvas, source = colonnes 160..239 de sList). */
    dexImg(&sTexList, 160, DEX_TOTALS_SRC_Y, 80, DEX_TOTALS_H,
           160, DEX_TOTALS_DST_Y, 80, DEX_TOTALS_H, 0.40f);

    /* 6. barre longue : capuchons exacts + piste étirée (layouts.c L997-1002),
     * lus dans le fond rendu — la barre GBA y est aux colonnes 12..15,
     * lignes 5..75 (DEX_BAR_TOP, DEX_BAR_H) : l'ancienne copie de la colonne
     * vers x=240 a disparu avec les tampons CPU. */
    dexImg(&sTexBack, DEX_BAR_X, DEX_BAR_TOP, DEX_BAR_W, 1, DEX_BAR_X,
           trackY - 1, DEX_BAR_W, 1, 0.45f);
    dexImg(&sTexBack, DEX_BAR_X, DEX_BAR_TOP + 1, DEX_BAR_W, 1, DEX_BAR_X,
           trackY, DEX_BAR_W, trackH, 0.45f);
    dexImg(&sTexBack, DEX_BAR_X, DEX_BAR_TOP + DEX_BAR_H - 1, DEX_BAR_W, 1,
           DEX_BAR_X, trackY + trackH, DEX_BAR_W, 1, 0.45f);

    /* 7. molette sur la barre (si garee), coupée par le tiroir. */
    if (dexKnobParked())
    {
        int ky = 80 + dexKnobOffset();

        if (!(dexDrawerOpen() && ky < 80 + dexDrawerShown()))
            dexRect(DEX_BAR_X - 4, ky, 16, 8, C2D_Color32(0xE8, 0xE8, 0xF0, 255),
                    0.50f);
    }

    /* 8. tiroir (modèle layouts.c L1003-1024) : ouvert = tout le texte
     * empilé ; en glisse = bas ancré au bas du tiroir, haut complété. */
    if (dexDrawerOpen())
    {
        int shown = dexDrawerShown();
        const DexTex *t = &sTexDrawer;   /* contenu choisi par dexCaptureDrawer */

        if (gMain.subState == DEX_ST_5)
            dexImg(t, 0, 0, 240, sDrawerH, 0, 80, 240, sDrawerH, 0.60f);
        else if (shown > 0)
        {
            int end = shown < DEX_DRAWER_END ? shown : DEX_DRAWER_END;

            if (shown > end)
                dexImg(t, 0, 0, 240, shown - end, 0, 80, 240, shown - end, 0.60f);
            dexImg(t, 0, sDrawerH - end, 240, end, 0, 80 + shown - end, 240, end,
                   0.60f);
        }
    }
}

/* ======================================================================== */
/* Portes d'entrée                                                           */
/* ======================================================================== */

int PokedexLayout_Active(void)
{
    if (gMain.mainState != STATE_POKEDEX)
        return 0;
    if (sFailed)
        return 0;
    if (!sInited && !dexTexInit())
        return 0;
    return 1;
}

void PokedexLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    if (sFailed || !sInited)
        return;

    /* Captures = rendus GPU dans des cibles hors écran : jamais pendant le
     * chargement (VRAM à moitié prête, subState 0). Tout est save/restore,
     * aucun thread — le rendu a lieu ICI, dans la frame C3D (le hook du jeu
     * ne fait que la replay). */
    if (gMain.subState != DEX_ST_LOAD)
    {
        int pic = dexDrawerPic();

        sNs = 0;   /* namespaces atlas de la frame (voir dexRender) */
        if (!sBackValid)
            dexCaptureBackdrop();
        if (sPagesPos != gPokedexListPosition)
            dexReplayPages(1);
        if (!sHeadValid || sHeadMon != gPokedexSelectedMon
            || sHeadSeen != gPokedexNumSeen || sHeadOwned != gPokedexNumOwned)
            dexCaptureHead();
        if (sDrawerMon != gPokedexSelectedMon
            || (gPokedexSelectedMon >= 0 && sTexDrawerPic != pic))
            dexCaptureDrawer(gPokedexSelectedMon, pic);
        if (dexWhole())
            dexCaptureWhole();
        if (!dexWhole())
            dexPortraits();
    }

    /* Les sprites du jeu (curseur, molette) ne suivent pas les rangées
     * 36 px : gare-les hors champ, le module dessine les siens. Jamais
     * pendant le chargement : les oamId sont encore ceux de l'écran
     * précédent. */
    if (gMain.subState != DEX_ST_LOAD)
    {
        dexParkGroup(SG_POKEDEX_CURSOR_HAND, dexCursorParked());
        dexParkGroup(SG_POKEDEX_SCROLL_INDICATOR, dexKnobParked());
    }

    C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(top);
    dexCompose(80, 0, 240);

    C2D_TargetClear(bot, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(bot);
    dexCompose(40, 240, DEX_CANVAS_H);
}

void Port_DexCapturePages(int backdrop)
{
    /* appelé par le jeu à l'init (src/pokedex.c hook R3d) : hors frame C3D,
     * AUCUN appel C3D/C2D autorisé ici. Il ne reste que les pushes et la
     * replay (RAM/VRAM pures) : le rendu des pages se fait dans
     * PokedexLayout_Draw, dans la frame — il rejoue, rend, restaure. */
    /* Le jeu pousse ses maps juste après le hook : on le fait nous-mêmes
     * pour que la replay lise la bonne map. */
    dexPushMap1();
    dexPushMap2();

    if (backdrop)
        sBackValid = 0;   /* (re)capture du fond = tâche de Draw */
    dexReplayPages(0);
}
