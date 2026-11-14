/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * table_photo_3ds.h — lane R3a livrable 4 : photo de la table (option A)
 * ; correction R3b : la photo contient les DEUX bandes = la table
 * entière (portrait), pas seulement la bande 0.
 *
 * Modèle : JVPPBPort layouts.c MakeBonusImage lit gPortTablePictures
 * (sur PC : captures hors ligne, PORT_TABLE 256×448 = la table entière)
 * — ici il n'existe AUCUN buffer CPU à copier (composition directe en
 * quads GPU). La photo est donc une C3D_RenderTarget en VRAM, repeinte
 * par le présentateur depuis la branche split (le seul endroit où
 * ruby/sapphire est rendu), 2 passes par tick (bande 0 puis bande 1,
 * alignées sur un oxPhoto unique) et JAMAIS en bonus ; sa color sert de
 * photo.
 *
 * Deux consommateurs :
 *   - le fond atténué du board bonus (bonus_layout_3ds, livrable 4) :
 *     ImageOf renvoie la BANDE HAUTE 400×240 — le contrat R3a, qui
 *     l'affiche 1:1 dans l'écran haut, reste pixel-identique ;
 *   - les 2 miniatures du field select (R3b) : le contenu complet se
 *     reconstruit à partir des constantes TABLE_PHOTO_* ci-dessous.
 * Les photos vivent PAR CHAMP (0 = ruby, 1 = sapphire) — API :
 * 0 photo = repli « pas de photo » documenté (ex. warp debug direct en
 * bonus : aucun board split joué → fond d'aplat).
 */
#ifndef TABLE_PHOTO_3DS_H
#define TABLE_PHOTO_3DS_H

#include <stdbool.h>

#include <citro3d.h>
#include <citro2d.h>

/* --- Géométrie de la photo (source unique pour présentateur + miniatures)
 *
 * Cible : texture VRAM pow2 512×512 (C3D_TexInitVRAM impose du pow2) ;
 * région utile TABLE_PHOTO_W × TABLE_PHOTO_H = 400 × 464 :
 *   bande 0 en y 0    (hauteur 232 · VIEW_K = 240),
 *   bande 1 en y 240  (hauteur 216 · VIEW_K = 222.4) → 462.4 ≤ 464.
 * CONTENU = la table entière, les 2 bandes ALIGNÉES (oxPhoto unique) :
 *   CW = TABLE_W 256 · VIEW_K 240/232 = 264.83,
 *   CH = (232 + 216) · VIEW_K = 462.41,
 *   OX = (400 − CW)/2 = 67.59 — et NON VIEW_BOT_OX : les 2 écrans sont
 *   centrés sur le boîtier (ox différents AU-ÉCRAN, 67.6 / 27.6), mais
 *   la photo doit former UNE table continue à la couture. */
#define TABLE_PHOTO_TEX_W 512
#define TABLE_PHOTO_TEX_H 512
#define TABLE_PHOTO_W 400                       /* largeur de la cible */
#define TABLE_PHOTO_H 464                       /* hauteur utile (2 bandes) */
#define TABLE_PHOTO_CW (256.0f * 240.0f / 232.0f)          /* 264.83 */
#define TABLE_PHOTO_CH ((232.0f + 216.0f) * 240.0f / 232.0f) /* 462.41 */
#define TABLE_PHOTO_OX (((float)TABLE_PHOTO_W - TABLE_PHOTO_CW) * 0.5f) /* 67.59 */
#define TABLE_PHOTO_OY1 (232.0f * 240.0f / 232.0f)         /* 240.0 */

/* Capture paresseuse (la target du champ est créée au 1er appel, en
 * VRAM) — PASSE 0 (bande 0) : fait le C2D_TargetClear de la cible.
 * CONTRAT : à la sortie, la cible courante EST la photo —
 * l'appelant dessine immédiatement dedans (sa 2e passe de bande 0) puis
 * doit rebasculer sa propre cible (C2D_SceneBegin) : l'ordre compte, la
 * suite du frame repart de la bonne cible.
 * Rejet : field hors 0..1 (champ bonus) ⇒ false. C'est la garde
 * structurelle « jamais de rafraîchissement en bonus », même prédicat
 * que le dim côté bonus_layout (une cible hors 0..1 n'existe pas). */
bool TablePhoto_Capture(int field);

/* PASSE 1 (bande 1, R3b) : MÊME cible, SANS clear (la bande 0 a nettoyé
 * au tick courant, écriture de la moitié basse à y TABLE_PHOTO_OY1).
 * Même contrat de cible. false = rien à faire : champ hors 0..1, ou
 * target absente (la passe 0 de CE tick a échoué/été sautée). */
bool TablePhoto_CaptureBand1(int field);

/* false = pas encore de photo pour ce champ (repli propre : l'appelant
 * conserve son fond d'aplat). */
bool TablePhoto_Get(int field, C3D_RenderTarget **out);

/* Dernier champ non-bonus capturé (0 ou 1) : le bonus lit la photo de
 * la table d'où la bille vient, alors que gMain.selectedField vaut déjà
 * un champ bonus. */
int TablePhoto_LastMainField(void);

/* C3D_RenderTarget ne porte PAS la C3D_Tex (struct citro3d = frameBuf
 * seul, cf. c3d/renderqueue.h) : l'image à échantillonner se dérive
 * ici, à partir de la cible renvoyée par Get.
 * ATTENTION (R3b) : la sous-texture renvoyée reste la BANDE HAUTE
 * 400×240 — le contrat consommé par bonus_layout_3ds (1:1 écran haut,
 * inchangé). Le contenu complet (TABLE_PHOTO_OX/CW/CH) se reconstruit
 * côté consommateur (field_select_layout_3ds) sur img.tex. */
bool TablePhoto_ImageOf(const C3D_RenderTarget *target, C2D_Image *out);

#endif /* TABLE_PHOTO_3DS_H */
