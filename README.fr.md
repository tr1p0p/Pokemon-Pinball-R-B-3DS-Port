# Pokémon Pinball Ruby & Sapphire — Port 3DS

**Port natif Nintendo 3DS** de *Pokémon Pinball : Ruby & Sapphire* (GBA) — pas
un émulateur. Le port recompile les sources C du jeu décompilées avec devkitARM
moderne et ajoute une couche de présentation 3DS : la table GBA 240×448 est
répartie sur les deux écrans de la 3DS (haut + bas, coupe à Y=232). **Licence :
GPL-3.0-or-later**.

Projet de fan non officiel. Aucun contenu de jeu n'est inclus dans ce dépôt.

## État

**Bêta jouable.**

| Jalon | Date | Livré |
|---|---|---|
| 0.6 | 2026-11-23 | Rendu propre + parité Ruby/Sapphire |
| 0.8 | 2026-11-19 | Mod PLUS de bout en bout |
| 0.9 (capacité) | 2026-11-28 | Présentation 59,7 i/s + audio NDSP au taux natif |

Reste ouvert : **persistance de la sauvegarde (SRAM)**, quelques bugs de
présentation et le panneau latéral — voir `docs/doc_eng/HANDOFF.md` et
`docs/doc_eng/TODO.md` pour la liste à jour. Feuille de route :
`docs/doc_eng/arch/11-roadmap-beta.md`.

## Fonctionnalités

- **Base EU par défaut** — 5 langues (EN/FR/DE/ES/IT), aucun dump ROM requis.
- **Variante base US** (`BASE=us`) — référence de non-régression.
- Rendu GPU natif avec repli PPU VirtuaPPU.
- Audio m4a GBA complet, sortie NDSP au taux natif.
- Lane de mod PLUS v1.1.6 (`MOD=plus_v1_1_6`).
- Lane debug/entraînement (`DEBUG=1`).
- Sorties `.3dsx` et `.cia`.
- Présentation 60 i/s (cadence GBA 59,7 Hz).

## Prérequis (machine de build)

- Linux
- `build-essential git jq libpng-dev`
- Python ≥ 3.11
- devkitPro : devkitARM, libctru, citro2d, citro3d, 3dstools (installation via
  `dkp-pacman` ; `DEVKITPRO` vaut par défaut `/opt/devkitpro`)
- Optionnel : `makerom` (uniquement pour la cible `.cia`)
- `pret/agbcc` installé dans **chaque** arbre de décomp (utilisé par la décomp
  uniquement, pour pré-générer les assets)

## Obtenir les sources

Ce dépôt contient **uniquement la couche port, les patches, les outils et la
documentation**. Les sources du jeu vivent dans **deux dépôts publics de
décompilation amont**, récupérés en tant que **sous-modules git** épinglés aux
commits exacts enregistrés dans `platform/common/port/upstream.lock` (`33ad42e`)
et `platform/common/port/upstream_eu.lock` (`29ae6f4`) — le build échoue sinon :

```sh
git clone --recurse-submodules https://forge.enmarge.art/tripop/pokemon-pinball-RB-3DS-Port.git
```

Pour un clone existant :

```sh
git submodule update --init
```

`git submodule status` affiche un préfixe d'espace quand un sous-module est à son
épingle. Le reste de `upstream/` reste dans le `.gitignore` (autres dépôts de
référence, non versionnés ici).

## Installation (clone vierge → build)

1. **Installer les prérequis** ci-dessus (devkitPro via `dkp-pacman` ;
   `DEVKITPRO` vaut par défaut `/opt/devkitpro`).
2. **Installer agbcc dans chaque décomp** selon son `INSTALL.md` :

   ```sh
   git clone https://github.com/pret/agbcc
   cd agbcc && ./build.sh
   ./install.sh ../pokepinballrs
   ./install.sh ../pokepinballrsEU
   ```

3. **Préparer chaque décomp une fois** — cela génère les assets
   `.4bpp`/`.gbapal`/`.bin` consommés par le build du port (un clone vierge n'en
   a aucun, et `build.sh` retomberait alors sur l'objectif `rom` de la décomp
   basé sur agbcc) :

   ```sh
   make -C upstream/pokepinballrs tools && make -C upstream/pokepinballrs -j$(nproc)
   make -C upstream/pokepinballrsEU tools && make -C upstream/pokepinballrsEU -j$(nproc)
   ```

