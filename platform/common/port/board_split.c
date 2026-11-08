/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A4 — découpe de la board en 2 bandes (voir docs/a4_vram_budget.md).
 *
 * Le jeu tourne inchangé (caméra GBA active ; culling remplacé par
 * « tout le field visible » via patches.json). Ce module reconstruit par
 * passe ce que le PPU doit afficher :
 *
 *   port_BoardSplit_Fill(band)       pools de tuiles dédupliquées (BG3+BG1)
 *                                    + maps ré-encodées en indices
 *                                    linéaires -> gVram, puis fusion des
 *                                    écritures ombre (lumières) ;
 *   port_BoardSplit_RestageOam(band) gOamBuffer (monde) -> gOamMem compacté
 *                                    avec Y locaux à la bande ;
 *
 * Sources (preuves : docs/a4_vram_budget.md, a4_budget_vram.py) :
 *   - art statique : gBoardBGTileBuffer (lignes 0..31) / ...Alt (32..63),
 *     1 ligne = 1024 o = 32 tuiles ; BG1 : lignes 22..31 (gVram 0xD800) ;
 *   - art de la case (d,c) = ligne_ram[d][c] ; flips du map entry
 *     conservés (flip compensatoire après canonicalisation) ;
 *   - budget mesuré : 25 120 o (bande haute) / 17 376 o (bande basse)
 *     pour 32 768 o de blocs char 2-3 — marge large.
 *
 * PIÈGES :
 *   - originals de map/art lus AVANT écrasement (snapshots) : le jeu ne
 *     réécrit ces zones qu'au chargement du field, ce qui arme le dirty ;
 *   - écrire gVram EN DIRECT (jamais via gba_MemCopy) : l'adaptateur
 *     remettrait le dirty sur nos propres écritures ;
 *   - matrices affines : renumérotées dans des slots libres après
 *     packing (sinon un sprite packé recouvre la matrice) ;
 *   - streaming anneau %22 neutralisé (patch UpdateScrollingBackgroundTiles)
 *     et écritures dynamiques routées vers l'ombre (gba_mem.c).
 */
#include "board_split.h"

#include <string.h>

#include "global.h"
#include "types.h"
#include "main.h" /* gMain, gOamBuffer (512 slots, patch A4) */
#include "gba_mem.h"

/* Comme dans all_board_process0_sprite_init.c : déclaration locale,
 * pas dans un en-tête. */
extern const struct SpriteSetTableEntry gFieldSpriteSets[];

/* Symboles RAM du jeu (EWRAM, [32 * 0x400] octets). */
extern u8 gBoardBGTileBuffer[32 * 0x400];
extern u8 gBoardBGTileBufferAlt[32 * 0x400];

#define BOARD_ROWS 56
#define MAP_U16 2048            /* 32 cols x 64 rows */
#define LINE_BYTES 1024

/* Zones gVram (offsets depuis 0x06000000). */
#define VRAM_BG3_MAP 0x0000u    /* screenbase 0 */
#define VRAM_BG0_MAP 0x2000u    /* screenbase 4 (HUD — hors dirty) */
#define VRAM_BG1_MAP 0x3000u    /* screenbase 6 */
#define VRAM_POOL 0x8000u       /* blocs char 2-3 : pools par passe */
#define VRAM_BG1_SRC 0xD800u    /* tuiles BG1 lignes 22..31 (source) */

/* 1023 = plafond utile : l'entry de map porte l'idx sur 10 bits et 1023
 * slots laissent TOUJOURS au moins 1 bucket libre dans sHt[1024] (100 %
 * de charge = probing infini). Mesuré 785 max + slots ombre. */
#define POOL_MAX_TILES 1023
#define OAM_SLOTS 128

/* Clé-ombre : BG_ADDR_FOR_BOARD_WRAP patché = 0x06020000 + d*1024 + x*32
 * (d = rangée de map = y_Board + 1). Routée ici par gba_mem.c. */
#define SHADOW_KEY_BASE 0x06020000u
#define SHADOW_BYTES (BOARD_ROWS * LINE_BYTES)   /* 56 Ko */

/* --- état -------------------------------------------------------------- */

static int sActive;
static unsigned sPoolsDirty = 3;       /* bit par bande */
static int sOrigValid;                 /* snapshots : 0=capturer, -1=verifier, 1=ok */

static u8 sPage[BOARD_BAND_COUNT][POOL_MAX_TILES * 32];
static u16 sPoolCount[BOARD_BAND_COUNT];
static u16 sHt[BOARD_BAND_COUNT][1024];
static u16 sOrig3[MAP_U16], sOrig1[MAP_U16];
static u16 sMap3[BOARD_BAND_COUNT][MAP_U16];
static u16 sMap1[BOARD_BAND_COUNT][MAP_U16];
static u8 sBg1Src[10 * LINE_BYTES];
static u8 sShadow[SHADOW_BYTES];
static int sCurBand;             /* bande en construction (Reencode) */
static int sLastFillBand = -1;   /* derniere bande remplie (verif gVram) */
static u64 sBg1ArtDirty[5];      /* bits 0..319 : tuiles art BG1 modifiées */
static int ZoneMapsPristine(int zone); /* garde re-capture (déf. plus bas) */

