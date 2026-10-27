/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Présentateur 3DS — A3 : PREMIER RENDU RÉEL.
 *
 * Le PPU vendoré (VirtuaPPU) compose l'image GBA depuis les mémoires
 * simulées du port (gIoMem/gVram/gPalettes/gOamMem — bind fait dans
 * Platform_Init). Ce fichier se contente de :
 *
 *   1. rendre la fenêtre GBA (240×160) dans un buffer externe ;
 *   2. le projeter sur l'écran haut 3DS (400×240, nearest) ;
 *   3. basculer les framebuffers.
 *
 * INVARIANT D'ACCEPTATION A3 (docs/PIEGES.md §1 P-f — règle gbarecomp
 * « OFF = identique octet à octet ») : avec la géométrie par défaut
 * (240×160), le buffer du PPU doit être PIXEL-IDENTIQUE à la capture
 * mGBA de la même frame. Toute extension (bandes, atlas, HUD) doit
 * préserver ce rendu de référence.
 *
 * A4 (suivant) : géométrie runtime 232 + 216 = deux bandes fixes du
 * board (D1/D2), rendues séparément, écran haut = Y 0..231, écran bas
 * = Y 232..447. La caméra est supprimée (D3) : fenêtres fixes du monde.
 *
 * PRÉSENTATION PROVISOIRE : blit direct vers le framebuffer LCD
 * (format BGR8888, 3 o/px, nearest). Phase C remplacera ça par
 * citro2d + politiques de vue (FIT/PIXEL_1X, sharp-bilinear — D8/Q5).
 */

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "port/platform.h"
#include "virtuappu.h"     /* virtuappu_registers (géo + mode) */
#include "cpu/mode1.h"     /* virtuappu_mode1_* */

/* --- Buffer de sortie du PPU ------------------------------------------
 *
 * ABGR8888, pitch en PIXELS (= largeur). 240×160×4 = 153 600 octets
 * statiques (.bss) — mémoire minimale sur 3DS, pas de free() à gérer.
 * Géométrie : virtuappu_registers reste à zéro (virtuappu_reset) =>
 * set_frame_geometry applique les défauts MODE1_GBA_WIDTH/NATIVE =
 * fenêtre GBA 240×160. A4 écrira frame_height = 232 / 216.
 */
#define FRAME_W 240
#define FRAME_H 160

static uint32_t sFrame[FRAME_W * FRAME_H];

/* --- Blit nearest vers le framebuffer LCD -----------------------------
 *
 * Sortie PPU = ABGR8888 (octets mémoire R,G,B,A — le rouge est dans
 * l'octet de poids faible, cf. piège RGB565 de docs/PIEGES.md) ;
 * framebuffer LCD 3DS = BGR888 (octets B,G,R).
 *
 * Le nearest est volontairement brut : l'échelle 400×240 sur 240×160
 * est non-entière, la Phase C gère les vraies politiques de vue.
 *
 * PIÈGE (payé — symptôme « rotation 90° sens horaire » signalée le
 * 2026-10-27) : le framebuffer haut est en PORTRAIT (gfx.h : « 240
 * pixels wide and 400 tall ») mais le panneau est en paysage. Le
 * contrôleur lit la ligne X = position physique HORIZONTALE :
 *     fb[X * w + col], col = w-1-Y (Y inversé)
 * Formule dérivée des exemples officiels (Refs/3ds-examples) :
 * camera/video : v = draw_y + draw_x*height avec draw_y = height-j ;
 * sdmc         : v = j + i*240 (i<400, j<240).
 * Écrire comme un bitmap paysage (y*w+x) — l'implémentation d'avant —
 * intervertissait les axes : image tournée à 90°.
 */
static void blitTop(const uint32_t* src) {
    u16 w = 0, h = 0;
    uint8_t* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (!fb) return;
    /* w = 240 (largeur tampon = pas de ligne ET côté court de l'écran)
     * h = 400 (nb de lignes = côté long de l'écran physique)          */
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

static void clearBottom(void) {
    u16 w = 0, h = 0;
    uint8_t* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
    if (fb) memset(fb, 0, (u32)w * h * 3);
}

/* Exportés pour le probe GDB : le stdout invité n'atteint pas le log
 * hôte (printf Azahar non routé) — on publie des moyennes sur 120
 * frames, lues par arm-none-eabi-gdb comme gPortFrameCounter. */
volatile uint32_t gPortPerfFrameUs;
volatile uint32_t gPortPerfRenderUs;
volatile uint32_t gPortPerfBlitUs;

/* --- Presentation ------------------------------------------------------ */

/* Instrumentation perf (Phase PERF, avant d'optimiser — regle TMC).
 * Tous : svcGetSystemTick (268 MHz → µs = ticks/268).
 *   frame  = intervalle entre 2 presentations (jeu + rendu + vsync)
 *   render = rasterizer PPU
 *   blit   = copie BGR + gfxFlushBuffers/gfxSwapBuffers
 * Moyenne glissante par tranches de 120 frames publiée dans les
 * gPortPerf*. Entiers uniquement (pas de flottant, PRATIQUES §4). */
void Platform_PresentFrame(void) {
    static int sBound = 0;
    static u64 sPrevFrame = 0;
    static unsigned sLogCount = 0;
    static uint32_t sSumFrame, sSumRender, sSumBlit;
    u64 t0, t1, t2, frameUs;

    if (!sBound) {
        virtuappu_mode1_set_output_buffer(sFrame, FRAME_W);
        sBound = 1;
        /* Ecran bas : effacement UNIQUE des deux tampons (garantit du
         * noir sans payer 230 Ko de memset à chaque frame — le blit du
         * bas = 1er coût mesuré, 23,5 ms/58,5). Réactiver un clear par
         * frame à la Phase C (contenu réel en bas). */
        clearBottom(); gfxFlushBuffers(); gfxSwapBuffers();
        clearBottom(); gfxFlushBuffers(); gfxSwapBuffers();
    }

    t0 = svcGetSystemTick();
    frameUs = sPrevFrame ? (t0 - sPrevFrame) / 268 : 0;
    sPrevFrame = t0;

    /* Rendu logiciel de la fenêtre GBA (mode 0 — le jeu n'utilise que
     * ça). Lecture des registres via virtuappu_mode1_io_read*, JAMAIS
     * gIoMem directement pendant le rendu (PRATIQUES §6). */
    virtuappu_mode1_render_frame(&virtuappu_registers);
    t1 = svcGetSystemTick();

    blitTop(sFrame);
    /* clearBottom() : voir l'effacement unique à l'init — pas de
     * memset par frame (Phase C remplace tout ça par citro2d). */

    gfxFlushBuffers();
    gfxSwapBuffers();
    t2 = svcGetSystemTick();

    sSumFrame += (uint32_t)frameUs;
    sSumRender += (uint32_t)((t1 - t0) / 268);
    sSumBlit += (uint32_t)((t2 - t1) / 268);
    if (++sLogCount >= 120) {
        gPortPerfFrameUs = sSumFrame / 120;
        gPortPerfRenderUs = sSumRender / 120;
        gPortPerfBlitUs = sSumBlit / 120;
        printf("PERF frame_us=%u render_us=%u blit_us=%u\n",
               gPortPerfFrameUs, gPortPerfRenderUs, gPortPerfBlitUs);
        fflush(stdout);
        sLogCount = 0;
        sSumFrame = sSumRender = sSumBlit = 0;
    }
}