4. **Builder** :

   ```sh
   ./platform/tools/build.sh all
   ```

   Sortie : `build/3ds/pinball.3dsx` (+ `.smdh`), `build/pinball_port.elf`.

## Variantes de build

| Variante | Ce qu'il faut | Notes |
|---|---|---|
| `BASE=eu` (défaut) | rien de plus | Aucun dump ROM original requis. |
| `BASE=us` | arbre base US | Les packs de langues exigent des dumps EU+USA propres, sinon repli anglais seul. |
| `DEBUG=1` | rien de plus | Lane debug/entraînement. **Exclusif de `MOD=`** (garde dure). |
| `MOD=plus_v1_1_6` | dump USA propre + `mods/PokemonPinballRSPlus-v1.1.6.ips` | Aucun des deux n'est publié ici : cette variante **n'est pas reproductible depuis ce seul dépôt** (voir `platform/tools/README_mod.md`). |
| Cible `cia` | `makerom` | `./platform/tools/build.sh cia` → `build/3ds/pinball.cia`. |

`platform/tools/rom_identity.py` **contrôle le SHA-1 de chaque build** : la
décomp doit être exactement au commit épinglé et son ROM construit
bit-identique à l'oracle — un ROM modifié échoue sèchement. Le build EU par
défaut ne nécessite aucun ROM original.

```sh
./platform/tools/build.sh all                 # base EU par défaut
BASE=us ./platform/tools/build.sh all         # base US
DEBUG=1 ./platform/tools/build.sh all         # lane debug/entraînement
MOD=plus_v1_1_6 ./platform/tools/build.sh all # mod PLUS (voir tableau ci-dessus)
./platform/tools/build.sh cia                 # .cia (nécessite makerom)
```

## Installation sur 3DS

- **`.3dsx`** : copier dans `sdmc:/3ds/pinball.3dsx`, lancer depuis le
  Homebrew Menu.
- **`.cia`** : installer via FBI.
- La configuration est enregistrée dans `sdmc:/3ds/pinball.cfg`.

Instructions complètes : `docs/doc_eng/MANUAL.md` (EN) / `docs/MANUAL.md` (FR).

## Commandes (résumé)

| 3DS | GBA |
|---|---|
| A / ZR / écran tactile | flipper gauche (A) |
| B / ZL | flipper droit (B) |
| SELECT + direction | tilt (comportement vanilla) |
| START | pause |
| Croix / Circle Pad / C-Stick | directions |
| L / R | report direct |
| X, Y | inutilisés |
| HOME | sortie propre |

Détails complets (y compris la config des boutons en jeu) :
`docs/doc_eng/MANUAL.md`.

## Structure du projet

```
platform/           couche port
  3ds/              cible 3DS (libctru / citro2d / citro3d)
  common/           code partagé (port, PPU, audio, view)
  tools/            outils de build et de vérification (point d'entrée build.sh)
  tests/            harnais de comparaison
mods/               recettes de mods
docs/               originaux français + miroirs anglais dans docs/doc_eng/
platform/tools/build.sh   point d'entrée du build
```

`build/`, `upstream/`, `roms/`, `saves/` sont locaux et ignorés par git.

## Documentation

- `docs/doc_eng/ARCHITECTURE.md` — architecture
- `docs/doc_eng/PLAN.md` — plan
- `docs/doc_eng/arch/11-roadmap-beta.md` — feuille de route bêta
- `PRATIQUES.md` — pratiques de codage/vérification
- `docs/doc_eng/LOTUS.md` — harnais de débogage IA
- `CREDITS.md` — crédits

## Licence

GPL-3.0-or-later — voir `LICENSE`.

- VirtuaPPU embarqué : GPL-3.0-or-later (`platform/common/ppu/`).
- Chaîne audio : CC0-1.0 (`platform/common/audio/LICENSE-CC0.txt`).
- Sources et assets du jeu **NON inclus** — les dépôts de décompilation amont
  gardent leurs propres conditions. Aucun contenu Nintendo / Game Freak n'est
  redistribué par ce dépôt.

## Crédits

Voir `CREDITS.md` — pret/pokepinballrs, Scannalupi300/pokepinballrsEU,
pret/agbcc, VirtuaPPU, zelda-tmc-3ds, jvppbport et autres.

## Avertissement

Projet de fan non officiel, sans affiliation avec Nintendo, Creatures Inc. ou
GAME FREAK. Ne distribuez pas de ROMs ni le jeu compilé.
