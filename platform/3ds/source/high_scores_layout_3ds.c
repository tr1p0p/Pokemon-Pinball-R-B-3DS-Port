/*
 * high_scores_layout_3ds.c — High Scores screen, two stacked lists
 * (lane R3c, arch/11 §3, milestone 0.7) : ONE layout table on the
 * 256×448 canvas of the engine (LvDraw), like the field select (R3b) — the
 * module no longer composes the screen geometry screen by screen.
 *
 * MIRROR of JVPPBPort `src/layouts.c` L384-726 (ScoreLayout L644-726,
 * ScoreListPieces L416-435, ScoreSourceLine L439-456, ScoreBackdrop
 * L497-640). On the GBA-port, the game keeps the two lists side by side
 * on 512 px backgrounds (Ruby at map x 0, Sapphire at x 240) and scrolls
 * between them ; here both are displayed at the same time, **Ruby
 * above Sapphire**, each on its own redrawn BG3 background
 * (ball resampled bilinearly), the game's scrolling being
 * ignored. The footer (PRESS START TRANS : transmission link) is omitted — the
 * port has no link cable.
 *
 * THE TABLE (ScoreLayout L646-724) transposed as-is :
 *   images[0] = flat grey full-canvas fill, grey read from Ruby's background
 *               (L722 : backdropPixels[0][HS_BAR_H*240]) ;
 *   images[1..2] = the 2 redrawn backgrounds, texture 240 × listH placed at
 *               (x, listTop[i]) (L668-672) ;
 *   images[3..8] = the 6 bars (L683-695) : top/bottom = frame grey,
 *               wide black line of 240 - HS_BAR_H - HS_BAR_INNER ;
 *   pieces = 15 text segments per list (ScoreListPieces L416-435,
 *               called L666-667 with BG2, fillUnder, bgX 0+1 / 240+1) ;
 *   fillBg -1 (no pattern), tiles 0 (L723).
 * The text comes from the GBA screen RENDERED BY THE ENGINE : BG2 layers
 * masked, `bgX` = mapX + 1 → the engine sets HOFS = mapX and the right
 * column of the game's 512 px map appears (the game displayed it behind
 * its own scrolling). The backgrounds alone stay on the CPU : PortCaptureBgMap(bg
 * 3) — bg 2 is no longer decoded here, the engine renders it.
 *
 * Stretching : rows are spread apart by repeating two lines of the
 * striped bands (under the 1st place row, then inside each
 * separator), the gap always being **EVEN** (pairs of whole
 * stripes, no half-stripe). The watermark ball, for its part, does not
 * support line repetition : it is redrawn as a
 * per-list image (hsBackdropBuild below).
 *
 * TRAPS PAID (switch to the engine) :
 *   - C3D_TexInit REQUIRES pow2 (citro3d checks w & (w-1)) : the old
 *     240×318 returned false, so Init() systematically failed and
 *     the presenter's scores branch NEVER ran. Textures
 *     256×256 — the exact dimensions of the cooker (bg_cook_3ds.c) — with
 *     content on the left 240 columns (srcW 240 = never
 *     columns 240..255, never sampled at FILTER NEAREST).
 *   - the GPU reads tex.data : the old `px` buffer (linearMemAlign aside)
 *     was never seen by the texture. px = tex.data, and Exit no longer does
 *     more than C3D_TexDelete (citro3d allocated it itself, on the linear
 *     heap, like the presenter's atlas and grid).
 *   - CPU write → texture = MORTON swizzle per 8×8 block, like
 *     the atlas (gpu_render_3ds.c L180) and the cooker (bg_cook_3ds.c
 *     L178-189) ; texel row y ↔ v = 1 - y/texH (« top >
 *     bottom » convention, cf. layout_engine_3ds.h).
 *   - the BG3 capture is compared to the previous one (ref. L510-512) :
 *     without that, the first capture is made with the mirror palette of
 *     the previous state (it is only refreshed at scene render) and
 *     the false tint would be frozen forever.
 *
 * Engine conventions taken up here : canvas centered by LvDraw (ox 72
 * top / 32 bottom — the two LCDs share their center, never a common ox),
 * composition base → fill → images → pieces. The presenter
 * calls Draw in the C3D frame, after GpuRender_BeginFrame()/
 * C2D_Prepare(), with the vanilla scene NOT rendered : a layout
 * replaces it entirely (PortRenderBegin ppu.c L1145).
 *
 * The OBJ layer (dialogs centered at (h-160)/2, name entry
 * arrows) remains the presenter's : this module only lays down background + bars +
 * text. It draws in canvas coordinates and does not know the screens.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>
#include <math.h>

#include "high_scores_layout_3ds.h"
#include "layout_engine_3ds.h"

/* --- Game API (like layouts.c, provided by the common port) ------------- */

