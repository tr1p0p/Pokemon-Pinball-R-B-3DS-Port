# Architecture — Port 3DS de Pokémon Pinball (Ruby & Sapphire)

*Document de stratégie vivant — mis à jour en fin de session 2026-11-08.*
*Références : `docs/PLAN.md` (décisions D1-D15, §4-6), `Refs/emerald-3ds/docs/ARCHITECTURE.md` (modèle),*
*`Refs/jvppbport/` (vue table statique, CC0 — source de D15 et de la §5.5).*

## 1. Vision

Un **port natif**, pas un émulateur : la décompilation pret (`Refs/pokepinballrs`,
même auteur que pokeemerald) est recompilée pour l'ARM11 et tourne **telle quelle**.
La couche `platform/` fournit ce que le hardware GBA faisait : RAM GBA (registres,
VRAM, OAM, palettes), DMA/entrées, et surtout le **rendu**.

Deux principes :

1. **Rendu 100 % GPU Pica200** (Citro2D/Citro3D), moteur natif inspiré d'emerald-3ds.
   Le PPU logiciel (VirtuaPPU, vendu de zelda-tmc-3ds) reste comme **fallback** et
   référence de pixels (diff interne PPU vs GPU).
2. **Split board** : la table de flipball fait 240×448 px (monde) affichée en
   **canvas 256×448** (D15 — 32 colonnes, modèle jvppbport). Elle est composée
   sur les 2 écrans 3DS : haut = monde 0..231, bas = monde 232..447 + HUD
   (D2 frontière à Y=232 alignée tuile), à **l'échelle UNIFORME k=240/232**
   (même échelle = couture alignée, aspect = `Refs/img/`). Scènes classiques :
   image GBA 240×160 en FIT aspect 1.5× en haut, miroir remplissage en bas.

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
  bandes centrées à l'échelle UNIFORME k=240/232 (D15) ; HOFS des bandes
  = wobble X seul ; HUD extrait par bande (GpuRender_DrawHudBoard), BG0
  non peint dans les bandes
  (sFrame en linearMemAlign : GX ne traduit pas le .bss — piège connu)