/* Sources BG1 en ROM (liées dans l'ELF, cf. data/board_data/*.inc). */
extern const u8 gRubyBoardBG1Tiles[];
extern const u8 gSapphireBoardBG1Tiles[];

/* Ancres par entree OAM (voir board_split.h) — ecrites par les loops de
 * draw du jeu, lues par buildObjWindow (natif) et RestageOam (PPU). */
int16_t gPortEntryBaseX[512];
int16_t gPortEntryBaseY[512];

void port_ClearEntryAnchors(void) {
    memset(gPortEntryBaseX, 0x7F, sizeof(gPortEntryBaseX));
    memset(gPortEntryBaseY, 0x7F, sizeof(gPortEntryBaseY));
}

/* Diagnostics lus via GDB (perf_probe) : OAM packé par bande, rebuilds. */
volatile unsigned gPortOamBandCount[BOARD_BAND_COUNT];
volatile unsigned gPortSplitRebuilds;
/* Filets (session 2026-10-29) : pool saturé (cellules dégradées en tuile
 * zéro) + tentatives de re-capture depuis nos propres maps encodées
 * (racine du « bruit BG » — refusées par ZoneMapsPristine). */
volatile unsigned gPortSplitPoolOom;
volatile unsigned gPortSplitRecaptures;
volatile unsigned gPortSplitPoolCount[BOARD_BAND_COUNT];

/* --- API de contrôle --------------------------------------------------- */

void port_BoardSplit_Set(int active) {
    if (active && !sActive) {
        sPoolsDirty = 3;
        sOrigValid = -1;               /* verifier gVram au prochain build */
        /* Ombre jamais purgee entre deux boards : des cellules de la board
         * precedente survivaient dans la fusion (= faux 'decalage 8 px' au
         * voisinage de la grotte). Chargement de field = re-ecriture totale
         * des couches dynamiques par le jeu, comme le reload VRAM GBA. */
        memset(sShadow, 0, sizeof(sShadow));
    }
    if (!active) {
        sOrigValid = -1;               /* inactif : re-verifier au re-activation */
    }
    sActive = active;
}

int port_BoardSplit_Active(void) {
    /* La découpe n'a de sens QUE sur un écran de board : l'état de jeu fait
     * foi. Les écrans menu (intro/titre/scores) qui suivent une board ne
     * repassent jamais par SetupDisplayRegistersForField — sans ce gate, le
     * split restait actif, leurs écritures VRAM (tilemap BG2 du high score
     * @0x0000) étaient routées dans le store et l'écran s'affichait en
     * garbage dès son affichage (corruption post-partie). */
    return sActive && (gMain.mainState == STATE_GAME_MAIN
                       || gMain.mainState == STATE_GAME_IDLE);
}

/* Marqueurs : JAMAIS de re-capture ici (bug paye — la re-capture lisait
 * le pool deja encode = "couche qui clignote"). Capture unique a la
 * premiere construction ; les ecritures post-capture du jeu vont dans le
 * store via port_BoardSplit_RouteVram (gba_mem.c). */
void port_BoardSplit_MarkPoolsDirty(void) { sPoolsDirty = 3; }
void port_BoardSplit_MarkArtDirty(void) { sPoolsDirty = 3; }

void port_BoardSplit_NoteShadowWrite(uint32_t key) {
    (void)key;   /* la fusion ombre se rejoue a chaque fill (pas de gate) */
}

int port_BoardSplit_IsShadowKey(uint32_t addr) {
    return addr >= SHADOW_KEY_BASE && addr < SHADOW_KEY_BASE + SHADOW_BYTES;
}

uint8_t* port_BoardSplit_ShadowPtr(uint32_t key) {
    return &sShadow[key - SHADOW_KEY_BASE];
}

/* Route des ecritures/lectures jeu vers le store RAM (post-capture) :
 * zones map BG3 (0x0000..0x1000), map BG1 (0x3000..0x4000), art BG1
 * (0xD800..0x10000). L'anneau BG3 (0x8000..0xD800) n'est jamais lu par
 * BuildBand -> ni route ni dirty. NULL = chemin normal gVram. */
