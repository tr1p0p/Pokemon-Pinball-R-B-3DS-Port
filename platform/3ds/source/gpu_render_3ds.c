/*
 * gpu_render_3ds.c — moteur de rendu NATIF Pica200 (Axe R).
 *
 * Remplace la rasterisation CPU (VirtuaPPU) par un compositeur GPU direct,
 * modèle emerald-3ds (Refs/emerald-3ds/3ds_port/src/3ds_video.c) :
 *   - atlas 1024x1024 RGBA5551 (linear heap), 16384 slots 8x8, ordre Morton,
 *     écrasé à C3D_FrameEnd (pas de flush par tuile) ;
 *   - tuiles décodées 4/8 bpp + palette à la demande ; invalidation par
 *     memcmp des octets + version de banque de palette (gVram/gPltt sont la
 *     source de vérité — les hooks gba_mem les tiennent à jour) ;
 *   - BG : un quad texturé par tuile depuis l'atlas (flips = échelle
 *     négative ; la quad s'étend de |scale|·8 depuis pos — citro2d
 *     utilise fabs, l'UV swappé fait le flip) ;
 *   - OBJ : cellules 8x8, affine = M⁻¹ (GBA échantillonne src = c + M·(dst−c)),
 *     diagonal exact en quads axis-aligned, rotation via angle C2D
 *     (approximation sans cisaillage) ; wrap Y signé (y >= hauteur → −256) ;
 *   - ordre GBA : priorité 3→0, par priorité BG3..BG0 puis OBJ.
 *
 * Entrées : gIoMem (registres), gVram (tuiles + tilemaps), gOamMem, gPltt —
 * exactement les sources du VirtuaPPU. Le split (board_split) prépare
 * gVram/gOamMem par bande entre deux DrawScene ; les slots d'atlas sont
 * namespacés par "page" pour éviter le re-décodage entre les deux bandes.
 *
 * Limites connues (fallback VirtuaPPU conservé) : pas de fenêtres WIN0/1,
 * pas d'OBJ window, pas de mosaic, pas de blend ciblé BLDCNT (les fades
 * BLDY et le shop à registres mid-frame restent sur le PPU).
 */

#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <string.h>

#include "gpu_render_3ds.h"
#include "port/gba_mem.h"
#include "global.h"
#include "types.h"
#include "main.h" /* gMain, gOamBuffer, spriteGroups (monde absolu, Axe S) */

extern const struct SpriteSetTableEntry gFieldSpriteSets[];

#define ATLAS_SIZE 1024
#define CACHE_COUNT 16384
#define HASH_COUNT 32768
#define PAL_IDS 34 /* 0-15 BG, 16-31 OBJ, 32 BG256, 33 OBJ256 */

typedef struct {
    uint32_t key;
    uint8_t bytes[64];
    uint32_t palVersion;
    uint8_t valid, visible;
} Tile;

static C3D_Tex sAtlas;
static Tile sTiles[CACHE_COUNT];
static uint16_t sHash[HASH_COUNT];
static uint32_t sUsed;
static uint8_t sMorton[64];
static uint16_t sPal[512];      /* miroir gPltt */
static uint16_t sTexPal[512];   /* RGBA5551 */
static uint32_t sPalVersion[PAL_IDS];
static int sOverflowWarned;

/* Probes GDB : le stdout invoyé d'Azahar n'atteint pas le log hôte. */
volatile uint32_t gPortGpuStats;    /* cellules << 16 | visibles (scène dernière) */
volatile uint32_t gPortGpuDispcnt;  /* DISPCNT lu par la dernière scène */
volatile uint32_t gPortGpuDrops;    /* draws rejetés buffer quads citro2d */
static uint32_t sStatCells, sStatVis;

static uint16_t rd16(const void* base, uint32_t off) {
    return *(const uint16_t*)((const uint8_t*)base + off);
}

