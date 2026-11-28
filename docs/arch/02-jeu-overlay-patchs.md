# 02 — Jeu : overlay & patches source

*Extrait de `docs/ARCHITECTURE.md` §3.1 — mis à jour en session 2026-10-30.*

## 1. Principe

Le décomp (`upstream/pokepinballrs`) n'est **jamais modifié**. Le build recopie ses
77 `.c` dans `build/overlay/` puis les corrige par **substitutions exactes** :

- `platform/tools/apply_port_patches.py` — copie décomp → overlay, applique les patchs ;
- `platform/common/port/patches.json` — **94 patchs** (compte de session 2026-10-29 (2)) ;
  **échec bruyant** si un motif manque (jamais d'application silencieuse).

C'est notre équivalent de la pile `patches/pokeemerald/*.patch` (56 diffs `git apply`)
d'emerald-3ds : mêmes rôles (épinglage + corrections de port), mécanisme plus simple
(substitution exacte vs diff d'arbre) adapté à des corrections ponctuelles.

## 2. Catégories de patchs (exemples)

| Catégorie | Exemple |
|---|---|
| Bug d'ABI compilateurs | padding `OamDataSimple` `__attribute__((aligned(4)))` (GCC15 vs agbcc — racine du « mix de sprites ») |
| Tailles buffers GBA | `gOamBuffer[512]` |
| Monde absolu (A4) | caméra neutralisée (`cameraYOffset = 0`), bille/traînée en Y monde, `ballInLowerHalf 232` |
| Conventions « caché » GBA | parks `baseY = 200 → 600` (et `180 → 600`, voir parks_audit) |
| Routage addresses | `BG_ADDR_FOR_BOARD_WRAP` → shadow key (RouteVram) |
| No-op hors périmètre | `UpdateScrollingBackgroundTiles` |
| Sémantique restaurée | suppression des `force-TRUE` (ghosts), gates de culling ouvertes systématiquement |

## 3. Invariants de layout

Garantis par `_Static_assert` dans `platform/common/port/gba_ram.c` :

```
sizeof(OamDataSimple) == 8
sizeof(SpriteGroup)   == 0xB8
oam          @ 0x08
spriteGroups @ 0x2F8
```

Tout patch qui touche une structure de ce lot doit re-vérifier ces asserts (build =
test).

## 4. Règles d'évolutivité (discipline emerald-3ds adoptée)

1. **Append-only** : les patchs ne se réordonnent pas ; une modification s'ajoute
   ou s'édite en place (une substitution = un objet reviewable).
2. **Échec bruyant** obligatoire (déjà en place).
3. **Aucun patch n'est ajouté pour compenser un bug de rendu sans racine confirmée**
   (leçons L1/culling déguisé, force-TRUE ghosts — sessions 2026-10-29).
4. Un patch source de plus = une ligne de `patches.json` ; rien d'autre à régénérer.

## 5. Frontière avec les autres couches

- La **machine GBA** (mémoire, split) : `03-memoire-split-board.md`.
- Le **code non décompilé / mods** (IPS) : `05-rom-identite-mods-ips.md` — un IPS
  ne devient un patch source ici que s'il est explicitement porté à la main
  (couche 3, squelette `mods/<hack>/`).