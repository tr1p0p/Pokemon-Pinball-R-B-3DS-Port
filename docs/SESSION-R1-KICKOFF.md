# SESSION R1 — Cuisson BG par bande (prompt de démarrage)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve (repo à jour :
> `eu-integration` == `master` == `748d0d2`).

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**, base de
travail). Cette session exécute la **lane R1 — cuisson BG par bande** de la
roadmap `docs/arch/11-roadmap-beta.md` (jalon 0.6). Objectif double :

1. **Tuer le « grillage »** : artefact beta N3DS = grille de tiles visible
   (seams des quads 8×8 posés à l'échelle fractionnaire k=240/232 ≈ 1,0345,
   UV aux bords sans inset demi-texel, backdrop qui transparaît entre quads —
   H1, diagnostic 2026-11-09) ;
2. **Faire tomber le coût quads** (~1700 quads/BG/bande → ~10-100 : 1 quad
   par couche par bande) — prérequis de la lane 60fps (`04` §6).

### État du projet (30 secondes)

- Build par défaut **BASE=eu** (décomp EU native multilingue,
  `Refs/pokepinballrsEU` épinglé `upstream_eu.lock`) ; `BASE=us` = banc de
  non-régression (161/0) + variante `MOD=`. Builds verts : EU 78/78 → 3dsx
  9,7M → cia 4,5M. Alpha→beta validé par l'utilisateur (dex 5 langues,
  portraits, sprites OK).
- Rendu ACTIF = chemin natif citro3d « 1 quad par tuile » depuis un atlas
  1024² RGBA5551 (16384 slots 8×8, invalidation memcmp + version de palette) ;
  FALLBACK = VirtuaPPU CPU 2 passes vers `sFrameTex`/`sBandTex1` (512×256) —
  structure de textures par bande **déjà là** à réutiliser. Split 240×448 en
  deux bandes 232+216, OAM restagé ≤128/bande. 30 fps constants.
- Probes live (GDB stub Azahar :34567) : `gPortPerfFrameUs/RenderUs/BlitUs`
  (mesure intro : 33441/2/27394 µs — le présent dépasse le budget 16,7 ms),
  `gPortGpuDrops` (à lire sur console pendant le grillage : si drops → H2
  budget quads passe devant H1, mais R1 règle les deux).

### Lecture obligatoire AVANT tout code (ordre)