extern void PortCaptureBgMap(int bg, int mapX, int w, int h, uint32_t *out);
extern int PortHighScoreNameEntryRow(void); /* high_scores.c (EU-patched) */

/* --- Static state, sScoreGap/sScoreTop model from layouts.c L412-413 ---- */

const uint8_t hsScoreGaps[HS_SCORE_GAPS_COUNT] = {40, 54, 70, 86, 102, 118, 134};

static int sScoreGap;    /* lines added to each separator (EVEN, 0..24) */
static int sScoreTop[2]; /* canvas y of each list : [0]=Ruby, [1]=Sapphire */

/* --- Backgrounds : one texture per list ---------------------------------
 * C3D_TexInit REJECTS non-pow2 (citro3d) : 256×256, the cooker's
 * dimensions — morton 8×8 verified on screen. RGBA8 : ARGB colors already
 * composited by PortCaptureBgMap.
 */
#define HS_BACK_W 240              /* usable width of a list */
#define HS_TEX_W  256              /* pow2 ≥ HS_BACK_W */
#define HS_TEX_H  256              /* pow2 ≥ listH of the 448 canvas (192) */

/* Map X of each list on the game's 512 px backgrounds : Ruby at 0, Sapphire at
 * 240 (= 0xF0, the gScrollXOffset that high_scores.c sets when entering on
 * Sapphire ; patches.json does not patch this constant, so it is the original
 * game's). ScoreListPieces (layouts.c L666-667) receives `bgX` =
 * « map x of the left edge, plus 1 » (jvppbport.h L100) : the engine sets
 * HOFS = bgX - 1. The PortCaptureBgMap capture, for its part, takes the map X WITHOUT
 * the +1 — a one-pixel shift would slide the first column of the
 * neighbouring list into the capture. A single constant, +1 at the time of the
 * piece : capture and segments cannot diverge.
 */
#define HS_LIST_MAP_X(list) ((list) * HS_BACK_W)

typedef struct HsTex
{
    C3D_Tex tex;
    uint32_t *px;   /* = tex.data, in MORTON (the GPU does not read linear) */
    bool ready;
} HsTex;

static HsTex sBack[2];  /* redrawn BG3 backgrounds (listH lines) */
static bool sInited;

/* Morton 8×8 (bits x0,y0,x1,y1,x2,y2) — same order as the atlas
 * (gpu_render_3ds.c L180) and the cooker (bg_cook_3ds.c L178-189). */
static unsigned hsMorton(int x, int y)
{
    return (unsigned)((x & 1) | ((y & 1) << 1) | ((x & 2) << 1)
                      | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3));
}

/* Texel (x,y) of the morton texture : 8×8 block = 64 words, blocks in rows. */
_Static_assert(HS_TEX_W % 8 == 0 && HS_TEX_H % 8 == 0,
               "hsTexGet/hsTexPut = 8×8 morton blocks");
static uint32_t hsTexGet(const uint32_t *tex, int x, int y)
{
    return tex[((unsigned)(y >> 3) * (HS_TEX_W / 8) + (unsigned)(x >> 3)) * 64
               + hsMorton(x, y)];
}

static void hsTexPut(uint32_t *tex, int x, int y, uint32_t c)
{
    tex[((unsigned)(y >> 3) * (HS_TEX_W / 8) + (unsigned)(x >> 3)) * 64
        + hsMorton(x, y)] = c;
}

/* CPU → GPU cache flush on the `lines` valid lines (stopped at the
 * 8-line morton block) : CPU write, the GX reads from physical
 * memory (presenter_3ds.c). */