#ifndef GBA_VRAM_START
#define GBA_VRAM_START 0x06000000u   /* miroir local (gba_mem.c ne l'exporte pas) */
#endif
uint8_t* port_BoardSplit_RouteVram(uint32_t addr) {
    if (!port_BoardSplit_Active() || sOrigValid <= 0) return NULL;
    if (addr >= GBA_VRAM_START && addr < GBA_VRAM_START + 0x1000u) {
        return (uint8_t*)sOrig3 + (addr - GBA_VRAM_START);
    }
    if (addr >= GBA_VRAM_START + 0x3000u && addr < GBA_VRAM_START + 0x4000u) {
        return (uint8_t*)sOrig1 + (addr - GBA_VRAM_START - 0x3000u);
    }
    if (addr >= GBA_VRAM_START + 0xD800u && addr < GBA_VRAM_START + 0x10000u) {
        return sBg1Src + (addr - GBA_VRAM_START - 0xD800u);
    }
    return NULL;
}

/* Marquage d'ÉCRITURE (appelé par gba_mem.c côté Dest UNIQUEMENT — une
 * lecture ne doit jamais armer de rebuild : bug 10 FPS payé). Précision
 * par rangée de map -> par bande (le rebuild complet = ~50 ms). */
void port_BoardSplit_MarkWriteAt(uint32_t addr) {
    uint32_t off;
    if (addr < GBA_VRAM_START) { sPoolsDirty = 3; return; }
    off = addr - GBA_VRAM_START;
    if (off < 0x1000u || (off >= 0x3000u && off < 0x4000u)) {
        uint32_t base = (off < 0x1000u) ? off : off - 0x3000u;
        uint32_t row = base >> 6;              /* 64 o par rangée de map */
        sPoolsDirty |= 1u << ((row < (BOARD_SPLIT_Y / 8)) ? 0 : 1);
    } else if (off >= 0xD800u && off < 0x10000u) {
        /* Art BG1 : les anims (slingshot/progress) font un DmaCopy16
         * chaque frame — traitement CIBLÉ (ApplyBg1Art), surtout pas un
         * rebuild complet (mesure : 6490 rebuilds = 10 FPS). Fenêtre de
         * 10 tuiles (≥ 0x200) pour couvrir les copies de 0x20..0xC0. */
        uint32_t t = (off - 0xD800u) >> 5;
        int k;
        for (k = 0; k < 10 && t + (uint32_t)k < 320u; k++) {
            uint32_t u = t + (uint32_t)k;
            sBg1ArtDirty[u >> 6] |= (u64)1 << (u & 63u);
        }
    }
}

/* --- canonicalisation des tuiles (groupe {t, h, v, hv}) ---------------- */

/* Flips GBA RÉELS : le renderer applique le miroir pixel (pix0 = nibble
 * BAS de l'octet 0). BUG PAYÉ (2026-10-29) : les versions « nibble seul »
 * (flipH) et « renverse les 16 premiers octets » (flipV) formaient un
 * groupe de canonisation auto-cohérent MAIS qui n'était pas le groupe
 * GBA → pool + entries cohérents entre eux, faux à l'affichage
 * (55 % des cellules = « bruit BG massif » sur PPU et natif). */
static void flipH(u8* t) {
    for (int r = 0; r < 8; r++) {
        u8* p = t + r * 4;
        u8 a = p[0], b = p[1], c = p[2], d = p[3];
        p[0] = (u8)((d << 4) | (d >> 4));
        p[1] = (u8)((c << 4) | (c >> 4));
        p[2] = (u8)((b << 4) | (b >> 4));
        p[3] = (u8)((a << 4) | (a >> 4));
    }
}

static void flipV(u8* t) {
    for (int r = 0; r < 4; r++) {
        u8* p = t + r * 4, * q = t + (7 - r) * 4;
        u8 tmp;
        for (int k = 0; k < 4; k++) {
            tmp = p[k]; p[k] = q[k]; q[k] = tmp;
        }
    }
}

static void canonOf(const u8* t, u8* out) {
    u8 v[3][32];
    int best = 0;
    memcpy(out, t, 32);
    memcpy(v[0], t, 32); flipH(v[0]);
    memcpy(v[1], t, 32); flipV(v[1]);
    memcpy(v[2], t, 32); flipH(v[2]); flipV(v[2]);
    if (memcmp(v[0], out, 32) < 0) { memcpy(out, v[0], 32); best = 1; }
    if (memcmp(v[1], out, 32) < 0) { memcpy(out, v[1], 32); best = 2; }
    if (memcmp(v[2], out, 32) < 0) { memcpy(out, v[2], 32); best = 3; }
    (void)best;
}

/* Flips (h,v) tels que apply_f(rep) == t. */
static void flipsToGet(const u8* rep, const u8* t, int* h, int* v) {
    u8 w[32];
    *h = 0; *v = 0;
    memcpy(w, rep, 32); if (memcmp(w, t, 32) == 0) return;
    *h = 1; *v = 0; memcpy(w, rep, 32); flipH(w); if (memcmp(w, t, 32) == 0) return;
    *h = 0; *v = 1; memcpy(w, rep, 32); flipV(w); if (memcmp(w, t, 32) == 0) return;
    *h = 1; *v = 1; memcpy(w, rep, 32); flipH(w); flipV(w);
}

