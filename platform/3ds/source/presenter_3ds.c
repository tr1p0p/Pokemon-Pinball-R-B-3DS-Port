/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Présentateur 3DS — Phase C : affichage GPU citro2d sur les 2 écrans.
 *
 * Le PPU vendoré (VirtuaPPU) compose la fenêtre GBA (240×160) dans
 * sFrame (ABGR8888). Ce présentateur la projette désormais sur les 2
 * écrans via citro2d, en remplacement du blit CPU provisoire d'A3
 * (23,5 ms/frame) :
 *
 *   sFrame ──C3D_SyncDisplayTransfer──► texture VRAM 512×256
 *                                            │
 *                    ┌───────────────────────┴──────────────────┐
 *                    ▼                                          ▼
 *            écran HAUT 400×240                    écran BAS 320×240
 *      split : bandes 232/216 à l'échelle UNIFORME VIEW_K=240/232
 *      centrées (aspect Refs/img, décision 2026-11-08) ; non-split :
 *      FIT aspect en haut (miroir remplissage en bas).
 *
 * Pattern repris de TMC (Refs/zelda-tmc-3ds/platform/3ds/source/
 * platform_gpu_3ds.c, GPL-3.0-or-later — même famille de code) :
 *   - cibles via C2D_CreateScreenTarget (coordonnées PAYSAGE gérées
 *     par la projection tiltée de citro2d — pas de rotation manuelle) ;
 *   - transfert 512×256 DANS la frame active (C3D_SyncDisplayTransfer
 *     hors frame bloque sur gspWaitForPPF, cf. TMC renderqueue.c) ;
 *   - cache CPU nettoyé avant le DMA GPU (svcStoreProcessDataCache,
 *     nettoyage local sans réveiller le core 1) ;
 *   - TEV 3 étapes ConfigureAbgrTextureEnv : le buffer port est ABGR
 *     (le rouge voyage dans le canal alpha) — sans ça, écran rouge
 *     (PLAN §5.3, piège documenté dans TMC) ;
 *   - transfer flags et formules de sous-texture identiques à TMC
 *     (FLIP_VERT(0), OUT_TILED(1), sous-texture top=1 …) — même mise
 *     en mémoire ⇒ même orientation.
 *
 * INVARIANT D'ACCEPTATION A3 (docs/PIEGES.md §1 P-f) : le buffer du
 * PPU (sFrame) reste PIXEL-IDENTIQUE à la capture mGBA ; seule la
 * projection vers les écrans change ici.
 *
 * Repli : si l'init GPU échoue (texel VRAM, citro2d), on retombe sur
 * l'ancien blit CPU écran haut + fond noir en bas (aucun écran noir
 * silencieux — diag sur stdout).
 *
 * A4 (suivant) : géométrie runtime 232 + 216 (deux bandes), la
 * sous-texture suit la hauteur réelle rendue.
 */

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>

#include "port/platform.h"
#include "port/board_split.h" /* A4 : bandes 232/216, fill + restage */
#include "port/gba_mem.h"     /* gIoMem : registres sauvés/restaurés */
#include "global.h"           /* gCurrentPinballGame — wobble tilt */
#include "main.h"             /* gMain.mainState — canvas forcé menus */
#include "config_3ds.h"       /* gPortConfig : filtres/gyro/rumble/showfps */
#include "gpu_render_3ds.h"   /* Axe R : moteur de rendu natif Pica200 */
#include "high_scores_layout_3ds.h" /* R3c : 2 listes empilées */
#include "pokedex_layout_3ds.h" /* R3d : pokédex pleine hauteur */
#include "title_layout_3ds.h" /* R3a : état {visible, y} de la rangée EXIT */
#include "bonus_layout_3ds.h" /* R3a : présentation des boards bonus */
#include "table_photo_3ds.h"  /* R3a : photo de la table (option A) */
#include "field_select_layout_3ds.h" /* R3b : 2 miniatures du field select */
#include "virtuappu.h"     /* virtuappu_registers (gémo + mode) */
#include "cpu/mode1.h"     /* virtuappu_mode1_* */

/* --- Buffer de sortie du PPU ------------------------------------------
 *
 * ABGR8888, pitch en PIXELS (= largeur). 240×160×4 = 153 600 octets
 * alloués en HEAP LINÉAIRE à l'init (voir ci-dessous).
 * Géométrie : fenêtre GBA 240×160 (A4 écrira frame_height = 232/216).
 *
 * PIÈGE (payé — erreur « Unknown virtual address @ sFrame » dans le log
 * Azahar, gpu.cpp VirtualToPhysicalAddress, une fois par frame) : GX ne
 * sait pas traduire les adresses du codebin (.bss à 0x009_XXXX) — le
 * DisplayTransfer échoue silencieusement, la texture reste vide et les
 * 2 écrans restent noirs. Le buffer doit vivre en heap linéaire
 * (osConvertVirtToPhys le couvre) — c'est aussi ce que fait TMC
 * (linearMemAlign). CPU-écrit → nettoyage cache avant DMA GPU
 * (svcStoreProcessDataCache, dans Platform_PresentFrame).
 */
#define FRAME_W 240
#define FRAME_H 160                  /* fenêtre GBA (scènes hors split) */
/* R3c : canvas continu des écrans scores = 447 lignes (haut 0..239 + bas
 * 240..447, modèle R2 §1.2). Compute(447) place la charnière pile dans
 * l'inter-liste (Ruby se termine 236, Sapphire démarre 242). */
#define SCORES_CANVAS_H 447
/* 0 = pas encore essayé, 1 = textures prêtes, -1 = OOM (repli classique).
 * shortcut: allouées (~0,9 Mo de heap linéaire) pour toute la durée du
 * processus — à libérer par HighScoresLayout_Exit si la mémoire venait
 * à manquer plus tard. */
static int sHsInit;
#define BAND0_H 232                  /* bande haute (BOARD_BAND_TOP_HEIGHT) */
#define BAND1_H 216                  /* bande basse (BOARD_BAND_BOTTOM_HEIGHT) */
#define TABLE_W 256                  /* canvas table : board BG 32 colonnes
                                       (art 0..255 — le GBA affichait une
                                       fenêtre 240 qui panne cameraBaseX) */
#define FRAME_BYTES (FRAME_W * FRAME_H * 4)
#define BAND0_BYTES (FRAME_W * BAND0_H * 4)
#define BAND1_BYTES (FRAME_W * BAND1_H * 4)

/* Échelle UNIFORME des 2 écrans (décision 2026-11-08, aspect = Refs/img) :
 * k = 240/232 ⇒ la bande haute remplit sa hauteur, la même échelle des
 * deux côtés garde la couture alignée et la table non déformée
 * (256×448 → 264.8×462.8). Marges latérales 67.6 (haut) / 27.6 (bas) ;
 * la bande basse est top-alignée → marge basse 240−216k ≈ 16.5 px sous
 * le drain (DrainFall garde sa noire). pixels : filtre NEAREST (atlas). */
#define VIEW_K (240.0f / (float)BAND0_H)
#define VIEW_TOP_OX ((400.0f - (float)TABLE_W * VIEW_K) * 0.5f)
#define VIEW_BOT_OX ((320.0f - (float)TABLE_W * VIEW_K) * 0.5f)
/* Scènes non-split : FIT aspect (240×160 → 360×240, marge 20) en haut ;
 * miroir bas = remplissage inchangé. */
#define FIT_K (240.0f / (float)FRAME_H)
#define FIT_TOP_OX ((400.0f - (float)FRAME_W * FIT_K) * 0.5f)
/* Fallback PPU : buffer 240 large = l'art seul (sans les 8 px de canvas),
 * même k ⇒ position écran identique au chemin natif (A/B comparable). */
#define PPU_BAND_W ((float)FRAME_W * VIEW_K)
#define PPU_TOP_OX ((400.0f - PPU_BAND_W) * 0.5f)
#define PPU_BOT_OX ((320.0f - PPU_BAND_W) * 0.5f)

/* R2 §1.1/§1.2 — présentation des scènes non-split. Deux régimes :
 * MENUS (mainState == STATE_OPTIONS) = canvas CONTINU à travers la
 * charnière, fixe : l'écran haut porte les lignes 0..239 (fenêtre GBA
 * 0..159 + continuation 160..239 où vit le panneau port, lignes
 * 152..183), l'écran bas porte 240..447 — modèle jvppbport
 * PortRenderBegin. R3a : STATE_TITLE partage ce canvas (rangée EXIT à
 * la ligne 176, hors fenêtre GBA). R3b : STATE_FIELD_SELECT aussi (2
 * miniatures portrait, 48..232). AUTRES SCÈNES = modes ECRAN (PORT_VIEW_*).
 * Le chemin board (split) n'est jamais concerné. */