```

## 3. Les couches

### 3.1 Jeu — `build/overlay` (jamais `Refs/`)

Les 77 `.c` du décomp sont copiés puis corrigés par
`platform/tools/apply_port_patches.py` + `platform/common/port/patches.json`
(**126 patchs** substitutions exactes au 2026-11-08, échec bruyant si le motif
manque ; générique `all` pour les motifs répétés type parks).
Exemples : padding `OamDataSimple` (`__attribute__((aligned(4)))` — bug GCC15 vs
agbcc, racine du « mix de sprites »), `gOamBuffer[512]`, caméra neutralisée
(`cameraYOffset = tiltYOffset` — monde absolu + wobble), bille/traînée en Y
monde, parks `baseY = 200/180 → 600` (convention « caché » GBA = coord écran,
devenue visible en monde — famille portrait incluse depuis le 2026-11-08),
`ballInLowerHalf 232`, `UpdateScrollingBackgroundTiles` → no-op,
`BG_ADDR_FOR_BOARD_WRAP` → shadow key.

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

### 3.4 Rendu — `platform/3ds/source/gpu_render_3ds.c` (Axe R)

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
- **Transform bande (D15)** : `GpuRender_DrawScene(width, sx, sy, ox, oy,
  page)` — le caller fournit la largeur (256 table / 240 écran GBA),
  l'échelle et la translation ; **X sprite = monde + `sObjXOff =
  cameraBaseX`** (le pan fenêtre GBA est retiré des BG dessinés à scroll 0
  et reporté sur les sprites) ; **clip des tuiles [0, width)** (règle
  `RenderSprites` jvppbport — sinon un sprite à X négatif déborde dans
  les marges noires).
- **HUD** : `GpuRender_DrawHudBoard` (P1) lit la map BG0 **au moment du
  draw** (indépendant du VOFS) et redessine score rows 62-63 au bas de la
  table (`hudY = cameraScrollMaxY−80`, +144, décalages +8 cols 17-28 / +4
  bolt) et timer rows 11-12 → `(216, 8)` écran haut ; Y en coordonnées
  **locales à la bande** (`− worldY0`, piège payé : PIEGES P-l).
- **Priorités = registres du jeu, aucune force** (Ruby/Sapphire : BG0=0,
  BG1=1, BG2=2, BG3=3) — l'ancienne « force prio » de présentation
  touchait `io[0x0C>>1]` = **BG2CNT**, la couche des **rampes**
  (charblock 1 = `BG_VRAM_ADDR_RUBY_RAMP_TILES`) → bille (prio 3
  dynamique, `all_board_process7.c:77`) en tie = au-dessus des couloirs
  (PIEGES P-k). Corrigé 2026-11-08.
- **Fallback** : VirtuaPPU conservé (`gPortNativeGpu = 0` si init GPU échoue).

### 3.5 Présentation — `presenter_3ds.c`

Citro2D/Citro3D : `C3D_FrameBegin(SYNCDRAW)` → draws → `C3D_FrameEnd` ; deux
`C2D_CreateScreenTarget` (haut 400×240, bas 320×240). Chemin historique (PPU →
`C3D_SyncDisplayTransfer` texture 512×256 → `C2D_DrawImage`) gardé pour le
fallback. PERF : `gPortPerfFrameUs/RenderUs/BlitUs` (moyennes 120 frames).
**Projection D15 (2026-11-08)** : bandes centrées à l'échelle **uniforme
`k = 240/232`** — haut ≈ 265×240 (marge 67,6), bas top-aligné ≈ 265×223,5
(marge basse 16,5 sous le drain) ; même `k` sur les 2 écrans ⇒ couture
alignée, aspect préservé (= `Refs/img/`). Registres posés par bande puis
restaurés intégralement : VOFS = origine + wobble Y, **HOFS = wobble X
seul** (`cameraBaseX` retiré du BG, reporté sur les sprites), BG0 coupé
des bandes + `GpuRender_DrawHudBoard` appelé après chaque draw (DISPCNT
jeu restauré pour la gate). Le fallback PPU garde la fenêtre GBA 240
(sans les marges 256) mais la **même projection centrée** (A/B équivalent).

## 4. Décisions clés (rappel PLAN)

D2 split Y=232 · caméra supprimée (monde absolu) · **D15 vue statique
(2026-11-08)** : canvas 256 + échelle uniforme k=240/232 + modèle popup
jvppbport (P2) + HUD extrait par lignes de map BG0 (P1 fait) ; D7/xBRZ2_CROP
reste un mode **optionnel** (Axe 4) ·
HUD 3 modes (D8), défaut = bande basse · audio agbplay_core · cible 3DS+ROM USA ·
PRATIQUES.md fait foi (hot paths entiers, pas de div flottant, arch flags R10).

## 4.5 Données, patchs IPS & langues — structure validée (2026-10-29)

**État actuel** : le build **ne consomme aucune ROM** — les assets sont
générés depuis les PNG/WAV versionnés du décomp (gbagfx/wav2agb) ; la ROM
USA ne sert que d'oracle de référence. Le port est **recompilé depuis la
décomp** : le code ARM du ROM n'existe pas dans notre binaire — conséquence
directe sur la portée IPS (ci-dessous).

**Références étudiées (`Refs/`, session 2026-10-29) :**
- **emerald-3ds** : ses « patches » = *git-diff du décomp épinglé*
  (`upstream.lock` + `bootstrap.py`) — notre `patches.json` ≈ l'équivalent
  en substitutions exactes. Les **données** ne sont pas dans l'exécutable :
  un `builder/` séparé reconstruit un `.pak` **depuis la cartouche du
  joueur** en recettes auto-vérifiées (ops `C` copie / `F` fill / `Z` LZ77 /
  `R` remap bits / `L` littéraux + CRC-32 par fichier + *engine ABI*),
  **SHA-1 strict** par profil (ROM patchée = refusée), une **variante de
  build par langue** (`GAME_LANGUAGE` compilé, textes venus de la
  cartouche correspondante — pas de language pack runtime).
- **gbarecomp** : supporte **IPS/IPS32/BPS** via son launcher — la ROM
  *source* est vérifiée par SHA-1 (stock), le patch est appliqué dans un
  cache (`mods/rom-patches/`), **le ROM n'est jamais réécrit** ; un build
  « traduction » peut imposer le SHA-1 exact de sortie
  (`launcher_required_patch_sha1`) ; règle : *data-only = ouvert, patch
  code = corpus à regénérer*.

**Notre structure — 4 modules indépendants** (s'ajoutent sans toucher au
jeu / machine GBA / hôte des §3) :

1. **Profil ROM** — table `sha1 → {nom, langue, base offsets, flags}`.
   USA = profil n°1. Tout ajout (Europe, révision, hack data) = **une
   ligne de plus**. SHA-1 strict à la manière emerald-3ds : message lisible
   en cas de mismatch, jamais d'acceptation par défaut.
2. **Pipeline IPS** — module tiers ~100 lignes (IPS / IPS32 / BPS) :
   applique le patch sur **une copie** du baserom de l'utilisateur,
   vérifie le SHA-1 de sortie attendu par le profil, expose la ROM
   patchée en mémoire/cache. La source n'est jamais réécrite (règle
   gbarecomp).
3. **Extraction data par offsets** — un IPS modifie **en place** → les
   offsets sont stables même patchés : recette `{asset ↔ offset+taille
   ROM}` → les octets extraits **overrident** les assets générés par le
   décomp (le décomp reste la base bit-exacte pour tout ce que le hack
   n'a pas touché).
4. **Couche langues** — le décomp cible le USA mono-langue (D13) :
   l'Europe 5 langues = **un profil de recettes de plus** dont textes et
   graphismes sont extraits de la ROM EU (le décomp USA ne contient pas
   les strings EU). Choix de build par langue (modèle emerald-3ds) à
   réévaluer à la livraison.

**Portée honnête & refus documentés :**
- ✅ **data-only** (graphics, palettes, tilemaps, textes, tables) à
  layout préservé.
- ❌ **patches code ARM** : notre exécutable est du C recompilé, un
  patch d'instructions n'a aucune prise. **Mesuré cette session** :
  `PokemonPinballRSPlus-v1.1.6.ips` modifie **78 % des octets**, passe
  la ROM de 8 → 16 Mo et **déplace l'entry point ARM** = hack
  code+data → **hors périmètre de l'extraction data** ; le faire
  tourner demanderait un recompilateur de ROM (modèle gbarecomp, projet
  distinct) ou un fork source du hack.
- Décision utilisateur : priorité aux **hacks data / tweaks graphiques /
  traductions** (RS PLUS = documenté, pas promis).

**Ordre** : partie « B » — après les items visuels (N1 magasin, L3 field
select…), suivi dans `docs/TODO.md`.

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

**Session 2026-10-29 (2) — lanciers board (94 patchs / 0 échec) :**
1. **L1 lanceur « sprite alpha » clos** : X OAM identiques oracle/port
   (la coupure x=240 est légitime GBA) ; racine réelle = **palette slot 11
   partagée** (`PAL_IX_HATCH_EGG == PAL_IX_SPOINK == 11`, un seul gagnant
   par frame choisi par `if (cameraYViewport < 170)`) — 2 patchs « culling »
   déguisés forçaient la mauvaise frame → restauration. Glitch ~1 s
   pendant l'envol = GBA-pur (oracle identique ; visible seulement chez
   nous car les 2 écrans montrent tout) → **accepté** (même racine que les
   bugs « feu du nid »).
2. **Grille capture** : seuil de culling `baseY >= 200` exprimé en écran
   GBA (160 px) devenait un park en coord **monde** avec `cameraYOffset=0`
   → positions monde [200,448) parkées 600. **13 sites → `>= 448`**
   (portrait/catch/launcher) — cases à Y monde 292-333 retrouvées.
3. **Blinks board** : `build.sh` assemblait `data/*.s` avec l'include
   décomp **non patché** → macro anneau morte `0x6008xxx` (zone non
   routée, réécrite par `Fill`) ; fix = includes overlay + guards
   `__ASSEMBLER__` sur les 3 surcouches + macro sans suffixes C (GAS) →
   **149 clés `0x0602xxxx` dans `rom_2.o`** (preuve), lamps/holes/trap/
   power-up/saver/flèches clignotent.
4. **Jauge pikachu** : park GBA `baseY=180` (OAM y=164 ≥ 160 = caché) hors
   du sweep A4 `200→600` → repos `180→600` (l'event slide reste) ;
   `parks_audit` élargi `{160,164,168,180,184,200,244}`.

**Dette ouverte (état fin session 2026-10-29 (2))** :
- **N1 — Barre UI magasin (evo shop) collée sur l'écran bas** : persiste
  jusqu'à un événement « clean » (catch'em) → **1er item prochaine session**
  (scène à faire reproduire ; suspect = groupe UI shop jamais désactivé
  à la sortie du shop).
- **Field select : éléments manquants** — scène non-split, jamais
  investiguée (L3).
- **Famille de parks non convertie** (surveillance) : `to_be_split`
  632/672/674/711/…, `pichu_entity` 283/391, clamps `>=180` de
  `portrait_display`, `groudon/kyogre/rayquaza` (`>= 200` en écran,
  scènes bonus non exposées) — voir HANDOFF §2.4 ; `parks_audit` élargi.
- **Straddle couture Y=232** (sprites traversants — cas Pinball-NS).
- Validation **saphir** (gates inversées + FX 44-47) et confirmation wipe
  fin de partie (`watch &sOrig3` muet, `RECAP=0`).
- **Partie B — IPS/data/langues** : structure §4.5 ci-dessus, à implémenter
  après les items visuels.

**À venir** : N1 magasin → field select → straddle → blend BLDCNT/BLDY
(R4) → batching FastCells si Old3DS (R6) → A7 HUD natif + view_policy
(Axe 4) → son (agbplay) → **Partie B (§4.5)**.

## 5.5 Passerelles jvppbport
**Session 2026-11-08 (7) — intégration jvppbport (commit `bc51130`, 126
patchs / 0 échec) :**
1. **P0 présentation (D15)** : canvas **256** (32 colonnes — le GBA
   affichait une fenêtre 240 qui *panne* via `cameraBaseX ∈ [0,16]`,
   process2:148), bandes centrées **échelle uniforme** `k=240/232`
   (choix utilisateur = aspect `Refs/img/`), HOFS bande = wobble X seul +
   delta sprite X = `cameraBaseX`, clip canvas des tuiles sprite,
   non-split FIT 1.5×, fallback PPU même projection. Validé capture
   (couture invisible, contenu aligné sur les 2 écrans).
2. **P1 HUD extrait** (`GpuRender_DrawHudBoard`) : score + pièces droite
   rows 62-63 → bas de table (rangées 420..435, décalages +8/+4), timer
   rows 11-12 → `(216,8)` **écran haut**, BG0 coupé des 2 bandes — fin
   du « VOFS figé » et du score à faux. Bug de livraison (Y absolu vs
   local bande → score sous l'écran) corrigé le jour même : user « score
   revenu ».
3. **Fix plans (bille/couloirs)** : l'ancienne « force prio » touchait
   `io[0x0C>>1]` = **BG2CNT** (couche des rampes) et non BG3CNT → bille
   prio 3 en tie avec les couloirs → OBJ gagnait. Force retirée des 2
   blocs (BG3 = prio 3 natif). User : « bille/couloirs corrigée, board
   pleinement jouable ».
4. **Fix panneaux** : parks **écran** `180` (états BANNER/SHOP +
   `ClampPortraitSpritesToOffscreen` ×3) → parks **monde** 600 (5 patchs,
   règle r.3). Ancres de scène 267/300/333 conservées (position monde du
   trou central = correcte).
5. **Reste ouvert** : bumpers invisibles (item 6), grotte 8 px, cadre
   « BALL SAVE » → écran bas (= P2), aspiration torrent du trou central
   (écritures jeu directes dans l'anneau 0x8000..0xD800 : ni routées ni
   dirty — « purge VRAM qui reste »), **P2** popup, **P3** OAM 16 bits.

 — items visuels (2026-11-08)

*Comparaison item par item du `Refs/jvppbport/` (vue table statique, CC0)
contre nos items ouverts, et du pont à construire dans notre architecture.*

| # | Item | Chez jvppbport | Notre écart | Pont |
|---|------|----------------|-------------|------|
| 1 | **Cadre field select qui déborde pendant la roulette** | `layouts.c` re-laye toute la scène (dont « Field Select's border ») ; leurs `#ifdef` dans `field_select.c` = **balle FAST uniquement** — aucun fix du cadre | Scène non-split = fenêtre GBA ; suspect = reconstruction Axe S `gOamBuffer[id].y + (group->baseY & ~0xFF)` : un park `baseY=200` donne `&~0xFF = 0` → le wrap u8 du template ressort **visible en haut** | Diagnostiquer les SG_FIELD_SELECT_* (positions écrites frame par frame) ; si wrap = corriger la règle de reconstruction ou ranger la scène en « screen » comme leur classement `PORT_SPRITE_SCREEN` |
| 2 | **Glitch sur certains bouts du terrain** | Canvas 256 px de large (pas de fenêtre 240) + `PortOamSetX/Y` **16 bits pleins** (jamais de wrap 9 bits X) | Notre RestageOam : `ox ≥ 256 → ox−512`, cull `ox ≥ 240` (chemin PPU) ; natif = wrap Y signé | **Précision demandée à l'utilisateur** (gauche ? droite ? couture ?) avant de fixer |
| 3 | **Board collée au bas → boule figée** | `DrainFall` (staticview.c) : la bille accélère vers le bas en quittant la table (gravité, `DRAIN_START_SPEED/GRAVITY`) | Bande basse étirée 216→240 (`sy=1.111`) : bille drain `441` → coupée **exactement au bord d'écran**, 80 frames de délai → « figée » | (a) dessiner la bande basse en **1:1 vertical** (`h=216`, marge noire 24 px sous le drain) + (b) porter `DrainFall` (déjà analysé P1) : la bille glisse dans la marge et sort |
| 4 | **Germignon (Chikorita) coupé** | Pas de couture : canvas unique 448 px + `PortPopupWindow` aligne la fenêtre GBA sur la caméra pendant les scènes cadrées (catch/evolution/trou central) | Ancres portrait `267/300/333 − cameraYOffset` (monde, bande basse ✓) mais les scènes sur trous **haut** (141/214) + les **46 parks `baseY=180`** non convertis (L2) → hors-bandes/ghosts | **Décision = choisir la bande** (l'utilisateur) : re-ancrer les portraits de capture/évoluton dans la bande choisie (type `PortPopupWindow` : position fixe + snap), + conversion famille L2 (`180/200 → 600`) |
| 5 | **Timer des phases manquant** | ppu.c ~1281-1360 : **extraction explicite du HUD depuis BG0 par lignes de map** — score = rangées 62-63 (positionné par le handler VCount du jeu), **timer = rangées 11-12, colonnes 25-28**, dessiné à `PortHudSpot` si `PortHudTimerShown()` (`eventTimerType != NONE`) | Notre HUD = BG0 entier échantillonné **une fois** par frame à VOFS figé (352−232) → les rangées 11-12 (timer) tombent **hors fenêtre** : invisibles | Porter **leur extracteur de HUD** (score + timer par rangées de map, au moment du draw) → destination = notre ancre HUD écran bas ; couvre aussi une partie de N1 (contenus BG0 hors fenêtre) |
| 6 | **Zones bumpers actives sans bumpers** | **Rien** : leurs `#ifdef` dans `process6_collision.c` = balle FAST + `wallSteps` — collision = jeu pur | Jeu pur aussi chez nous (nos 2 patchs bumpers = parks FX électricité Minun/Plusle) → **divergence = logique entité vs collision** : les gardes `cameraYViewport` ouvertes (sweep A4/process3) ou l'état `pondBumperStates`/positions à lire | Diagnostic dans `ruby/sapphire_collision.c` + `main_board_bumpers.c` : qui active/désactive la zone, et quel gate maison l'a retiré — **pas un fix d'affichage** |

**État (2026-11-08)** :
- ✅ **3** DrainFall + bande basse 1:1 (fait antérieur, conservé) ;
- ✅ **5** extracteur HUD **porté** (`GpuRender_DrawHudBoard` : score rows
  62-63 → rangées 420..435 avec décalages +8/+4, timer → `(216,8)` écran
  haut) ;
- ✅ **bille/couloirs** (racine : force sur BG2CNT — §5 session 2026-11-08) ;
- ✅ **panneaux BANNER/SHOP** parks écran→monde (§5) ;
- ⏳ **4** Germignon/portraits → **P2** : la décision « bande » est tranchée
  = modèle jvppbport (`PortPopupWindow` : spot centré ou caméra, snap
  pendant les scènes cadrées) ; ajout utilisateur : cadre **« BALL SAVE »
  → écran bas** (popup camera-framed pendant `MODE_CHANGE_BALL_SAVER`) ;
- ⏳ **1** field select → **P3** (OAM 16 bits / règle de reconstruction) ;
- ⏳ **6** bumpers : diagnostic logique **confirmé ouvert** (déclaré par
  l'utilisateur — zones de bump actives, Pokémon bumpers absents de la
  zone étang) ;
- ⏳ **2** bords de terrain : précision utilisateur requise (→ P3) ;
- ➕ **aspiration torrent** du trou central : écritures jeu directes dans
  l'anneau (0x8000..0xD800) — jamais routées ni dirty-marked = le contenu
  de la fenêtre centrale n'est pas rafraîchi (« purge VRAM qui reste »).

**Ordre retenu** : **P2 (couche popup : 4 + BALL SAVE + N1/bannières) →
P3 (OAM 16 bits : 1 + 2) → 6 (logique bumpers) → torrent (écritures
anneau)**.

## 6. Outils

- `platform/tools/build.sh` — chaîne complète (assets/overlay/compile/data/link/3dsx) ;
  patchs dans `platform/common/port/patches.json` ; lien `-lcitro2d -lcitro3d -lctru`.
- `platform/tools/azahar_debug.sh` — run/shot/stop (⚠️ jamais `pkill -f azahar`,
  utiliser les motifs `[a]zahar` ; captures vers `/tmp/opencode/azahar_shots/`).
- **Capture sans vol de focus** : Ctrl+P (raccourci interne Azahar
  « Capture Screenshot ») → `~/.local/share/azahar-emu/screenshots/` —
  lancer avec `AZAHAR_QT_PLATFORM=xcb` pour piloter via `xdotool`
  (activer la fenêtre « Azahar <version> », **pas** « Qt Selection
  Owner ») ; la capture plein écran (portail GNOME) dépend du focus
  utilisateur — ne jamais lui voler la fenêtre.
- `/tmp/opencode/b3/` — harness B3 vs mGBA (`b3_compare.py`, `--offset 370`),
  probes GDB (`probe_a4s1.gdb`, stub `:34567`, symboles `gPort*`).
- Références : `Refs/emerald-3ds` (moteur vidéo natif), `Refs/zelda-tmc-3ds`
  (VirtuaPPU, patterns Citro3D), `Refs/Pinball-NS` (split GBC), `Refs/3dbrew`.
- **Fork Retnuhytnuob** (`github.com/Retnuhytnuob/pokepinballrs`, remote
  `retnuhyt` ajouté dans `Refs/pokepinballrs`, lecture seule) — même master que
  notre référence (`33ad42e8`) ; ses branches WIP = mine de savoir, **jamais
  fusionnées dans `Refs/`** (oracle). Pertinentes pour le port :
  `mem_consts` + `board_tile_addressing` + `bg0tilemapbuffer_addressing`
  (consts d'adressage tilemap/VRAM par board — indexation BG0, swaps Ruby),
  `travel-tracker-state` (états Pelipper/Spoink/Plusle-Minun/Makuhita/Gulpin),
  `sapphire-hatch-states` (machine d'éclosion, phases catch-burst), `spheal`
  (steps flipper/proc). Le reste (`move_externs`, `oamPackedDataType`,
  `mul_sin_cos`, `general_cleanup`, `switch_case_cleanup`,
  `directsound_emerald_names`, `cleanup_data_dump_comments`) = renommage
  cosmétique sans effet logique. **Rien sur ROM PAL/EU** (les branches
  `pal_*` = palettes, pas la région).
- **`platform/tools/gfx_segmenting/`** — outils gfx importés du fork (branche
  `interactive_segmenting_tool`) : `segment_gfx.py` (interactif, découpe un
  `.4bpp` en PNG nommés + `gfx_segments.json` via `split_gfx.py`/`gbagfx` de la
  décomp — chemins résolus depuis la racine du repo) et `split_pal.py` (éclate
  un `.gbapal` multi-palettes en `_N.gbapal`). Sert la Partie B (§4.5) :
  découpage/nommage des assets graphiques pour les recettes d'extraction.
  La famille `split_gfx`/`convert`/`prune`/`init_gfx_json` existe déjà dans
  `Refs/pokepinballrs/tools/gbagfx/oam_helper_scripts/` (fusionnée en amont).