/* --- pool (hachage ouverture linéaire) --------------------------------- */

/* 0xFFFF = OOM. JAMAIS 0 : le slot 0 est la tuile transparente réservée
 * (BuildBand) — y retomber affichait la tuile 0 en boucle (« tuiles 8×8
 * parasites en régions »). La saturation est testée AVANT le probing :
 * sinon, à 100 % de charge, la boucle ne trouve plus jamais bucket vide. */
static u16 PoolFindOrAdd(int band, const u8* tile) {
    u16 h = 0;
    for (int i = 0; i < 32; i++) h = (u16)(h * 3 + tile[i]);
    h &= 1023;
    if (sPoolCount[band] >= POOL_MAX_TILES) {
        for (;;) {
            u16 e = sHt[band][h];
            if (e == 0) return 0xFFFF;
            if (memcmp(&sPage[band][(e - 1) * 32], tile, 32) == 0) return (u16)(e - 1);
            h = (u16)((h + 1) & 1023);
        }
    }
    for (;;) {
        u16 e = sHt[band][h];
        if (e == 0) break;
        if (memcmp(&sPage[band][(e - 1) * 32], tile, 32) == 0) return (u16)(e - 1);
        h = (u16)((h + 1) & 1023);
    }
    {
        u16 slot = sPoolCount[band];
        memcpy(&sPage[band][slot * 32], tile, 32);
        sPoolCount[band] = (u16)(slot + 1);
        sHt[band][h] = (u16)(slot + 1);
        return slot;
    }
}

/* Ré-encode un entry (idx+flips+pal) : art source déjà pixel-final. */
static u16 Reencode(u16 entry, const u8* art, u8* work) {
    u8 rep[32];
    int h, v;
    memcpy(work, art, 32);
    if (entry & (1u << 10)) flipH(work);
    if (entry & (1u << 11)) flipV(work);
    canonOf(work, rep);
    {
        u16 slot = PoolFindOrAdd(sCurBand, rep);
        if (slot == 0xFFFF) {
            gPortSplitPoolOom++;
            slot = 0;           /* cellule -> tuile zéro : invisible, jamais du garbage */
        }
        flipsToGet(rep, work, &h, &v);
        return (u16)((entry & 0xF000u) | slot | ((u16)h << 10) | ((u16)v << 11));
    }
}

/* --- construction par bande -------------------------------------------- */

/* gVram est un HYBRIDE : lignes 0..28 du BG3/BG1 = dernière écriture de
 * la bande 0, lignes 29..63 = bande 1 (chacune recopie sa plage). Une
 * compare full-map donnait un faux mismatch -> re-capture du pool ->
 * terrain en tuiles mélangées (bug payé). */
static int StoreMatchesGvram(void) {
    const size_t sp = (size_t)(BOARD_SPLIT_Y / 8) * 64u;   /* 29 lignées */
    const size_t total = (size_t)MAP_U16 * 2u;
    if (memcmp(&gVram[VRAM_BG3_MAP], sMap3[0], sp) != 0) return 0;
    if (memcmp(&gVram[VRAM_BG3_MAP] + sp, ((const u8*)sMap3[1]) + sp,
               total - sp) != 0) return 0;
    if (memcmp(&gVram[VRAM_BG1_MAP], sMap1[0], sp) != 0) return 0;
    if (memcmp(&gVram[VRAM_BG1_MAP] + sp, ((const u8*)sMap1[1]) + sp,
               total - sp) != 0) return 0;
    return 1;
}

/* Re-encode CIBLÉ des cellules BG1 qui pointent les tuiles d'art
 * modifiées (anim écrites en direct dans sBg1Src par la route) : quelques
 * cellules, pas les 1792 d'un rebuild.
 * INVERSION (perf 2026-10-29) : la boucle d'origine était
 * O(tuiles sales × cellules) par fill — depuis l'ouverture des gates
 * indicateurs (~150 DMA d'art/frame au lieu de ~7) cela coûtait
 * ~25 ms/frame (FPS 30 → 20). O(cellules) équivalent : chaque cellule a
 * au plus un t (idx-704), le résultat est identique. */
static void ApplyBg1Art(int band) {
    const u16 lo = (band == BOARD_BAND_TOP) ? 0 : (BOARD_SPLIT_Y / 8);
    const u16 hi = (band == BOARD_BAND_TOP) ? (BOARD_SPLIT_Y / 8) : BOARD_ROWS;
    u8 work[32];
    u16 d, c;
    sCurBand = band;
    for (d = lo; d < hi; d++) {
        for (c = 0; c < 32; c++) {
            u16 entry = sOrig1[d * 32 + c];
            u16 idx = entry & 0x3FF;
            u16 t;
            if (idx < 704) continue;
            t = (u16)(idx - 704);
            if (t >= 320) continue;
            if (!(sBg1ArtDirty[t >> 6] & ((u64)1 << (t & 63)))) continue;
            sMap1[band][d * 32 + c] =
                Reencode(entry, &sBg1Src[t * 32], work);
        }
    }
}

