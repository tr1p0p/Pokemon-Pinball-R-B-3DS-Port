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
#include "bg_cook_3ds.h" /* R1 : cuisson BG par bande (repli = drawBg) */
#include "port/gba_mem.h"
#include "port/board_split.h" /* port_BoardSplit_DrainFall (bille hors table) */
#include "global.h"
#include "types.h"
#include "main.h" /* gMain, gOamBuffer, spriteGroups (monde absolu, Axe S) */

extern const struct SpriteSetTableEntry gFieldSpriteSets[];

#define ATLAS_SIZE 1024
#define CACHE_COUNT 16384
#define HASH_COUNT 32768
#define PAL_IDS 34 /* 0-15 BG, 16-31 OBJ, 32 BG256, 33 OBJ256 */

/* Valeur congruent à `value` (mod `period`) la plus proche de `near`
 * (jvppbport staticview.c Nearest) — les offsets de pièces u8/u9 wrap
 * (pièce à gauche/au-dessus de son groupe) sortent 512/256 trop loin. */
static int NearestMod(int value, int near, int period) {
    int diff = (value - near) % period;

    if (diff < -period / 2)
        diff += period;
    else if (diff >= period / 2)
        diff -= period;
    return near + diff;
}

typedef struct {
    uint32_t key;
    uint8_t bytes[64];
    uint32_t palVersion;
    uint8_t valid, visible;
} Tile;

/* Transform de la scène courante : translation canvas → écran (posée par
 * GpuRender_DrawScene) et delta X des sprites table (P0 : la table est
 * peinte à scroll 0 sur 32 colonnes, mais les écritures sprite sont
 * `world − cameraXOffset` avec cameraXOffset = cameraBaseX + tiltX +
 * shakeX — le pan de fenêtre GBA (cameraBaseX ∈ [0,16], process2:148)
 * est donc retiré du BG et reporté ici pour garder sprites et art
 * alignés en coordonnées monde. 0 en chemin legacy (écran = monde). */
static float sTx, sTy;
static int sObjXOff;
static int sCanvasW;   /* largeur canvas (clip X des sprites table) */

static C3D_Tex sAtlas;
static int sAtlasReady;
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
/* R3c : le fond GBA (rect backdrop) est le PREMIER draw de la scène —
 * un présentateur qui compose une couche avant (relayout scores) doit
 * pouvoir appeler DrawScene ensuite pour la couche OBJ seule sans que le
 * fond n'écrase sa composition. Défaut 1 = comportement vanilla. */
volatile int gPortSceneBackdrop = 1;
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

/* Cuisson BG (R1) : miroir palette deja converti en RGBA5551 + version
 * BG (incrementee par updatePalette ci-dessus = l'invalidation palette). */
