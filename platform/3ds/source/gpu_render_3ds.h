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

/* Appelé une fois par frame (après C3D_FrameBegin, avant le premier
 * DrawScene) : réinitialise l'atlas plein. SYNCDRAW garantit que la frame
 * GPU précédente est consommée → les slots sont réutilisables. */
void GpuRender_BeginFrame(void);

/*
 * Dessine la scène GBA (240 x height) dans la cible C2D courante, en
 * coordonnées GBA (le caller fournit l'échelle vers la cible 400x240 /
 * 320x240). page = 0/1 : espace de noms des slots d'atlas (le split réécrit
 * gVram par bande entre deux DrawScene, même adresse = contenu différent).
 *
 * worldY0 : fenêtre monde pour les OBJ (Axe S). >= 0 = les sprites sont
 * lus directement dans les structures jeu (spriteGroups + gOamBuffer) et
 * filtrés sur [worldY0, worldY0+height) — c'est le chemin split board
 * (0 = bande haute, BOARD_SPLIT_Y = bande basse). < 0 = legacy OAM GBA
 * (gOamMem, scènes non-split, écran = monde).
 */
void GpuRender_DrawScene(int worldY0, int height, float sx, float sy, int page);

#endif /* GPU_RENDER_3DS_H */