static void BuildBand(int band) {
    const u16 lo = (band == BOARD_BAND_TOP) ? 0 : (BOARD_SPLIT_Y / 8);
    const u16 hi = (band == BOARD_BAND_TOP) ? (BOARD_SPLIT_Y / 8) : BOARD_ROWS;
    u8 work[32];
    u16 d, c;

    if (sOrigValid < 0) {
        /* Inactif depuis le dernier fill : gVram peut porter une nouvelle
         * charge de terrain — OU le store est resté frais grâce à la route
         * (les écritures vont au store, gVram ne bouge pas). Comparaison
         * par PLAGES (cf. StoreMatchesGvram). */
        if (sLastFillBand >= 0 && StoreMatchesGvram()) {
            sOrigValid = 1;
        } else {
            sOrigValid = 0;
        }
    }
    if (!sOrigValid) {
        /* Re-capture PAR ZONE, protégée par l'invariant : l'ancien code
         * recapturait les 2 zones en bloc dès qu'UNE DIFFÉRAIT — l'autre
         * reprenait gVram = nos maps encodées → sOrig poisonné → bruit
         * BG en régions. Si une zone n'est pas pristine, on garde le
         * store (il porte les vraies écritures jeu routées ici). */
        if (ZoneMapsPristine(0)) {
            memcpy(sOrig3, &gVram[VRAM_BG3_MAP], MAP_U16 * 2);
        } else {
            gPortSplitRecaptures++;
        }
        if (ZoneMapsPristine(1)) {
            memcpy(sOrig1, &gVram[VRAM_BG1_MAP], MAP_U16 * 2);
        } else {
            gPortSplitRecaptures++;
        }
        sOrigValid = 1;
    }
    {   /* BG1 : capture depuis LE ROM, jamais gVram — des le premier fill,
         * le pool couvre 0xD800 (re-capture gVram = rails/rails du haut
         * corrompus = "bout de cadre glitché"). */
        static int sBg1Field = -1;
        int f = gMain.selectedField;
        if (f != sBg1Field) {
            const u8* src = NULL;
            if (f == FIELD_RUBY)
                src = (const u8*)gRubyBoardBG1Tiles + 704 * 32;
            else if (f == FIELD_SAPPHIRE)
                src = (const u8*)gSapphireBoardBG1Tiles + 704 * 32;
            if (src != NULL) {
                memcpy(sBg1Src, src, sizeof(sBg1Src));
                sBg1Field = f;
            }
        }
    }

    sPoolCount[band] = 0;
    memset(sHt[band], 0, sizeof(sHt[band]));
    memset(sPage[band], 0, sizeof(sPage[band]));
    /* Slot 0 réservé = tuile zéro (transparente) : filet OOM, hash d'une
     * tuile nulle = 0 → sHt[0] = slot+1 = 1. */
    sPoolCount[band] = 1;
    sHt[band][0] = 1;

    sCurBand = band;

    /* BG3 (plateau) : art = ligne_ram[d][c], flips = entry. */
    for (d = lo; d < hi; d++) {
        const u8* line = (d < 32) ? &gBoardBGTileBuffer[d * LINE_BYTES]
                                  : &gBoardBGTileBufferAlt[(d - 32) * LINE_BYTES];
        for (c = 0; c < 32; c++) {
            u16 entry = sOrig3[d * 32 + c];
            sMap3[band][d * 32 + c] = Reencode(entry, &line[c * 32], work);
        }
    }
    /* Rangées hors bande : conserver l'original (jamais lues). */
    for (d = 0; d < BOARD_ROWS; d++) {
        if (d >= lo && d < hi) continue;
        sMap3[band][d * 32 + 0] = sOrig3[d * 32 + 0];
        for (c = 1; c < 32; c++) {
            sMap3[band][d * 32 + c] = sOrig3[d * 32 + c];
        }
    }

    /* BG1 (barrières/rails) : art = snapshot lignes 22..31, par idx. */
    for (d = lo; d < hi; d++) {
        for (c = 0; c < 32; c++) {
            u16 entry = sOrig1[d * 32 + c];
            u16 idx = entry & 0x3FF;
            if (idx < 704) {                 /* case vide : conserver */
                sMap1[band][d * 32 + c] = entry;
                continue;
            }
            sMap1[band][d * 32 + c] =
                Reencode(entry, &sBg1Src[(idx - 704) * 32], work);
        }
    }
    for (d = 0; d < BOARD_ROWS; d++) {
        if (d >= lo && d < hi) continue;
        for (c = 0; c < 32; c++) sMap1[band][d * 32 + c] = sOrig1[d * 32 + c];
    }
}