const uint16_t* GpuRender_TexPal(void) { return sTexPal; }
uint32_t GpuRender_BgPalVersion(void) { return sPalVersion[32]; }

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
    trackDraw(C2D_DrawImageAt(img, gx * sx + sTx, gy * sy + sTy, 0.5f, NULL,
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

static void drawBg(int bg, int height, int width, float sx, float sy, int page) {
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
        for (x = -1; x * 8 <= width; ++x) {
            int px = x * 8 - (scrollX & 7);
            unsigned column, addr, index;
            uint16_t entry;
            int slot;
            if (px + 8 <= 0 || px >= width) continue;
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
                       float sx, float sy, int page, int grpBaseX) {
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
    /* X monde : OAM u9 wrap ramené près de la base du groupe (mod 512)
     * — règle Nearest jvppbport : une pièce à gauche de son groupe
     * (pause x=-0x10, grotte x=-0x18) sort 512 trop loin si on garde
     * la valeur wrap brute. P0 : + delta cameraBaseX (les écritures
     * incluent le pan fenêtre GBA, le BG est peint à scroll 0). */
    ox = NearestMod(ox, grpBaseX, 512) + sObjXOff;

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
                /* Clip canvas [0, width) : comme RenderSprites jvppbport
                 * (screenX hors canvas → skip) — hors ça, un sprite à X
                 * monde négatif déborde dans les marges noires. */
                if (px < 0.0f || px >= (float)sCanvasW) continue;
                if (d01 == 0.0f && d10 == 0.0f) {
                    /* Diagonal : exact, quads axis-aligned. Extent =
                     * |scale|·8 depuis pos (fabs côté citro2d) → offset
                     * centré sur la valeur absolue. */
                    Tex3DS_SubTexture sub;
                    C2D_Image img = slotImage(slot, &sub);
                    trackDraw(C2D_DrawImageAt(img, px * sx + sTx
                                    - 4 * fabsf(d00) * sx,
                                    py * sy + sTy - 4 * fabsf(d11) * sy,
                                    0.5f, NULL,
                                    d00 * sx, d11 * sy));
                } else {
                    /* Rotation : angle + échelle (cisaillage ignoré). */
                    Tex3DS_SubTexture sub;
                    C2D_Image img = slotImage(slot, &sub);
                    float sxs = sqrtf(d00 * d00 + d10 * d10) * sx;
                    float sys = sqrtf(d01 * d01 + d11 * d11) * sy;
                    float ang = atan2f(sy * d10, sx * d00);
                    trackDraw(C2D_DrawImageAtRotated(img, px * sx + sTx,
                                           py * sy + sTy, 0.5f,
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
                int cxp;
                if (addr + (c256 ? 64u : 32u) > 0x18000) continue;
                slot = getTileSlot(addr, palId, c256, page);
                if (slot < 0) continue;
                cxp = ox + cxx * 8;
                if (cxp < 0 || cxp >= sCanvasW) continue; /* clip canvas */
                drawTile(slot, (float)cxp, (float)(oy + cyy * 8),
                         fx, fy, sx, sy);
            }
        }
    }
}

/* --- HUD natif (P1 — modèle jvppbport ppu.c TakeHudPixels/DrawHud) ------
 *
 * Sur GBA, VCountIntr (main.c) pose BG0VOFS=352 → les rangées de map
 * BG0 62-63 (score + pièces droite) tombent aux lignes écran 144..159,
 * et le VBlank remet VOFS=80 → timer (rangées 11-12, colonnes 25-28)
 * aux lignes 8..23. En split, l'échantillonnage VOFS unique ne montrait
 * que des rangées arbitraires : score à faux, timer invisible (item 5,
 * ARCHITECTURE §5.5).
 *
 * Ici : les cellules sont lues directement dans la map BG0 (n'importe
 * quel VOFS, comme chez eux) et redessinées à leur place TABLE :
 *   score → (8 + col·8 + décalage, hudY + 144 + rangée·8), avec
 *           hudY = cameraScrollMaxY − 80 (le bas de la table quand la
 *           caméra est au plus bas) et décalages +8 (colonnes 17..28) /
 *           +4 (colonne 29, le bolt) — constantes jvppbport ;
 *   timer → (HUD_TIMER_X=216, 8) si eventTimerType actif.
 * Appelé après chaque DrawScene avec sa fenêtre : le timer tombe dans la
 * bande haute, le score dans la bande basse.
 */
#define HUD_SCORE_MAP_ROW 62
#define HUD_RIGHT_MAP_COL 17
#define HUD_RIGHT_SHIFT 8
#define HUD_BOLT_MAP_COL 29
#define HUD_BOLT_SHIFT 4
#define HUD_TIMER_MAP_ROW 11
#define HUD_TIMER_MAP_COL 25
#define HUD_TIMER_W 32
#define HUD_TIMER_X (256 - 8 - HUD_TIMER_W)  /* 216 : coin haut-droit table */
#define HUD_TIMER_Y 8

/* Une cellule de map → quad atlas en coordonnées écran (cx, cy). */
static void drawMapCell(unsigned map, unsigned size, unsigned chars,
                        unsigned col, unsigned row, float cx, float cy,
                        float sx, float sy, int c256, int page) {
    uint16_t entry = rd16(gVram, map + textMapOffset(col, row, size));
    unsigned index = entry & 1023;
    unsigned addr;
    int slot;
    Tex3DS_SubTexture sub;
    C2D_Image img;

    if (!index) return;                          /* case vide */
    addr = chars + index * (c256 ? 64u : 32u);
    if (addr + (c256 ? 64u : 32u) > 0x10000u) return;
    slot = getTileSlot(addr, c256 ? 32u : (entry >> 12), c256, page);
    if (slot < 0) return;
    img = slotImage(slot, &sub);
    trackDraw(C2D_DrawImageAt(img, cx, cy, 0.6f, NULL,
               (entry & 1024) ? -(float)sx : sx,
               (entry & 2048) ? -(float)sy : sy));
}

void GpuRender_DrawHudBoard(int worldY0, int height, float sx, float sy,
                            float ox, float oy, int page) {
    uint16_t dispcnt = rd16(gIoMem, 0x00);
    uint16_t bg0cnt;
    unsigned map, chars, size;
    int c256, r, col;
    struct PinballGame *g = gCurrentPinballGame;

    if (!(dispcnt & 0x0100u)) return;            /* BG0 off : rien à tirer */
    bg0cnt = rd16(gIoMem, 0x08);                 /* BG0CNT */
    size = bg0cnt >> 14;
    map = ((bg0cnt >> 8) & 31) * 0x800;
    chars = ((bg0cnt >> 2) & 3) * 0x4000;
    c256 = (bg0cnt & 128) != 0;

    /* Y = (position CANVAS − origine de la bande) × échelle + translation :
     * DrawScene transforme des coords LOCALES à la bande (le VOFS porte
     * l'origine monde). Sans le − worldY0, le score (canvas 420 en bande
     * basse) tombait à 434 px = sous l'écran — HUD invisible (bug du
     * 2026-11-08). Le contrôle de fenêtre garantit l'élément dedans. */

    /* Timer (bande haute : lignes écran 8..23 à VOFS 80). */
    if (g != NULL && g->eventTimerType != EVENT_TIMER_MODE_NONE
        && worldY0 <= HUD_TIMER_Y
        && HUD_TIMER_Y + 16 <= worldY0 + height) {
        for (r = 0; r < 2; r++) {
            unsigned row = (unsigned)(HUD_TIMER_MAP_ROW + r);
            float cy = (float)(HUD_TIMER_Y + r * 8 - worldY0) * sy + oy;
            for (col = HUD_TIMER_MAP_COL; col < HUD_TIMER_MAP_COL + 4; col++) {
                float cx = (float)(HUD_TIMER_X
                                   + (col - HUD_TIMER_MAP_COL) * 8) * sx + ox;
                drawMapCell(map, size, chars, (unsigned)col, row, cx, cy,
                            sx, sy, c256, page);
            }
        }
    }

    /* Score + pièces droite (bande basse : hudY+144..+159). */
    if (g != NULL) {
        int hudY = gBoardConfig.fieldLayout.cameraScrollMaxY - 80;
        if (worldY0 <= hudY + 144 && hudY + 160 <= worldY0 + height) {
            for (r = 0; r < 2; r++) {
                unsigned row = (unsigned)(HUD_SCORE_MAP_ROW + r);
                float cy = (float)(hudY + 144 + r * 8 - worldY0) * sy + oy;
                for (col = 0; col < 30; col++) {   /* colonnes écran 0..29 */
                    float cx = (float)(8 + col * 8) * sx + ox;
                    if (col >= HUD_BOLT_MAP_COL)
                        cx += (float)HUD_BOLT_SHIFT * sx;
                    else if (col >= HUD_RIGHT_MAP_COL)
                        cx += (float)HUD_RIGHT_SHIFT * sx;
                    drawMapCell(map, size, chars, (unsigned)col, row, cx, cy,
                                sx, sy, c256, page);
                }
            }
        }
    }
}

/* Legacy : OAM GBA (gOamMem) pour les scènes non-split, écran = monde. */
static void drawObjs(int prio, int height, float sx, float sy, int page) {    uint16_t dispcnt = rd16(gIoMem, 0x00);
    int map1d = (dispcnt & 0x0040) != 0;
    int i;

    for (i = 127; i >= 0; --i) {
        uint16_t a0 = gOamMem[i * 4], a1 = gOamMem[i * 4 + 1], a2 = gOamMem[i * 4 + 2];
        int oy;
        if (((a2 >> 10) & 3) != (unsigned)prio) continue;
        oy = a0 & 255;
        if (oy >= height) oy -= 256;            /* wrap Y signé GBA */
        drawOneObj(a0, a1, a2, oy, gOamMem, map1d, sx, sy, page, 120);
    }
}

/* Axe S : OBJ monde directement depuis les structures jeu (gOamBuffer +
 * spriteGroups), fenêtre monde [worldY0, worldY0+height). Pas de staging
 * ni de cap : la 3DS digère les ~360 sprites actifs tels quels.
 * Y monde = gOamBuffer[id].y (écrit CHAQUE FRAME par le process de
 * l'entité — bumpers/écrans multi-parties positionnent par id, pas par
 * groupe) + page baseY & ~0xFF (reconstruit le u8 GBA : bille monde 362
 * → buffer 106 + 256 ; parks baseY 600 naturellement hors fenêtre). */
static struct { uint16_t a0, a1, a2; int16_t oy; int baseX; uint8_t used; } sObjWin[512];

/* Valeur congruent à `value` (mod `period`) la plus proche de `near`
 * (jvppbport staticview.c Nearest) : le jeu garde les offsets de pièces
 * comme u8/u9 non signés (LoadSpriteSets) → une pièce au-dessus/à
 * gauche de son groupe sort 256/512 trop loin. La reconstruction brute
 * « y + (baseY & ~0xFF) » casse sur les groupes à offsets négatifs
 * (HatchCave y=-0x20, pause y=-0x10) et sur baseY non aligné (221) :
 * la moitié du sprite passait dans l'autre bande (Germignon coupé,
 * décalages couloirs/grotte). */
static void buildObjWindow(int worldY0, int height) {
    int i, j, id;
    const int drainFall = port_BoardSplit_DrainFall(); /* jvppbport : bille hors table */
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
            /* Y monde : la valeur écrite OAM (u8 wrap) ramenée près de la
             * base du groupe (mod 256) — règle Nearest jvppbport. Ancre par
             * entree si le draw a posé une base de pièce (bumpers). */
            {
                int anch = gPortEntryBaseY[id];
                oy = NearestMod((int)(src[0] & 0xFF),
                                anch != PORT_ANCHOR_NONE ? anch : grp->baseY, 256);
            }
            if (grp == gMain.fieldSpriteGroups[FIELD_SG_BALL])
                oy += drainFall;
            if (oy < worldY0 || oy >= worldY0 + height) continue;
            sObjWin[id].a0 = src[0];
            sObjWin[id].a1 = src[1];
            sObjWin[id].a2 = src[2];
            sObjWin[id].oy = (int16_t)oy;
            { /* ancre X par entree (idem Y) pour Nearest X (u9 wrap) */
                int ax = gPortEntryBaseX[id];
                sObjWin[id].baseX = ax != PORT_ANCHOR_NONE ? ax : grp->baseX;
            }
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
                   (const uint16_t *)gOamBuffer, map1d, sx, sy, page,
                   sObjWin[id].baseX);
    }
}

void GpuRender_Exit(void) {
    /* Sortie propre (beta N3DS) : libérer l'atlas (tas linéaire) — appelé
     * APRÈS C2D_Fini/attente GPU, ordre emerald (3ds_video.c). */
    if (sAtlasReady) {
        C3D_TexDelete(&sAtlas);
        sAtlasReady = 0;
    }
    BgCook_Exit(); /* textures cuites (tas linéaire) — avant C3D_Fini */
}

bool GpuRender_Init(void) {
    unsigned i;
    if (!C3D_TexInit(&sAtlas, ATLAS_SIZE, ATLAS_SIZE, GPU_RGBA5551))
        return false;
    sAtlasReady = 1;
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
    BgCook_Init();  /* R1 : échec → repli par-tuile interne, pas fatal */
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

void GpuRender_DrawScene(int worldY0, int height, int width, float sx,
                         float sy, float ox, float oy, int page) {
    uint16_t dispcnt, c0;
    int prio, bg;

    sStatCells = sStatVis = 0;
    sTx = ox;
    sTy = oy;
    sCanvasW = width;
    /* Delta X sprites table = cameraBaseX (pan fenêtre GBA retiré du BG
     * à scroll 0) ; 0 en chemin legacy (scènes non-split : fenêtre GBA). */
    sObjXOff = (worldY0 >= 0 && gCurrentPinballGame)
                   ? gCurrentPinballGame->cameraBaseX : 0;
    updatePalette();

    /* Fond = couleur 0 de la palette BG (backdrop GBA) — skippable :
     * gPortSceneBackdrop = 0 → la scène n'ajoute que OBJ/BG par-dessus
     * ce que le présentateur a déjà composé (R3c, relayout scores). */
    if (gPortSceneBackdrop) {
        c0 = gBgPltt[0];
        C2D_DrawRectSolid(ox, oy, 0.0f, width * sx, height * sy,
            C2D_Color32((uint8_t)(((c0 & 31) << 3) | ((c0 & 31) >> 2)),
                        (uint8_t)(((((c0 >> 5) & 31) << 3) | (((c0 >> 5) & 31) >> 2))),
                        (uint8_t)(((((c0 >> 10) & 31) << 3) | (((c0 >> 10) & 31) >> 2))),
                        255));
    }

    dispcnt = rd16(gIoMem, 0x00);
    if (worldY0 >= 0 && (dispcnt & 0x1000u))
        buildObjWindow(worldY0, height);   /* 1× par bande, pas par prio */
    for (prio = 3; prio >= 0; prio--) {
        for (bg = 3; bg >= 0; bg--) {
            if (!(dispcnt & (0x0100u << bg))) continue;
            if ((rd16(gIoMem, 0x08 + (unsigned)bg * 2) & 3) != (unsigned)prio)
                continue;
            /* R1 : 1 quad par couche cuite (bandes split ET
             * fenêtre GBA legacy — le grillage se voit sur ce dernier,
             * hardware 1:1) — repli par-tuile si non cuisinable (toggle,
             * map 512, OOM). */
            if (!BgCook_Render(bg, worldY0, height, width, sx, sy, ox, oy))
                drawBg(bg, height, width, sx, sy, page);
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
