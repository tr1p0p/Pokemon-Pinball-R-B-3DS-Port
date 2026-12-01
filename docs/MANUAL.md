# Pokémon Pinball Ruby & Sapphire — Manuel 3DS (FR)

Projet de fan non officiel — port natif 3DS du jeu GBA. Aucun contenu de jeu
n'est inclus ; voir l'Avertissement en fin de document.

## 1. Ce qu'il vous faut

- Une console 3DS / 2DS avec **Luma3DS** (homebrew) installé.
- Une carte SD.
- Optionnel : **FBI** pour installer un build `.cia` (le build `.3dsx` ne
  nécessite rien au-delà du Homebrew Menu).

## 2. Installation

**`.3dsx` (recommandé) :**

1. Copier le fichier vers `sdmc:/3ds/pinball.3dsx`.
2. Le lancer depuis le Homebrew Menu.

**`.cia` :**

1. Le builder avec `./platform/tools/build.sh cia` (nécessite `makerom`) ou
   utiliser un fichier déjà compilé.
2. Le copier sur la carte SD et l'installer avec **FBI**.

**ROM requise au démarrage :** la version compilée ne contient aucune ROM du
jeu. Placez une image d'origine (non modifiée) dans
`sdmc:/3ds/pinball/rom.gba` avant de lancer le jeu. Le port vérifie sa taille,
son code jeu et son SHA-1 strict ; un fichier absent, erroné ou d'une autre
région affiche un écran d'erreur. Utilisez l'image EU (16 777 216 octets,
`BPPP`, SHA-1 `b8b7881e…`) pour la version `BASE=eu` par défaut, ou l'image USA
(8 388 608 octets, `BPPE`, SHA-1 `9fec81ce…`) pour `BASE=us`. Un fichier
`rom.ips` facultatif à côté de la ROM est appliqué sur l'image d'origine ; les
patchs BPS sont refusés.

**Premier démarrage :** avec une ROM valide, le jeu démarre — la présentation
répartit la table GBA 240×448 sur les écrans haut et bas (coupe à Y=232). La
configuration du port est créée dans `sdmc:/3ds/pinball.cfg`.

## 3. Sauvegardes

- Le jeu utilise un `.sav` au format GBA : **format EU** pour le build par
  défaut `BASE=eu`, **format US** pour `BASE=us`.
- Une sauvegarde existante peut être placée dans `sdmc:/3ds/pinball.sav` ; elle
  est validée (signature + checksum) au démarrage. Un fichier invalide est
  ignoré et le jeu démarre normalement.
- La **persistance de la sauvegarde SRAM** (écriture de la progression en jeu
  sur la carte SD) est prévue pour la **1.0** — voir l'état actuel dans
  `docs/doc_eng/TODO.md`. **Les sauvegardes peuvent encore ne pas survivre
  d'une session à l'autre.**

## 4. Commandes

Source de vérité : `platform/3ds/source/platform_3ds.c`, `buildKeyInput()`.

| GBA | 3DS | Note |
|---|---|---|
| A (flipper gauche) | A, ou ZR, ou écran tactile | ZR place le flipper sous l'index |
| B (flipper droit) | B, ou ZL | |
| SELECT | SELECT (+ direction = tilt) | le tilt est un comportement vanilla : SELECT+direction |
| START | START | menu pause, comportement GBA vanilla |
| Croix directionnelle | Croix / Circle Pad / C-Stick (New 3DS) | seuil digital ±20 |
| L / R | L / R | report direct |
| — | X, Y | inutilisés |
| — | HOME | sortie propre |

Notes :

- Le Circle Pad et le C-Stick agissent comme la croix (seuil digital ±20) ; la
  GBA n'a que 4 directions.
- L'écran de configuration des boutons du jeu (**Options → EDIT**) existe
  toujours — comportement vanilla. Il n'y a **aucun remapping au niveau du
  port**.

## 5. Menu Options

L'écran **Options** du jeu comporte des lignes propres au port sous la fenêtre
GBA (source : `platform/3ds/source/options_panel_3ds.c`) :

| Ligne | Valeurs | Signification |
|---|---|---|
| `FILTRE` | NET / LINEAIRE / GRILLE | sans filtre / linéaire / grille |
| `ECRAN` | ACTUEL (upscalé) / PIXEL-PERFECT / STRETCHED / GBA+ | disposition de l'écran |
| `GYRO` | OFF / ON | inclinaison de la console — implémenté, **pas encore totalement validé** |
| `SECOUSSE` | OFF / ON | vibration |
| `SHOWFPS` | OFF / ON | compteur d'i/s |
| `INTERP` | OFF / ON | interpolation d'images (R6) |

- **A** fait défiler la valeur de la ligne sélectionnée, **←/→** aussi, **B**
  sort.
- Les réglages sont enregistrés atomiquement dans `sdmc:/3ds/pinball.cfg`
  (clés `view`, `filter`, `gyro`, `rumble`, `showfps`, `interpolate`).

## 6. Dépannage

- **Écran noir / app absente du Homebrew Menu** : vérifier le chemin
  (`sdmc:/3ds/pinball.3dsx`) et votre version de Luma.
- **Écran d'erreur ROM** : vérifier que `sdmc:/3ds/pinball/rom.gba` contient
  l'image d'origine correspondant à la région de la version (voir §2) ; aucun
  patch BPS.
- **Pas de `.cia`** : il doit être construit avec `makerom`
  (`./platform/tools/build.sh cia`).
- **Échec du build de mod** (`MOD=plus_v1_1_6`) : voir
  `platform/tools/README_mod.md` — le mod nécessite un dump USA propre et le
  fichier IPS, ni l'un ni l'autre n'étant publié dans ce dépôt.
- **Échec du contrôle SHA-1** : les builds sont contrôlés par
  `platform/common/port/rom_profiles.toml` et les commits amont épinglés —
  utilisez les exacts commits de `platform/common/port/upstream.lock` /
  `upstream_eu.lock`, et des dumps propres (non modifiés) là où un dump est
  requis.

## 7. Avertissement

Projet de fan non officiel, sans affiliation ni endorsement de Nintendo,
Creatures Inc. ou GAME FREAK. Ce dépôt ne contient aucune ROM ni contenu de jeu
d'origine : le jeu nécessite votre propre image ROM au démarrage, et vous ne
devez distribuer ni ROMs ni jeu compilé.