/* --- remplissage gVram par passe --------------------------------------- */

/* gVram porte-t-il les tilemaps DU JEU (et pas nos maps encodées) ?
 * Invariants mesurés sur ruby ET sapphire (data/board_data + binaires
 * graphics/stage/<field>/{bg3,bg1}_tilemap.bin) :
 *   BG3 : idx == ((d+10)%22)*32 + c sur les 56 rangées board, 0 au-delà ;
 *   BG1 : idx >= 704 partout (704 = tuile zéro transparente).
 * Une entry « slot de pool » (= notre propre écriture) ferait échouer
 * l'invariant : re-capturer depuis là = sOrig = pool encodé → art
 * désindexé en régions = le « bruit BG ». Refusée : on garde le store. */
static int ZoneMapsPristine(int zone) {
    const u16* map = (const u16*)&gVram[zone ? VRAM_BG1_MAP : VRAM_BG3_MAP];
    int d, c;
    for (d = 0; d < 64; d++) {
        for (c = 0; c < 32; c++) {
            u16 idx = map[d * 32 + c] & 0x3FFu;
            if (zone) {
                if (idx < 704) return 0;
            } else {
                u16 expect = (d < BOARD_ROWS) ? (u16)(((d + 10) % 22) * 32 + c) : 0;
                if (idx != expect) return 0;
            }
        }
    }
    return 1;
}

void port_BoardSplit_Fill(int band) {
    const u16 lo = (band == BOARD_BAND_TOP) ? 0 : (BOARD_SPLIT_Y / 8);
    const u16 hi = (band == BOARD_BAND_TOP) ? (BOARD_SPLIT_Y / 8) : BOARD_ROWS;
    const size_t mapOff = (size_t)lo * 64u;
    const size_t mapEnd = (band == BOARD_BAND_TOP)
        ? (size_t)hi * 64u : (size_t)MAP_U16 * 2u;
    int row;

    /* Anims BG1 (slingshot/progress) écrites chaque frame -> ciblé. */
    ApplyBg1Art(band);

    if (sPoolsDirty & (1u << band)) {
        BuildBand(band);
        sPoolsDirty &= ~(1u << band);
        gPortSplitRebuilds++;
    }

    /* Pool + plage de map TOUJOURS recopiés : le pool VRAM est partagé
     * entre bandes (layouts différents) ; la copie map se limite aux
     * lignes de cette bande (une map full écrasait l'autre bande). */
    memcpy(&gVram[VRAM_POOL], sPage[band], (size_t)sPoolCount[band] * 32);
    memcpy(&gVram[VRAM_BG3_MAP] + mapOff, ((const u8*)sMap3[band]) + mapOff,
           mapEnd - mapOff);
    memcpy(&gVram[VRAM_BG1_MAP] + mapOff, ((const u8*)sMap1[band]) + mapOff,
           mapEnd - mapOff);
    sLastFillBand = band;

    /* Fusion des écritures ombre (lumières/pieges) : cellule -> slot pool,
     * sur TOUTES les cellules non vides a chaque fill — elle doit rejouer
     * apres chaque rebuild (le memcpy ci-dessus ecrase les cellules deja
     * fusionnées), donc aucun gate par bits ici. */
    for (row = lo; row < hi; row++) {
        u16 c;
        for (c = 0; c < 32; c++) {
            const u8* cell = &sShadow[row * LINE_BYTES + c * 32];
            int nz = 0;
            int i;
            for (i = 0; i < 32; i++) { if (cell[i]) { nz = 1; break; } }
            if (!nz) continue;
            {
                u16 slot = PoolFindOrAdd(band, cell);
                u16* mapE = &((u16*)&gVram[VRAM_BG3_MAP])[row * 32 + c];
                if (slot == 0xFFFF) {
                    /* Saturation : laisser la cellule terrain (jamais
                     * réécrire le slot 0 = filet des OOM). */
                    gPortSplitPoolOom++;
                    continue;
                }
                memcpy(&gVram[VRAM_POOL + slot * 32], cell, 32);
                *mapE = (u16)((*mapE & 0xF000u) | slot);
                /* Miroir dans sMap3 : la verif d'inactivité compare gVram
                 * aux dernieres ecritures — sans ceci, une fusion ombre =
                 * faux mismatch = re-capture du pool. */
                sMap3[band][row * 32 + c] = *mapE;
            }
        }
    }
    gPortSplitPoolCount[band] = sPoolCount[band];

    /* Les 2 bandes ont appliqué les bits (fill = bande 0 puis 1). */
    if (band != BOARD_BAND_TOP) {
        int b;
        for (b = 0; b < 5; b++) sBg1ArtDirty[b] = 0;
    }
}