/* BGR555 GBA -> RGBA5551 PICA (formule emerald-3ds, sans perte). */
static uint16_t toRGBA5551(uint16_t c) {
    return (uint16_t)(((c & 31) << 11) | ((c & 0x3e0) << 1) | ((c >> 9) & 0x3e) | 1);
}

static uint32_t paletteBase(unsigned palId) {
    if (palId < 16) return palId * 16;
    if (palId < 32) return 256 + (palId - 16) * 16;
    return palId == 32 ? 0 : 256;
}

static void updatePalette(void) {
    unsigned bank;
    int bgChanged = 0, objChanged = 0;
    for (bank = 0; bank < 32; bank++) {
        /* gBgPltt/gObjPltt = les 2 moitiés contiguës du bloc palette. */
        const uint16_t* src = (bank < 16 ? gBgPltt : gObjPltt) + (bank & 15) * 16;
        if (memcmp(sPal + bank * 16, src, 32) == 0) continue;
        unsigned i;
        for (i = 0; i < 16; i++) {
            uint16_t p = src[i];
            sPal[bank * 16 + i] = p;
            sTexPal[bank * 16 + i] = toRGBA5551(p);
        }
        sPalVersion[bank]++;
        if (bank < 16) bgChanged = 1; else objChanged = 1;
    }
    if (bgChanged) sPalVersion[32]++;
    if (objChanged) sPalVersion[33]++;
}

/*
 * Résout une tuile vers son slot d'atlas, décode si octets ou palette
 * ont changé. -1 = tuile entièrement transparente (rien à dessiner).
 */
static int getTileSlot(uint32_t addr, unsigned palId, int c256, int page) {
    unsigned bytes = c256 ? 64 : 32;
    sStatCells++;    uint32_t key = ((addr >> 5) * 2u + (unsigned)page) * PAL_IDS + palId + 1u;
    unsigned hash = (unsigned)(key * 2654435761u) & (HASH_COUNT - 1);

    while (sHash[hash] && sTiles[sHash[hash] - 1].key != key)
        hash = (hash + 1) & (HASH_COUNT - 1);
    if (!sHash[hash]) {
        if (sUsed == CACHE_COUNT) {
            /* Pas de reset en cours de frame : les quads déjà soumis
             * échantillonnent encore ces slots. Le budget (16384) couvre
             * largement Pinball (~2000 tuiles distinctes). */
            if (!sOverflowWarned) {
                sOverflowWarned = 1;
                printf("GPU_RENDER: atlas plein\n");
                fflush(stdout);
            }
            return -1;
        }
        sHash[hash] = (uint16_t)(++sUsed);
        memset(&sTiles[sUsed - 1], 0, sizeof(Tile));
        sTiles[sUsed - 1].key = key;
    }
    Tile* tile = &sTiles[sHash[hash] - 1];
    if (!tile->valid || memcmp(tile->bytes, gVram + addr, bytes) != 0
        || tile->palVersion != sPalVersion[palId]) {
        uint16_t* dest = (uint16_t*)sAtlas.data + (unsigned)(sHash[hash] - 1) * 64;
        uint32_t base = paletteBase(palId);
        unsigned pixel;
        memcpy(tile->bytes, gVram + addr, bytes);
        tile->visible = 0;
        for (pixel = 0; pixel < 64; pixel++) {
            unsigned idx = c256 ? tile->bytes[pixel]
                : (unsigned)((tile->bytes[pixel / 2] >> ((pixel & 1) * 4)) & 15);
            dest[sMorton[pixel]] = idx ? sTexPal[base + idx] : 0;
            if (idx) tile->visible = 1;
        }
        tile->valid = 1;
        tile->palVersion = sPalVersion[palId];
    }
    if (!tile->visible) return -1;
    sStatVis++;
    return (int)(sHash[hash] - 1);
}

/* Subtex construite dans la frame de l'appelant : le pointeur doit rester
 * vivant pendant C2D_DrawImageAt (emerald : sub locale au call site — un
 * pointeur vers la frame de slotImage serait écrasé = UV nulles). */
