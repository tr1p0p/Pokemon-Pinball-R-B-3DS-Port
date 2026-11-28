# 03 — Mémoire GBA & split board

*Extrait de `docs/ARCHITECTURE.md` §3.2-3.3 + sections Split/Axe S de §5 — mis à jour en session 2026-10-30.*

## 1. Mémoire GBA — `platform/common/port/`

- `gba_mem.c` : `gIoMem / gEwram / gIwram / gBgPltt+gObjPltt / gVram / gOamMem`
  + **résolution des copies** (D1 : DMA vers symboles natifs via
  `gba_ResolveCopyDest`) ; `gba_ResolveCopyDest(addr, size)` route l'écriture
  **seulement si elle tient dans la zone** (sinon `gVram` display) — racine du
  bug wipe VRAM (memset 96 Ko depuis `sOrig3` = smash BSS).
- `gba_ram.c` : symboles IWRAM/EWRAM/SRAM que les ld scripts GBA placeraient ;
  porte les `_Static_assert` de layout (voir `02-jeu-overlay-patchs.md` §3).
- Hooks copies → dirty + shadow keys (consommés par le split et le cache de tuiles
  du renderer, `04-rendu-presentation.md`).
- `board_split.c/h` (A4) : gestionnaire de split.

## 2. Split board — `board_split.c`

### 2.1 Monde absolu (Option A)

Caméra neutralisée, `baseY` = monde partout ; restage OAM par bande
`wy = yOffset + baseY`, wrap Y à la sortie (`y ≥ hauteur → −256`).

### 2.2 Pages de tuiles par bande

- Les 56 rangées de la board sont **résidentes en RAM** (`gBoardBGTileBuffer/Alt`) ;
  le ring GBA (WRAP_ROW %22) est abandonné.
- `BuildBand` ré-encode les cellules dans un pool par bande (dépalette/flips) ;
  `Fill(band)` écrit pool+map dans `gVram` (plage de lignes de la bande).
- **Écritures dynamiques** (lumières, pièges) : macro `BG_ADDR_FOR_BOARD_WRAP`
  → clé `0x06020000 + d*1024 + x*32` routée dans un store (RouteVram),
  fusionnée dans la map à chaque fill.
- Flips **GBA réels** (les nibble-swaps non-GBA étaient la racine du « bruit BG »
  — 509/928 cellules réparées en bande 0).

### 2.3 Restage Oam

Sprites groupés par bandes, matrices affines dans les blocs réservés 24..31
(entrées 96..127), sprites plafonnés à 96.

### 2.4 Lien avec le renderer (Axe S, résolu 2026-10-29)

Le staging OAM (`RestageOam` = cap/slots) est **retiré du chemin natif** ; le
renderer lit directement les structures jeu :

```
buildObjWindow(worldY0, height)  1×/bande  (filtre !active, fenêtre monde)
→ gOamBuffer[id].y + (group->baseY & ~0xFF)   (position écrite CHAQUE FRAME
  par le process de l'entité + reconstruction du u8 GBA : bille 362 → 106+256,
  parks baseY 600 naturellement hors fenêtre)
→ drawStagedObjs(prio)  (ids décroissants, ordre GBA)
```

`RestageOam` reste pour le fallback PPU seul.

**Registres posés par bande (2026-11-08)** : VOFS = origine monde + wobble Y ;
**HOFS = wobble X seul** (`tiltX + screenShakeX` — `cameraBaseX` retiré du BG,
reporté sur les sprites via `sObjXOff` = delta X monde) ; **BG0 coupé des
bandes** (HUD extrait par `GpuRender_DrawHudBoard`) ; priorités natives
laissées telles quelles (BG3=3 / BG2=2 / BG1=1 — l'ancienne « force »
touchait `io[0x0C>>1]` = BG2CNT, PIEGES P-k).

## 3. Culling — gates systématiquement ouvertes

Le gel caméra (`cameraYViewport = 80`, patch64) a été **supprimé** (2026-10-29) :
il bloquait la logique clé sur `YV` (scroll des bannières = séquence catch,
seuil `>138` de `CheckCatchTileRevealState`) → softlock. Remplacé par
**l'ouverture systématique des gates de culling** : process0 ×14, indicateurs ×81
(`hudSpriteBaseY`), edge/lanceur, ruby/saphir process3 (formes inversées
`if (0x76 < YV)` incluses).