#define GBA_VIEW_OX ((400.0f - (float)FRAME_W) * 0.5f)  /* marge 80 haut */
#define GBA_VIEW_OY ((240.0f - (float)FRAME_H) * 0.5f)  /* marge 40 (vue 1) */
#define GBA_CONT_DY (-240.0f)   /* ligne canvas 240 → y écran bas 0 (vue 2) */
#define GBA_CONT_TOP_H 240      /* haut de la vue 2 : lignes 0..239 */
#define GBA_CONT_H 256          /* bas de la vue 2 : 240..255 (cartes 32×32) */
/* BgCook_Render ajoute +8 texels à height (bg_cook_3ds.c H = height + 8) :
 * sur l'écran bas ces 8 px débordent PAST la ligne 31 de la carte 32×32 et
 * wrappent sur la ligne 0 → le titre « OPTIONS » réapparaissait en bandeau
 * (bug 3.3). On demande 8 px de moins : le cook repart à 256 = exactement
 * la continuation 240..255. Repli non-cooké : bande de 8 px au lieu de 16
 * (sans wrap — chemin dégradé). */
#define GBA_CONT_DRAW_H (GBA_CONT_H - 8)
#define GBA_CONT_OX ((320.0f - (float)FRAME_W) * 0.5f)  /* marge 40 bas */

static uint32_t* sFrame;             /* ≥232 lignes : scènes 160 + bande 0 */
static uint32_t* sFrameBand1;        /* 216 lignes : bande 1 (A4) */

/* --- Repli blit CPU (uniquement si le GPU n'a pas démarré) ----------
 * CF. A3 : framebuffer LCD en PORTRAIT (gfx.h « 240 wide and 400
 * tall »), le contrôleur lit fb[X * w + col] avec col = w-1-Y.
 */
static void blitTop(const uint32_t* src) {
    u16 w = 0, h = 0;
    uint8_t* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (!fb) return;
    for (u32 X = 0; X < h; X++) {
        u32 sx = X * FRAME_W / h;
        const uint32_t* colsrc = src + sx;
        uint8_t* line = fb + X * (u32)w * 3;
        for (u32 Y = 0; Y < w; Y++) {
            u32 sy = Y * FRAME_H / w;
            uint32_t p = colsrc[sy * FRAME_W];
            u32 col = w - 1 - Y;
            line[col * 3 + 0] = (uint8_t)(p >> 16); /* B */
            line[col * 3 + 1] = (uint8_t)(p >> 8);  /* G */
            line[col * 3 + 2] = (uint8_t)(p);       /* R */
        }
    }
}

/* --- État GPU (Phase C) ----------------------------------------------- */

static int sGpuReady;                 /* 0 → repli blit CPU */
/* Exporté pour le probe GDB : bascule native/PPU en live (set var
 * gPortNativeGpu=0) — le diff interne PPU vs GPU sans oracle externe. */
volatile int gPortNativeGpu;           /* Axe R : quads natifs (sinon PPU) */
/* Modes ECRAN (`gPortView`) — R2 §1.1 + partie 3 (board). Deux lectures
 * selon la scène ; les MENUS sont de toute façon fixés en canvas 2
 * écrans (STATE_OPTIONS) donc seul le board et les autres scènes
 * non-split les consomment :
 *   0 ACTUEL        menus : 360×240 uniforme 1,5× (l'ancien FIT = le
 *                   DÉFAUT, byte-unchanged) ; board : k jvppbport
 *                   240/232 (D15, inchangé) ;
 *   1 PIXEL-PERFECT menus : 240×160 à l'identique centré + bas noir
 *                   (TMC DISPLAY_PIXEL_PERFECT) ; board : table 1:1 sur
 *                   les 2 écrans ;
 *   2 STRETCHED     menus : 400×240 remplit l'écran, aspect déformé
 *                   (TMC ASPECT_STRETCH) ; board : remplit la largeur du
 *                   bas en rognant la gouttière de lancement (voir
 *                   boardGeom) ;
 *   3 GBA+          board seul : haut = caméra GBA native, bas = écran
 *                   bonus (score/high/attrapés, modèle TMC) — à
 *                   brancher, retombe sur ACTUEL pour l'instant.
 * Le chemin board (split) ignore tout ça en mode ACTUEL ; le0/1
 * historiques gardent leur rendu byte-à-byte (cfg `view=` existantes). */
#define PORT_VIEW_UPSCALE       0 /* menus : 360×240 ; board : ACTUEL */
#define PORT_VIEW_PIXEL_PERFECT 1
#define PORT_VIEW_STRETCHED     2
#define PORT_VIEW_GBA_PLUS      3 /* board seul (R2 partie 3) */
volatile int gPortView;

/* Probes perf (GDB :34567) — déplacés ici pour être lisibles des
 * overlays ci-dessous. Moyennes sur 120 frames, µs. */
volatile uint32_t gPortPerfFrameUs;
volatile uint32_t gPortPerfRenderUs;
volatile uint32_t gPortPerfBlitUs;

/* --- R2 step 4 : grille LCD (filtre 2) --------------------------------
 * Un seul overlay par écran : une tuile 8×8 (lignes tous les 4 px,
 * alpha 64) répétée en WRAP REPEAT → 2 draws/frame, pas 320
 * C2D_DrawRectSolid. NEAREST pour la grille (elle doit rester nette) ;
 * l'atlas et les polices ne sont jamais touchés. Le repli PPU n'a pas
 * de grille (chemin dégradé, comme pour les modes ECRAN). */
static C3D_Tex sGridTex;
static int sGridReady;

/* Morton 8×8 (bits x0,y0,x1,y1,x2,y2) — même ordre que l'atlas. */
static uint32_t gridMorton(unsigned x, unsigned y) {
    return (x & 1u) | ((y & 1u) << 1) | ((x & 2u) << 1) | ((y & 2u) << 2)
         | ((x & 4u) << 2) | ((y & 4u) << 3);
}

static int gridInit(void) {
    uint32_t px[64];
    unsigned x, y;
    if (sGridReady)
        return 1;
    if (!C3D_TexInit(&sGridTex, 8, 8, GPU_RGBA8))
        return 0;
    C3D_TexSetFilter(&sGridTex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sGridTex, GPU_REPEAT, GPU_REPEAT);
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 8; x++) {
            int line = (x & 3) == 0 || (y & 3) == 0;
            /* RGBA8 little-endian = 0xAABBGGRR : ici RVB noirs. */
            px[gridMorton(x, y)] = line ? 0x40000000u : 0u;
        }
    }
    memcpy(sGridTex.data, px, sizeof(px));
    svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)sGridTex.data,
                             sizeof(px));
    sGridReady = 1;
    return 1;
}

static void gridDraw(C3D_RenderTarget *target, int w, int h) {
    C2D_Image img = {
        .tex = &sGridTex,
        .subtex = &(Tex3DS_SubTexture){
            .width = (u16)w,
            .height = (u16)h,
            .left = 0.0f,
            .top = (float)h / 8.0f,     /* UV → répétées toutes les 8 px */
            .right = (float)w / 8.0f,
            .bottom = 0.0f,
        },
    };
    C2D_SceneBegin(target);
    C2D_DrawImageAt(img, 0.0f, 0.0f, 0.5f, NULL, 1.0f, 1.0f);
}

/* --- R2 step 5 : gyro = inclinaison console (accéléromètre) ----------
 * hidAccelRead (accéléro, PAS hidGyroRead = °/s) → tilt de présentation
 * ±3 px ajouté à wobX/tiltY. Hystérésis ±80 mg (≈40 raw à 512 raw/g)
 * pour ne pas trembler à l'arrêt — seuil et sens à recalibrer sur
 * console (shortcut : Azahar n'a pas d'accéléromètre, il lira 0).
 * Défaut OFF : le service HID n'est même pas activé. */
#define GYRO_RAW_PER_G 512
#define GYRO_HYST_RAW  40
#define GYRO_MAX_PX    3
static int sAccelOn;
static int sAccRawX, sAccRawY;
static int sGyroX, sGyroY;

static int clampTilt(int v) {
    return v > GYRO_MAX_PX ? GYRO_MAX_PX
                           : (v < -GYRO_MAX_PX ? -GYRO_MAX_PX : v);
}