static C2D_Image slotImage(int slot, Tex3DS_SubTexture* sub) {
    unsigned tx = ((unsigned)slot & 127) * 8, ty = ((unsigned)slot >> 7) * 8;
    *sub = (Tex3DS_SubTexture){8, 8, tx / (float)ATLAS_SIZE,
        1.0f - ty / (float)ATLAS_SIZE, (tx + 8) / (float)ATLAS_SIZE,
        1.0f - (ty + 8) / (float)ATLAS_SIZE};
    C2D_Image img = {&sAtlas, sub};
    return img;
}

/*
 * Tuile 8x8 en coordonnées GBA -> cible (échelle sx,sy). Flips = échelle
 * négative (citro2d étend la quad de |scale|·8 depuis pos : C2Di_CalcQuad
 * utilise fabs — l'UV swappé fait le flip, pas la position).
 */
static int sGeomDrops;

/* Un draw rejeté = buffer de quads citro2d plein (partagé par les deux
 * écrans, remis à zéro à chaque FrameEnd) : signalé une fois. */
static void trackDraw(int ok) {
    if (!ok && !sGeomDrops) {
        printf("GPU_RENDER: budget quads C2D épuisé\n");
        fflush(stdout);
    }
    if (!ok) sGeomDrops++;
}

static void drawTile(int slot, float gx, float gy, int flipX, int flipY,
                     float sx, float sy) {
    Tex3DS_SubTexture sub;
    C2D_Image img = slotImage(slot, &sub);
    trackDraw(C2D_DrawImageAt(img, gx * sx, gy * sy, 0.5f, NULL,
                              flipX ? -sx : sx, flipY ? -sy : sy));
}

static uint32_t textMapOffset(unsigned x, unsigned y, unsigned size) {
    unsigned width = (size & 1) ? 64 : 32;
    unsigned height = (size & 2) ? 64 : 32;
    x &= width - 1;
    y &= height - 1;
    return (((y / 32) * (width / 32) + x / 32) * 1024
            + (y & 31) * 32 + (x & 31)) * 2;
}

static void drawBg(int bg, int height, float sx, float sy, int page) {
    uint16_t control = rd16(gIoMem, 0x08 + (unsigned)bg * 2);
    unsigned size = control >> 14;
    unsigned map = ((control >> 8) & 31) * 0x800;
    unsigned chars = ((control >> 2) & 3) * 0x4000;
    int c256 = (control & 128) != 0;
    int scrollX = rd16(gIoMem, 0x10 + (unsigned)bg * 4) & 511;
    int scrollY = rd16(gIoMem, 0x12 + (unsigned)bg * 4) & 511;
    int y, x;

    for (y = -1; y * 8 <= height; ++y) {
        int py = y * 8 - (scrollY & 7);
        unsigned row, rowBase;
        if (py + 8 <= 0 || py >= height) continue;
        row = (unsigned)(y + scrollY / 8);
        rowBase = map + textMapOffset(0, row, size);
        for (x = -1; x * 8 <= 240; ++x) {
            int px = x * 8 - (scrollX & 7);
            unsigned column, addr, index;
            uint16_t entry;
            int slot;
            if (px + 8 <= 0 || px >= 240) continue;
            column = (unsigned)(x + scrollX / 8) & ((size & 1) ? 63u : 31u);
            entry = rd16(gVram, rowBase + (column & 31) * 2 + (column >> 5) * 2048);
            index = entry & 1023;
            addr = chars + index * (c256 ? 64u : 32u);
            if (addr + (c256 ? 64u : 32u) > 0x10000) continue;
            slot = getTileSlot(addr, c256 ? 32u : (entry >> 12), c256, page);
            if (slot < 0) continue;
            drawTile(slot, (float)px, (float)py, (entry & 1024) != 0,
                     (entry & 2048) != 0, sx, sy);
        }
    }
}