static void hsTexUpload(HsTex *t, int lines)
{
    if (!t->ready)
        return;
    lines = (lines + 7) & ~7;
    svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (uintptr_t)t->px,
                             (size_t)HS_TEX_W * (size_t)lines * 4);
}

static bool hsTexMake(HsTex *t)
{
    if (!C3D_TexInit(&t->tex, HS_TEX_W, HS_TEX_H, GPU_RGBA8))
        return false;
    /* 1:1 everywhere (240 → 240, listH → listH) : NEAREST, sharp, and no
     * blending with column 240 at the right edge. */
    C3D_TexSetFilter(&t->tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&t->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    t->px = (uint32_t *)t->tex.data;   /* the GPU reads HERE (cf. header) */
    if (!t->px)
    {
        C3D_TexDelete(&t->tex);
        return false;
    }
    t->ready = true;
    return true;
}

bool HighScoresLayout_Init(void)
{
    int i;

    if (sInited)
        return true;
    for (i = 0; i < 2; i++)
        if (!hsTexMake(&sBack[i]))
        {
            HighScoresLayout_Exit();
            return false; /* OOM → presenter's per-tile fallback */
        }
    sInited = true;
    return true;
}

void HighScoresLayout_Exit(void)
{
    int i;

    for (i = 0; i < 2; i++)
    {
        if (sBack[i].ready)
        {
            C3D_TexDelete(&sBack[i].tex);   /* citro3d allocated tex.data */
            sBack[i].ready = false;
            sBack[i].px = NULL;
        }
    }
    sInited = false;
}

/* --- Compute : geometry (mirror of ScoreLayout L644-663) ----------------- */

bool HighScoresLayout_Compute(HighScoresLayout3ds *out, int w, int h,
                              int nameEntryList)
{
    /* Default (canvas too small) : degraded rendering at gap 0. */
    memset(out, 0, sizeof(*out));
    out->canvasW = w;
    out->canvasH = h;
    out->x = (w - HS_LIST_W) / 2;
    out->gap = 0;
    out->touch = h > 2 * HS_LIST_H + HS_PANEL_GAP; /* big canvas → touch screen */
    out->top = out->touch ? HS_TOUCH_TOP : HS_MARGIN;

    int natural = 2 * HS_LIST_H + HS_PANEL_GAP;
    int gaps = 2 * HS_SCORE_GAPS_COUNT;
    /* Even : the separators repeat pairs of whole stripes. */
    int gap = ((h - out->top - HS_MARGIN - natural) / gaps) & ~1;
    bool ok = true;

    if (h - out->top - HS_MARGIN < natural)
    {
        gap = 0;    /* not even the natural height : degraded */
        ok = false;
    }
    if (gap < 0)
        gap = 0;
    if (gap > HS_MAX_GAP)
        gap = HS_MAX_GAP;

    out->gap = gap;
    out->listH = HS_LIST_H + gap * gaps / 2;
    /* What remains above and below the two lists. */
    out->top += (h - out->top - HS_MARGIN - (natural + gap * gaps)) / 2;
    out->listTop[0] = out->top;
    out->listTop[1] = out->top + out->listH + HS_PANEL_GAP;
    sScoreGap = out->gap;   /* SourceLine / ListPieces read sScoreGap */
    sScoreTop[0] = out->listTop[0];
    sScoreTop[1] = out->listTop[1];

    /* Name entry window : ±16 lines around the row (L696-714). */
    out->nameEntryFrom = 0;
    out->nameEntryTo = HS_LIST_H;
    out->nameEntryShift = 0;
    if (nameEntryList == 0 || nameEntryList == 1)
    {
        int row = PortHighScoreNameEntryRow();

        if (row < 0 || row > HS_SCORE_GAPS_COUNT)
            row = 0;
        int from = row == 0 ? 0 : hsScoreGaps[row - 1] + 2;
        int to = row < HS_SCORE_GAPS_COUNT ? hsScoreGaps[row] : HS_LIST_H;

        out->nameEntryShift = row * gap; /* each separator above is gap lines higher */
        out->nameEntryFrom = from - 16 < 0 ? 0 : from - 16;
        out->nameEntryTo = to + 16 > HS_LIST_H ? HS_LIST_H : to + 16;
    }
    return ok;
}

/* --- SourceLine (exact mirror of ScoreSourceLine L439-456) -------------- */

int HighScoresLayout_SourceLine(int y, int gap)
{
    int i, from = 0;

    for (i = 0; i < HS_SCORE_GAPS_COUNT; i++)
    {
        int to = hsScoreGaps[i];

        if (y < to - from)
            return from + y;
        y -= to - from;
        if (y < 2 + gap)
            return to + (y & 1); /* separator : the 2 alternating lines */
        y -= 2 + gap;
        from = to + 2;
    }
    return from + y;
}

/* --- ListPieces (exact mirror of ScoreListPieces L416-435) ----------------
 * `srcX` (HS_LIST_MAP_X : 0 / 240, the list's map column) and `layers`
 * (LV_LAYER_BG(2)) are not about geometry : they are used by the
 * caller when it translates the segments into engine pieces ; the .c
 * ignores them.
 */
int HighScoresLayout_ListPieces(const HighScoresLayout3ds *l, int list,
                                int srcX, int layers, HsPiece3ds *pieces)
{
    (void)srcX;
    (void)layers;
    int n = 0, i, from = 0, y = l->listTop[list];

    for (i = 0; i <= HS_SCORE_GAPS_COUNT; i++)
    {
        int to = i < HS_SCORE_GAPS_COUNT ? hsScoreGaps[i] : HS_LIST_H;

        pieces[n].srcY = from;
        pieces[n].h = to - from;
        pieces[n].dh = to - from;
        pieces[n].dstY = y;
        y += to - from;
        n++;
        if (i == HS_SCORE_GAPS_COUNT)
            break;
        /* Separator : 2 source lines stretched to 2 + gap (y & 1 in
         * SourceLine alternates them — the engine repeats the 2-line
         * block, same result). */
        pieces[n].srcY = hsScoreGaps[i];
        pieces[n].h = 2;
        pieces[n].dh = 2 + sScoreGap;
        pieces[n].dstY = y;
        y += 2 + sScoreGap;
        n++;
        from = to + 2;
    }
    return n;
}

/* --- Redrawn BG3 background (mirror of ScoreBackdrop L497-640) ----------------
 * The game draws the ball INSIDE the BG3 stripes : repeating lines would
 * cut it into stair steps. We capture the list's BG3, derive from it per
 * stripe color its darkened tint under the ball (the most
 * frequent), then recompose the image : stripes of the source line
 * (spread like the text), ball sampled bilinearly around
 * its centre column, line 150 (GBA end of list) placed at the end of the image
 * so that the bottom cut of the ball stays under the list.
 *
 * Returns true if the background has just been (re)made in `out` (= tex.data,
 * written in morton) : the caller must then flush the cache.
 */
#define HS_SHADE_N 64 /* stripe colors tracked per list */

typedef struct HsBackdrop
{
    uint32_t stripe[HS_SHADE_N]; /* flat color of each stripe */
    uint32_t dark[HS_SHADE_N];   /* its tint under the ball */
    uint16_t shade[160 * HS_BACK_W]; /* darkening from 0 to 256 per pixel */
    uint32_t src[160 * HS_BACK_W];   /* BG3 capture of the list */
    uint32_t last[160 * HS_BACK_W];  /* previous capture (ref. L510) */
    int stripes;
    int lastH;
} HsBackdrop;

static HsBackdrop sBd[2];

/* t of 256, from a to b (Mix of layouts.c L471-482). */
static uint32_t hsMix(uint32_t a, uint32_t b, int t)
{
    uint32_t out = 0xFF000000;
    int k;

    for (k = 0; k < 24; k += 8)
    {
        int ca = (a >> k) & 0xFF, cb = (b >> k) & 0xFF;

        out |= (uint32_t)(ca + (cb - ca) * t / 256) << k;
    }
    return out;
}

static int hsColorDistance(uint32_t a, uint32_t b)
{
    int k, d = 0;

    for (k = 0; k < 24; k += 8)
    {
        int c = (int)((a >> k) & 0xFF) - (int)((b >> k) & 0xFF);

        d += c * c;
    }
    return d;
}

static bool hsBackdropBuild(int list, int listH, uint32_t *out)
{
    HsBackdrop *bd = &sBd[list];
    const uint32_t *s = bd->src;
    float scale = (float)listH / HS_LIST_H;
    int x, y, i;

    /* BG3 capture of the list (list's map X, game's vertical scroll). */
    PortCaptureBgMap(3, HS_LIST_MAP_X(list), HS_BACK_W, 160, bd->src);
    /* Ref. L510-512 : nothing to redo if neither the geometry nor the content
     * has moved (mirror palette included — it is only refreshed at the
     * render of a scene, cf. header). */
    if (listH == bd->lastH && memcmp(bd->src, bd->last, sizeof(bd->src)) == 0)
        return false;
    memcpy(bd->last, bd->src, sizeof(bd->src));
    bd->lastH = listH;

    /* Stripes : color of the column without the ball ; tint under the ball
     * = the most frequent of the line's other colors (L516-556). */
    {
        static uint32_t seen[HS_SHADE_N][8];
        static int seenCount[HS_SHADE_N][8];

        bd->stripes = 0;
        memset(seenCount, 0, sizeof(seenCount));
        for (y = 0; y < 160; y++)
        {
            uint32_t plain = s[y * HS_BACK_W + HS_BALL_PLAIN_X];
            int slot;

            for (slot = 0; slot < bd->stripes && bd->stripe[slot] != plain; slot++)
                ;
            if (slot == bd->stripes)
            {
                if (slot == HS_SHADE_N)
                    continue;
                bd->stripe[bd->stripes++] = plain;
            }
            for (x = HS_BALL_X0; x < HS_BALL_X1; x++)
            {
                uint32_t c = s[y * HS_BACK_W + x];
                int k;

                if (c == plain)
                    continue;
                for (k = 0; k < 8 && seenCount[slot][k] && seen[slot][k] != c; k++)
                    ;
                if (k < 8)
                    seen[slot][k] = c, seenCount[slot][k]++;
            }
        }
        for (i = 0; i < bd->stripes; i++)
        {
            int k, best = 0;

            bd->dark[i] = bd->stripe[i];
            for (k = 0; k < 8; k++)
                if (seenCount[i][k] > best)
                    best = seenCount[i][k], bd->dark[i] = seen[i][k];
        }
    }

    /* Darkening of each pixel (0..256) : how far it left
     * its line's color towards that color's tint (L559-580). */
    for (y = 0; y < 160; y++)
    {
        uint32_t plain = s[y * HS_BACK_W + HS_BALL_PLAIN_X];
        int slot;

        for (slot = 0; slot < bd->stripes && bd->stripe[slot] != plain; slot++)
            ;
        for (x = 0; x < HS_BACK_W; x++)
        {
            uint32_t c = s[y * HS_BACK_W + x];
            uint32_t d = slot < bd->stripes ? bd->dark[slot] : plain;
            int full = hsColorDistance(plain, d), t = 0, k;

            if (x >= HS_BALL_X0 && x < HS_BALL_X1 && c != plain && full)
            {
                for (k = 0; k < 24; k += 8)
                    t += ((int)((plain >> k) & 0xFF) - (int)((c >> k) & 0xFF))
                         * ((int)((plain >> k) & 0xFF) - (int)((d >> k) & 0xFF));
                t = t * 256 / full;
                t = t < 0 ? 0 : t > 256 ? 256 : t;
            }
            bd->shade[y * HS_BACK_W + x] = (uint16_t)t;
        }
    }

    /* The image : stripes of the source line spread out, bilinear ball,
     * its line 150 placed at the end of the image (L585-639) — written
     * directly into the texture, in morton (cf. header). */
    if (scale > HS_BALL_MAX_SCALE)
        scale = HS_BALL_MAX_SCALE;
    for (y = 0; y < listH; y++)
    {
        int line = HighScoresLayout_SourceLine(y, sScoreGap);
        uint32_t plain = s[line * HS_BACK_W + HS_BALL_PLAIN_X], d = plain;
        float by = HS_LIST_H - (listH - y) / scale;
        int y0 = (int)floorf(by), ty = (int)((by - y0) * 256);
        int slot;

        for (slot = 0; slot < bd->stripes && bd->stripe[slot] != plain; slot++)
            ;
        if (slot < bd->stripes)
            d = bd->dark[slot];
        else
        {
            /* A color never covered by the ball on GBA : the
             * nearest's tint, shifted by the difference. */
            int k, best = -1, bestD = 0;

            for (k = 0; k < bd->stripes; k++)
                if (best < 0 || hsColorDistance(plain, bd->stripe[k]) < bestD)
                    best = k, bestD = hsColorDistance(plain, bd->stripe[k]);
            if (best >= 0)
            {
                d = 0xFF000000;
                for (k = 0; k < 24; k += 8)
                {
                    int c = (int)((plain >> k) & 0xFF) + (int)((bd->dark[best] >> k) & 0xFF)
                            - (int)((bd->stripe[best] >> k) & 0xFF);

                    d |= (uint32_t)(c < 0 ? 0 : c > 255 ? 255 : c) << k;
                }
            }
        }
        for (x = 0; x < HS_BACK_W; x++)
        {
            float bx = HS_BALL_CX + (x - HS_BALL_CX) / scale;
            int x0 = (int)floorf(bx), tx = (int)((bx - x0) * 256), t = 0, j;

            if (x < HS_BALL_X0 - 40 || x >= HS_BALL_X1)
            {
                hsTexPut(out, x, y, s[line * HS_BACK_W + x]);
                continue; /* the frame, and the stripes left of the ball */
            }
            /* Bilinear : the 4 GBA pixels around (bx, by). */
            for (j = 0; j < 4; j++)
            {
                int sx = x0 + (j & 1), sy = y0 + (j >> 1);
                int w = ((j & 1) ? tx : 256 - tx) * ((j >> 1) ? ty : 256 - ty) >> 8;

                if (sx >= HS_BALL_X0 && sx < HS_BALL_X1 && sy >= 0 && sy < 160)
                    t += bd->shade[sy * HS_BACK_W + sx] * w;
            }
            hsTexPut(out, x, y, hsMix(plain, d, t >> 8));
        }
    }
    return true;
}

/* --- Draw : ONE table (mirror of ScoreLayout L644-726) ---------------------- */

/* Flat fill (SetRect of the field select L69-74) : color in 0xAARRGGBB, the
 * engine swaps R↔B (lvArgb) before C2D. */
static void hsSetRect(LvImage *im, int x, int y, int w, int h, uint32_t color)
{
    *im = (LvImage){ .pixels = NULL, .color = color, .w = (int16_t)w,
                     .h = (int16_t)h, .dx = (int16_t)x, .dy = (int16_t)y,
                     .brightness = 256 };
}

/* Frame color read from the background (pixel (0,4) = grey, (236,4) = black) :
 * a zero capture (BG3 masked in DISPCNT, cf. PortCaptureBgMap)
 * falls back to the flat fill the old module had. */
static uint32_t hsFrameColor(int list, int x)
{
    uint32_t c = hsTexGet(sBack[list].px, x, HS_BAR_H);

    if (!(c >> 24))
        c = x == 0 ? 0xFF42324Au : 0xFF000000u;
    return c;
}

bool HighScoresLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    static LvPiece sPieces[2 * HS_PIECES_PER_LIST];
    static LvImage sImages[1 + 2 + 2 * 3]; /* flat fill + 2 backgrounds + 6 bars (L647) */
    HighScoresLayout3ds l;
    LvLayout layout;
    int rebuilt[2];
    int i, p, n = 0, np, k = 0;

    if (!sInited)
        return false; /* OOM at init : the presenter keeps its default rendering */
    if (!HighScoresLayout_Compute(&l, LV_CANVAS_W, LV_CANVAS_H, -1))
        return false; /* canvas too short : vanilla scene */

    /* shortcut: the backgrounds only hold HS_TEX_H lines ; at max gap the
     * list would be 318 lines (710 px canvas) — the 448 canvas
     * gives 192. When: if LV_CANVAS_H exceeds ~460. */
    if (l.listH > HS_TEX_H)
        return false;

    /* 2 redrawn backgrounds (L668-672), rebuild only if the content has
     * moved ; Sapphire's tint right behind, AS LONG AS the texture
     * has not been flushed (L673-682). */
    for (i = 0; i < 2; i++)
        rebuilt[i] = hsBackdropBuild(i, l.listH, sBack[i].px);
    if (rebuilt[1])
    {
        uint32_t grey = hsTexGet(sBack[0].px, 0, HS_BAR_H);
        uint32_t other = hsTexGet(sBack[1].px, 0, HS_BAR_H);

        if (other != grey)
            for (p = 0; p < l.listH; p++)
                for (i = 0; i < HS_BACK_W; i++)
                    if (hsTexGet(sBack[1].px, i, p) == other)
                        hsTexPut(sBack[1].px, i, p, grey);
    }
    for (i = 0; i < 2; i++)
        if (rebuilt[i])
            hsTexUpload(&sBack[i], l.listH);

    /* images[0] : the dark grey around the lists, instead of their
     * stripes (L722) — read from Ruby's background. */
    hsSetRect(&sImages[n++], 0, 0, LV_CANVAS_W, LV_CANVAS_H,
              hsFrameColor(0, 0));

    /* images[1..2] : the 2 backgrounds, at (x, listTop[i]) (L671). */
    for (i = 0; i < 2; i++)
    {
        sImages[n] = (LvImage){
            .w = HS_LIST_W, .h = (int16_t)l.listH,
            .dx = (int16_t)l.x, .dy = (int16_t)l.listTop[i],
            .dw = HS_LIST_W, .dh = (int16_t)l.listH,
            .brightness = 256,
            .srcTex = &sBack[i].tex,
            .srcX = 0, .srcY = 0, .srcW = HS_LIST_W, .srcH = (int16_t)l.listH,
        };
        n++;
    }

    /* images[3..8] : top = grey, bottom = black framed by grey, width
     * 240 - HS_BAR_H - HS_BAR_INNER (L683-695) — colors read from the
     * background itself (after tinting, both lists are Ruby's grey). */
    for (i = 0; i < 2; i++)
    {
        uint32_t grey = hsFrameColor(i, 0);
        uint32_t black = hsFrameColor(i, HS_BACK_W - HS_BAR_H);
        int bottom = l.listTop[i] + l.listH;

        hsSetRect(&sImages[n++], l.x, l.listTop[i] - HS_BAR_H,
                  HS_LIST_W, HS_BAR_H, grey);
        hsSetRect(&sImages[n++], l.x, bottom, HS_LIST_W, HS_BAR_H, grey);
        hsSetRect(&sImages[n++], l.x + HS_BAR_H, bottom,
                  HS_LIST_W - HS_BAR_H - HS_BAR_INNER, HS_BAR_INNER, black);
    }

    /* pieces : the text segments of the 2 lists (L666-667) — the list's
     * BG2, filled over the background, map column = HS_LIST_MAP_X(i),
     * bgX = mapX + 1 (the engine sets HOFS = mapX). */
    for (i = 0; i < 2; i++)
    {
        HsPiece3ds hp[HS_PIECES_PER_LIST];

        np = HighScoresLayout_ListPieces(&l, i, HS_LIST_MAP_X(i),
                                         LV_LAYER_BG(2), hp);
        if (np > HS_PIECES_PER_LIST)
            return false; /* guard rail : sPieces[2 × HS_PIECES_PER_LIST] */
        for (p = 0; p < np; p++, k++)
            sPieces[k] = (LvPiece){ 0, (int16_t)hp[p].srcY, HS_LIST_W,
                                    (int16_t)hp[p].h, (int16_t)l.x,
                                    (int16_t)hp[p].dstY,
                                    (uint8_t)LV_LAYER_BG(2),
                                    1 /* fillUnder */, 0,
                                    (int16_t)(HS_LIST_MAP_X(i) + 1), 0,
                                    (int16_t)hp[p].dh };
    }

    layout = (LvLayout){
        .fillBg = -1, .fillX = 0, .fillY = 0, .fillW = 0, .fillH = 0,
        .image = NULL,
        /* no `fromScreen` image : the text arrives via the pieces. */
        .screenLayers = 0,
        .pieceCount = k, .pieces = sPieces,
        .imageCount = n, .images = sImages,
        .tileCount = 0, .tiles = NULL,
    };
    /* The OBJ (dialogs centered at (h-160)/2, name entry window :
     * row PortHighScoreNameEntryRow() shifted by nameEntryShift) stays with
     * the presenter — cf. the module's header. */
    return LvDraw(&layout, top, bot);
}
