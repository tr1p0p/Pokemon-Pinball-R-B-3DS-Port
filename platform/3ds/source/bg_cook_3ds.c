/*
 * bg_cook_3ds.c — cuisson BG par bande (lane R1, arch/11 §3, jalon 0.6).
 *
 * PROBLÈME : le chemin natif dessine 1 quad 8×8 par tuile (~1700 quads/
 * bande). Chaque quad est mis à l'échelle fractionnaire k=240/232 ≈ 1,0345
 * avec des UV aux bords sans inset demi-texel → coutures visibles entre
 * quads (« grillage » beta N3DS, H1) + coût CPU côté présentation (H2).
 *
 * SOLUTION : composer chaque couche BG dans UNE texture 256×256 RGBA5551
 * (linear heap, ordre Morton comme l'atlas) et l'afficher par 1 à 4 quads.
 * Une seule quad = zéro arête interne = couture impossible (argument
 * emerald-3ds : rendu offscreen 1:1 puis scale une fois par couche).
 *
 * Sémantiques GBA reproduites à l'identique de drawBg() (mêmes entrées
 * gVram, même addressing textMapOffset, même flips/palette/clip) :
 * l'A/B gPortCooked 0↔1 doit être pixel-identique hors artefact de
 * couture. Le chemin par-tuile reste le repli complet.
 *
 * SALETÉ PAR LIGNE (modèle rowKey de Refs/pokepinballrsEU/pc/ppu.c) :
 *   clé = FNV(BGCNT + entrées de la rangée de tilemap + octets des tuiles
 *   référencées + version BG de la palette) taguée par l'indice de rangée ;
 *   seule une rangée dont la clé change est re-cuite. Relire le contenu à
 *   chaque frame couvre TOUTES les écritures VRAM (routées par
 *   gba_ResolveCopyDest/RouteVram ou directes) sans accrocher de hook :
 *   la couche ne peut pas être périmée par un chemin d'écriture raté.
 *   Garde Q6 : Spheal/Kyogre réécrivent BG3 par frame → les rangées BG3
 *   sales se recoivent chaque frame (coût accepté, mesuré via
 *   gPortCookMade/gPortCookChecked).
 *
 * SCROLL = offset texel ENTIER (le scroll GBA est en pixels entiers) :
 * la texture stocke les lignes à adresse absolue (ligne texel = ligne GBA
 * & 255), le wobble tiltY fait entrer/sortir des rangées de la fenêtre
 * par leur clé — aucun re-cooking de défilement. Le wrap des UV est
 * résolu par découpage en segments (quads aux bords), sans dépendre du
 * mode REPEAT du sampler.
 *
 * VUES : 2 bandes split (board ruby/sapphire) + 1 vue legacy (fenêtre
 * GBA 240×160 : intro/menus ET boards bonus — port_BoardSplit_Set(0)
 * hors ruby/sapphire, c'est LE chemin où le grillage se voit sur
 * hardware). La vue legacy cuite lit les mêmes registres gIoMem au même
 * moment que drawBg() → sémantique strictement identique, y compris le
 * BG0 à VOFS jeu (le VCountIntr mid-frame ne concerne que STATE_GAME_MAIN
 * et le split coupe BG0 de toute façon). Mosaic/blend restent non gérés
 * côté natif, exactement comme le chemin par-tuile (regate connu 04 §3).
 *
 * Limites (repli par-tuile, cf. header) : map 512 de large, canvas > 256.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>

#include "bg_cook_3ds.h"
#include "gpu_render_3ds.h" /* GpuRender_TexPal / GpuRender_BgPalVersion */
#include "config_3ds.h"     /* gPortConfig.filter — R2 step 4 */
#include "port/board_split.h"
#include "port/gba_mem.h" /* gIoMem, gVram */

#define COOK_TEXSIZE 256   /* 256 colonnes × 256 lignes de map (mod 256) */
#define COOK_BG_COUNT 4    /* BG0..BG3 */
#define COOK_VIEW_BANDS 2  /* vues 0/1 : bandes split (board) */
#define COOK_VIEW_LEGACY 2 /* vue 2 : fenêtre GBA 240 (menus + bonus) */
#define COOK_VIEW_COUNT 3
#define COOK_ROWS 32       /* COOK_TEXSIZE/8 : index de clé = rangée & 31 */

