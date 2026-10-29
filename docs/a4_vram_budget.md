# A4 — Découpe 2 bandes : forensique VRAM + preuves (2026-10-27)

État : analyse complète, code A4 non commencé. Ce doc est la référence
technique de l'étape 1 (board_split). Toutes les valeurs ci-dessous sont
**vérifiées sur les données réelles** (ROM/dumps), pas déduites.

## 1. Preuves — mapping anneau de scroll (layer « plateau » BG3)

- **Map BG3** = `graphics/stage/ruby/ruby_board_bg3_tilemap.bin` = 4096 o =
  32 colonnes × 64 rangées ; rangées 0..55 remplies → 56 × 8 = 448 px ✓.
- **Encodage prouvé** : sur la map, `idx_tuile // 32 = (rangée_map + 10) % 22`
  (vérifié : rangée 0 → slots 10, rangée 11 → 21, la séquence wrappe à 0).
  Les `BG_ADDR_FOR_BOARD_WRAP(y,x)` du jeu utilisent `(y+11)%22` car leur `y`
  est en coordonnées « board » = rangée_map + 1 (offset BOARD_ROW_OFFSET).
- **Source RAM** : `gBoardBGTileBuffer` (= `ruby_board_bgtop_tiles`, 32 lignes)
  pour lignes 0..31, `gBoardBGTileBufferAlt` (= `bgbottom`, 32 lignes) pour
  32..63 → **`ligne_ram(d) = d` en coordonnées rangée_map** (vérifié sur les
  3 flux : load initial `buffer[0xC00]`→slot13, `buffer[0x3000]`→slot0,
  table `gScrollTileUpdateTable` forward/backward). 1 ligne = `MEM_SIZE_OF_TILE_ROW`
  = 32 tuiles × 32 o = **1024 o** (32 tuiles = 256 px, board 240 px = 30 utiles).
- **Tous les 56 rows de board sont résidents en RAM** → pas de lecture ROM.
- Streaming GBA : anneau 22 lignes dans blocs char 2-3 ; fenêtre de caméra
  160 px = 20 lignes < 22 → ne sert JAMAIS 29 lignes d'un coup. **L'anneau %22
  doit être abandonné** : layout linéaire par bande (rangée_map → ligne 0..28
  / 0..26), re-mappage des entrées de map à chaque passe.

## 2. Mémoire VRAM GBA (96 Ko, `gVram`) — relevé exact

| Région | Contenu | Taille |
|---|---|---|
| 0x0000-0x4000 (bloc0) | 4 tilemaps 256×512 : BG3 sbase0, BG2 sbase2, BG0 sbase4, BG1 sbase6 | 16 Ko **plein** |
| 0x4000-0x8000 (bloc1, charbase BG2=1 et BG0=1) | BG2 rampes : 215 tuiles distinctes = 6880 o (lignes 0..6) ; HUD `HUD_TILES_A` ligne10 (1 Ko) + `_B` lignes11-12 (2 Ko) ; **libre : lignes 7-9 + 13-15 = 6 Ko** | 16 Ko |
| 0x8000-0x10000 (blocs2-3, charbase BG1=2 et BG3=2) | anneau BG3 (lignes0-21) + **BG1 : 300 tuiles distinctes = 9600 o dans lignes 22-31** (map BG1 = `ruby_board_bg1_tilemap.bin`, contenu lignes map 8..46, flip usage : 82 vflip/11 hflip — asset déjà compactée) | 32 Ko |
| 0x10000-0x18000 | OBJ (obj_tile_base = 0x10000, mode1.c:1247) | 32 Ko |