/* --- OAM monde -> OAM local par bande ----------------------------------
 *
 * gOamBuffer contient les entrées chargées par LoadSpriteSets (jusqu'à
 * ~364 avec le culling supprimé) en Y monde (baseY = monde ; caméra
 * neutre = 0 sur les champs, patchs A4). Chaque passe repack ses
 * entrées dans gOamMem (128 slots) avec
 * y_local = yOffset + baseY − origine_bande. Les entrées hors
 * bande sont simplement absentes (pré-remplissage mode 2 = désactivé).
 *
 * Matrices affines : le champ matrix (attr1 bits 9..13) indexe 32 o dans
 * le pool d'entrée — les matrices sont recopiées dans la zone RÉSERVÉE
 * entrées 96..127 (8 matrices) et le champ est renuméroté.
 */

/* --- Drain : la bille quitte la table (modèle jvppbport DrainFall) -----
 *
 * Le jeu gare la bille au drain (ballDrainY = 448) pendant ~80 frames
 * avant la fin de partie. Sur GBA, la caméra masquait la zone ; ici la
 * bille resterait figée sur le bord bas de l'écran. Comme jvppbport
 * (staticview.c DrainFall) : chute accélérée ajoutée au Y d'affichage —
 * la bille sort par le bas de la bande (clip) pendant le délai.
 * Remise à zéro dès que la bille remonte ou en ball saver.
 * Avance 1×/frame de jeu : appelable des 2 renderers, N fois par frame. */
int port_BoardSplit_DrainFall(void) {
    static int fall, speed;   /* 1/16 px */
    static uint32_t sFrame = 0xFFFFFFFFu;
    int y = gCurrentPinballGame->ballStates[0].positionQ0.y;

    if (sFrame != gMain.systemFrameCount) {
        sFrame = gMain.systemFrameCount;
        if (y < gBoardConfig.fieldLayout.ballDrainY
            || (gMain.modeChangeFlags & MODE_CHANGE_BALL_SAVER)) {
            fall = 0;
            speed = 48;        /* DRAIN_START_SPEED : 1/16 px/frame */
        } else if (fall < BOARD_HEIGHT * 16) {
            fall += speed;
            speed += 4;        /* DRAIN_GRAVITY : 1/16 px/frame² */
        }
    }
    return fall / 16;
}

/* Valeur congruent à `value` (mod `period`) la plus proche de `near`
 * (jvppbport staticview.c Nearest) — la reconstruction signée naïve
 * casse sur les offsets de pièces hors de leur page u8 (grotte à
 * offsets négatifs, bases non alignées). */
static int NearestMod(int value, int near, int period) {
    int diff = (value - near) % period;

    if (diff < -period / 2)
        diff += period;
    else if (diff >= period / 2)
        diff -= period;
    return near + diff;
}