/* Toggle + compteurs probes (GDB :34567). */
volatile int gPortCooked = 1;
volatile uint32_t gPortCookChecked;
volatile uint32_t gPortCookMade;
volatile uint32_t gPortCookQuads;
volatile uint32_t gPortCookDrops;

typedef struct {
    uint16_t tag;    /* indice de rangée GBA (0..63), 0xFFFF = vide */
    uint32_t hash;   /* cle FNV de la rangee (entrees + tuiles + pal) */
} CookRowKey;

typedef struct {
    C3D_Tex tex;
    CookRowKey key[COOK_ROWS];
} CookLayer;

static CookLayer sLayers[COOK_VIEW_COUNT][COOK_BG_COUNT];
static int sReady;
static uint8_t sMorton[64];

/* --- adresses (copies pures des helpers de gpu_render_3ds.c) ------------ */

static uint16_t rd16(const void* base, uint32_t off) {
    return *(const uint16_t*)((const uint8_t*)base + off);
}

/* Offset (octets) d'une case de map texte — identique à textMapOffset()
 * de gpu_render_3ds.c (mise en page GBA : screenblocks 0x400). */
static uint32_t textMapOffset(unsigned x, unsigned y, unsigned size) {
    unsigned width = (size & 1) ? 64 : 32;
    unsigned height = (size & 2) ? 64 : 32;
    x &= width - 1;
    y &= height - 1;
    return (((y / 32) * (width / 32) + x / 32) * 1024
            + (y & 31) * 32 + (x & 31)) * 2;
}

/* Adresse d'entrée de map pour la colonne `col` — identique au fetch de
 * drawBg() (block 32 colonnes, décalage 2048 o au-delà). */
static uint32_t mapEntryOff(unsigned rowBase, unsigned col) {
    return rowBase + (col & 31) * 2u + (col >> 5) * 2048u;
}

/* --- cle FNV-1a d'une rangee de map ------------------------------------ */

#define FNV_INIT 2166136261u
#define FNV_PRIME 16777619u

static uint32_t fnvWord(uint32_t h, uint32_t w) {
    return (h ^ w) * FNV_PRIME;
}

static uint32_t rowHash(int bg, unsigned r, uint16_t control, uint32_t palVer) {
    unsigned size = control >> 14;
    unsigned mapCols = (size & 1) ? 64u : 32u; /* le jeu = 256 de large */
    unsigned map = ((control >> 8) & 31u) * 0x800u;
    unsigned chars = ((control >> 2) & 3u) * 0x4000u;
    int c256 = control & 128;
    unsigned bytes = c256 ? 64u : 32u;
    unsigned rowBase = map + textMapOffset(0, r, size);
    uint32_t h = FNV_INIT;
    unsigned c;

    /* BGCNT (charbase/screenbase/size/c256) + version de palette BG :
     * un changement d'implantation ou de palette re-cooit la rangee. */
    h = fnvWord(h, control);
    h = fnvWord(h, palVer);
    for (c = 0; c < mapCols; c++) {
        unsigned entry = rd16(gVram, mapEntryOff(rowBase, c));
        unsigned addr = chars + (entry & 1023u) * bytes;
        h = fnvWord(h, entry);
        if (addr + bytes <= 0x10000u) {
            /* Octets de la tuile referencee : les ecritures d'art du jeu
             * (lumières, anims, ring) changent la rangee meme si la map
             * est stable. Lecture 32/64 o alignees (chars 0x4000, index*32). */
            const uint32_t* w = (const uint32_t*)(gVram + addr);
            unsigned n = bytes / 4u, i;
            for (i = 0; i < n; i++) h = fnvWord(h, w[i]);
        }
    }
    return h;
}

/* --- cuisson d'une rangee (8 lignes texel × 256 colonnes) --------------- */

