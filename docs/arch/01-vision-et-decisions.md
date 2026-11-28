# 01 — Vision & décisions clés

*Extrait de `docs/ARCHITECTURE.md` §1 et §4 — mis à jour en session 2026-10-30.*
*Références : `docs/PLAN.md` (décisions D1-D13, §4-6), `upstream/emerald-3ds/docs/ARCHITECTURE.md` (modèle).*

## 1. Vision

Un **port natif**, pas un émulateur : la décompilation pret (`upstream/pokepinballrs`,
même auteur que pokeemerald) est recompilée pour l'ARM11 et tourne **telle quelle**.
La couche `platform/` fournit ce que le hardware GBA faisait : RAM GBA (registres,
VRAM, OAM, palettes), DMA/entrées, et surtout le **rendu**.

Deux principes :

1. **Rendu 100 % GPU Pica200** (Citro2D/Citro3D), moteur natif inspiré d'emerald-3ds.
   Le PPU logiciel (VirtuaPPU, vendu de zelda-tmc-3ds) reste comme **fallback** et
   référence de pixels (diff interne PPU vs GPU).
2. **Split board** : la table de flipball fait 240×448 px. Elle est composée sur
   les 2 écrans 3DS : haut = monde 0..231, bas = monde 232..447 + HUD GBA
   (D2 frontière à Y=232 alignée tuile). Scènes classiques : image GBA 240×160
   étirée en haut (FIT), miroir en bas (le HUD natif A7/D8 remplacera).

## 2. Décisions clés (rappel PLAN)

- **D2** split Y=232 (frontière alignée tuile, 2 bandes : monde 0..231 / 232..447).
- **Caméra supprimée** : monde absolu (`cameraYOffset = 0`), `baseY` en coordonnées monde.
- **xBRZ / view_policy = Axe 4** (upscaling : axe unique, pas de politique mixte).
- **HUD 3 modes (D8)**, défaut = bande basse ; A7 = HUD natif en fin de parcours.
- **Audio : agbplay_core** (pas de m4a réimplémenté).
- **Cible : 3DS + ROM USA** en référence bit-exacte (l'Europe est la couche langues,
  voir `07-extraction-eu-gbarecomp.md`).
- **PRATIQUES.md fait foi** : hot paths entiers, pas de division flottante,
  arch flags R10.
- **D13** : le décomp cible le USA mono-langue ; les langues EU sont une couche
  de données au-dessus (voir `06-donnees-recettes-langues.md`).
- **D14** (évaluation 2026-10-31) : **l'architecture boards = contrat GBA
  conservé + backend natif**. Le split 240×448 est orthogonal à l'identité du
  board : tout board respectant le contrat VRAM/OAM/palette hérite du split —
  **mais les 94 patchs logique (caméra monde, culling, parks) vivent dans le mur
  source**, un binaire mod ne les a pas. D'où : (a) exécuter des ROM patchées
  (recomp type gbarecomp/Pinball-NS) = écarté pour les boards (ré-implanter le
  split en hooks **par binaire**) ; (b) display 100 % code pur (supprimer le
  modèle VRAM/OAM) = écarté (casse l'oracle PPU + l'injection data mods) ;
  (c) retenu : **porte GBA (sémantique) + rendu natif (déjà actif, Axe R) +
  portage des boards mod par décompilation ciblée**. Chiffres de l'évaluation
  (diff fonctionnel vanilla↔PLUS, map comme table de noms) : 215 fonctions
  bit-identiques (le diff est fiable), dex 22/41 réécrites, boards ~50 %
  « réécrites » (±15 % : seuil k-mers contaminé par les literals d'adresses),
  0 bloc LZ 32 Ko neuf (art des nouveaux boards à anatomier). Détail :
  `03-memoire-split-board.md` §6, `04-rendu-presentation.md` §6.

## 3. Frontières du projet (invariants)

| Invariant | Pourquoi |
|---|---|
| `upstream/` n'est **jamais** modifié — le décomp est la base bit-exacte | régénérabilité, oracle |
| Le code qui s'exécute = **seulement** le C de la décomp recompilé | pas d'émulation, pas de ROM en exécution |
| Le build de base **ne consomme aucune ROM** (assets = PNG/WAV du décomp) | dev sans ROM, provenance claire |
| Une ROM ne sert que de **source d'extraction** ou d'oracle — jamais réécrite | règle gbarecomp/emerald |
| Toute donnée dérivée d'une ROM passe par une **recette vérifiée** (CRC) | reproductibilité |

## 4. Ordre de travail

**Priorité déclarée par l'utilisateur (2026-10-31) : les boards sur les deux
écrans** — c'est l'atout du port. Tout le reste se déduit de là (D14) :

1. **B1 — boards vanilla sur split** : exposer les boards bonus déjà compilés
   dans le mur (spheal/kecleon/dusclops + scènes légendes groudon/kyogre/
   rayquaza) via field select (L3) ; traiter Q6 (BG3 réécrit par frame).
   Zéro mod, zéro RE — le code et la data sont déjà dans notre binaire.
2. **B2 — perf 60 FPS** (sans accélération du jeu) : mesurer le budget
   16,7 ms (probes `gPortPerf*`) → cuisson des BG statiques par bande
   (levier 30→60 identifié, `04` §6).
3. **B3 — boards PLUS** : anatomie de la ROM patchée (art + dispatch +
   `*_process3` neufs) → portage par **décompilation ciblée** (R1) en patches
   source sur le mur — le split tombe tout seul.
4. Side quests (non bloquants) : numéros dex glitchés + portraits (29 fct dex
   réécrites par le mod + F3b), persistance save (P1) + injection `.sav` (P2),
   F2.3 (13 assets modifiés), dette visuelle résiduelle (N1 magasin,
   straddle, R4 blend, HUD A7, son agbplay) — suivi `docs/TODO.md`.

**Partie B** (identité/IPS/data/langues) : démarrée 2026-10-30 — F1+F2+F3a
livrés (voir `05-rom-identite-mods-ips.md` §5-6) ; le reste suit les besoins
des lanes B1-B3.