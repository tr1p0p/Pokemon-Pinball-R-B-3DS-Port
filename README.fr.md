# Pokémon Pinball Ruby & Sapphire — Port 3DS

**Port natif Nintendo 3DS** de *Pokémon Pinball : Ruby & Sapphire* (GBA) — pas
un émulateur. Le port recompile les sources C du jeu décompilées avec devkitARM
moderne et ajoute une couche de présentation 3DS : la table GBA 240×448 est
répartie sur les deux écrans de la 3DS (haut + bas, coupe à Y=232). **Licence :
GPL-3.0-or-later**.

Projet de fan non officiel. Aucun contenu de jeu n'est inclus dans ce dépôt.
**Divulgation :** [DISCLOSURE.md](DISCLOSURE.md).

Nouveau sur la console ? Le guide joueur en anglais et le QR code du CIA sont
dans [PLAY-ON-3DS.md](PLAY-ON-3DS.md).

## État

**v1.0.1 (2026-12-01).** Hotfix : sortie HOME propre (handshake APT).

| Jalon | Date | Livré |
|---|---|---|
| 0.6 | 2026-11-23 | Rendu propre + parité Ruby/Sapphire |
| 0.8 | 2026-11-19 | Mod PLUS de bout en bout |
| 0.9 | 2026-12-01 | Mode d'exécution PLAYER : ROM sur SD découverte par SHA-1, cache `gamedata.bin` + barre de chargement, UID CIA `0xFF000` |
| 1.0 | 2026-12-01 | Persistance SRAM, 60 i/s, parité Sapphire + polish final de présentation (titre/options pixel-perfect plein écran, options en boîtes style jvppbport, correction des palettes Spoink/caverne, bannière BALL SAVE qui suit la balle dans les griffes de Latios) |
| **1.0.1** | **2026-12-01** | Sortie HOME propre : `aptInit()` redondant supprimé, hook de cycle de vie APT enregistré/désenregistré, poignée de fermeture libctru équilibrée |

Le mode PLAYER, la persistance SRAM (`sdmc:/3ds/pinball.sav`), la présentation
60 i/s et la parité Ruby/Sapphire sont livrés. La suite — tests, meilleur gyro,
vrai mode étiré et études exploratoires 3D/DS — est dans la
[feuille de route 1.x](docs/ROADMAP-1x.md). L'ancienne feuille de route bêta
(`docs/arch/11-roadmap-beta.md`) est historique, terminée jusqu'à 1.0.

## Fonctionnalités

- **Base EU par défaut** — 5 langues (EN/FR/DE/ES/IT) ; nécessite votre propre
  image ROM EU au démarrage (aucune ROM n'est fournie).
- **Variante base US** (`BASE=us`) — nécessite l'image USA ; référence de
  non-régression.
- Rendu GPU natif avec repli PPU VirtuaPPU.
- Audio m4a GBA complet, sortie NDSP au taux natif.
- Lane de mod PLUS v1.1.6 (`MOD=plus_v1_1_6`).
- Lane debug/entraînement (`DEBUG=1`).
- Sorties `.3dsx`, `.cia` et `.3ds`.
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
| `BASE=eu` (défaut) | rien de plus | Aucun dump ROM original requis sur la machine de build. |
| `BASE=us` | arbre base US | Les packs de langues exigent des dumps EU+USA propres, sinon repli anglais seul. |
| `DEBUG=1` | rien de plus | Lane debug/entraînement. **Exclusif de `MOD=`** (garde dure). |
| `MOD=plus_v1_1_6` | dump USA propre + `mods/PokemonPinballRSPlus-v1.1.6.ips` | Aucun des deux n'est publié ici : cette variante **n'est pas reproductible depuis ce seul dépôt** (voir `platform/tools/README_mod.md`). |
| Cible `cia` | `makerom` | `./platform/tools/build.sh cia` → `build/3ds/pinball.cia`. |

`platform/tools/rom_identity.py` **contrôle le SHA-1 de chaque build** : la
décomp doit être exactement au commit épinglé et son ROM construit
bit-identique à l'oracle — un ROM modifié échoue sèchement. Le build EU par
défaut ne nécessite aucun ROM original sur la machine de build ; le joueur
fournit le sien au démarrage.

```sh
./platform/tools/build.sh all                 # base EU par défaut
BASE=us ./platform/tools/build.sh all         # base US
DEBUG=1 ./platform/tools/build.sh all         # lane debug/entraînement
MOD=plus_v1_1_6 ./platform/tools/build.sh all # mod PLUS (voir tableau ci-dessus)
./platform/tools/build.sh cia                 # .cia (nécessite makerom)
```

## Installation sur 3DS

Mode d'usage : voir [README.md # Play on your 3DS](../README.md#play-on-your-3ds).

Les versions publiées utilisent `BASE=eu` et ne contiennent aucune ROM du jeu :
placez votre image ROM d'origine (non modifiée) dans `sdmc:/3ds/pinball/`
(par exemple `rom.gba`) ; le balayage couvre aussi `sdmc:/3ds/` et `sdmc:/`.
Tout fichier `*.gba` y est identifié par sa taille, son code jeu et son SHA-1
strict — aucun nom de fichier fixe n'est imposé. Le premier démarrage crée
`sdmc:/3ds/pinball/gamedata.bin`, un cache vérifié qui accélère les démarrages
suivants et affiche une barre de chargement ; un fichier absent ou incorrect
affiche un écran d'erreur. L'image doit correspondre à la région de la version
compilée : EU 16 777 216 octets, code `BPPP`, SHA-1 `b8b7881e…` pour `BASE=eu` ;
USA 8 388 608 octets, code `BPPE`, SHA-1 `9fec81ce…` pour `BASE=us`. Une version
EU refuse une ROM USA, et inversement.

Un fichier IPS facultatif de même nom de base, `sdmc:/3ds/pinball/rom.ips`, est
appliqué sur l'image d'origine ; les mods connus comme PLUS et DX sont reconnus
et signalés au démarrage. Les patchs BPS ne sont pas pris en charge
(`rom.bps` est refusé), et un IPS qui change la taille de la ROM est refusé.

Les instructions de prérequis et de compilation ci-dessus ne servent qu'à
reconstruire le port depuis les sources décompilées ; les joueurs n'en ont pas
besoin.

Guide joueur court **en anglais**, avec le QR code du CIA v1.0.1 :
[PLAY-ON-3DS.md](../PLAY-ON-3DS.md).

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

- [PLAY-ON-3DS.md](../PLAY-ON-3DS.md) — guide joueur anglais + QR code du CIA v1.0.1
- [DISCLOSURE.md](DISCLOSURE.md) — divulgation / aucun contenu de jeu fourni
- `docs/ROADMAP-1x.md` — feuille de route 1.x (tests, gyro, mode étiré, études 3D/DS)
- `docs/doc_eng/ARCHITECTURE.md` — architecture
- `docs/doc_eng/PLAN.md` — plan (historique)
- `docs/arch/11-roadmap-beta.md` — feuille de route bêta (historique, terminée jusqu'à 1.0)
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

Voir [DISCLOSURE.md](DISCLOSURE.md) — projet de fan non officiel, sans
affiliation avec Nintendo, Game Freak ou The Pokémon Company, aucune ROM ni
aucun IPS fourni.