static void cookRow(CookLayer* ly, int bg, unsigned r, uint16_t control) {
    unsigned size = control >> 14;
    unsigned map = ((control >> 8) & 31u) * 0x800u;
    unsigned chars = ((control >> 2) & 3u) * 0x4000u;
    int c256 = control & 128;
    unsigned bytes = c256 ? 64u : 32u;
    unsigned rowBase = map + textMapOffset(0, r, size);
    const uint16_t* pal = GpuRender_TexPal();
    uint16_t* tex = (uint16_t*)ly->tex.data;
    unsigned bx, k, px;

    (void)bg;
    /* 32 blocs 8×8 par rangée : decode GBA direct (4/8 bpp, flips,
     * palette) — pixel d'indice 0 = transparent (0 = alpha 0 en
     * RGBA5551, comme l'atlas). */
    for (bx = 0; bx < 32; bx++) {
        unsigned entry = rd16(gVram, mapEntryOff(rowBase, bx));
        unsigned addr = chars + (entry & 1023u) * bytes;
        int inRange = addr + bytes <= 0x10000u;
        unsigned base = c256 ? 0u : (entry >> 12) * 16u;
        int hf = (entry & 1024) != 0, vf = (entry & 2048) != 0;

        for (k = 0; k < 8; k++) {
            unsigned t = (r * 8u + k) & (COOK_TEXSIZE - 1u);
            unsigned py = vf ? 7u - k : k;
            unsigned by = t >> 3, ty = t & 7u;
            uint16_t* blk = tex + (by * (COOK_TEXSIZE / 8) + bx) * 64u;
            for (px = 0; px < 8; px++) {
                unsigned tx = hf ? 7u - px : px;
                unsigned idx = 0;
                if (inRange) {
                    if (c256)
                        idx = gVram[addr + py * 8u + tx];
                    else
                        idx = (gVram[addr + py * 4u + (tx >> 1)]
                               >> ((tx & 1u) * 4u)) & 15u;
                }
                blk[sMorton[ty * 8u + px]] = idx ? pal[base + idx] : 0;
            }
        }
    }
}

/* --- preparation : ne recoit que les rangees dont la cle change -------- */

static void cookPrepare(int bg, int view, int height) {
    CookLayer* ly = &sLayers[view][bg];
    uint16_t control = rd16(gIoMem, 0x08 + (unsigned)bg * 2);
    unsigned size = control >> 14;
    unsigned mapRows = (size & 2) ? 64u : 32u;
    int scrollY = rd16(gIoMem, 0x12 + (unsigned)bg * 4) & 511;
    unsigned nLines = (unsigned)height + 8u; /* +8 : marge anti-gap sous
                                             * l'echelle k = 240/232 */
    uint32_t palVer = GpuRender_BgPalVersion();
    unsigned prev = 0xFFFFFFFFu;
    unsigned i;

    for (i = 0; i < nLines; i++) {
        unsigned line = (unsigned)(scrollY + (int)i) & 511u;
        unsigned r = (line >> 3) % mapRows;
        CookRowKey* k;
        uint32_t h;
        if (r == prev) continue;   /* meme rangee : une cle par rangee */
        prev = r;
        k = &ly->key[r & (COOK_ROWS - 1u)];
        gPortCookChecked++;
        h = rowHash(bg, r, control, palVer);
        /* Fenetre < 32 rangees : deux rangees de meme index different de
         * 32 — le tag rangee detecte l'arrivee d'une autre rangee. */
        if (k->tag == (uint16_t)r && k->hash == h) continue;
        cookRow(ly, bg, r, control);
        k->tag = (uint16_t)r;
        k->hash = h;
        gPortCookMade++;
    }
}

/* --- dessin : fenetres UV decoupees en segments (wrap sans REPEAT) ------ */

