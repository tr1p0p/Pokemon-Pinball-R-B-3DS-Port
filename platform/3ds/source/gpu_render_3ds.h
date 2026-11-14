/*
 * gpu_render_3ds.h — moteur de rendu NATIF Pica200 (Axe R).
 * Voir gpu_render_3ds.c : remplace la rasterisation CPU (VirtuaPPU) par un
 * compositeur GPU direct modèle emerald-3ds (3ds_video.c).
 */
#ifndef GPU_RENDER_3DS_H
#define GPU_RENDER_3DS_H

#include <stdbool.h>

/* Atlas + caches. À appeler après C2D_Prepare(). false = fallback PPU. */
bool GpuRender_Init(void);
void GpuRender_Exit(void);

/* Appelé une fois par frame (après C3D_FrameBegin, avant le premier
 * DrawScene) : réinitialise l'atlas plein. SYNCDRAW garantit que la frame
 * GPU précédente est consommée → les slots sont réutilisables. */
void GpuRender_BeginFrame(void);

/*
 * Dessine la scène GBA dans la cible C2D courante, en coordonnées de la
 * canvas (width × height), transformée par l'échelle (sx, sy) puis la
 * translation écran (ox, oy). page = 0/1 : espace de noms des slots
 * d'atlas (le split réécrit gVram par bande entre deux DrawScene, même
 * adresse = contenu différent).
 *
 * worldY0 : fenêtre monde pour les OBJ (Axe S). >= 0 = les sprites sont
 * lus directement dans les structures jeu (spriteGroups + gOamBuffer) et
 * filtrés sur [worldY0, worldY0+height) — c'est le chemin split board
 * (0 = bande haute, BOARD_SPLIT_Y = bande basse). Ils sont décalés de
 * `cameraBaseX` (+ delta X) : leur valeur vient de `world −
 * cameraXOffset` (cameraXOffset inclut cameraBaseX = pan fenêtre GBA,
 * 0..16), alors que la table est peinte à scroll 0 sur les 32 colonnes
 * → canvas = monde pur (modèle jvppbport). < 0 = legacy OAM GBA
 * (gOamMem, scènes non-split, écran = monde, aucun delta).
 *
 * largeur 256 = table complète (BOARD_WIDTH 240 reste le monde de jeu) ;
 * 240 = fenêtre GBA (scènes non-split).
 */
void GpuRender_DrawScene(int worldY0, int height, int width, float sx,
                         float sy, float ox, float oy, int page);
/* HUD natif (P1) : score (map BG0 rows 62-63) + timer (rows 11-12)
 * lus dans la map BG0 et redessinés à leur place TABLE (modèle
 * jvppbport TakeHudPixels/DrawHud, voir le bloc dans le .c). Appelé
 * APRÈS le DrawScene de chaque bande avec sa fenêtre [worldY0,
 * worldY0+height) et sa transform (sx,sy,ox,oy) — le timer tombe en
 * bande haute, le score en bande basse. */
void GpuRender_DrawHudBoard(int worldY0, int height, float sx, float sy,
                            float ox, float oy, int page);

/* Cuisson BG (R1, bg_cook_3ds.c) : miroir palette RGBA5551 déjà converti
 * par updatePalette() + version des banques BG (sPalVersion[32] —
 * l'invalidation palette de la cuisson). */
const uint16_t* GpuRender_TexPal(void);
uint32_t GpuRender_BgPalVersion(void);

/* Probes GPU (GDB :34567 ; affichés par l'option SHOWFPS) : la scène
 * dernière (cellules << 16 | visibles) et les quads rejetés du buffer
 * citro2d (H2 budget). */
extern volatile uint32_t gPortGpuStats;
extern volatile uint32_t gPortGpuDrops;
/* R3c : 0 = DrawScene ne peint pas le fond backdrop (le présentateur a
 * déjà composé sa couche et ne veut que les OBJ). Défaut 1 = vanilla. */
extern volatile int gPortSceneBackdrop;

#endif /* GPU_RENDER_3DS_H */