1. `docs/arch/11-roadmap-beta.md` §2-3 (R1, sources d'inspiration) ;
2. `docs/arch/04-rendu-presentation.md` §1-6 (chaîne actuelle, chemin 60fps,
   Q6) ; `docs/arch/03-memoire-split-board.md` §6 (R0/split, budgets VRAM) ;
3. `docs/PRATIQUES.md` (règles du projet) ; `docs/arch/08` (dette ouverte) ;
4. Références (jamais modifier, uniquement lire) :
   - `Refs/pokepinballrsEU/pc/ppu.c` : `FetchTextRow` (L218-277 — composition
     d'une ligne BG aux sémantiques GBA exactes, transparent = 0x8000),
     cache `Band` rowKey/lineKey (L353-366, L676-704 — ne refetcher que les
     lignes sales), `RenderOutLine` (priorités/blend par pixel) ;
     `Refs/pokepinballrsEU/pc/gba_bios.c` `CaptureLine`/`RunLine` (L59-87,
     L238-269 — **les registres IO par scanline** existent dans ce jeu :
     blend/mosaic mid-frame, panneau boutique, barres de cutscene) ;
   - `Refs/jvppbport/JVPPBPort/src/staticview.c` : `PortStreamedWrite`
     (L368-421) + `sRowTiles[56][0x400]` — le GBA ne garde que 22 rangées de
     tiles board en VRAM sur 56 (wrap `(r+10)%22`) ; le port garde une copie
     intégrale MAJ par interception DMA ; `sLit`/`sLitSet` (L60-71, L394-417)
     = tuiles « allumées » (flèches, H-O-L-E, Saver) re-journalisées et
     **réappliquées immédiatement** après chaque rechargement de rangée (LE
     fix anti-clignotement) ; `PortBoardBuffersWritten` (L324-335, appelé
     depuis bios.c sur LZ77) = invalidation par écriture VRAM ;
   - `Refs/emerald-3ds/3ds_port/src/3ds_video.c` L4345-4420 : rendu de chaque
     couche BG dans une cible offscreen 1:1 entière puis scale une fois par
     couche (un seam y est impossible) — l'argument d'architecture.

### Spécification R1 (ce qu'il faut construire)

- **Par bande (232 / 216) et par couche BG (BG0..BG3)** : une texture RGBA5551
  dédiée (≈256×232+256×216 ×4 couches ≈ **0,94 Mo** linear — à vérifier dans
  le budget ; l'atlas 2 Mo reste pour les sprites/OBJ) ;
- Composition aux sémantiques GBA exactes (tilemap + tuiles atlas OU décodage
  direct gVram — au choix de l'implémentation, documenter le trade-off) avec
  **suivi de saleté par ligne** (modèle rowKey : hash/clé de la ligne de
  tilemap + état VRAM/palette de ses tuiles) ; le scroll vertical glisse par
  lignes déjà cuites ;
- **Invalidation** : brancher sur les écritures VRAM (le routage
  `gba_ResolveCopySrc/Dest` de `gba_mem.c` + les touches-ombre
  `port_BoardSplit_RouteVram` existent déjà) → marquer sales les lignes des
  bandes touchées ; palettes via le mécanisme `palVersion` existant ;
- **Garde Q6** : Spheal/Kyogre réécrivent BG3 **par frame** → ces couches
  doivent être invalidées chaque frame (coût accepté, mesurer) ;
- **Registres par scanline** : si BLDCNT/BGHOFS/blend changent en cours de
  frame (fenêtres, cutscenes), couper la bande de cuisson aux lignes où ils
  diffèrent (runs de lignes identiques) — ne PAS cuire par-dessus un effet
  mid-frame ;
- **Sortie** : 1 quad par couche par bande (UV entières, scroll = offset
  texel), sprites OAM **inchangés** (quads atlas actuels), HUD extrait
  existant inchangé ; derrière un `gPortCooked` (nouveau toggle probe,
  défaut activé après validation ; chemin par-tuile conservé en repli) ;
- **Invariant dur** : zéro modification du code de jeu (mur D14), fallback
  PPU intact (`gPortNativeGpu`), vanilla bit-exact (le build US reste vert).

### Plan de travail proposé

0. Lire docs+refs, écrire un mini-plan d'implémentation dans le rapport ;
   **lane D LIVRÉE — utiliser `DEBUG=1 ./platform/tools/build.sh all`** :
   warp direct vers les 8 boards (cfg `sdmc:/3ds/pinball_debug.cfg`,
   `field=kyogre|…`, `mode=catch|…`, trace `sdmc:/3ds/pinball_debug.log`),
   combo SELECT+↑+R = menu debug natif (déplacement balle/vitesse). Idéal
   pour mesurer Q6 (Spheal/Kyogre) sans passer par l'intro —
   `docs/SESSION-D-KICKOFF.md` ;
1. Mesurer l'état initial **sur board** (probes + `gPortGpuDrops`, intro ET
   ruby en jeu) — refix H1/H2 par la mesure ;
2. Cuisson BG1-3 d'abord (le plus statique), BG0/HUD ensuite si utile ;
3. Toggle `gPortCooked` + validation : captures Azahar avant/après (lé
   grillage doit disparaître), probes avant/après, harness
   `platform/tests/b3_compare.py` vs oracle ;
4. Sapphire/boards bonus : vérifier Q6 (BG3 par frame) et le coût réel ;
5. Docs à jour à la fin : `04` §5-6 (nouvelle architecture), `11` (R1 ✅),
   `08` (dette résiduelle), `TODO`/`HANDOFF` (bloc session) — puis commit
   (style du dépôt, une ligne descriptive longue, arbre propre, `Refs/`
   jamais committé) et fast-forward `master`.

### Ce que la session NE fait PAS

Pas de 60fps (R6), pas d'options/filtres (R2), pas d'UI (R3), pas de mods
(R5), pas de modification du décomp ou de `Refs/*`, pas de renumérotation du
mur de patchs. Si H2 (drops) est confirmé dominant par la mesure, le fix
budget (`C2D_Init`) est autorisé **en plus**, jamais à la place de R1.

---
*(Généré le 2026-11-09, fin de session beta-diagnostic — commit `748d0d2`.)*
