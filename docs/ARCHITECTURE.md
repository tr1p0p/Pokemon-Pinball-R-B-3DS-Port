# Architecture — Port 3DS de Pokémon Pinball (Ruby & Sapphire)

*Document de stratégie vivant — mis à jour en fin de session 2026-10-28.*
*Références : `docs/PLAN.md` (décisions D1-D13, §4-6), `Refs/emerald-3ds/docs/ARCHITECTURE.md` (modèle).*

## 1. Vision

Un **port natif**, pas un émulateur : la décompilation pret (`Refs/pokepinballrs`,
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

## 2. Pipeline de frame

```
jeu (décomp, logique inchangée)
  │ écritures : gIoMem, gVram, gOamMem, gPltt (RAM — gba_mem.c)
  │ hooks copies (gba_ResolveCopyDest/RouteVram) → dirty + shadow keys
  ▼
┌─ rendu ─────────────────────────────────────────────────────────────┐
│ ACTIF  : gpu_render_3ds.c (Axe R) — quads natifs Pica200            │
│ FALLBK : VirtuaPPU 2 passes CPU (232/216) → buffers ABGR → GX       │
└─────────────────────────────────────────────────────────────────────┘
  ▼
presenter_3ds.c : 2 cibles Citro2D — haut 400×240 / bas 320×240
  (sFrame en linearMemAlign : GX ne traduit pas le .bss — piège connu)
```

## 3. Les couches

### 3.1 Jeu — `build/overlay` (jamais `Refs/`)

Les 77 `.c` du décomp sont copiés puis corrigés par
`platform/tools/apply_port_patches.py` + `platform/common/port/patches.json`
(**63 patchs** substitutions exactes, échec bruyant si le motif manque).
Exemples : padding `OamDataSimple` (`__attribute__((aligned(4)))` — bug GCC15 vs
agbcc, racine du « mix de sprites »), `gOamBuffer[512]`, caméra neutralisée
(`cameraYOffset = 0`), bille/traînée en Y monde, parks `baseY = 200 → 600`
(convention « caché » GBA qui devenait visible en bande 0), `ballInLowerHalf 232`,
`UpdateScrollingBackgroundTiles` → no-op, `BG_ADDR_FOR_BOARD_WRAP` → shadow key.

Invariant layout garanti par `_Static_assert` dans `platform/common/port/gba_ram.c` :
`OamDataSimple == 8`, `SpriteGroup == 0xB8`, `oam @ 0x08`, `spriteGroups @ 0x2F8`.

### 3.2 Mémoire GBA — `platform/common/port/`

`gba_mem.c` : `gIoMem/gEwram/gIwram/gBgPltt+gObjPltt/gVram/gOamMem` + résolution
des copies (D1 : DMA vers symboles natifs via `gba_ResolveCopyDest`).
`gba_ram.c` : symboles IWRAM/EWRAM/SRAM que les ld scripts GBA placeraient.
`board_split.c/h` (A4) : gestionnaire de split.

### 3.3 Split board — `board_split.c`

- **Monde absolu (Option A)** : caméra neutralisée, `baseY` = monde partout ;
  restage OAM par bande `wy = yOffset + baseY`, wrap Y à la sortie.
- **Pages de tuiles par bande** : les 56 rangées de la board sont résidentes en
  RAM (`gBoardBGTileBuffer/Alt`), le ring GBA (WRAP_ROW %22) est abandonné ;
  `BuildBand` ré-encode les cellules dans un pool par bande (dépalette/flips),
  `Fill(band)` écrit pool+map dans `gVram` (plage de lignes de la bande).
- **Écritures dynamiques** (lumières, pieges) : macro `BG_ADDR_FOR_BOARD_WRAP`
  → clé `0x06020000 + d*1024 + x*32` routée dans un store (RouteVram), fusionnée
  dans la map à chaque fill.
- **Restage Oam** : sprites groupés par bandes, matrices affines dans les blocs
  réservés 24..31 (entrées 96..127), sprites plafonnés à 96.

### 3.4 Rendu — `platform/3ds/source/gpu_render_3ds.c` (Axe R, en cours)

Modèle emerald-3ds (`3ds_video.c`) :

- **Atlas** 1024×1024 RGBA5551 (linear heap), 16384 slots 8×8, écriture Morton ;
  flushing mémoire linéaire une fois par `C3D_FrameEnd` (pas de flush par tuile).
- **Cache de tuiles** : clé `(adresse/32, banque palette, page)` — `page` (0/1)
  espace de noms par bande car le split réécrit `gVram` entre deux passes ;
  décodage 4/8 bpp + palette à la demande, invalidation par `memcmp` des octets +
  version de banque de palette. Pas de reset en cours de frame (16384 slots
  suffisent largement).
- **BG** : un quad texturé 8×8 par tuile (flips = échelle négative C2D ;
  `C2Di_CalcQuad` étend de `|scale|·8` depuis `pos` — le flip est un swap
  d'UV, pas un décalage). Scroll/wrap GBA exacts
  (TextMapOffset).
- **OBJ** : parcours 127→0, ordre GBA priorité 3→0 puis BG3..BG0 puis OBJ ;
  non-affine = cellules 8×8 ; affine = **M⁻¹** (GBA échantillonne
  `src = centre + M·(dst−centre)`), diagonal exact en quads axis-aligned,
  rotation via `C2D_DrawImageAtRotated` (cisaillage ignoré — limite connue).
  Wrap Y signé (y ≥ hauteur → −256).
- **Fallback** : VirtuaPPU conservé (`gPortNativeGpu = 0` si init GPU échoue).

### 3.5 Présentation — `presenter_3ds.c`

Citro2D/Citro3D : `C3D_FrameBegin(SYNCDRAW)` → draws → `C3D_FrameEnd` ; deux
`C2D_CreateScreenTarget` (haut 400×240, bas 320×240). Chemin historique (PPU →
`C3D_SyncDisplayTransfer` texture 512×256 → `C2D_DrawImage`) gardé pour le
fallback. PERF : `gPortPerfFrameUs/RenderUs/BlitUs` (moyennes 120 frames).

## 4. Décisions clés (rappel PLAN)

D2 split Y=232 · caméra supprimée (monde absolu) · xBRZ/view_policy = Axe 4 ·
HUD 3 modes (D8), défaut = bande basse · audio agbplay_core · cible 3DS+ROM USA ·
PRATIQUES.md fait foi (hot paths entiers, pas de div flottant, arch flags R10).

## 5. État au 2026-10-29 — dette ouverte

**Fait** : Phase C Citro2D (blit 23,5 → 7,9-12,9 ms), P4 mix de sprites corrigé
(padding `OamDataSimple`), A4 split 2 bandes opérationnel (restage OAM, pages de
tuiles, store d'écritures), caméra neutralisée, parks corrigés, matrices dans
blocs réservés. 95 % de rendu correct côté jeu (constat utilisateur) ; résidu :
bille derrière le cadre pendant le *ball save* (priorité OBJ/BG).

**En cours — Axe R** : `gpu_render_3ds.c` — **rendu natif validé** (captures
`azahar_shots/r9_fixed.png`, `r12_native3.png` : écran titre complet sur les
2 écrans). Racines du « rouge plein / bas noir » :
(1) `C2D_Init(128)` → 128 quads/frame PARTAGÉS entre les 2 écrans — `C2D_DrawImage`
rejetait silencieusement (budget emerald : `MAX_DRAWS 12288`) ;
(2) `C3D_FrameEnd(GX_CMDLIST_FLUSH)` **supprime** le flush du tas linéaire
citro3d (`if (!(flags & GX_CMDLIST_FLUSH)) GSPGPU_FlushDataCache(heap)` —
l'atlas et la géo y vivent) → `C3D_FrameEnd(0)` comme emerald ;
(3) depth test GEQUAL de `C2D_Prepare` arbitrait z mixtes → `Flat2D()`
(`C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR)`) ;
(4) **bug fatal** : `slotImage()` retournait un `C2D_Image.subtex` pointant
dans SA propre frame — lecture après retour = UV écrasées ≈ (0,0) →
tout échantillonné au coin de l'atlas (invisible/dégradé). Fix : subtex
dans la frame de l'appelant (pattern emerald `DrawSlotTinted`) ;
(5) palId 256c BG : `c256 ? 32 : entry>>12` ; flips : supprimer le `+8`
(`C2Di_CalcQuad` étend de `|scale|·8`, fabs côté affine).
L'hypothèse TexEnv ABGR est **réfutée** : `C2D_Prepare` ne touche que les
stages 4/5 et `C2Di_Update` reconfigure 0-3 à chaque changement de mode.
Probes live (GDB stub :34567) : `gPortNativeGpu` (bascule PPU/natif en
cours de session), `gPortGpuStats/GpuDispcnt/GpuDrops`. Atlas : reset
complet en début de frame si plein (`GpuRender_BeginFrame`, sûr via
SYNCDRAW) — sans ça, sessions longues = fond nu après ~16384 slots.

**Objectif NoSplit (réaffirmé 2026-10-28)** : comme `Refs/Pinball-NS`
(mod GBC « table complète »), la table entière = **un seul champ** en
continu ; sur 3DS, les 2 écrans composent le monde 0..447 (bandes 232/216,
D2) — c'est exactement ce que faisait le build PPU antérieur et la **base
du port**. Architecture de référence (session *« Autopsie Pinball-NS single
field »*, `ses_e809088a7ffeu7G9muCZiazQsC`) : composition par bandes
(136+144+10 lignes), copie 1:1 sans échelle, crop explicite en tête de
bande haute, un OAM par page, Y locaux par bande, HUD en bande dédiée,
frontière gérée côté sprites (halo bille).

**Split board restructuré (2026-10-28, fin de session)** : la préparation
par bande (registres VOFS 0/232, `Fill`, `RestageOam`) est passée
**dans** la frame native, bande après bande, avec draw immédiat — avant,
les 2 fills tournaient avant la frame (le restage bande 1 écrasait
l'OAM staging de la bande 0) et les 2 draws lisaient les registres jeu
restaurés (= miroir sur les 2 écrans). A/B PPU vs natif (`gPortNativeGpu`)
donne la même image = bug dans la chaîne split, pas dans les renderers.
Sondes à l'instant du draw (`GpuRender_DrawScene`, break 0x180610) :
staging OAM bande 0 présent (96 sprites, cap saturé), tuiles OBJ
remplies, matrices block 24 vide (bande 0 sans affine). Tests OBJ-only
(via GDB) : les sprites de la bande 0 existent — le « bruit BG »
top-left est en réalité des **panneaux OBJ mal positionnés**.

**Axe S — pipeline sprites natif (2026-10-29, RÉSOLU)** : le staging OAM
(`RestageOam` = cap/slots) est **retiré du chemin natif**. Le renderer lit
directement les structures jeu :
`buildObjWindow(worldY0,height)` 1×/bande (filtre `!active`, fenêtre monde)
→ `gOamBuffer[id].y + (group->baseY & ~0xFF)` (position écrite CHAQUE FRAME
par le process de l'entité + reconstruction du u8 GBA : bille 362 → 106+256,
parks `baseY 600` naturellement hors fenêtre) → `drawStagedObjs(prio)` (ids
décroissants, ordre GBA). `RestageOam` reste pour le fallback PPU seul.
**Gel caméra (Axe C, patch64)** : `UpdateFrameProcess2_CameraShakeDrain_
MainBoards` force `cameraYViewport = 80` → gates `UpdateFrameProcess0`
(<110/<168/<220/>63) toujours ouverts → gfx/positions des entités rafraîchis
chaque frame sur toute la table, quelle que soit la position de la bille
(recette des « bumpers seulement si bille en haut »). Confirmé live :
`YV=80` (gelé, camBase=62), `perf_frame=33441 µs = 30 FPS stable`,
`gpustats=0e4f0505`. Résultat : sprites corrects partout sur le board quel
que soit le mouvement de la bille.
⚠️ **Gel SUPPRIMÉ le 2026-10-29** : il bloquait la logique clé sur
`cameraYViewport` (scroll des bannières = séquence catch, seuil
`>138` de `CheckCatchTileRevealState`) → softlock. Remplacé par
**l'ouverture systématique des gates de culling** (voir ci-dessous).

**Session 2026-10-29 — stabilisation visuelle (7 racines, tous
confirmés par dump/recon offline) :**
1. **Bruit BG = `flipH`/`flipV` non-GBA** dans `board_split.c`
   (nibble-swap sans ordre d'octets / 16 premiers octets) — canon
   auto-cohérent mais faux à l'affichage, **identique PPU et natif** →
   flips GBA réels (509/928 cellules réparées en bande 0).
2. **FPS 30→20 = `ApplyBg1Art`** O(tuiles sales × cellules) ×4 fills
   après l'ouverture des gates indicateurs → inversé en O(cellules).
3. **Sprites manquants = gates `cameraYViewport >115/>130/>168`** de
   `ruby_process3_entities.c` (boxer/linoone/lanceur jamais appelés à
   YV=80) + saphir ×7 dont **formes inversées `if (0x76 < YV)`**.
4. **Softlock catch/cases absentes = gel YV** (scroll bannières +
   seuil >138) → gel supprimé ; vérifié : `cameraYViewport` ne sert
   qu'aux gates/`hudSpriteBaseY`/debug, **jamais aux positions**
   (`cameraYOffset=0` A4 + `cameraXOffset≈0` restent les termes de
   position).
5. **Ghosts = force-TRUE A4** (tous groupes actifs chaque frame =
   écrasement de la machine d'état GBA, FX de mode en position
   template) → patches force-TRUE **supprimés**, sémantique d'origine
   restaurée + culling ouvert : process0 ×14, indicateurs ×81
   `hudSpriteBaseY`, edge/lanceur, ruby/saphir process3.
6. **Wipe VRAM (`FadeOutScreen` 0x18000) routé sans la taille** →
   memset 96 Ko depuis `sOrig3` = smash BSS + store zéro →
   `gba_ResolveCopyDest(addr,size)` : routé seulement si l'écriture
   tient dans la zone (sinon gVram display).
7. **Durcissement pool** : 1023 tuiles (10 bits − bucket libre), slot 0
   = tuile zéro réservée, OOM → sentinelle 0xFFFF, re-capture **par
   zone** garde par invariant (`ZoneMapsPristine`, mesuré sur les
   binaires des 2 champs). Outils : `platform/tools/gdb/`
   (`dump_board.gdb` + `check_board_data.py` = **assert de la couche
   données BG** — invisible au diff PPU-vs-GPU, `obj_state` +
   `parks_audit`, `dma_obj_watch`).
Résultat utilisateur : « Quasi tout est réglé, le jeu se joue, plus de
ghost, évolution massive » — capture `session_finale_2026-10-29.png`,
30 FPS constants (`frame=33441`).

**Dette ouverte (état 2026-10-29, capture `session_finale_2026-10-29`)** :
- **Lanceur en « sprite alpha »** : ses 3 sprites (monde x 231/235/247)
  sont coupés par le bord x=240 — **le calcul est identique GBA**
  (camX≈0) → comparer à l'oracle mGBA avant tout patch.
- **Placements d'éléments/animations** : certains en haut au lieu d'en
  bas (constat utilisateur) — suspects : straddle Y=232 / Y monde.
- **Écran de terrain (field select) : éléments manquants** — scène
  non-split, jamais investiguée.
- Traînées/cadres FX_BASE (panneaux SAVE/CATCH) — à re-vérifier après
  les fixes (ball-save revenu ✓) ; `dma_obj_watch.gdb` prêt.
- **Mix DMA inter-champs** (tuile bumpers 372 écrasée — audit plages
  `OBJ_VRAM_ADDR_*`) — outil prêt, pas déclenché.
- Validation **saphir** (gates inversées + FX 44-47 saphir) et
  confirmation wipe en fin de partie (`watch &sOrig3` doit rester muet).
- straddle couture Y=232 (sprites traversants — cas Pinball-NS).

**À venir (prochaine session)** : placements Y + lanceur (vs oracle) →
field select → traînées FX_BASE + mix DMA inter-champs (watchs prêts) →
straddle → blend BLDCNT/BLDY (R4) → batching FastCells si Old3DS (R6) →
A7 HUD natif + view_policy (Axe 4) → son.

## 6. Outils

- `platform/tools/build.sh` — chaîne complète (assets/overlay/compile/data/link/3dsx) ;
  patchs dans `platform/common/port/patches.json` ; lien `-lcitro2d -lcitro3d -lctru`.
- `platform/tools/azahar_debug.sh` — run/shot/stop (⚠️ jamais `pkill -f azahar`,
  utiliser les motifs `[a]zahar` ; captures vers `/tmp/opencode/azahar_shots/`).
- `/tmp/opencode/b3/` — harness B3 vs mGBA (`b3_compare.py`, `--offset 370`),
  probes GDB (`probe_a4s1.gdb`, stub `:34567`, symboles `gPort*`).
- Références : `Refs/emerald-3ds` (moteur vidéo natif), `Refs/zelda-tmc-3ds`
  (VirtuaPPU, patterns Citro3D), `Refs/Pinball-NS` (split GBC), `Refs/3dbrew`.