Fetch PPU : `row_base = char_base + idx*32 + …` **sans masque 0xFFFF**
(mode1.c:778/923/1046) — un tilemap peut indexer au-delà de 512 tuiles
(la map BG1 indexe déjà 704..1014 = dépasse le charblock, le hardware lit
dans le bloc suivant). Fenêtre adressable max par BG = charbase*0x4000 + 1023*32
→ depuis charbase 2 : borné à 0x10000 (ne peut **pas** aller dans l'OBJ).

## 3. Exigence par passe & le compte serré

Par passe, simultané : BG3 (29 lignes = **29 Ko**) + BG1 visible
(9,6 Ko, indispensable : barrières/rails lignes 8-46) + BG2 (7 Ko, bloquant
dans bloc1) + HUD (3 Ko, bande basse seulement).

Bloc2-3 = 32 Ko ; besoin = 29 + 9,6 = **38,6 Ko → dépassement 6,6 Ko**.
Bloc1 libre = 6 Ko → **gap final ≈ 0,6 Ko ≈ 19 tuiles** (ou ~1 tuile-ligne).
Objet : combler ≥ 600 o. Leviers (dans l'ordre de coût) :

- **L1 — dédup tuiles de marge BG3** : colonnes 0..1 et 30..31 répètent
  probablement la même art sur les 29 lignes (~58 tuiles ≈ 1,8 Ko) →
  tool de dédup sur bgtop/bgbottom (les 2 fichiers `.4bpp` non compressés
  existent) + re-map d'index par passe. Suffit seul si répétition réelle.
- **L2 — dédup miroirs BG1** : 300 « distinctes » hors canonicalisation
  hflip/vflip (déjà 82 vflip dans la map) — à mesurer.
- **L3 — pack HUD/BG2** : micro-gains (≤ 256 o), dernier recours.
- **L4 (recours visuel) — fusion BG1→BG3** : désactiver BG1, fusionner ses
  entrées dans la map BG3 (priorité change : BG1 était AU-DESSUS de BG2) —
  risque visuel, testable en playtest. Zéro coût mémoire.
- **OBJ-tail mort** : 0x10000-0x14000 = tuiles OBJ basses (indices 45..490
  vus en jeu) → impossible.

## 4. Écritures dynamiques (audit)

`BG_ADDR_FOR_BOARD_WRAP` utilisé dans `src/`, `data/rom_2.s`,
`src/save_and_restore_game.c` (sauvegarde/restaure l'anneau !).
Rows dynamiques (audit dédup) : 12, 20-37, 41, 42, 44-47 (board-rows).
**Collisions d'alias réelles** sous anneau %22 : (12,34), (20,42), (22,44),
(23,45), (24,46), (25,47) → l'adresse brute `0x06008xxx` est **ambiguë**
(2 rows visibles en même temps sur nos 2 bandes, impossible sur GBA fenêtre 160).
→ **Décision : passer par une clé-ombre côté port** : redéfinir la macro
(patch en-tête `gba/defines.h` via patches.json) vers
`SHADOW_BASE(=0x06020000) + band*0x10000 + ligne_bande*1024 + x*32`
(band = f(y) calculable au compile/asm time, `y` toujours littéral) ;
l'adaptateur DMA du port (`gba_ResolveCopyDest`, D1) route ce versoir vers
un hôte tampon ; `board_split` fusionne les écritures ombre dans le remplissage
par passe. Le remplissage vient des buffers RAM (statique) — les writes
dynamiques ne sont JAMAIS écrasés car fusionnés depuis l'ombre.

## 5. Séquence d'implémentation (inchangée, outil d'abord)

1. **Outil `budget_vram.py`** (host) : recompte exact des 4 invariants
   (tuiles distinctes BG1 dédup miroir, dédup colonnes marge BG3, BG2, HUD)
   → décide L1/L2 suffisants ou non **par nombres**.
2. `board_split.c/.h` : remplissage par passe (RAM→blocs2-3 linéaire + fusion
   ombre) + re-mappage map (prêt en mémoire hôte) + API `BoardSplit_Fill(band)`.
   Test hôte : round-trip y→ligne_ram, injectivité des clés ombre, couverture 56 rows.
3. Patchs jeu : caméra→0 (5 sites), culling→bande, `ballInLowerHalf` 244→232,
   macro wrap→clé-ombre, `UpdateScrollingBackgroundTiles`→no-op.
4. Presenter : 2 passes (frame_height 232/216, VOFS, BGxCNT overrides/bande).
5. Résidus : priorité bille/ball-save, compte OAM/bande, drain 448.

Référence architecture : `Refs/Pinball-NS` (bandes au rendu, 1 page vidéo +
1 OAM par moitié, Y local par page — on garde cette grammaire, pas son
double-update GBC qu'on n'a pas besoin de).