static const uint8_t sObjSize[3][4][2] = {
    {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
    {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
    {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
};

/* Dessin d'une entrée OAM unique. matBase = source des matrices affines
 * (gOamBuffer pour le monde absolu, gOamMem pour le legacy). oy est
 * fourni par le caller : local à la bande/cible, Y monde déjà résolu. */
static void drawOneObj(uint16_t a0, uint16_t a1, uint16_t a2, int oy,
                       const uint16_t *matBase, int map1d,
                       float sx, float sy, int page) {
    unsigned affineMode, shape, sizeb, tileNum, palId, palNum;
    int w, h, ox, c256, cyy, cxx;

    affineMode = (a0 >> 8) & 3;
    if (affineMode == 2) return;                /* désactivé */
    if (((a0 >> 10) & 3) == 2) return;          /* OBJ window : non géré */
    shape = a0 >> 14;
    sizeb = a1 >> 14;
    if (shape == 3) return;
    w = sObjSize[shape][sizeb][0];
    h = sObjSize[shape][sizeb][1];
    c256 = (a0 & 0x2000) != 0;
    tileNum = a2 & 0x3FF;
    palNum = (a2 >> 12) & 15;
    palId = c256 ? 33 : 16 + palNum;
    ox = a1 & 511;
    if (ox >= 256) ox -= 512;

    if (affineMode & 1) {
        unsigned m = (a1 >> 9) & 31;
        float pa = (int16_t)matBase[m * 16 + 3] / 256.0f;
        float pb = (int16_t)matBase[m * 16 + 7] / 256.0f;
        float pc = (int16_t)matBase[m * 16 + 11] / 256.0f;
        float pd = (int16_t)matBase[m * 16 + 15] / 256.0f;
        float det = pa * pd - pb * pc;
        float d00, d01, d10, d11, cx, cy;
        int w2, h2;
        if (det < 1e-6f && det > -1e-6f) return;
        /* GBA : src = centre + M·(dst−centre) => affichage = M⁻¹ */
        d00 = pd / det; d01 = -pb / det; d10 = -pc / det; d11 = pa / det;
        w2 = (affineMode == 3) ? w * 2 : w;
        h2 = (affineMode == 3) ? h * 2 : h;
        cx = (float)ox + w2 / 2.0f;
        cy = (float)oy + h2 / 2.0f;
        for (cyy = 0; cyy < h / 8; cyy++) {
            for (cxx = 0; cxx < w / 8; cxx++) {
                unsigned t = tileNum + (unsigned)(cyy
                    * (map1d ? (w / 8) * (c256 ? 2 : 1) : 32)
                    + cxx * (c256 ? 2 : 1));
                unsigned addr = 0x10000 + (t & 1023) * 32;
                int slot;
                float dx, dy, px, py;
                if (addr + (c256 ? 64u : 32u) > 0x18000) continue;
                slot = getTileSlot(addr, palId, c256, page);
                if (slot < 0) continue;
                dx = (float)(cxx * 8 + 4) - w / 2.0f;
                dy = (float)(cyy * 8 + 4) - h / 2.0f;
                px = cx + d00 * dx + d01 * dy;
                py = cy + d10 * dx + d11 * dy;
                if (d01 == 0.0f && d10 == 0.0f) {
                    /* Diagonal : exact, quads axis-aligned. Extent =
                     * |scale|·8 depuis pos (fabs côté citro2d) → offset
                     * centré sur la valeur absolue. */
                    Tex3DS_SubTexture sub;
                    C2D_Image img = slotImage(slot, &sub);
                    trackDraw(C2D_DrawImageAt(img, px * sx - 4 * fabsf(d00) * sx,
                                    py * sy - 4 * fabsf(d11) * sy, 0.5f, NULL,
                                    d00 * sx, d11 * sy));
                } else {
                    /* Rotation : angle + échelle (cisaillage ignoré). */
                    Tex3DS_SubTexture sub;
                    C2D_Image img = slotImage(slot, &sub);
                    float sxs = sqrtf(d00 * d00 + d10 * d10) * sx;
                    float sys = sqrtf(d01 * d01 + d11 * d11) * sy;
                    float ang = atan2f(sy * d10, sx * d00);
                    trackDraw(C2D_DrawImageAtRotated(img, px * sx, py * sy, 0.5f,
                                           -ang, NULL, sxs, sys));
                }
            }
        }
    } else {
        int fx = (a1 & 0x1000) != 0, fy = (a1 & 0x2000) != 0;
        for (cyy = 0; cyy < h / 8; cyy++) {
            for (cxx = 0; cxx < w / 8; cxx++) {
                unsigned tx = (unsigned)(fx ? w / 8 - 1 - cxx : cxx);
                unsigned ty = (unsigned)(fy ? h / 8 - 1 - cyy : cyy);
                unsigned t = tileNum + (unsigned)(ty
                    * (map1d ? (w / 8) * (c256 ? 2 : 1) : 32)
                    + tx * (c256 ? 2 : 1));
                unsigned addr = 0x10000 + (t & 1023) * 32;
                int slot;
                if (addr + (c256 ? 64u : 32u) > 0x18000) continue;
                slot = getTileSlot(addr, palId, c256, page);
                if (slot < 0) continue;
                drawTile(slot, (float)(ox + cxx * 8), (float)(oy + cyy * 8),
                         fx, fy, sx, sy);
            }
        }
    }
}

/* Legacy : OAM GBA (gOamMem) pour les scènes non-split, écran = monde. */
static void drawObjs(int prio, int height, float sx, float sy, int page) {
    uint16_t dispcnt = rd16(gIoMem, 0x00);
    int map1d = (dispcnt & 0x0040) != 0;
    int i;

    for (i = 127; i >= 0; --i) {
        uint16_t a0 = gOamMem[i * 4], a1 = gOamMem[i * 4 + 1], a2 = gOamMem[i * 4 + 2];
        int oy;
        if (((a2 >> 10) & 3) != (unsigned)prio) continue;
        oy = a0 & 255;
        if (oy >= height) oy -= 256;            /* wrap Y signé GBA */
        drawOneObj(a0, a1, a2, oy, gOamMem, map1d, sx, sy, page);
    }
}

/* Axe S : OBJ monde directement depuis les structures jeu (gOamBuffer +
 * spriteGroups), fenêtre monde [worldY0, worldY0+height). Pas de staging
 * ni de cap : la 3DS digère les ~360 sprites actifs tels quels.
 * Y monde = gOamBuffer[id].y (écrit CHAQUE FRAME par le process de
 * l'entité — bumpers/écrans multi-parties positionnent par id, pas par
 * groupe) + page baseY & ~0xFF (reconstruit le u8 GBA : bille monde 362
 * → buffer 106 + 256 ; parks baseY 600 naturellement hors fenêtre). */
static struct { uint16_t a0, a1, a2; int16_t oy; uint8_t used; } sObjWin[512];

static void buildObjWindow(int worldY0, int height) {
    int i, j, id;
    memset(sObjWin, 0, sizeof(sObjWin));
    for (i = 0; i < (int)gFieldSpriteSets[gMain.selectedField].numSpriteSets; i++) {
        const struct SpriteGroup *grp = &gMain.spriteGroups[i];
        int count;
        if (!grp->active) continue;
        count = gFieldSpriteSets[gMain.selectedField].spriteSets[i]->count;
        if (count > MAX_SPRITES_IN_GROUP) count = MAX_SPRITES_IN_GROUP;
        for (j = 0; j < count; j++) {
            const uint16_t *src;
            int oy;
            id = grp->oam[j].oamId;
            if (id >= 512) continue;
            src = (const uint16_t *)&gOamBuffer[id];
            oy = (int)(src[0] & 0xFF) + (grp->baseY & ~0xFF);
            if (oy < worldY0 || oy >= worldY0 + height) continue;
            sObjWin[id].a0 = src[0];
            sObjWin[id].a1 = src[1];
            sObjWin[id].a2 = src[2];
            sObjWin[id].oy = (int16_t)oy;
            sObjWin[id].used = 1;
        }
    }
    (void)worldY0;
}

static void drawStagedObjs(int prio, int worldY0, float sx, float sy, int page) {
    int id, map1d = (rd16(gIoMem, 0x00) & 0x0040) != 0;
    for (id = 511; id >= 0; --id) {
        if (!sObjWin[id].used) continue;
        if (((sObjWin[id].a2 >> 10) & 3) != (unsigned)prio) continue;
        drawOneObj(sObjWin[id].a0, sObjWin[id].a1, sObjWin[id].a2,
                   (int)sObjWin[id].oy - worldY0,
                   (const uint16_t *)gOamBuffer, map1d, sx, sy, page);
    }
}

bool GpuRender_Init(void) {
    unsigned i;
    if (!C3D_TexInit(&sAtlas, ATLAS_SIZE, ATLAS_SIZE, GPU_RGBA5551))
        return false;
    C3D_TexSetFilter(&sAtlas, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sAtlas, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    for (i = 0; i < 64; i++) {
        unsigned x = i & 7, y = i / 8;
        sMorton[i] = (uint8_t)((x & 1) | ((y & 1) << 1) | ((x & 2) << 1)
            | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3));
    }
    memset(sHash, 0, sizeof(sHash));
    memset(sTiles, 0, sizeof(sTiles));
    sUsed = 0;
    memset(sPal, 0xFF, sizeof(sPal));   /* force la première updatePalette */
    memset(sPalVersion, 0, sizeof(sPalVersion));
    return true;
}

void GpuRender_BeginFrame(void) {
    /* Atlas plein (sessions longues : scènes variées × pages × banques) :
     * reset complet, sûr à ce point car SYNCDRAW a attendu la frame
     * précédente — sans ça, getTileSlot() refuse tout slot = fond nu. */
    if (sUsed < CACHE_COUNT) return;
    memset(sHash, 0, sizeof(sHash));
    memset(sTiles, 0, sizeof(sTiles));
    sUsed = 0;
    sOverflowWarned = 0;
}

void GpuRender_DrawScene(int worldY0, int height, float sx, float sy, int page) {
    uint16_t dispcnt, c0;
    int prio, bg;

    sStatCells = sStatVis = 0;
    updatePalette();

    /* Fond = couleur 0 de la palette BG (backdrop GBA). */
    c0 = gBgPltt[0];
    C2D_DrawRectSolid(0, 0, 0.0f, 240 * sx, height * sy,
        C2D_Color32((uint8_t)(((c0 & 31) << 3) | ((c0 & 31) >> 2)),
                    (uint8_t)(((((c0 >> 5) & 31) << 3) | (((c0 >> 5) & 31) >> 2))),
                    (uint8_t)(((((c0 >> 10) & 31) << 3) | (((c0 >> 10) & 31) >> 2))),
                    255));

    dispcnt = rd16(gIoMem, 0x00);
    if (worldY0 >= 0 && (dispcnt & 0x1000u))
        buildObjWindow(worldY0, height);   /* 1× par bande, pas par prio */
    for (prio = 3; prio >= 0; prio--) {
        for (bg = 3; bg >= 0; bg--) {
            if (!(dispcnt & (0x0100u << bg))) continue;
            if ((rd16(gIoMem, 0x08 + (unsigned)bg * 2) & 3) != (unsigned)prio)
                continue;
            drawBg(bg, height, sx, sy, page);
        }
        if (dispcnt & 0x1000u) {
            if (worldY0 >= 0)
                drawStagedObjs(prio, worldY0, sx, sy, page);
            else
                drawObjs(prio, height, sx, sy, page);
        }
    }
    gPortGpuStats = (sStatCells << 16) | (sStatVis & 0xFFFF);
    gPortGpuDispcnt = dispcnt;
    gPortGpuDrops = (uint32_t)sGeomDrops;
}