Vérifié : `cameraYViewport` ne sert **qu'**aux gates / `hudSpriteBaseY` / debug —
**jamais aux positions** (`cameraYOffset = 0` + `cameraXOffset ≈ 0` restent les
termes de position).

## 4. Convention des parks « caché »

Le GBA cachait les sprites par des `baseY` hors écran (OAM y ≥ 160). En monde
absolu (caméra à 0) ces positions deviennent visibles → sweep `≥ 200 → 600`
(et `180 → 600` jauge pikachu), et seuils de culling `baseY >= 200` en écran
redatés `>= 448` en monde (13 sites : portrait/catch/launcher).

`parks_audit` surveille `{160,164,168,180,184,200,244}` — **famille non convertie**
(en dette : `to_be_split` 632/672/674/711, `pichu_entity` 283/391,
clamps `>=180` de `portrait_display`, `groudon/kyogre/rayquaza` — voir
`08-etat-dette-et-outils.md`).

## 5. Objectif NoSplit (réaffirmé 2026-10-28)

Comme `upstream/Pinball-NS` (mod GBC « table complète ») : la table entière = **un seul
champ continu** ; sur 3DS, les 2 écrans composent le monde 0..447 (bandes 232/216,
D2) — exactement le comportement du build PPU antérieur. Architecture de référence
(session « Autopsie Pinball-NS single field », `ses_e809088a7ffeu7G9muCZiazQsC`) :
composition par bandes (136+144+10 lignes), copie 1:1 sans échelle, crop explicite
en tête de bande haute, un OAM par page, Y locaux par bande, HUD en bande dédiée,
frontière gérée côté sprites (halo bille).

## 6. Stratégie boards sur deux écrans (évaluation 2026-10-31, D14)

Le split-board est un **sandwich de 3 couches** — clé de toute la suite :

```
① LOGIQUE (mur source)   les 94 patchs : caméra monde (cameraYOffset=0),
                         culling >=448, parks convertis → le jeu "voit" tout
                         le board 240×448 au lieu d'une fenêtre 240×160
② BOARD (jeu, décomp)    dispatch par champ : ConfigureBoardProcessesForField()
                         + gBoardProcPairs[7 slots] + BoardStateDispatcher
                         (init/update/teardown) + data (collision, palsets,
                         BG LZ77, sprite groups)
③ PRÉSENTATION (split)   bandes 0/232 (232+216) → haut 400×240 / bas 320×240
```

- **Orthogonalité split ↔ board** : la couche ③ ne connaît pas l'identité du
  board — tout board qui respecte le contrat VRAM/OAM/palette (écritures GBA)
  hérite du split. **Mais la couche ① vit dans le mur** : un binaire mod patché
  ne contient pas nos 94 patchs → « faire tourner la ROM patchée » (recomp)
  perdrait le split sauf à le ré-implanter en hooks **par binaire**. D'où D14 :
  contrat GBA conservé, boards mod **portés en source** (décompilation ciblée).
- **Les boards bonus sont déjà dans le mur** : `spheal/kecleon/dusclops_process3`
  + scènes légendes `groudon/kyogre/rayquaza_process3` sont compilés dans notre
  binaire (data pals/collision/BG présente). Ils sont hors-jeu par **dette**,
  pas par absence : field select (L3) jamais investigué, scènes « non exposées »
  (`08` §2), **Q6 = Spheal/Kyogre réécrivent BG3 par frame** (le cas dur du
  split : invalidation de la couche BG à chaque frame sur les 2 bandes).
- **PLUS** ajoute ~2 boards bonus : anatomie de la ROM patchée nécessaire
  (dispatch + `*_process3` + art — l'art n'est **pas** au format LZ 32 Ko
  attendu : 0 bloc neuf mesuré, format à identifier).
- Ordre de travail retenu (lanes) : **B1 boards vanilla → B2 perf 60 →
  B3 boards PLUS**, détaillé `01-vision-et-decisions.md` §4.