static void gyroUpdate(void) {
    accelVector v;

    if (!gPortConfig.gyro) {
        if (sAccelOn) {
            HIDUSER_DisableAccelerometer();
            sAccelOn = 0;
        }
        sGyroX = sGyroY = 0;
        return;
    }
    if (!sAccelOn) {
        HIDUSER_EnableAccelerometer();
        sAccelOn = 1;
    }
    hidAccelRead(&v);
    if (v.x - sAccRawX > GYRO_HYST_RAW)
        sAccRawX = v.x - GYRO_HYST_RAW;
    else if (sAccRawX - v.x > GYRO_HYST_RAW)
        sAccRawX = v.x + GYRO_HYST_RAW;
    if (v.y - sAccRawY > GYRO_HYST_RAW)
        sAccRawY = v.y - GYRO_HYST_RAW;
    else if (sAccRawY - v.y > GYRO_HYST_RAW)
        sAccRawY = v.y + GYRO_HYST_RAW;
    sGyroX = clampTilt(sAccRawX * GYRO_MAX_PX / GYRO_RAW_PER_G);
    sGyroY = clampTilt(-sAccRawY * GYRO_MAX_PX / GYRO_RAW_PER_G);
}

/* --- R2 step 5 : rumble → secousse visuelle brève ---------------------
 * Pas de moteur sur 3DS : le pattern GBP devient une oscillation de
 * présentation pendant N frames (table du modèle pc/input.c
 * Input_RumblePattern : 1 = léger flipper 3 f, 12 = gros 30 f…).
 * Option SECOUSSE = OFF par défaut → no-op strict.
 * Appelé par Port_RumblePattern() (hook patches.json sur PlayRumble). */
static int sRumbleFrames;
static int sRumbleX, sRumbleY;

void Port_RumblePattern(int pattern) {
    static const u8 kFrames[16] = {
        0, 3, 0, 0, 0, 0, 18, 5, 10, 26, 0, 14, 30, 12, 0, 0
    };
    if (!gPortConfig.rumble || pattern < 0 || pattern > 15)
        return;
    if (kFrames[pattern] > (u8)sRumbleFrames)
        sRumbleFrames = kFrames[pattern];
}

static void rumbleTick(void) {
    if (!gPortConfig.rumble)
        sRumbleFrames = 0;
    if (sRumbleFrames > 0) {
        sRumbleFrames--;
        sRumbleX = (sRumbleFrames & 1) ? 2 : -2;
        sRumbleY = (sRumbleFrames & 1) ? -1 : 1;
    } else {
        sRumbleX = sRumbleY = 0;
    }
}

/* --- R2 step 5 : showfps (probes gPortPerfFrameUs / gPortGpuDrops) ----
 * Police système citro2d (même usage que lang_select.c), réinterprétée
 * chaque frame : ~12 glyphes, négligeable. */
static C2D_TextBuf sFpsBuf;
static C2D_Text sFpsText;

static void fpsDraw(C3D_RenderTarget *target) {
    uint32_t fps = gPortPerfFrameUs ? 1000000u / gPortPerfFrameUs : 0;
    char s[40];

    if (!sFpsBuf)
        sFpsBuf = C2D_TextBufNew(64);
    if (!sFpsBuf)
        return;
    snprintf(s, sizeof(s), "%u fps  d%u", (unsigned)fps,
             (unsigned)gPortGpuDrops);
    C2D_TextBufClear(sFpsBuf);
    if (!C2D_TextParse(&sFpsText, sFpsBuf, s))
        return;
    C2D_SceneBegin(target);
    C2D_DrawText(&sFpsText, C2D_WithColor, 4.0f, 4.0f, 0.5f, 0.4f, 0.4f,
                 C2D_Color32(255, 240, 0, 255));
}

/* --- R3a : rangée EXIT du menu titre (mot « EXIT » sous la boîte) ------
 * L'état {visible, y} est posé par Port_TitleExitDraw() (appelé par le
 * jeu PENDANT la logique, hors frame C3D — aucun C2D de ce côté, voir
 * title_layout_3ds.c). Lecture + acquittance ici, à chaque frame : le
 * jeu repose l'état tant que la boîte est ouverte, un état périmé ne
 * survit donc pas à la fermeture du menu.
 * Géométrie canvas des menus (R2 §1.2) : (x, y) → (x + GBA_VIEW_OX, y),
 * écran haut — la rangée vit à la ligne 176, dans la continuation
 * 160..239 sous la fenêtre GBA. Motif identique à fpsDraw() (police
 * system citro2d, réinterprété 4 glyphes/frame = négligeable). */
#if PORT_R3_TITLE_EXIT
static C2D_TextBuf sExitBuf;
static C2D_Text sExitText;

static void titleExitDraw(C3D_RenderTarget *target) {
    int y;
    float w;

    if (!Port_TitleExitTake(&y))
        return;
    if (!sExitBuf)
        sExitBuf = C2D_TextBufNew(32);
    if (!sExitBuf)
        return;
    C2D_TextBufClear(sExitBuf);
    if (!C2D_TextParse(&sExitText, sExitBuf, "EXIT"))
        return;
    C2D_TextGetDimensions(&sExitText, 0.4f, 0.4f, &w, NULL);
    C2D_SceneBegin(target);
    /* canvas (120 - largeur/2, y) → écran (+ GBA_VIEW_OX en x). */
    C2D_DrawText(&sExitText, C2D_WithColor,
                 GBA_VIEW_OX + 120.0f - w * 0.5f, (float)y, 0.5f,
                 0.4f, 0.4f, C2D_Color32(0xFF, 0xFF, 0xFF, 255));
}
#endif /* PORT_R3_TITLE_EXIT */

/* --- R2 partie 3 : mode GBA+ — écran bonus (bas, modèle TMC) -----------
 * Le haut porte la fenêtre GBA native (voir la branche dans le split) ;
 * le bas devient un panneau d'information : SCORE (gMain scoreHi/scoreLo),
 * HIGH SCORE (meilleur des 2×8 entrées de la sauvegarde) et CAUGHT
 * (gBoardConfig.caughtSpeciesCount — pokémon attrapés de la board).
 * Police système citro2d, même usage que lang_select.c. */
static C2D_TextBuf sBonusBuf;
static C2D_Text sBonusText[3];

static void bonusPanelDraw(C3D_RenderTarget *target) {
    static const char *const kLabel[3] = { "SCORE", "HIGH SCORE", "CAUGHT" };
    uint32_t val[3];
    char s[48];
    int i;

    val[0] = gCurrentPinballGame
                 ? (uint32_t)gCurrentPinballGame->scoreHi * 100000000u
                       + (uint32_t)gCurrentPinballGame->scoreLo
                 : 0;
    val[1] = 0;
    for (i = 0; i < 2; i++) {
        int j;
        for (j = 0; j < NUM_HIGH_SCORES; j++) {
            uint32_t v =
                (uint32_t)gMain_saveData.highScores[i][j].data.parts.scoreHi
                    * 100000000u
                + (uint32_t)gMain_saveData.highScores[i][j].data.parts.scoreLo;
            if (v > val[1])
                val[1] = v;
        }
    }
    val[2] = (uint32_t)(uint16_t)gBoardConfig.caughtSpeciesCount;

    if (!sBonusBuf)
        sBonusBuf = C2D_TextBufNew(160);
    if (!sBonusBuf)
        return;

    C2D_SceneBegin(target);
    C2D_TargetClear(target, C2D_Color32(0x10, 0x1B, 0x2E, 255));
    C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 48.0f,
                      C2D_Color32(0x1A, 0x27, 0x40, 255));
    C2D_TextBufClear(sBonusBuf);
    for (i = 0; i < 3; i++) {
        snprintf(s, sizeof(s), "%s  %lu", kLabel[i], (unsigned long)val[i]);
        if (!C2D_TextParse(&sBonusText[i], sBonusBuf, s))
            continue;
        C2D_DrawText(&sBonusText[i], C2D_WithColor | C2D_AlignCenter,
                     160.0f, 64.0f + (float)i * 52.0f, 0.5f, 0.55f, 0.55f,
                     C2D_Color32(0xFF, 0xFF, 0xFF, 255));
    }
}

/* Drapeau lu par le patch A4 (patches.json → all_board_process2.c) :
 * 1 = laisser la camera GBA native suivre la bille (mode GBA+), 0 =
 * neutralisation A4 (monde absolu + wobble) qui rend le board possible
 * en split. Posé en tête de présentation → effet sur la frame suivante
 * (le jeu tourne avant la présentation). */
volatile int gPortCameraNative;
static int sFallbackCleared;          /* repli : clear bas effectué */
static u32 sPhotoTick;                /* R3a/R3b : cadence photo — 2 passes
                                       * par tick (bandes 0 puis 1), hors
                                       * bonus) */
