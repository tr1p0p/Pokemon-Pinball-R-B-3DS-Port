# SESSION R3 — Écrans UI : pokédex, bonus, field select, high scores (prompt)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : R1 +
> R2 livrées** (cuisson/'options') ; c'est la lane la plus **invasive sur le
> code de jeu** — patches dual-tree à écrire prudemment.

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**). Cette
session exécute la **lane R3 — écrans UI** (`docs/arch/11-roadmap-beta.md`,
jalon 0.7) : pokédex pleine hauteur à la JVPPBPort, présentation des boards
bonus, field select à 2 miniatures, high scores.

### État projet (30 s)

- BASE=eu défaut ; R1 (textures par couche×bande, `gPortCooked`) et R2
  (options persistantes + menu intégré) livrées ; R4 sapphire paritaire.
- Les 8 boards (ruby, sapphire, 6 bonus) sont compilés dans le binaire ;
  le jeu gère tout le contenu des bonus — seul le **présentateur** est à
  améliorer.

### Lecture obligatoire (ordre)

1. `docs/arch/11-roadmap-beta.md` §2-3 (R3, sources) ;
2. **Pokédex (la réussite majeure de JVPPBPort)** —
   `Refs/jvppbport/JVPPBPort/src/pokedex.c:2575-2790` :
   `PortCaptureSecondPage` (L2588-2626 : fait **rejouer au jeu** les pages
   suivantes — position +5, re-print, capture BG1 160×80, restauration
   VRAM), `PortDexPortrait` (L2746-2790 : décode `gMonPortraitGroupGfx`+
   palette, silhouette = pal[15], alpha 0 hors couleur 0, cache par marque),
   `PortCaptureDrawer`/`PortCaptureDrawerText` (L2663-2721 : tiroir +
   textes capturés page par page = **tout affiché d'un coup**),
   `PortDexPlaceSprites` (L2727-2740 : curseur/knob replacés),
   `PortDexScrollTo` ; constants `JVPPBPort/include/jvppbport.h:161-197` ;
   relayout : `JVPPBPort/src/layouts.c:729-1029` (DexLayout) ;
3. **Boards bonus / field select / high scores / titre** —
   `Refs/jvppbport/JVPPBPort/src/layouts.c` : bonus (L1031-1090 : écran GBA
   entier à (8,254) **par-dessus la table atténuée** brightness 77/256 +
   cadre 2 px ; fond = `KeepTable` `ppu.c:1244-1279` ou photo cuite),
   field select (L254-382 : 2 miniatures côte à côte + onglets du jeu),
   high scores (L384-726 : deux listes empilées), titre (L151-210 : item
   EXIT inséré) ; dispatch `PortScreenLayout()` par `gMain.mainState`
   (L1100-1133) ; photos de tables cuites par copies cachées du programme
   (`gamedata.c:299-364` — **fork interdit sur 3DS, refaire in-process**) ;
4. **Side panels** (optionnel, si le temps le permet) :
   `Refs/pokepinballrsEU/pc/ui.c` `DrawPanels` (L1237-1355, minimap 1 f/8) ;
5. Notre couture : `patches.json` dual-tree (**les fichiers pokedex.c/
   high_scores.c/field_select.c EU diffèrent de l'US — variants `eu`
   obligatoires**, mécanisme S3), présentateur (R1 : couches cuites =
   source de capture), `platform/3ds/source/presenter_3ds.c`.

### Spécification R3 (ordre de livraison interne)

1. **R3a — bonus + titre** (le plus simple, valider la technique) :
   présentation bonus (table atténuée + écran GBA + cadre, fond = snapshot
   des couches cuites R1) ; item EXIT au titre ; dispatch par mainState ;
2. **R3b — field select** : 2 miniatures ; les photos = snapshots des
   couches cuites de la dernière partie sur chaque table (pas de cook
   headless au premier lancement : fallback « pas de photo » propre, photo
   mise à jour en jouant — simplification assumée, documentée) ;
3. **R3c — high scores** : deux listes empilées ;
4. **R3d — pokédex** (la plus grosse pièce) : pages capturées, portraits
   décodés par entrée, tiroir tout-affiché, barre de scroll longue, curseur
   étendu (toutes les rangées), tactile éventuel (R2 a la couche input) ;
   ⚠️ **base EU** : le dex EU a la feuille de glyphes étendue + 5 langues —
   les captures passent par le code de jeu EU tel quel ;
5. Chaque étape : verdict écran utilisateur AVANT de passer à la suivante
   (règle « yeux » du projet), patches dual-tree auto-vérifiés (rejeu US +
   comptages), vanilla bit-exact options par défaut.

### Validation / livrables

Captures Azahar de chaque écran (dex EN/FR, bonus ruby+sapphire, field
select, scores), pas de régression sur les chemins existants (intro, jeu,
pause), docs (`11` R3 ✅, `04` §écrans, `08`, TODO/HANDOFF), commit + ff
master. Périmètre négatif : pas de 60fps (R6), pas de mods (R5), pas de
refonte du dispatch board.

---
*(Généré 2026-11-09 — `7039c95`.)*
