/*
 * bg_cook_3ds.h — cuisson BG par bande (lane R1, arch/11 §3, jalon 0.6).
 *
 * Remplace le « 1 quad par tuile » des couches BG (artefact « grillage »
 * N3DS : coutures des quads 8×8 à échelle fractionnaire k=240/232) par
 * 1 texture par couche × bande composée aux sémantiques GBA exactes,
 * affichée en 1 à 4 quads. Voir bg_cook_3ds.c pour le détail.
 */
#ifndef BG_COOK_3DS_H
#define BG_COOK_3DS_H

#include <stdbool.h>
#include <stdint.h>

/* Toggle probe (GDB stub :34567) : 1 = couches BG cuites (défaut),
 * 0 = repli par-tuile (chemin Axe R d'origine). */
extern volatile int gPortCooked;
/* Compteurs monotones — delta entre deux lectures GDB :
 *   Checked : lignes de map vérifiées (cle) ;
 *   Made    : lignes réellement cuites (garde Q6 : BG3 par frame) ;
 *   Quads   : quads cuits soumis (attendu ~6-24/bande) ;
 *   Drops   : quads rejetés par le budget C2D. */
extern volatile uint32_t gPortCookChecked;
extern volatile uint32_t gPortCookMade;
extern volatile uint32_t gPortCookQuads;
extern volatile uint32_t gPortCookDrops;

/* Textures : 3 vues (2 bandes split + fenêtre GBA legacy) × 4 couches =
 * 12 × 128 Ko = 1,5 Mo linear. false = OOM → repli par-tuile silencieux
 * (le reste du renderer n'est pas impacté). */
bool BgCook_Init(void);
void BgCook_Exit(void);

/*
 * Cuit (lignes sales seulement) puis dessine la couche `bg` :
 *   worldY0 >= 0 = bande split (0 = haute, BOARD_SPLIT_Y = basse, voFS/
 *   HOFS posés par le présentateur, fenêtre TABLE_W 256) ;
 *   worldY0 < 0  = scène legacy (fenêtre GBA 240, registres jeu bruts).
 *
 * Retourne 0 = non cuisinable → l'appelant garde drawBg() par-tuile :
 * gPortCooked = 0, map 512 de large (le jeu n'en a pas —
 * SetupDisplayRegistersForField = TXT256x512/256x256), canvas > 256,
 * ou texture indisponible (OOM).
 */
int BgCook_Render(int bg, int worldY0, int height, int width,
                  float sx, float sy, float ox, float oy);

#endif /* BG_COOK_3DS_H */