static C3D_Tex sFrameTex;             /* conteneur 512×256 (GX impose 512×256) */
static C3D_Tex sBandTex1;             /* conteneur bande 1 (2 textures = zéro
                                       * course entre transferts/draws) */
static Tex3DS_SubTexture sFrameSubtex;/* région 240×160 (scènes hors split) */
static Tex3DS_SubTexture sBand0Subtex;/* région 240×232 */
static Tex3DS_SubTexture sBand1Subtex;/* région 240×216 */
static C3D_RenderTarget* sTargetTop;
static C3D_RenderTarget* sTargetBot;

/* Transfert linéaire → texelé, identique à TMC TextureTransfer(). */
static const u32 sTransferFlags =
    GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);

/* Dé-swizzle ABGR : le buffer port range le rouge dans le byte de poids
 * faible (= canal alpha du texel). 3 étapes TEV (TMC
 * ConfigureAbgrTextureEnv) reconstituent R,V,B. L'alpha de sortie est
 * forcé opaque (constante 255) : sans ça, le canal rouge piloterait la
 * transparence et les pixels sans rouge deviendraient transparents. */
static void configureAbgrTexEnv(void) {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_ALPHA, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
    C3D_TexEnvSrc(env, C3D_Alpha, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
    C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(env, C2D_Color32(255, 0, 0, 255));

    env = C3D_GetTexEnv(1);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_B, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MULTIPLY_ADD);
    C3D_TexEnvColor(env, C2D_Color32(0, 255, 0, 255));

    env = C3D_GetTexEnv(2);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_G, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MULTIPLY_ADD);
    C3D_TexEnvColor(env, C2D_Color32(0, 0, 255, 255));
}

void Platform3DS_Presenter_Exit(void) {
    /* Sortie propre (beta N3DS 2026-11-09 : crash au HOME) — l'ordre
     * d'emerald (3ds_video.c:11327) : le delete du render target ATTEND
     * les commandes GPU en vol avant toute libération ; puis textures
     * VRAM, C2D, atlas (tas linéaire), C3D. gfxExit() ne doit jamais
     * tuer le GSP avec une command list active. */
    if (!sGpuReady)
        return;
    if (sTargetTop) { C3D_RenderTargetDelete(sTargetTop); sTargetTop = NULL; }
    if (sTargetBot) { C3D_RenderTargetDelete(sTargetBot); sTargetBot = NULL; }
    C3D_TexDelete(&sFrameTex);
    C3D_TexDelete(&sBandTex1);
    if (sGridReady) { /* R2 : texture grille LCD (filtre 2) */
        C3D_TexDelete(&sGridTex);
        sGridReady = 0;
    }
    if (sFpsBuf) {
        C2D_TextBufDelete(sFpsBuf);
        sFpsBuf = NULL;
    }
    if (sAccelOn) { /* R2 : ne pas laisser l'accéléro allumée */
        HIDUSER_DisableAccelerometer();
        sAccelOn = 0;
    }
    C2D_Fini();
    GpuRender_Exit();
    C3D_Fini();
    sGpuReady = 0;
}

