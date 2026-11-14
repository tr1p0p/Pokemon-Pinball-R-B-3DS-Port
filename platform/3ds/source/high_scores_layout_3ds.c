/*
 * high_scores_layout_3ds.c — écran High Scores, deux listes empilées
 * (lane R3c, arch/11 §3, jalon 0.7).
 *
 * MIROIR de JVPPBPort `src/layouts.c` L384-726 (ScoreLayout, ScoreListPieces,
 * ScoreSourceLine, ScoreBackdrop). Sur le GBA-port, le jeu garde les deux
 * listes côte à côte sur des fonds 512 px (Ruby à map x 0, Sapphire à
 * map x 240) et fait défiler entre elles ; ici les deux sont affichées en
 * même temps, **Ruby au-dessus de Sapphire**, chacune sur son propre fond
 * BG3 redessiné (ballon rééchantillonné bilinéairement), le défilement du
 * jeu étant ignoré. Le footer (PRESS START TRANS : transmission link) est
 * omis — le port n'a pas de câble link.
 *
 * Étirement : les rangées sont écartées en répétant deux lignes des bandes
 * rayées (sous la rangée 1ère place, puis dans chaque séparateur), le gap
 * étant toujours **PAIR** (paires de rayures entières, pas de demi-rayure).
 * Le ballon du filigrane, lui, ne supporte pas la répétition de lignes : il
 * est redessiné comme une image par liste (ScaleBackdrop ci-dessous).
 *
 * Conventions citro2d du présentateur (presenter_3ds.c) reprises ici sans
 * le toucher : textures en heap linéaire + svcStoreProcessDataCache avant
 * le rendu (GX ne suit pas les adresses .bss), sous-textures orientées
 * « top > bottom » (ligne texel = (1 - v) * h), quads C2D_DrawImageAt /
 * C2D_DrawRectSolid en coordonnées canvas. Le présentateur doit avoir
 * commence sa scène sur la cible avant d'appeler HighScoresLayout_Draw.
 * La couche OBJ (dialogues / flèches de saisie de nom) reste du
 * présentateur : ce module ne dessine que fond + barres + texte BG2.
 */

#include <3ds.h>
#include <citro2d.h>
#include <string.h>
#include <math.h>

#include "high_scores_layout_3ds.h"

/* --- API jeu (comme layouts.c, fourni par le port commun) --------------- */

extern void PortCaptureBgMap(int bg, int mapX, int w, int h, uint32_t *out);
extern int PortHighScoreNameEntryRow(void); /* high_scores.c (patché EU) */

/* --- État statique, modèle sScoreGap/sScoreTop de layouts.c L412-413 ---- */

const uint8_t hsScoreGaps[HS_SCORE_GAPS_COUNT] = {40, 54, 70, 86, 102, 118, 134};

static int sScoreGap;    /* lignes ajoutées à chaque séparateur (PAIR, 0..24) */
static int sScoreTop[2]; /* y canvas de chaque liste : [0]=Ruby, [1]=Sapphire */

/* --- Textures tampon -----------------------------------------------------
 * Deux images de fond 240 × HS_MAX_LIST_H (le ballon y est posé une fois
 * par géométrie) + deux captures BG2 240 × HS_LIST_H pour le texte, en
 * heap linéaire (cache nettoyé avant chaque rendu — cf. entête).
 * RGBA8 (GPU_RGBA8) : couleurs ARGB déjà composites par PortCaptureBgMap.
 */
#define HS_BACK_W 240
#define HS_TEX_H  HS_MAX_LIST_H /* 150 + 24*7 = 318 → texture 512 alignée */

/* Map X de chaque liste sur les fonds 512 px du jeu : Ruby à 0, Sapphire à
 * 240 (= 0xF0, le gScrollXOffset que high_scores.c pose en entrant sur
 * Sapphire ; patches.json L16-27 ne patche pas cette constante, c'est donc
 * celle du jeu d'origine). ScoreListPieces (layouts.c L666-667) reçoit le
 * bgX du moteur, défini comme « map x du bord gauche, moins 1 »
 * (jvppbport.h L100) : 0+1 / 240+1. La capture PortCaptureBgMap, elle, prend
 * la map X SANS le +1 — le décalage d'un pixel ferait glisser la première
 * colonne de la liste voisine dans la capture (texte de la mauvaise liste).
 * Une seule constante pour la capture et pour les tronçons : ils ne
 * peuvent pas diverger.
 */
#define HS_LIST_MAP_X(list) ((list) * HS_BACK_W)

typedef struct HsTex
{
    C3D_Tex tex;
    uint32_t *px;   /* heap linéaire, HS_BACK_W × HS_TEX_H */
    int h;          /* lignes valides (listH ou HS_LIST_H) */
    bool ready;
} HsTex;

