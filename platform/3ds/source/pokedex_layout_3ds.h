/*
 * pokedex_layout_3ds.h — pokédex pleine hauteur (lane R3d, arch/11 §3,
 * jalon 0.7).
 *
 * Source de vérité : JVPPBPort `src/pokedex.c` L2575-2793 (captures :
 * PortCaptureSecondPage / PortCaptureDrawer / PortCaptureDrawerText /
 * PortDexPortrait) + `JVPPBPort/src/layouts.c` L729-1029 (DexLayout,
 * découpe de la page GBA sur un canvas continu) + `JVPPBPort/include/
 * jvppbport.h` L161-197 (constantes).
 *
 * Adaptation 2 écrans : la référence compose sur UN canvas 256×448 ; ici
 * le canvas est 240×447 lignes, continu à travers la charnière (haut =
 * lignes 0..239, bas = 240..447 — même convention que SCORES_CANVAS_H,
 * presenter_3ds.c L87), centré horizontalement par écran (ox 80/40, comme
 * GBA_VIEW_OX / GBA_CONT_OX).
 *
 * Deux portes d'entrée :
 *   - Port_DexCapturePages(int backdrop) : appelée PAR LE JEU à l'init du
 *     dex (hook patches.json, gate PORT_R3_TITLE_EXIT) — hors frame C3D :
 *     AUCUN appel C3D/C2D. Elle ne fait que pousser les maps du jeu et
 *     REJOUER l'impression des pages (PortCaptureSecondPage), en
 *     sauvegard/restaurant la VRAM et les tampons — le rendu des pages est
 *     déporté dans PokedexLayout_Draw, seul lieu où le GPU tourne.
 *   - PokedexLayout_Active/Draw : appelées par le présentateur DANS la
 *     frame C3D (modèle bonus_layout_3ds / high_scores_layout_3ds).
 *     Draw REND d'abord les régions GBA nécessaires dans des cibles hors
 *     écran (C3D_TexInitVRAM pow2 + C3D_RenderTargetCreateFromTex, recette
 *     table_photo_3ds / layout_engine_3ds), avec les calques voulus masqués
 *     dans DISPCNT, puis compose le fond des deux écrans + portraits
 *     décodés ; la couche OBJ du jeu est repeinte par le présentateur
 *     par-dessus (snippet HOOKS_R3D.md : gPortSceneBackdrop + io[0] &=
 *     ~0x0F00).
 *
 * Base EU : les captures passent par les fonctions d'impression du jeu EU
 * telles quelles (PrintDexNumbersFromListPosition, PrintString,
 * PrintDexDescription) — feuille de glyphes étendue et 5 langues non
 * dupliquées ici.
 */
#ifndef POKEDEX_LAYOUT_3DS_H
#define POKEDEX_LAYOUT_3DS_H

#include <citro3d.h>

/* --- Géométrie (jvppbport.h L161-197 + layouts.c L750-763) --------------- */

#define DEX_CANVAS_W    240     /* largeur GBA = largeur du canvas */
#define DEX_CANVAS_H    447     /* haut 0..239 + bas 240..447 (charnière) */
#define DEX_HEADER_H    80      /* en-tête : lignes GBA 0..79 */
#define DEX_FOOTER      28      /* marge sous la dernière rangée */
#define DEX_ROW_H       36      /* rangée avec portrait (DEX_ROW_H layouts.c) */
#define DEX_TEXT_Y      10      /* texte 16 lignes depuis le haut de la rangée */
#define DEX_LINE_H      16      /* rangée d'1 liste GBA */
#define DEX_PORTRAIT_X  178
#define DEX_PORTRAIT_Y  2
#define DEX_SHADOW      2       /* ombre portée : décalage x/y du portrait */
#define DEX_TOTALS_H    22      /* Seen/Own : lignes GBA 120..141 */
#define DEX_TOTALS_SRC_Y 40     /* Seen/Own dans la capture liste (120 - 80) */
#define DEX_TOTALS_DST_Y (DEX_CANVAS_H - 4 - DEX_TOTALS_H) /* 421 */
#define DEX_PAGE_W      160     /* page de texte : colonnes GBA 0..159 */
#define DEX_PAGE_H      80      /* lignes GBA 80..159 */
#define DEX_ROWS        ((DEX_CANVAS_H - DEX_HEADER_H - DEX_FOOTER) / DEX_ROW_H) /* 9 */
#define DEX_PAGES       ((DEX_ROWS + 4) / 5)                                  /* 2 */
#define DEX_BAR_X       12      /* barre GBA : colonnes 12..15 (jvppbport) */
#define DEX_BAR_W       4
#define DEX_BAR_TOP     5       /* depuis le haut de la liste (ligne 80) */
#define DEX_BAR_H       71      /* lignes GBA 85..155 */
#define DEX_DRAWER_TEXT_H 48    /* une page de description */
#define DEX_DRAWER_END  16      /* dernières lignes du tiroir (bande basse) */
#define DEX_DRAWER_MAX_H (2 * DEX_DRAWER_TEXT_H + DEX_DRAWER_END) /* 112 */
#define DEX_PORTRAIT_W  48
#define DEX_PORTRAIT_H  32

/*
 * 1 = frame pokédex (gMain.mainState == STATE_POKEDEX). Tente l'init
 * paresseuse des textures : OOM → 0, le présentateur garde les scènes
 * classiques (modèle sHsInit, presenter_3ds.c L826-828).
 */
int PokedexLayout_Active(void);

/*
 * Compose le fond des deux écrans (clear + scène C2D compris) : en-tête
 * vivant, pages de liste, portraits, Seen/Own, barre longue + molette,
 * curseur, tiroir. Avant ça, REND les régions nécessaires dans des cibles
 * hors écran — DISPCNT et gPortSceneBackdrop sont filtrés puis RESTAURÉS
 * aussitôt, la replay sauvegarde/restaure la VRAM, l'OAM n'est touché que
 * pour garer le curseur/molette du jeu (voir .c). À appeler dans la frame
 * C3D après GpuRender_BeginFrame()/C2D_Prepare().
 */
void PokedexLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

/*
 * Hook appelé PAR LE JEU à l'init du dex (patches.json "src/pokedex.c",
 * gate PORT_R3_TITLE_EXIT) — HORS frame C3D : replay + pushes RAM/VRAM
 * uniquement, aucun appel C3D/C2D. backdrop != 0 : invalide la capture du
 * fond (elle est refaite au prochain Draw).
 */
void Port_DexCapturePages(int backdrop);

#endif /* POKEDEX_LAYOUT_3DS_H */