int BgCook_Render(int bg, int worldY0, int height, int width,
                  float sx, float sy, float ox, float oy) {
    CookLayer* ly;
    uint16_t control;
    int scrollX, scrollY, view;
    int H, t0, u0, nys, nxs, yi, xi;

    if (!gPortCooked || !sReady) return 0;
    if (bg < 0 || bg >= COOK_BG_COUNT) return 0;
    if (width <= 0 || width > COOK_TEXSIZE) return 0;
    control = rd16(gIoMem, 0x08 + (unsigned)bg * 2);
    if (control & 0x4000u) return 0;           /* map 512 de large */

    /* Vue : bandes split (0/1) ou fenêtre GBA legacy (2). */
    if (worldY0 < 0)
        view = COOK_VIEW_LEGACY;
    else
        view = (worldY0 == 0) ? BOARD_BAND_TOP : BOARD_BAND_BOTTOM;
    ly = &sLayers[view][bg];
    cookPrepare(bg, view, height);

    /* R2 step 4 — filtre de sampling PAR TEXTURE (les couches cuites
     * seulement ; l'atlas des polices/sprites reste NEAREST ailleurs,
     * le texte doit rester net). NET = défaut = rendu inchangé. La
     * grille LCD (filtre 2) est un overlay côté présentateur. */
    {
        GPU_TEXTURE_FILTER_PARAM f =
            (gPortConfig.filter != 0) ? GPU_LINEAR : GPU_NEAREST;
        C3D_TexSetFilter(&ly->tex, f, f);
    }

    scrollX = rd16(gIoMem, 0x10 + (unsigned)bg * 4) & 511;
    scrollY = rd16(gIoMem, 0x12 + (unsigned)bg * 4) & 511;

    H = height + 8;
    t0 = scrollY & (COOK_TEXSIZE - 1);  /* 1re ligne texel de la fenetre */
    u0 = scrollX & (COOK_TEXSIZE - 1);  /* 1re colonne texel (map 256) */

    /* Y : [t0, min(t0+H,256)) sur ecran [0, rowsA) ; si wrap, [0, t0+H-256)
     * sur ecran [rowsA, H). X : [u0, min(u0+W,256)) sur [0, colsA) ; si
     * wrap, [0, u0+W-256) sur [colsA, W). Les bords voisins sont calcules
     * par la meme expression flottante = couture exactement jointive. */
    nys = (t0 + H <= COOK_TEXSIZE) ? 1 : 2;
    nxs = (u0 + width <= COOK_TEXSIZE) ? 1 : 2;

    for (yi = 0; yi < nys; yi++) {
        int ya, yb, ey;
        if (yi == 0) {
            ya = t0;
            yb = (nys == 1) ? t0 + H : COOK_TEXSIZE;
            ey = 0;
        } else {
            ya = 0;
            yb = t0 + H - COOK_TEXSIZE;
            ey = COOK_TEXSIZE - t0;
        }
        for (xi = 0; xi < nxs; xi++) {
            int xa, xb, ex;
            Tex3DS_SubTexture sub;
            C2D_Image img;
            if (xi == 0) {
                xa = u0;
                xb = (nxs == 1) ? u0 + width : COOK_TEXSIZE;
                ex = 0;
            } else {
                xa = 0;
                xb = u0 + width - COOK_TEXSIZE;
                ex = COOK_TEXSIZE - u0;
            }
            /* Subtex orientee normalement (top > bottom, comme l'atlas) :
             * ligne texel = (1 - v) * 256. */
            sub = (Tex3DS_SubTexture){
                (u16)(xb - xa), (u16)(yb - ya),
                (float)xa / (float)COOK_TEXSIZE,
                1.0f - (float)ya / (float)COOK_TEXSIZE,
                (float)xb / (float)COOK_TEXSIZE,
                1.0f - (float)yb / (float)COOK_TEXSIZE,
            };
            img.tex = &ly->tex;
            img.subtex = &sub;
            gPortCookQuads++;
            if (!C2D_DrawImageAt(img, ox + (float)ex * sx,
                                 oy + (float)ey * sy, 0.5f, NULL, sx, sy))
                gPortCookDrops++;
        }
    }
    return 1;
}

/* --- cycle de vie ------------------------------------------------------- */

bool BgCook_Init(void) {
    unsigned v, bg, i;
    for (i = 0; i < 64; i++) {
        unsigned x = i & 7, y = i / 8;
        sMorton[i] = (uint8_t)((x & 1) | ((y & 1) << 1) | ((x & 2) << 1)
                               | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3));
    }
    for (v = 0; v < COOK_VIEW_COUNT; v++) {
        for (bg = 0; bg < COOK_BG_COUNT; bg++) {
            CookLayer* ly = &sLayers[v][bg];
            if (!C3D_TexInit(&ly->tex, COOK_TEXSIZE, COOK_TEXSIZE,
                             GPU_RGBA5551)) {
                printf("BG_COOK: TexInit KO (vue %u bg %u) — repli par-tuile\n",
                       v, bg);
                fflush(stdout);
                BgCook_Exit();
                return false;
            }
            C3D_TexSetFilter(&ly->tex, GPU_NEAREST, GPU_NEAREST);
            C3D_TexSetWrap(&ly->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
            memset(ly->key, 0xFF, sizeof(ly->key)); /* tag 0xFFFF = vide */
        }
    }
    sReady = 1;
    return true;
}

void BgCook_Exit(void) {
    unsigned v, bg;
    for (v = 0; v < COOK_VIEW_COUNT; v++) {
        for (bg = 0; bg < COOK_BG_COUNT; bg++) {
            CookLayer* ly = &sLayers[v][bg];
            if (ly->tex.data) {
                C3D_TexDelete(&ly->tex);
                memset(&ly->tex, 0, sizeof(ly->tex));
            }
        }
    }
    sReady = 0;
}