static HsTex sBack[2];  /* fonds BG3 redessinés (listH lignes) */
static HsTex sText[2];  /* texte BG2 capturé (HS_LIST_H lignes) */
static bool sInited;

/* Ligne 0 = haut de la texture ; subtex orienté « top > bottom » comme
 * bg_cook_3ds.c (ligne texel = (1 - v) * texH). */
static void hsTexUpload(HsTex *t, int lines)
{
    if (!t->ready)
        return;
    t->h = lines;
    /* écriture CPU → nettoyage cache avant le DMA GPU (presenter_3ds.c).
     * Seulement les `lines` lignes valides que l'appelant vient d'écrire :
     * les textures de texte ne remplissent que HS_LIST_H lignes — flushing
     * toute la texture (318 lignes) lirait de la mémoire non initialisée à
     * chaque frame. */
    svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (uintptr_t)t->px,
                             HS_BACK_W * lines * 4);
}

static bool hsTexMake(HsTex *t)
{
    if (!C3D_TexInit(&t->tex, HS_BACK_W, HS_TEX_H, GPU_RGBA8))
        return false;
    C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&t->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    t->px = (uint32_t *)linearMemAlign(HS_BACK_W * HS_TEX_H * 4, 128);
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
        if (!hsTexMake(&sBack[i]) || !hsTexMake(&sText[i]))
        {
            HighScoresLayout_Exit();
            return false; /* OOM → repli par-tuile du présentateur */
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
            C3D_TexDelete(&sBack[i].tex);
            if (sBack[i].px)
                linearFree(sBack[i].px);
            sBack[i].ready = false;
        }
        if (sText[i].ready)
        {
            C3D_TexDelete(&sText[i].tex);
            if (sText[i].px)
                linearFree(sText[i].px);
            sText[i].ready = false;
        }
    }
    sInited = false;
}

/* --- Compute : géométrie (miroir ScoreLayout L644-663) ------------------- */

bool HighScoresLayout_Compute(HighScoresLayout3ds *out, int w, int h,
                              int nameEntryList)
{
    /* Par défaut (canvas trop petit) : rendu dégradé à gap 0. */
    memset(out, 0, sizeof(*out));
    out->canvasW = w;
    out->canvasH = h;
    out->x = (w - HS_LIST_W) / 2;
    out->gap = 0;
    out->touch = h > 2 * HS_LIST_H + HS_PANEL_GAP; /* gros canvas → écran tactile */
    out->top = out->touch ? HS_TOUCH_TOP : HS_MARGIN;

    int natural = 2 * HS_LIST_H + HS_PANEL_GAP;
    int gaps = 2 * HS_SCORE_GAPS_COUNT;
    /* Pair : les séparateurs répètent des paires de rayures entières. */
    int gap = ((h - out->top - HS_MARGIN - natural) / gaps) & ~1;
    bool ok = true;

    if (h - out->top - HS_MARGIN < natural)
    {
        gap = 0;    /* pas même la hauteur naturelle : dégradé */
        ok = false;
    }
    if (gap < 0)
        gap = 0;
    if (gap > HS_MAX_GAP)
        gap = HS_MAX_GAP;

    out->gap = gap;
    out->listH = HS_LIST_H + gap * gaps / 2;
    /* Ce qui reste au-dessus et en dessous des deux listes. */
    out->top += (h - out->top - HS_MARGIN - (natural + gap * gaps)) / 2;
    out->listTop[0] = out->top;
    out->listTop[1] = out->top + out->listH + HS_PANEL_GAP;
    sScoreGap = out->gap;   /* SourceLine / ListPieces lisent sScoreGap */
    sScoreTop[0] = out->listTop[0];
    sScoreTop[1] = out->listTop[1];

    /* Fenêtre de saisie de nom : ±16 lignes autour de la rangée (L696-714). */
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

        out->nameEntryShift = row * gap; /* chaque séparateur au-dessus est gap lignes plus haut */
        out->nameEntryFrom = from - 16 < 0 ? 0 : from - 16;
        out->nameEntryTo = to + 16 > HS_LIST_H ? HS_LIST_H : to + 16;
    }
    return ok;
}

/* --- SourceLine (miroir exact de ScoreSourceLine L439-456) -------------- */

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
            return to + (y & 1); /* séparateur : les 2 lignes alternées */
        y -= 2 + gap;
        from = to + 2;
    }
    return from + y;
}

/* --- ListPieces (miroir ScoreListPieces L416-435) ------------------------
 * `srcX` (HS_LIST_MAP_X : 0 / 240, colonne map BG2 de la liste) et
 * `layers` (PORT_LAYER_BG(2)) ne concernent pas la géométrie : ils sont
 * utilisés par l'appelant quand il soumet les tronçons au moteur ; le .c
 * les ignore.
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
        /* Séparateur : 2 lignes sources étirées à 2 + gap (y & 1 dans
         * SourceLine les alterne). */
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