void port_BoardSplit_RestageOam(int band) {
    const int origin = BOARD_BAND_ORIGIN_Y(band);
    const int drainFall = port_BoardSplit_DrainFall();
    const int height = (band == BOARD_BAND_TOP) ? BOARD_BAND_TOP_HEIGHT
                                                : BOARD_BAND_BOTTOM_HEIGHT;
    /* Blocs matrice réservés 24..31 = entrées 96..127 (lit aussi le GPU).
     * shortcut: un sprite traversant la couture Y=232 (straddle Pinball-NS)
     * n'est staggé que dans une bande -> coupé net ; à traiter si le
     * ball-save le montre. */
    const int matBase = 24;   /* bloc matrice 24..31 = entrées 96..127 */
    const int matMax = 8;     /* blocs disponibles 24..31 */
    u8 covered[512];
    u8 matSeen[32];
    struct { u16 id; s16 wy; } keep[OAM_SLOTS];
    int kept = 0, matCount = 0, i, j, m, pass;

    /* Pré-remplir : les 128 slots partent désactivés (attr0 mode 2). */
    for (i = 0; i < OAM_SLOTS * 4; i++) gOamMem[i] = 0;
    for (i = 0; i < OAM_SLOTS; i++) gOamMem[i * 4] = 0x0200;
    memset(covered, 0, sizeof(covered));
    memset(matSeen, 0, sizeof(matSeen));

    /* Phase 1 : collecte des sprites de la bande + matrices distinctes.
     * yOffset est stocké 0..255 par LoadSpriteSets (octet GBA brut) mais
     * le template peut être négatif (ancrage central) : sans sign-extension
     * ces sprites décollent de +256 px en monde absolu (hors bande = invisibles). */
    /* Deux passes : d'abord les groupes à baseY≠0 (entités board ancrées
     * en monde absolu — bumpers, bille, flippers…), puis baseY=0 (statics
     * haut d'écran). Avec la caméra neutralisée, cameraYViewport est figé :
     * toutes les portes d'UpdateFrameProcess0 restent ouvertes → 364
     * groupes actifs, ~239 candidats en bande 0 > 128 slots — les bumpers
     * (i=62/84) étaient éjectés en fin d'index derrière les statiques. */
    for (pass = 0; pass < 2; pass++) {
    for (i = 0; i < (int)gFieldSpriteSets[gMain.selectedField].numSpriteSets; i++) {
        struct SpriteGroup* grp = &gMain.spriteGroups[i];
        int count = gFieldSpriteSets[gMain.selectedField].spriteSets[i]->count;
        if (!grp->active) continue;
        if ((grp->baseY != 0) != (pass == 0)) continue;
        if (count > MAX_SPRITES_IN_GROUP) count = MAX_SPRITES_IN_GROUP;
        for (j = 0; j < count; j++) {
            u16 id = grp->oam[j].oamId;
            int wy;
            const u16* src;
            if (id >= 512) continue;
            covered[id] = 1;
            {   /* ancre par entree : piece à base propre (bumpers) → la
                 * valeur OAM écrite + la base de la pièce ; sinon template. */
                int anch = gPortEntryBaseY[id];
                wy = (anch != PORT_ANCHOR_NONE)
                   ? NearestMod((int)(gOamBuffer[id].y & 0xFF), anch, 256)
                   : NearestMod((int)(s16)(s8)(grp->oam[j].yOffset & 0xFF), grp->baseY, 256);
            }
            if (grp == gMain.fieldSpriteGroups[FIELD_SG_BALL])
                wy += drainFall;   /* chute hors table (jvppbport) */
            if (wy < origin || wy >= origin + height) continue;
            if (kept >= OAM_SLOTS) break;
            src = (const u16*)&gOamBuffer[id];
            /* Sprite « garé » (convention GBA : x≥256 → wrap négatif,
             * hors écran) : ne pas consommer de slot — le cap 96
             * saturait avant les groupes tardifs (bumpers i≈62/84). */
            {
                static const u8 sObjW[3][4] = {
                    {8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32} };
                int shape = src[0] >> 14;
                int ox = src[1] & 0x1FF;
                if (shape == 3) continue;
                if (ox >= 256) ox -= 512;
                if (ox + sObjW[shape][(src[1] >> 14) & 3] <= 0 || ox >= 240)
                    continue;
            }
            if (((src[0] >> 8) & 3) == 1) matSeen[(src[1] >> 9) & 0x1F] = 1;
            keep[kept].id = id;
            keep[kept].wy = (s16)wy;
            kept++;
        }
    }
    } /* pass */
    for (m = 0; m < 32; m++)
        if (matSeen[m] && matCount < matMax) matCount++;
    /* Cap dynamique : on ne réserve que les blocs matrices réellement
     * utilisés (les 96 fixes éjectaient la fin des listes — bumpers,
     * bille — en saturant la bande 0). */
    {
        const int spriteCap = OAM_SLOTS - matCount * 4;
        int slot = 0;
        int affineCount = 0;
        struct { u16 slot; u16 m; } affines[OAM_SLOTS];
        u16 matNew[32];
        memset(matNew, 0xFF, sizeof(matNew));

        /* Phase 2 : copie dans les slots + renumérotation des matrices. */
        for (i = 0; i < kept && slot < spriteCap; i++) {
            u16 id = keep[i].id;
            const u16* src = (const u16*)&gOamBuffer[id];
            memcpy(&gOamMem[slot * 4], src, 8);
            gOamMem[slot * 4] =
                (u16)((gOamMem[slot * 4] & 0xFF00) | (u16)(keep[i].wy - origin));
            if (((src[0] >> 8) & 3) == 1) {
                affines[affineCount].slot = (u16)slot;
                affines[affineCount].m = (u16)((src[1] >> 9) & 0x1F);
                affineCount++;
            }
            slot++;
        }
        /* Matrices : zone réservée = blocs 24..31 (entrées 96..127).
         * nm doit rester ≤ 31, sinon nm<<9 déborde dans les bits taille
         * (14-15) d'attr1 (bug payé : sprites affines en 64x64 bruités). */
        {
            int matAlloc = 0;
            for (i = 0; i < affineCount; i++) {
                u16 mm = affines[i].m;
                u16 nm = matNew[mm];
                if (nm == 0xFFFF) {
                    if (matAlloc >= matMax) {
                        gOamMem[affines[i].slot * 4] |= 0x0200;
                        continue;
                    }
                    nm = (u16)(matBase + matAlloc);
                    memcpy(&gOamMem[nm * 16], &((const u8*)gOamBuffer)[mm * 32], 32);
                    matNew[mm] = nm;
                    matAlloc++;
                }
                {
                    u16* a1 = &gOamMem[affines[i].slot * 4 + 1];
                    *a1 = (u16)((*a1 & ~0x3E00u) | (nm << 9));
                }
            }
            if (matAlloc > matCount) matCount = matAlloc;
        }

        /* Diag : entrées consommées (sprites + 4 par matrice) sur 128. */
        gPortOamBandCount[band] = (unsigned)(slot + matCount * 4);
    }
}