static int gpuInit(void) {
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
        printf("PHASE_C: C3D_Init KO, repli blit CPU\n");
        return 0;
    }
    if (!C2D_Init(12288)) {  /* budget emerald (MAX_DRAWS) : ~1000 quads/écran */
        printf("PHASE_C: C2D_Init KO, repli blit CPU\n");
        C3D_Fini();
        return 0;
    }
    C2D_Prepare();
    /* Conteneur 512×256 : destination imposée par GX (PLAN §5.3) ;
     * la région utile est décrite par la sous-texture. Échec = fatal
     * pour l'écran haut (PLAN §5.3) → repli blit. */
    if (!C3D_TexInitVRAM(&sFrameTex, 512, 256, GPU_RGBA8)) {
        printf("PHASE_C: TexInitVRAM KO, repli blit CPU\n");
        C2D_Fini();
        C3D_Fini();
        return 0;
    }
    if (!C3D_TexInitVRAM(&sBandTex1, 512, 256, GPU_RGBA8)) {
        printf("PHASE_C: TexInitVRAM(2) KO, repli blit CPU\n");
        C3D_TexDelete(&sFrameTex);
        C2D_Fini();
        C3D_Fini();
        return 0;
    }
    C3D_TexSetFilter(&sFrameTex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sFrameTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexSetFilter(&sBandTex1, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sBandTex1, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    /* Sous-textures : région utile dans le conteneur 512×256, formule
     * TMC (sourceY = 0). 3 géométries : scènes 160 / bande 0 (232) /
     * bande 1 (216). */
    sFrameSubtex = (Tex3DS_SubTexture){
        .width = FRAME_W,
        .height = FRAME_H,
        .left = 0.0f,
        .top = 1.0f,
        .right = (float)FRAME_W / 512.0f,
        .bottom = 1.0f - (float)FRAME_H / 256.0f,
    };
    sBand0Subtex = (Tex3DS_SubTexture){
        .width = FRAME_W,
        .height = BAND0_H,
        .left = 0.0f,
        .top = 1.0f,
        .right = (float)FRAME_W / 512.0f,
        .bottom = 1.0f - (float)BAND0_H / 256.0f,
    };
    sBand1Subtex = (Tex3DS_SubTexture){
        .width = FRAME_W,
        .height = BAND1_H,
        .left = 0.0f,
        .top = 1.0f,
        .right = (float)FRAME_W / 512.0f,
        .bottom = 1.0f - (float)BAND1_H / 256.0f,
    };

    sTargetTop = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    sTargetBot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    if (!sTargetTop || !sTargetBot) {
        printf("PHASE_C: CreateScreenTarget KO, repli blit CPU\n");
        C3D_TexDelete(&sFrameTex);
        C2D_Fini();
        C3D_Fini();
        return 0;
    }

    configureAbgrTexEnv(); /* première frame déjà dé-swizzlée */
    return 1;
}

/* --- R2 partie 3 : géométrie des modes ECRAN sur le BOARD (split) -----
 * Contrainte dure : les écrans ont des largeurs différentes (400 / 320),
 * donc seule une cartographie horizontale COMMUNE (même sx + même ox)
 * évite de décaler les couloirs à la charnière — et elle impose que
 * l'un des deux écrans rogne ou garde une bande vide.
 *
 *  0 ACTUEL : k uniforme 240/232 (D15) — défaut, inchangé.
 *  1 PIXEL-PERFECT : 1:1, ox = (400-256)/2 = 72 (centré sur le haut ;
 *     le bas rogne 8 px = la bordure extérieure de la gouttière),
 *     bandes centrées verticalement.
 *  2 STRETCHED : sx = 320/232 ≈ 1,379 → le bas remplit exactement sa
 *     largeur en n'affichant que les colonnes 0..232 : il ne rogne QUE
 *     la gouttière de lancement (cols 232..256 mesurées sur Refs/img =
 *     coulisseur + mécanisme + bordure droite). Tant que la bille est
 *     dans la gouttière (ballInLaunchChute / launcherCharging) on
 *     revient à sx = 320/256 (aucun rognage) → le lancement reste
 *     visible sur les 2 écrans, puis la gouttière se recolle en jeu.
 *     ox = 0 (calé à gauche sur les DEUX bandes = aligné), sy = VIEW_K
 *     (même distorsion des deux côtés + bande basse de 16,5 px comme en
 *     ACTUEL, prolongée par le clear rose).
 *  3 GBA+ : hors split (voir le branchement plus bas) — pour l'instant
 *     il retombe sur ACTUEL. */
static void boardGeom(int band, float *sx, float *sy, float *ox, float *oy) {
    float screenW = band ? 320.0f : 400.0f;

    if (gPortView == PORT_VIEW_PIXEL_PERFECT) {
        *sx = 1.0f;
        *sy = 1.0f;
        *ox = (screenW - (float)TABLE_W) * 0.5f;
        *oy = (240.0f - (float)(band ? BAND1_H : BAND0_H)) * 0.5f;
        return;
    }
    if (gPortView == PORT_VIEW_STRETCHED) {
        int chute = gCurrentPinballGame != NULL
                    && (gCurrentPinballGame->ballInLaunchChute
                        || gCurrentPinballGame->launcherCharging);
        /* 320/208 ≈ 1,538 : le bas ne garde que les colonnes 24..232 =
         * 24 colonnes de bordure décor à gauche + 232..256 (gouttière de
         * lancement) à droite — les 2 seules zones rognables (Refs/img :
         * le haut de la table et la gouttière sont déjà hors champ).
         * Pendant le lancement on revient à 320/256 = rien de rogné, la
         * gouttière et le coulisseur restent visibles. */
        *sx = chute ? 320.0f / (float)TABLE_W : 320.0f / 208.0f;
        *sy = VIEW_K;
        /* CENTRAGE PAR ÉCRAN : les 2 LCD sont centrés sur le boîtier, donc
         * leurs centres coïncident en coordonnées device — centrer la
         * table sur CHAQUE écran = table continue à la charnière. Caler à
         * gauche (ox = 0, l'erreur de la 1re version) décale la table de
         * 40 px sur l'écran bas = couloirs cassés + bande vide à droite
         * du haut. */
        *ox = (screenW - (float)TABLE_W * *sx) * 0.5f;
        *oy = 0.0f;
        return;
    }
    /* ACTUEL (défaut, et GBA+ tant que ce dernier n'est pas branché) */
    *sx = VIEW_K;
    *sy = VIEW_K;
    *ox = band ? VIEW_BOT_OX : VIEW_TOP_OX;
    *oy = 0.0f;
}

/* --- Presentation ------------------------------------------------------ */

/* Instrumentation perf (Phase PERF, avant d'optimiser — regle TMC).
 * Tous : svcGetSystemTick (268 MHz → µs = ticks/268).
 *   frame  = intervalle entre 2 presentations (jeu + rendu + vsync)
 *   render = rasterizer PPU
 *   blit   = cache flush + transfert GX + draws C2D + C3D_FrameEnd
 *            (attente du GPU — c'était 23,5 ms en blit CPU)
 * Moyenne glissante par tranches de 120 frames publiée dans les
 * gPortPerf*. Entiers uniquement (pas de flottant, PRATIQUES §4). */
void Platform_PresentFrame(void) {
    static int sBound = 0;
    static u64 sPrevFrame = 0;
    static unsigned sLogCount = 0;
    static uint32_t sSumFrame, sSumRender, sSumBlit;
    u64 t0, t1, t2, frameUs;

    /* R2 partie 3 : la caméra native n'existe que pour le mode GBA+
     * (le patch A4 all_board_process2.c lit ce drapeau). Posé ici, il
     * prend effet sur la frame suivante — le jeu tourne avant la
     * présentation. */
    gPortCameraNative = (gPortView == PORT_VIEW_GBA_PLUS);

    if (!sBound) {
        /* Allocation AVANT set_output_buffer : le PPU écrit dedans
         * dès la première frame (y compris en repli blit). */
        sFrame = (uint32_t*)linearMemAlign(BAND0_BYTES, 128);
        sFrameBand1 = (uint32_t*)linearMemAlign(BAND1_BYTES, 128);
        if (!sFrame || !sFrameBand1) {
            /* OOM linéaire : impossible de rendre — message visible
             * sur stdout (probe) plutôt qu'un crash sans diagnostic. */
            printf("PHASE_C: linearMemAlign KO (%d+%d o)\n",
                   BAND0_BYTES, BAND1_BYTES);
            fflush(stdout);
            while (aptMainLoop()) svcSleepThread(1000000000ll);
        }
        virtuappu_mode1_set_output_buffer(sFrame, FRAME_W);
        sBound = 1;
        sGpuReady = gpuInit();
        gPortNativeGpu = sGpuReady && GpuRender_Init();
        if (!sGpuReady) {
            /* Repli A3 : fond noir unique sur les 2 tampons bas. */
            u16 w = 0, h = 0;
            uint8_t* fb;
            for (int i = 0; i < 2; i++) {
                fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
                if (fb) memset(fb, 0, (u32)w * h * 3);
                gfxFlushBuffers();
                gfxSwapBuffers();
            }
        }
    }

    t0 = svcGetSystemTick();
    frameUs = sPrevFrame ? (t0 - sPrevFrame) / 268 : 0;
    sPrevFrame = t0;

    /* Bandes : communes aux deux chemins de rendu. */
    const int split = port_BoardSplit_Active();
    const int native = sGpuReady && gPortNativeGpu;

    /* Wobble tilt Y (modèle jvppbport PortTableWobble) : la caméra GBA
     * reste neutralisée (monde absolu, patch process2) mais tiltYOffset
     * est conservé dans cameraYOffset → les sprites ancrés monde
     * oscillent ; ce tilt est aussi porté par les VOFS des 2 bandes pour
     * que le BG bouge au même rythme (authentique GBA : bgOffsets[1..3]
     * suivent le tilt, bgOffsets[0] = HUD jamais — il ne wobble pas).
     * Le X (tilt + shake) traverse déjà les HOFS du jeu, intouchés. */
    int tiltY = (split && gCurrentPinballGame)
                    ? gCurrentPinballGame->tiltYOffset : 0;
    /* Wobble X (tilt + shake Whiscash) : le BG des bandes est peint à
     * scroll 0 (canvas = 32 colonnes) → on ne garde du HOFS jeu
     * (cameraBaseX + tiltX + shakeX, process2:160) que le wobble ;
     * cameraBaseX (pan fenêtre 0..16) est reporté sur les sprites par
     * GpuRender_DrawScene (sObjXOff). */
    int wobX = (split && gCurrentPinballGame)
                   ? (gCurrentPinballGame->tiltXOffset
                      + gCurrentPinballGame->screenShakeX) : 0;

    /* R2 step 5 : gyro (±3 px, accéléro) + secousse rumble — ces deux
     * options sont OFF par défaut ⇒ termes nuls et le chemin board est
     * strictement inchangé (règle « défaut = vanilla exact »). Ces
     * offsets ne sont consommés que par le chemin split. */
    gyroUpdate();
    rumbleTick();
    tiltY += sGyroY + sRumbleY;
    wobX += sGyroX + sRumbleX;

    /* --- Rendu(x) logiciel(s) -------------------------------------------
     * A4 (split actif) : 2 passes — bande haute (232 lignes, VOFS =
     * origine 0, HUD coupé) puis bande basse (216, VOFS = 232, HUD
     * ancré : VOFS jeu − 232 ⇒ 352 → 120). gIoMem est sauvegardé puis
     * restauré : le jeu ne voit jamais nos valeurs. Sinon : fenêtre GBA
     * 160 tel quel (scènes hors board, bonus).
     * Pendant le rendu, le PPU lit les registres via
     * virtuappu_mode1_io_read* (PRATIQUES §6) — nos écritures sont faites
     * avant, dans une seule fenêtre sans jeu qui tourne. */
    if (split && !native) {
        u16* io = (u16*)gIoMem;
        u16 savedDispcnt = io[0];
        u16 savedVofs[4] = { io[0x12 >> 1], io[0x16 >> 1],
                             io[0x1a >> 1], io[0x1e >> 1] };
        /* PANNEAU corrigé (2026-11-08) : la « force BG3 » touchait en
         * réalité io[0x0C>>1] = BG2CNT (0x0C = BG2 !) et démontrait la
         * couche des rampes en priorité 3 → bille au-dessus des couloirs
         * (priorités natives : BG3=3, BG2=2, BG1=1 — voir
         * SetupDisplayRegistersForField). Le fallback reste fidèle aux
         * registres GBA (c'est l'oracle pixel). */

        /* Bande 0 : monde 0..231 (+ wobble tilt). */
        virtuappu_mode1_set_output_buffer(sFrame, FRAME_W);
        virtuappu_registers.frame_height = BAND0_H;
        io[0x16 >> 1] = (u16)(tiltY & 0x1FF);
        io[0x1a >> 1] = (u16)(tiltY & 0x1FF);
        io[0x1e >> 1] = (u16)(tiltY & 0x1FF);
        io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
        port_BoardSplit_Fill(BOARD_BAND_TOP);
        port_BoardSplit_RestageOam(BOARD_BAND_TOP);
        if (!gPortNativeGpu) virtuappu_mode1_render_frame(&virtuappu_registers);

        /* Bande 1 : monde 232..447 + HUD (+ wobble tilt). */
        virtuappu_mode1_set_output_buffer(sFrameBand1, FRAME_W);
        virtuappu_registers.frame_height = BAND1_H;
        io[0x16 >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
        io[0x1a >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
        io[0x1e >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
        io[0x12 >> 1] = (u16)((savedVofs[0] - BOARD_SPLIT_Y) & 0x1FF);
        io[0] = (u16)(savedDispcnt | (u16)MODE1_DISP_BG0_ON);
        port_BoardSplit_Fill(BOARD_BAND_BOTTOM);
        port_BoardSplit_RestageOam(BOARD_BAND_BOTTOM);
        if (!gPortNativeGpu) virtuappu_mode1_render_frame(&virtuappu_registers);

        /* Restauration intégrale pour le jeu. */
        io[0] = savedDispcnt;
        io[0x12 >> 1] = savedVofs[0];
        io[0x16 >> 1] = savedVofs[1];
        io[0x1a >> 1] = savedVofs[2];
        io[0x1e >> 1] = savedVofs[3];
        virtuappu_registers.frame_height = 0;
        virtuappu_mode1_set_output_buffer(sFrame, FRAME_W);
    } else {
        if (!gPortNativeGpu) virtuappu_mode1_render_frame(&virtuappu_registers);
    }
    t1 = svcGetSystemTick();

    if (sGpuReady) {
        const int topH = split ? BAND0_H : FRAME_H;

        /* Ordre TMC : FrameBegin d'abord — le transfert doit être
         * QUEUE dans la frame active (hors frame il est synchrone et
         * bloque sur gspWaitForPPF). SYNCDRAW = attend la frame GPU
         * précédente (citro3d renderqueue). */
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

        /* R3c : textures du relayout scores — init paresseuse HORS frame
         * (allocation VRAM citro3d), seulement sur les écrans scores ;
         * OOM → sHsInit -1 et on retombe sur la scène classique. */
        if (sHsInit == 0 && (gMain.mainState == STATE_SCORES_MAIN
                             || gMain.mainState == STATE_SCORES_IDLE))
            sHsInit = HighScoresLayout_Init() ? 1 : -1;

        if (native) {
            /* Axe R : quads natifs depuis l'atlas — aucun transfert GX ni
             * rasterisation CPU (les appels render_frame sont gardés). */
            GpuRender_BeginFrame();
            C2D_Prepare();
            /* Emerald (Flat2D) : la 2D compose en ordre de soumission,
             * z=0/0.5 mélangés → le depth test GEQUAL de C2D_Prepare ne
             * ferait qu'arbitrer au hasard. */
            C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
            if (split && gPortView == PORT_VIEW_GBA_PLUS) {
                /* --- R2 partie 3 : mode GBA+ --------------------------
                 * Haut = la fenêtre GBA native du jeu (caméra restaurée
                 * via gPortCameraNative, AUCUN registre touché ici) ;
                 * bas = écran bonus (bonusPanelDraw). On compose juste le
                 * canvas dans gVram (Fill des 2 bandes) pour que la
                 * fenêtre lise la table — SANS RestageOam : la caméra
                 * étant restaurée, l'OAM du jeu est déjà en coordonnées
                 * écran, exactement ce que veut le rendu legacy. */
                port_BoardSplit_Fill(BOARD_BAND_TOP);
                port_BoardSplit_Fill(BOARD_BAND_BOTTOM);
                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, FRAME_H, FRAME_W,
                                    400.0f / (float)FRAME_W,
                                    240.0f / (float)FRAME_H,
                                    0.0f, 0.0f, 0);
                bonusPanelDraw(sTargetBot);
            } else if (PokedexLayout_Active()) {
                /* R3d — pokédex pleine hauteur : le module compose le fond
                 * des 2 écrans (captures pages/fond/tiroir + portraits) ;
                 * ci-dessous, la couche OBJ du jeu repasse AU-DESSUS en
                 * coordonnées GBA (portrait d'en-tête, popups, flèches de
                 * page, icônes). */
                u16* ioDex = (u16*)gIoMem;
                u16 savedDexDispcnt = ioDex[0];

                /* Fond AVANT tout masquage : les captures lentes du module
                 * lisent DISPCNT dans gIoMem. */
                PokedexLayout_Draw(sTargetTop, sTargetBot);

                /* Fond sous les OBJ uniquement : le rect backdrop de
                 * DrawScene ne doit pas recouvrir le relayout, et seuls les
                 * sprites doivent passer (modèle R3c scores). */
                gPortSceneBackdrop = 0;
                ioDex[0] = savedDexDispcnt & ~(u16)0x0F00;
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, GBA_CONT_TOP_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_VIEW_OX, 0.0f, 0);
                ioDex[0] = savedDexDispcnt;
                gPortSceneBackdrop = 1;
            } else if (BonusLayout_Active()) {
                /* R3a livrable 3 — BOARDS BONUS : haut = table atténuée
                 * (aplat le temps de la photo, étape 2), bas = la scène
                 * GBA du bonus + cadre 0xFFE6E6E6 — modèle jvppbport
                 * layouts.c L1031-1090. Gate = même dispatch que la
                 * référence (L1125 : GAME + selectedField >=
                 * FIELD_BONUS_START). Posée AVANT la branche split : un
                 * board bonus charge via SetupDisplayRegistersForField →
                 * port_BoardSplit_Set(0) (hors RUBY/SAPPHIRE, patches.json
                 * L337) — il prendrait sinon la branche « scènes
                 * classiques » ; seul le frame de transition (split encore
                 * actif) est aussi couvert. */
                BonusLayout_Draw(sTargetTop, sTargetBot);
            } else if (split) {
                /* Registres par bande POSÉS puis draw IMMÉDIAT : DrawScene
                 * lit gIoMem/gVram/gOamMem — le fill et le restage doivent
                 * précéder LE draw de leur bande (les deux fills avant la
                 * frame laissaient la bande 1 écraser l'OAM staging de la
                 * bande 0 = sprites de board absents, et les deux draws
                 * lisaient les registres jeu = écrans identiques). */
                u16* io = (u16*)gIoMem;
                u16 savedDispcnt = io[0];
                u16 savedVofs[4] = { io[0x12 >> 1], io[0x16 >> 1],
                                     io[0x1a >> 1], io[0x1e >> 1] };
                u16 savedHofs[3] = { io[0x14 >> 1], io[0x18 >> 1],
                                     io[0x1c >> 1] };
                /* PANNEAU corrigé (2026-11-08) : l'ancien code forçait
                 * io[0x0C>>1] en priorité 3 en croyant toucher BG3CNT —
                 * 0x0C = **BG2CNT** ! BG2 = la couche des RAMPES (charblock
                 * 1 = BG_VRAM_ADDR_RUBY_RAMP_TILES, priorité 2 native) : la
                 * bille « sous-rampes » (priorité 3, process7.c:77-85)
                 * faisait tie → OBJ gagnait → bille AU-DESSUS des couloirs.
                 * BG3 (table composée) est déjà en priorité 3 native
                 * (SetupDisplayRegistersForField) : les priorités du jeu
                 * font foi, comme chez jvppbport (Composite : OBJ > BG0..3 à
                 * égalité) — aucune force. */
                /* HOFS BG1-3 = wobble X seul : la canvas montre les 32
                 * colonnes à scroll 0 (cameraBaseX retiré — voir wobX). */
                io[0x14 >> 1] = (u16)(wobX & 0x1FF);
                io[0x18 >> 1] = (u16)(wobX & 0x1FF);
                io[0x1c >> 1] = (u16)(wobX & 0x1FF);

                /* Bande 0 : monde 0..231 (VOFS origine 0 + wobble tilt).
                 * BG0 coupé : le HUD n'est plus échantillonné par la
                 * bande, il est extrait (GpuRender_DrawHudBoard). */
                io[0x16 >> 1] = (u16)(tiltY & 0x1FF);
                io[0x1a >> 1] = (u16)(tiltY & 0x1FF);
                io[0x1e >> 1] = (u16)(tiltY & 0x1FF);
                io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                port_BoardSplit_Fill(BOARD_BAND_TOP);
                /* Axe S : pas de RestageOam en natif — DrawScene lit
                 * spriteGroups/gOamBuffer directement (fenêtre monde 0..231).
                 * Le staging OAM reste pour le fallback PPU ci-dessus. */
                /* Modes ECRAN sur le board (R2 partie 3) : géométrie par
                 * bande — X commun = couloirs alignés à la charnière. Le
                 * clear passe par le fond du tableau en STRETCHED (bande
                 * rose à droite du haut plutôt que du noir). */
                float sx0, sy0, ox0, oy0, sx1, sy1, ox1, oy1;
                boardGeom(0, &sx0, &sy0, &ox0, &oy0);
                boardGeom(1, &sx1, &sy1, &ox1, &oy1);

                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(0, BAND0_H, TABLE_W, sx0, sy0,
                                    ox0, oy0, 0);
                /* Timer (rows 11-12 → (216,8)) : DISPCNT jeu restauré
                 * pour la gate, fenêtre = bande haute. */
                io[0] = savedDispcnt;
                GpuRender_DrawHudBoard(0, BAND0_H, sx0, sy0, ox0, oy0, 0);

                /* --- PHOTO DE LA TABLE (option A) — 2 passes / tick (R3b) ---
                 * ICI gVram/registres/OAM sont encore ceux de la bande 0
                 * (le restage bande 1 commence en dessous) : une 2e passe
                 * des MÊMES draws = image de la bande 0. Cadence :
                 * !BonusLayout_Active() — la MÊME garde que le dim côté
                 * bonus, jamais de rafraîchissement pendant le bonus (les
                 * tuiles R1 ré-écrites par le board bonus écraseraient la
                 * photo) — échantillonnée UNE seule fois par frame : la
                 * bande 1 consomme le même `photoTick` plus bas (table
                 * entière dans la même frame). La photo vit PAR CHAMP
                 * (TablePhoto_Capture gère le 0/1).
                 * shortcut: tout éteindre = préfixer la condition de `0 &&`.
                 * ORDRE QUI COMPTE : Capture bascule la cible courante sur
                 * la photo, les draws suivants vont dedans, puis
                 * C2D_SceneBegin(sTargetTop) RESTAURE aussitôt — la bande 1
                 * et tout le reste du frame doivent repartir du bon. */
                const int photoTick =
                    !BonusLayout_Active() && (sPhotoTick++ % 30 == 0);
                if (photoTick) {
                    /* DISPCNT identique à la passe 1 : DrawScene SANS BG0
                     * (couche HUD bande, extraite par DrawHudBoard), puis
                     * HudBoard AVEC BG0 (gate timer lit la map BG0). */
                    io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                    if (TablePhoto_Capture(gMain.selectedField)) {
                        /* GEOMÉTRIE PHOTO, pas géométrie écran : sx/sy =
                         * VIEW_K et ox = TABLE_PHOTO_OX (67.59) pour les
                         * DEUX bandes — VIEW_BOT_OX recentre sur l'écran
                         * bas, la photo doit elle former UNE table. */
                        GpuRender_DrawScene(0, BAND0_H, TABLE_W, VIEW_K,
                                            VIEW_K, TABLE_PHOTO_OX, 0.0f, 0);
                        io[0] = savedDispcnt;
                        GpuRender_DrawHudBoard(0, BAND0_H, VIEW_K, VIEW_K,
                                               TABLE_PHOTO_OX, 0.0f, 0);
                    } else {
                        io[0] = savedDispcnt;
                    }
                    C2D_SceneBegin(sTargetTop);
                }

                /* Bande 1 : monde 232..447 (board : 232 + wobble tilt).
                 * BG0 coupé aussi : score + pièces droite extraits de la
                 * map (rows 62-63) à hudY+144, plus d'échantillonnage
                 * VOFS (l'ancien score « à faux » disparaît). */
                io[0x16 >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
                io[0x1a >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
                io[0x1e >> 1] = (u16)((BOARD_SPLIT_Y + tiltY) & 0x1FF);
                io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                port_BoardSplit_Fill(BOARD_BAND_BOTTOM);
                C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetBot);
                /* Même cartographie X que le haut (couture alignée) ;
                 * top-aligné → marge basse ~16.5 px (la bille glisse via
                 * port_BoardSplit_DrainFall), rose en STRETCHED. */
                GpuRender_DrawScene(BOARD_SPLIT_Y, BAND1_H, TABLE_W, sx1,
                                    sy1, ox1, oy1, 1);
                io[0] = savedDispcnt;
                GpuRender_DrawHudBoard(BOARD_SPLIT_Y, BAND1_H, sx1, sy1,
                                       ox1, oy1, 1);

                /* --- R3b : BANDE 1 de la photo, même frame de tick ---
                 * gVram/OAM/VOFS sont encore ceux de la bande 1 (le
                 * restage suivant est la restauration) ; la passe 0 a
                 * fait le clear au tick courant → CaptureBand1 NE clear
                 * PAS, il n'écrit que la moitié basse. Même oxPhoto que
                 * la bande 0 (et surtout PAS ox1 = VIEW_BOT_OX), décalé
                 * en y de TABLE_PHOTO_OY1 (232·VIEW_K = 240) : les 2
                 * bandes s'alignent → UNE table continue. */
                if (photoTick) {
                    io[0] = (u16)(savedDispcnt & ~(u16)MODE1_DISP_BG0_ON);
                    if (TablePhoto_CaptureBand1(gMain.selectedField)) {
                        GpuRender_DrawScene(BOARD_SPLIT_Y, BAND1_H, TABLE_W,
                                            VIEW_K, VIEW_K, TABLE_PHOTO_OX,
                                            TABLE_PHOTO_OY1, 1);
                        io[0] = savedDispcnt;
                        GpuRender_DrawHudBoard(BOARD_SPLIT_Y, BAND1_H, VIEW_K,
                                               VIEW_K, TABLE_PHOTO_OX,
                                               TABLE_PHOTO_OY1, 1);
                    } else {
                        io[0] = savedDispcnt;
                    }
                    C2D_SceneBegin(sTargetBot); /* cible courante = photo */
                }

                /* Restauration intégrale pour le jeu. */
                io[0] = savedDispcnt;
                io[0x12 >> 1] = savedVofs[0];
                io[0x16 >> 1] = savedVofs[1];
                io[0x1a >> 1] = savedVofs[2];
                io[0x1e >> 1] = savedVofs[3];
                io[0x14 >> 1] = savedHofs[0];
                io[0x18 >> 1] = savedHofs[1];
                io[0x1c >> 1] = savedHofs[2];
            } else if (gMain.mainState == STATE_OPTIONS
                       || gMain.mainState == STATE_TITLE
                       || gMain.mainState == STATE_FIELD_SELECT) {
                /* R2 §1.2 — MENUS FIXES SUR LES 2 ÉCRANS : l'écran Options
                 * est toujours en canvas continu à travers la charnière
                 * (haut = lignes 0..239, bas = 240..447), sans bascule de
                 * vue. Le panneau port (options_panel_3ds.c) vit dans la
                 * continuation 152..183 et doit être visible en permanence.
                 * R3a livrable 2 : l'écran TITRE rejoint ce canvas — la
                 * rangée EXIT (TITLE_EXIT_Y 176) est HORS de la fenêtre
                 * GBA (0..159), donc invisible en « scènes classiques »
                 * (FRAME_H 160 lignes) : elle vit dans la continuation
                 * 160..239. R3b : STATE_FIELD_SELECT rejoint à son tour ce
                 * canvas — 2 miniatures portrait (H 184) débordent de la
                 * fenêtre GBA 0..159. Seuls ces 3 mainState changent de
                 * branche ; les 3 modes ECRAN restent ceux des autres
                 * scènes non-split.
                 * Modèle jvppbport PortRenderBegin ; le board (split) n'est
                 * jamais concerné. */
                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, GBA_CONT_TOP_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_VIEW_OX, 0.0f, 0);
                C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetBot);
                GpuRender_DrawScene(-1, GBA_CONT_DRAW_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_CONT_OX, GBA_CONT_DY, 0);
                if (gMain.mainState == STATE_FIELD_SELECT) {
                    /* R3b — 2 MINIATURES + OBJ DU JEU PAR-DESSUS.
                     * Le canvas vanilla (header, onglets de nom, cartes,
                     * box Ball Speed) est déjà peint ci-dessus ; on
                     * recouvre la zone des cartes, puis on repasse la
                     * couche OBJ (curseur/highlight, box en OBJ) au-dessus
                     * : scène sans BG0..3, OBJ gardés, sans le rect
                     * backdrop (sinon il effacerait le relayout) — la
                     * même recette que la branche scores. */
                    u16 *io = (u16 *)gIoMem;
                    u16 savedDispcnt = io[0];

                    FieldSelectLayout_Draw(sTargetTop);

                    gPortSceneBackdrop = 0;
                    io[0] = (u16)(savedDispcnt & ~(u16)0x0F00); /* BG0..3 coupés, OBJ gardés */
                    C2D_SceneBegin(sTargetTop);
                    GpuRender_DrawScene(-1, GBA_CONT_TOP_H, FRAME_W, 1.0f,
                                        1.0f, GBA_VIEW_OX, 0.0f, 0);
                    io[0] = savedDispcnt;
                    gPortSceneBackdrop = 1;
                }
            } else if (sHsInit == 1
                       && (gMain.mainState == STATE_SCORES_MAIN
                           || gMain.mainState == STATE_SCORES_IDLE)) {
                /* R3c — DEUX LISTES EMPILÉES sur les 2 écrans : le module
                 * peint en coordonnées canvas, un canvas par écran (largeur
                 * = largeur du target : il centre les listes et étale son
                 * fond sur canvasW). Haut = lignes 0..239, bas = 240..447 ;
                 * Compute(447) tombe pile dans la charnière (Ruby se
                 * termine 236, Sapphire démarre 242). */
                static HighScoresLayout3ds hs;
                HighScoresLayout3ds hsBot;
                u16* io = (u16*)gIoMem;
                u16 savedDispcnt = io[0];

                HighScoresLayout_Compute(&hs, 400, SCORES_CANVAS_H, -1);
                HighScoresLayout_Compute(&hsBot, 320, SCORES_CANVAS_H, -1);
                hsBot.listTop[0] -= 240;
                hsBot.listTop[1] -= 240;

                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                HighScoresLayout_Draw(&hs);
                C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetBot);
                HighScoresLayout_Draw(&hsBot);

                /* OBJ du jeu par-dessus (popup START, flèches de page,
                 * curseur de saisie) : scène vanilla sans BG0..3 ni fond
                 * — le rect backdrop serait peint APRÈS le relayout et
                 * l'effacerait. Sprites en coord GBA (0..159) = écran haut
                 * seul, à la même transform que le canvas (ox 80). */
                gPortSceneBackdrop = 0;
                io[0] = savedDispcnt & ~(u16)0x0F00;
                C2D_SceneBegin(sTargetTop);
                GpuRender_DrawScene(-1, GBA_CONT_TOP_H, FRAME_W, 1.0f, 1.0f,
                                    GBA_VIEW_OX, 0.0f, 0);
                io[0] = savedDispcnt;
                gPortSceneBackdrop = 1;
            } else {
                /* Scènes classiques : les 3 modes ECRAN (R2 §1.1). */
                const int pixelPerfect = (gPortView == PORT_VIEW_PIXEL_PERFECT);

                C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetTop);
                if (gPortView == PORT_VIEW_STRETCHED) {
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W,
                                        400.0f / (float)FRAME_W,
                                        240.0f / (float)FRAME_H,
                                        0.0f, 0.0f, 0);
                } else if (pixelPerfect) {
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W, 1.0f, 1.0f,
                                        GBA_VIEW_OX, GBA_VIEW_OY, 0);
                } else { /* UPSCALE : uniforme 1.5×, aspect exact */
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W, FIT_K, FIT_K,
                                        FIT_TOP_OX, 0.0f, 0);
                }
                C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
                C2D_SceneBegin(sTargetBot);
                if (!pixelPerfect) {
                    /* Miroir de remplissage (inchangé depuis la phase C).
                     * En PIXEL-PERFECT le bas reste noir : l'image n'est
                     * ni redimensionnée ni dupliquée. */
                    GpuRender_DrawScene(-1, FRAME_H, FRAME_W,
                                        320.0f / (float)FRAME_W,
                                        240.0f / (float)FRAME_H,
                                        0.0f, 0.0f, 0);
                }
            }
        } else {

        /* Repli PPU (GPU non démarré) : géométrie unique « tout l'écran
         * » — ni modes ECRAN ni canvas des menus (shortcut: le panneau
         * Options n'apparaît pas en repli ; dégradation assumée, ce
         * chemin ne se déclenche qu'en échec d'init GPU). */
        /* Nettoyage cache D : le PPU a écrit le buffer en mémoire
         * cache, le DMA GPU lit la mémoire physique. Store (clean)
         * suffit — pas d'invalidation pour un lecteur seul (pattern
         * TMC). */
        svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)sFrame,
                                 (u32)topH * FRAME_W * 4);

        C3D_SyncDisplayTransfer((u32*)sFrame, GX_BUFFER_DIM(FRAME_W, topH),
                                (u32*)sFrameTex.data, GX_BUFFER_DIM(512, 256),
                                sTransferFlags);

        C2D_Prepare();

        /* Écran haut : bande 0 centrée à l'échelle uniforme VIEW_K
         * (marge latérale 75.9 = position art identique au natif) ;
         * scène hors split = FIT aspect 1.5× (inchangé). */
        C2D_TargetClear(sTargetTop, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(sTargetTop);
        {
            C2D_Image img = { .tex = &sFrameTex,
                              .subtex = split ? &sBand0Subtex : &sFrameSubtex };
            C2D_DrawParams topParams = {
                .pos = { .x = 0.0f, .y = 0.0f, .w = 400.0f, .h = 240.0f },
                .center = { 0.0f, 0.0f },
                .depth = 0.0f,
                .angle = 0.0f,
            };
            if (split) {
                topParams.pos.x = PPU_TOP_OX;
                topParams.pos.w = PPU_BAND_W;
                topParams.pos.h = (float)BAND0_H * VIEW_K;
            }
            C2D_DrawImage(img, &topParams, NULL);
        }
        configureAbgrTexEnv();

        /* Écran bas : bande 1 (texture dédiée — transfert postérieurs
         * aux draws du haut, FIFO sûr) ; sinon miroir des scènes
         * classiques (le HUD A7/D8 le remplacera dans les deux cas). */
        C2D_TargetClear(sTargetBot, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(sTargetBot);
        if (split) {
            svcStoreProcessDataCache(CUR_PROCESS_HANDLE, (u32)sFrameBand1,
                                     BAND1_BYTES);
            C3D_SyncDisplayTransfer((u32*)sFrameBand1,
                                    GX_BUFFER_DIM(FRAME_W, BAND1_H),
                                    (u32*)sBandTex1.data, GX_BUFFER_DIM(512, 256),
                                    sTransferFlags);
            {
                C2D_Image img = { .tex = &sBandTex1, .subtex = &sBand1Subtex };
                /* Même k que le haut : couture alignée, non déformée ;
                 * top-aligné → marge basse 16.5 px sous le drain. */
                C2D_DrawParams botParams = {
                    .pos = { .x = PPU_BOT_OX, .y = 0.0f, .w = PPU_BAND_W,
                             .h = (float)BAND1_H * VIEW_K },
                    .center = { 0.0f, 0.0f },
                    .depth = 0.0f,
                    .angle = 0.0f,
                };
                C2D_DrawImage(img, &botParams, NULL);
            }
        } else {
            C2D_Image img = { .tex = &sFrameTex, .subtex = &sFrameSubtex };
            C2D_DrawParams botParams = {
                .pos = { .x = 0.0f, .y = 0.0f, .w = 320.0f, .h = 240.0f },
                .center = { 0.0f, 0.0f },
                .depth = 0.0f,
                .angle = 0.0f,
            };
            C2D_DrawImage(img, &botParams, NULL);
        }
        configureAbgrTexEnv();

        } /* fin !gPortNativeGpu */

        /* R2 steps 4/5 — overlays : grille LCD (filtre 2) + showfps.
         * Chemin natif seulement : le repli PPU laisse l'environnement
         * TEV en mode ABGR, un draw C2D y serait mal coloré (et ce
         * chemin ne porte ni modes ECRAN ni canvas, cf. plus bas). */
        if (gPortNativeGpu) {
            if (gPortConfig.filter == 2 && gridInit()) {
                gridDraw(sTargetTop, 400, 240);
                gridDraw(sTargetBot, 320, 240);
            }
            if (gPortConfig.showfps)
                fpsDraw(sTargetTop);
#if PORT_R3_TITLE_EXIT
            titleExitDraw(sTargetTop);
#endif
        }

        /* C3D_FrameEnd(0) : FLUSH retire le flush du tas linéaire (source
         * citro3d : « if (!(flags & GX_CMDLIST_FLUSH)) GSPGPU_FlushDataCache
         * heap ») — l'atlas et la géo citro2d vivent là, sans flush le GPU
         * lit des texels périmés. Identique à emerald (GetTileSlot). */
        C3D_FrameEnd(0);
    } else {
        blitTop(sFrame);
        if (!sFallbackCleared) {
            u16 w = 0, h = 0;
            uint8_t* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
            if (fb) memset(fb, 0, (u32)w * h * 3);
            sFallbackCleared = 1;
        }
        gfxFlushBuffers();
        gfxSwapBuffers();
    }
    t2 = svcGetSystemTick();

    sSumFrame += (uint32_t)frameUs;
    sSumRender += (uint32_t)((t1 - t0) / 268);
    sSumBlit += (uint32_t)((t2 - t1) / 268);
    if (++sLogCount >= 120) {
        gPortPerfFrameUs = sSumFrame / 120;
        gPortPerfRenderUs = sSumRender / 120;
        gPortPerfBlitUs = sSumBlit / 120;
        printf("PERF frame_us=%u render_us=%u blit_us=%u gpu=%d\n",
               gPortPerfFrameUs, gPortPerfRenderUs, gPortPerfBlitUs, sGpuReady);
        fflush(stdout);
        sLogCount = 0;
        sSumFrame = sSumRender = sSumBlit = 0;
    }
}