/* --- Fond BG3 redessiné (miroir ScoreBackdrop L497-640) ------------------
 * Le jeu dessine le ballon DANS les rayures du BG3 : répéter des lignes le
 * découperait en marches d'escalier. On capture le BG3 de la liste, on en
 * tire par couleur de rayure sa teinte assombrie sous le ballon (la plus
 * fréquente), puis on recompose l'image : rayures de la ligne source
 * (étalées comme le texte), ballon échantillonné bilinéairement autour de
 * sa colonne centrale, ligne 150 (fin de liste GBA) posée en fin d'image
 * pour que la coupe du bas du ballon reste sous la liste.
 */
#define HS_SHADE_N 64 /* couleurs de rayure suivies par liste */

typedef struct HsBackdrop
{
    uint32_t stripe[HS_SHADE_N]; /* couleur unie de chaque rayure */
    uint32_t dark[HS_SHADE_N];   /* sa teinte sous le ballon */
    uint16_t shade[160 * HS_BACK_W]; /* assombrissement de 0 à 256 par pixel */
    uint32_t src[160 * HS_BACK_W];   /* capture BG3 de la liste */
    int stripes;
    int lastH;
} HsBackdrop;

static HsBackdrop sBd[2];

/* t de 256, de a vers b (MiX de layouts.c L471-482). */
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

static void hsBackdropBuild(int list, int listH, uint32_t *out)
{
    HsBackdrop *bd = &sBd[list];
    const uint32_t *s = bd->src;
    float scale = (float)listH / HS_LIST_H;
    int x, y, i;

    /* Capture BG3 de la liste (map X de la liste, scroll vertical du jeu). */
    PortCaptureBgMap(3, HS_LIST_MAP_X(list), HS_BACK_W, 160, bd->src);
    if (listH == bd->lastH)
        return; /* même géométrie : l'image est déjà faite */
    bd->lastH = listH;

    /* Rayures : couleur de la colonne sans ballon ; teinte sous le ballon
     * = la plus fréquente des autres couleurs de la ligne (L516-556). */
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

    /* Assombrissement de chaque pixel (0..256) : à quel point il a quitté
     * la couleur de sa ligne vers la teinte de cette couleur (L559-580). */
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

    /* L'image : rayures de la ligne source étalées, ballon bilinéaire,
     * sa ligne 150 posée en fin d'image (L585-639). */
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
            /* Une couleur jamais couverte par le ballon sur GBA : la
             * teinte de la plus proche, déplacée de la différence. */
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
                out[y * HS_BACK_W + x] = s[line * HS_BACK_W + x];
                continue; /* le cadre, et les rayures à gauche du ballon */
            }
            /* Bilinéaire : les 4 pixels GBA autour de (bx, by). */
            for (j = 0; j < 4; j++)
            {
                int sx = x0 + (j & 1), sy = y0 + (j >> 1);
                int w = ((j & 1) ? tx : 256 - tx) * ((j >> 1) ? ty : 256 - ty) >> 8;

                if (sx >= HS_BALL_X0 && sx < HS_BALL_X1 && sy >= 0 && sy < 160)
                    t += bd->shade[sy * HS_BACK_W + sx] * w;
            }
            out[y * HS_BACK_W + x] = hsMix(plain, d, t >> 8);
        }
    }
}

/* --- Draw ---------------------------------------------------------------- */

/* Quad plein écran (couleur unie) ou sous-rect de texture, coords canvas. */
static void hsImage(const HsTex *t, int sx, int sy, int sw, int sh,
                    int dx, int dy, int dw, int dh)
{
    C2D_Image img;
    Tex3DS_SubTexture sub;

    /* Subtex orientée « top > bottom » (bg_cook_3ds.c L300-308) :
     * ligne texel = (1 - v) * texH. */
    sub = (Tex3DS_SubTexture){
        (u16)sw, (u16)sh,
        (float)sx / (float)HS_BACK_W,
        1.0f - (float)sy / (float)HS_TEX_H,
        (float)(sx + sw) / (float)HS_BACK_W,
        1.0f - (float)(sy + sh) / (float)HS_TEX_H,
    };
    img.tex = (C3D_Tex *)&t->tex; /* citro2d ne modifie pas la texture */
    img.subtex = &sub;
    C2D_DrawImageAt(img, (float)dx, (float)dy, 0.5f, NULL,
                    (float)dw / (float)sw, (float)dh / (float)sh);
}

void HighScoresLayout_Draw(const HighScoresLayout3ds *l)
{
    if (!sInited)
        return; /* OOM à l'init : l'appelant garde son rendu par défaut */
    uint32_t grey = 0xFF42324A; /* repli si pas encore de capture */
    int i, k;

    /* 1. le gris sombre du cadre, autour des listes : posé AVANT les fonds
     * (z plus bas), il ne reste visible qu'en dehors de leurs 240 px. */
    C2D_DrawRectSolid(0.0f, 0.0f, 0.4f, (float)l->canvasW, (float)l->canvasH,
                      C2D_Color32((grey >> 16) & 0xFF, (grey >> 8) & 0xFF,
                                  grey & 0xFF, 255));

    for (i = 0; i < 2; i++)
    {
        /* 2. fond : BG3 de la liste redessiné (ballon rééchantillonné). */
        hsBackdropBuild(i, l->listH, sBack[i].px);
        hsTexUpload(&sBack[i], l->listH);
        hsImage(&sBack[i], 0, 0, HS_BACK_W, l->listH,
                l->x, l->listTop[i], HS_LIST_W, l->listH);
        if (i == 0)
            grey = sBack[i].px[HS_BAR_H * HS_BACK_W];
    }

    /* 3. correction de teinte : le gris de Sapphire (0x4A424A, un poil
     * violacé) est ramené au gris de Ruby pour ne pas jurer à côté
     * (layouts.c L673-682). */
    {
        uint32_t other = sBack[1].px[HS_BAR_H * HS_BACK_W];
        int n = HS_BACK_W * l->listH;

        if (other != grey)
            for (k = 0; k < n; k++)
                if (sBack[1].px[k] == other)
                    sBack[1].px[k] = grey;
        hsTexUpload(&sBack[1], l->listH);
    }

    /* 4. quatre barres par liste : haut = gris, bas = noir encadré du gris,
     * largeur 240 - HS_BAR_H - HS_BAR_INNER (L683-695). */
    for (i = 0; i < 2; i++)
    {
        const uint32_t *row = &sBack[i].px[HS_BAR_H * HS_BACK_W];
        uint32_t black = row[HS_BACK_W - HS_BAR_H];
        int bottom = l->listTop[i] + l->listH;

        C2D_DrawRectSolid((float)l->x, (float)(l->listTop[i] - HS_BAR_H), 0.45f,
                          (float)HS_LIST_W, (float)HS_BAR_H,
                          C2D_Color32((grey >> 16) & 0xFF, (grey >> 8) & 0xFF,
                                      grey & 0xFF, 255));
        C2D_DrawRectSolid((float)l->x, (float)bottom, 0.45f,
                          (float)HS_LIST_W, (float)HS_BAR_H,
                          C2D_Color32((grey >> 16) & 0xFF, (grey >> 8) & 0xFF,
                                      grey & 0xFF, 255));
        /* Sa ligne noire va du gris du flanc gauche au noir du flanc droit. */
        C2D_DrawRectSolid((float)(l->x + HS_BAR_H), (float)bottom, 0.46f,
                          (float)(HS_LIST_W - HS_BAR_H - HS_BAR_INNER),
                          (float)HS_BAR_INNER,
                          C2D_Color32((black >> 16) & 0xFF, (black >> 8) & 0xFF,
                                      black & 0xFF, 255));
    }

    /* 5. le texte BG2 par-dessus : captures 240 × HS_LIST_H à la map X de
     * chaque liste — HS_LIST_MAP_X(i), la constante que le jeu patché
     * utilise aussi (Ruby 0, Sapphire 240 ; cf. la définition ci-dessus) :
     * capture ET tronçons de ListPieces partagent le même `mapX`, donc pas
     * de texte de la mauvaise liste en cas de décalage. Affichage par
     * tronçons de ListPieces (les séparateurs étirés lisent 2 lignes
     * alternées). */
    for (i = 0; i < 2; i++)
    {
        HsPiece3ds pieces[HS_PIECES_PER_LIST];
        int mapX = HS_LIST_MAP_X(i); /* capture = tronçons, même constante */
        int np, p;

        PortCaptureBgMap(2, mapX, HS_BACK_W, HS_LIST_H, sText[i].px);
        hsTexUpload(&sText[i], HS_LIST_H);
        np = HighScoresLayout_ListPieces(l, i, mapX, 2, pieces);
        for (p = 0; p < np; p++)
        {
            const HsPiece3ds *pc = &pieces[p];

            hsImage(&sText[i], 0, pc->srcY, HS_BACK_W, pc->h,
                    l->x, pc->dstY, HS_LIST_W, pc->dh);
        }
    }
    /* La couche OBJ (dialogues centrés à (h-160)/2, ou fenêtre de saisie de
     * nom : rangée PortHighScoreNameEntryRow() déplacée de nameEntryShift)
     * reste au présentateur — cf. l'entête du module. */
}
