# SESSION R3 — ÉCRANS UI — STATE OF DELIVERY 2026-11-14 (session stopped partial)

> **This file is the state of the R3 lane** (mirror of `SESSION-R2-PLAN.md`). Read it
> **before** `SESSION-R3-KICKOFF.md` on return — the kickoff's « state 30 s » assumes
> the lane untouched, the reality has diverged.
> Branch `eu-integration` @ `3c5b76c`, BASE=eu. Session of 2026-11-14 = nocturnal
> **code only** (user absent, validation next day), stopped on explicit request
> « the session takes too much time ».

## 1. State per deliverable (order of internal delivery R3a→d)

| piece | state | artefact |
|---|---|---|
| **R3a — bonus + titre (EXIT)** | ✅ **complet, intégré, buildé** (yeux pending) | worktree `team-r3a-bonus-title` (même worktree que R3b) : livr.1 `title_layout_3ds.{c,h}` (hooks `Port_TitleExitInput/Draw/Take`, **zéro écrit SRAM** = R7) + `build.sh` gate `-DPORT_R3_TITLE_EXIT=1` **par fichier sur `titlescreen.c`** (globale = ouvre aussi l'insert R3d de pokedex.c → lien cassé) ; livr.2 dispatch `STATE_TITLE` → canvas continu (sans lui `TITLE_EXIT_Y 176` tomberait à 264 px = hors écran) ; livr.3 `bonus_layout_3ds.{c,h}` = cadre 2 px `0xFFE6E6E6` + écran GBA 240×160 ×1,3 centré (4,16) en bas + haut atténué ; livr.4 `table_photo_3ds.{c,h}` = target 512×256 **par champ**, capture 1/30 frames dans la branche `split` après la bande 0, dim 0.70 = `77/256` en TEV. Symbols vérifiés dans l'ELF. |
| **R3b — field select 2 miniatures** | ✅ **complet, intégré, buildé** (yeux pending) | `field_select_layout_3ds.{c,h}` : 2 cartes 108×184 (X 8/124, Y 48 → 232 ≤ 240), cadre orange 2 px, non-choisie à `FS_DIM` 110/256, **contain** sans crop (échelle 0,3979), repli aplat `FS_DARK` = « pas de photo ». Dispatch `STATE_FIELD_SELECT` dans le canvas continu. OBJ du jeu repassé au-dessus via `gPortSceneBackdrop=0` + `io[0] &= ~0x0F00`. **Photo élargie aux 2 bandes** (target 512×512, `TABLE_PHOTO_OX 67,59` **commun** aux 2 bandes + `TABLE_PHOTO_OY1 240` — piège ox-par-écran de R2 évité). |
| **R3c — high scores 2 listes empilées** | ✅ **codé + BRANCHÉ** (non commité, choix utilisateur) | `platform/3ds/source/high_scores_layout_3ds.{c,h}` (584+183 l.) **+** entrée `patches.json` `src/high_scores.c` (`PortCaptureBgMap`/`PortHighScoreNameEntryRow`, fragment verbatim du `.h`) **+** branche `presenter_3ds.c` sur `STATE_SCORES_*` **+** toggle `gPortSceneBackdrop` (`gpu_render_3ds.c/.h`) pour repasser la couche OBJ au-dessus. Build `146/26/0 · 78/78 · ELF 12M · 3DSX 9,8M`, symbols dans l'ELF. **Reste : verdict yeux.** |
| **R3d — pokédex 2 pages** | 🟡 **diagnostiqué, capture à refaire en GPU** | module `pokedex_layout_3ds.{c,h}` (988 l.) câblé (branche avant `BonusLayout_Active()`, gate `pokedex` dans `build.sh`) mais **fond noir**. Sonde GDB établi : le hook **tourne** (`Port_DexCapturePages backdrop=1` à l'entrée), les tampons existent, `dispcnt=0x1EC0` (BG1 allumé ✓), le push map est correct (buffer RAM == miroir VRAM octet à octet), et **la composition vanilla rend parfaitement** ce que la capture rend vide. Cause n°1 trouvée et corrigée : `dexPixel` lit `GpuRender_TexPal()` dont le miroir n'était rafraîchi que dans `GpuRender_DrawScene` → palette à 0 → captures noires → ajout de `GpuRender_SyncPalette()` appelé en tête du hook (`sBack` : noir → gris ✓). Cause n°2 non résolue : `sList` (les rangées) reste **100 % à zéro**. **Décision : abandonner `dexPixel`** (deuxième implémentation du décodeur GBA, distincte de celle qui rend) → capture par **rendu du moteur** dans une cible offscreen, faite **dans** la frame (`PokedexLayout_Draw`), la replay restant dans le hook. |
| **dual-tree patches.json** | ⏳ staged, not integrated | branch `hexiel/team-dual-tree-survey` @ `504adf2` : `platform/common/port/patches.json` +68 lines — titre EXIT (4 pieces, with mandatory `eu` variants: US 4/5 items vs EU 5/6 items, option LANGUAGES arch/07 §0) + dex pages capture hook (`Port_DexCapturePages`, anchors identical US/EU → no `eu` variant needed); JSON validated parseable by the member |
| captures Azahar / regressions / docs ✅ R3 | ❌ not started | zero screenshot, no build re-run on `eu-integration` |

## 2. Verified / unverified state

- **R3c module** : the member reported compile OK + bug fix inside its worktree
  (`-Wall -Wextra` 0 warnings, `HS_PIECES_PER_LIST` 8→15 due to `-Warray-bounds`,
  texture flush reduced to valid lines) — **verdict not re-run on `eu-integration`**
  (the `build3ds` call of this session was interrupted). On return, first thing :
  `target=compile base=eu` full green before anything else.
- The 3 other pieces returned empty : the team members were interrupted at step 0
  (no file, no reading). No conclusion to draw on the brief — it must be repeated
  shorter.

## 3. Git state — updated 2026-11-14 (2nd pass, in progress)

```
eu-integration @ 504adf2 (dual-tree R3 MERGED) — working tree DIRTY, NOT COMMITTED
  ?? docs/SESSION-R3-PLAN.md · M .gitignore · M docs/arch/11-roadmap-beta.md
  M platform/common/port/patches.json   (+1 entry : src/high_scores.c = R3c)
  M platform/3ds/source/gpu_render_3ds.{c,h} · M presenter_3ds.c
  ?? platform/3ds/source/high_scores_layout_3ds.{c,h}
```

- **R3c = CODÉ ET BRANCHÉ, non commité (choix utilisateur : valider les yeux
  plus tard)** — détails §1. Symbols vérifiés dans l'ELF :
  `HighScoresLayout_Draw`, `PortCaptureBgMap`, `PortHighScoreNameEntryRow`,
  `gPortSceneBackdrop`.
- dual-tree **fusionné** : 172 entrées, **EU 146/26/0 · US 172/0 · 0 échec**.
- Worktrees : `team-r3a-bonus-title` ff'd à `504adf2` **+ symlinks `Refs`,
  `roms`, `platform/tools/bin`** (absents d'un worktree neuf = build
  impossible sinon). `team-r3b-field-select` / `team-r3d-pokedex` sont encore
  à `3c5b76c` → **à ff avant usage**, sinon leur `patches.json` n'a pas les
  entrées R3.

## 4. What R3 imposes on the architecture (to respect)

- **`port_BoardSplit_Set` is ON only for `FIELD_RUBY` / `FIELD_SAPPHIRE`** —
  `SetupDisplayRegistersForField` (`all_board_pinball_game_main.c` L217)
  poses `Set(0)` then `Set(1)` for those two cases only. So **bonus boards
  (`selectedField >= FIELD_BONUS_START`) render through the CLASSIC branch,
  not the split branch** (paid discovery 2026-11-14, R3a livrable 3 — the
  brief said the opposite).
- **One photo mechanism serves two screens** : the dimmed backdrop behind a
  bonus board (R3a) AND the two Field Select miniatures (R3b,
  `gPortTablePictures` on the JVPPBPort side). Store it **per field**
  (`table_photo_3ds.{c,h}`, `TablePhoto_Capture/Get/LastMainField`) —
  capture happens in the split branch (ruby/sapphire is where the main
  tables are drawn), bonus reads `TablePhoto_LastMainField()` because
  `selectedField` already holds a bonus field by then.
  First play = no photo = the documented clean fallback (the spec assumes it).
- Reference geometry (`JVPPBPort/include/jvppbport.h`) : `PORT_CANVAS 256×448`,
  `PORT_TABLE 256×448` — **their PC canvas IS our two screens** (we use
  240 wide, 447 lines). Any `FS_*` / `BONUS_*` constant from `layouts.c`
  scales from there.
- **The R3d gate shares the R3a macro name** (`PORT_R3_TITLE_EXIT`) — it is
  what `patches.json` staged, so keep it. Opening it means adding `"pokedex"`
  to the **per-file** `-D` list in `build.sh` (currently `titlescreen` only).
  Never make it global : `#ifndef PORT_R3_TITLE_EXIT` inside `pokedex.c`
  would then yield 1 and the missing `Port_DexCapturePages` breaks the link.

- Module = new files, additive hooks in `presenter_3ds.c`, default gate off →
  vanilla path bit-identical (invariant A3 : `sFrame` from the PPU untouched).
- Dual-tree shape to copy : `old`/`new` + an `eu` object when anchors diverge
  (cf. the staged branch), gate `#ifndef X #define X 0 #endif` local +
  `-DX=1` in build.sh to open, externs implemented in R3 files (broken link only
  if gate opens).

## 5. How to resume — live order (2026-11-14, 2nd pass)

1. ~~`build` green with the 2 new R3c files~~ ✅ (use the `all` target, see §6).
2. ~~Merge of `hexiel/team-dual-tree-survey`~~ ✅ ff, 172 entries, EU 146/26/0
   · US 172/0.
3. ~~**Finish R3c** : `patches.json` entry + presenter hook~~ ✅ — **verdict
   yeux pending** (user chose to defer the capture).
4. **R3a livrable 1** (rangée EXIT du titre) : sub-agent launched in worktree
   `team-r3a-bonus-title` (brief = 3 reads → new `title_layout_3ds.{c,h}` →
   presenter overlay + `-DPORT_R3_TITLE_EXIT=1` → `build.sh all` green).
   Integration : copy the 2 new files, re-apply its `presenter_3ds.c` /
   `build.sh` hunks by hand (my tree is dirty with R3c → no merge possible).
5. **R3a livrable 2** (bonus : table atténuée + écran GBA + cadre,
   `layouts.c:1031-1090`, photo in-process depuis les couches cuites R1).
6. **R3b retry** : `field_select_layout_3ds.c/h` (photo cache = dernier
   snapshot des couches cuites par table, repli « pas de photo »).
7. **R3d retry** (biggest) : `pokedex_layout_3ds.c/h` must implement the
   staged `Port_DexCapturePages(int backdrop)`.
8. Only then : Azahar captures (bonus, titre, field select, scores, dex
   EN/FR), regression on existing paths (intro, game, pause), docs R3 ✅ +
   commit + ff master — the user validates each screen (eyes rule).
9. Perimeter negative : no 60fps (R6), no mods (R5), no board dispatch rework.

## 6. Rules learned during this nocturnal session (to avoid repeating the failure)

- One **sub-agent write per deliverable**, its own worktree, brief self-contained
  (file of reading → source of truth `Refs/jvppbport/` → done criterion =
  `build3ds` green + diff reported). The 3 retries of this session died at 0 step
  with a long brief — the brief must stay short and the member must start
  immediately with reading.
- The presenter `presenter_3ds.c` (1055 lines) and `patches.json` are shared
  between pieces → each sub-agent works in **new files** + minimal additive hook,
  `patches.json` only via the dedicated member.
- The main session verifies the build itself after each integration (a
  `build3ds target=compile` per milestone).

### Lessons added 2026-11-14 (2nd pass)

- **`build.sh compile` does NOT compile `platform/3ds/source/*.c`** — those
  objects are built inside `link_elf` (targets `link` / `3dsx` / `all`).
  « 78/78 » from `compile` says nothing about the 3DS target files. Real gate
  = `BASE=eu ./platform/tools/build.sh all`.
- **Verify the binary, not the patch** : `nm build/pinball_port.elf | grep
  <sym>` after each integration (a module present but unreferenced is
  GC-collated by `--gc-sections` = dead code, and its undefined externs
  resolve silently).
- **JVPPBPort paths** : the *game* sources live in `Refs/jvppbport/src/`
  (`titlescreen.c`, `pokedex.c`, `field_select.c`, `high_scores.c`) ; only
  the *port* layer is in `Refs/jvppbport/JVPPBPort/src/` (`layouts.c`,
  `ppu.c`, `screenmenu.c`). The kickoff's directory prefix
  `JVPPBPort/src/<game>.c` **does not exist** — the *line numbers* it cites
  are still valid (e.g. `src/pokedex.c` is 2795 lines, `PortCaptureSecondPage`
  at L2588).
- **A fresh worktree cannot build** without symlinks `Refs`, `roms`,
  `platform/tools/bin` (all absent = gitignored) → `ln -sfn` them first.
- **citro2d runs with the depth test DISABLED** (`C3D_DepthTest(false, …)`,
  presenter ~L779) → submission order is the only order. Anything composed
  after `GpuRender_DrawScene` sits on top, and its **unconditional backdrop
  rect** erases whatever was composed before it — that is exactly what the
  `gPortSceneBackdrop` toggle (gpu_render_3ds.c) exists for.
- **Two stacked 150-line lists fit the 2-screen canvas at 447 lines** :
  `Compute(447)` puts the hinge inside `HS_PANEL_GAP` (Ruby ends 236,
  Sapphire starts 242). To centre a module's canvas per screen, call
  `Compute` twice — `w = 400` (haut) puis `w = 320` (bas) — `l->x` /
  `l->canvasW` follow, and shift `listTop[] -= 240` for the bottom copy.
  **No change to the module is needed** (the rect drawn at (0,0,canvasW,447)
  covers a 240-tall screen entirely).

### Lessons added 2026-11-15 (layout engine debugging, field select pilot)

- **`lvBlit` : la source Y d'un blit doit être PROPORTIONNELLE à la
  destination** — `ty + (y0-cy)*th/ch`, pas `ty + (y0-cy)`. Payé longtemps
  en « le cadre n'est pas rempli » ET « la photo est cadrée en tranche »
  (le « moche » de la photo JVPPBPort venait de là). Les pièces ne le
  montraient jamais parce que `th == ch` pour elles — d'où le faux
  diagnostic « blend BG1 ». Correctif unique dans `layout_engine_3ds.c`.
- **`LvLayout.screenLayers`** : la table décide des calques de son image-
  source. Utile pour écarter une couche que le jeu mélange par `BLDCNT`
  (`RenderFieldSelectSprites` mélange BG1 sur BG2 à 8/8) et que notre
  compositeur natif peindrait opaque. **Notre moteur ne fait PAS le blend
  BG/BG du GBA** — à garder en tête pour les autres écrans.
- **Géométrie vanilla du field select** (décodée depuis
  `gFieldSelectWindowTilemap` = tilemap BG2, charblock 2 =
  `gFieldSelectMiniFields_Gfx`) : carte à x 32..104 / 136..208 ;
  **étiquette RUBIS/SAPHIR en y 32..40** (à exclure quand on dessine sa
  propre languette, sinon doublon de calques) ; **illustration y 40..144**
  (72×104, elle remplit toute la carte). Recadrage retenu **60×105** →
  ratio 4/7 = exactement `FS_PREVIEW 116×203` → une seule échelle
  ×1,933, zéro déformation.
- **`BGCNT_TXT256x256` = taille de map (256×256 px), PAS la profondeur
  couleur** : sans `BGCNT_256_COLOR`, BG2 est en **4bpp** (32 o/tuile →
  448 tuiles). Et la palette BG n'a pas d'alpha (bit 15 ignoré) : seul
  l'indice 0 est transparent.
- **`GpuRender_TexPal()` n'est rafraîchi QUE dans `GpuRender_DrawScene`** :
  toute capture hors frame qui lit ce miroir (R3d lit `dexPixel` à l'init du
  dex) voit une palette périmée → toutes les couleurs à 0 = captures noires.
  Ajout de `GpuRender_SyncPalette()` (gpu_render_3ds.{c,h}) à appeler avant
  toute telle capture. Mesure : `sBack` noir → gris après correctif.
- **`dexPixel` (pokedex_layout_3ds) est une SECONDE implémentation du
  décodeur GBA**, distincte de `GpuRender_DrawScene` — et c'est elle qui
  pêche (cause n°2 non résolue : `sList` à 100 % alors que le vanilla rend
  exactement ces lignes). Règle : **ne jamais réimplémenter le décodeur**,
  capturer avec le moteur (rendu dans une cible offscreen).
- **GDB sur Azahar (stub :34567)** : les blocs `commands`/`silent`/`end`
  ne marchent qu'en **fichier `-x`**, jamais en `-ex` ; pour bypandre une
  fonction sans debug info : `return (int)0` dans le bloc. ⚠ `finish` dans
  un bloc `commands` **interrompt la liste** et fait sortir GDB en mode
  batch → ne pas s'en servir. Une fonction `static` inlinée n'a **pas** de
  symbole dans l'ELF (`nm` peut la montrer, `break` échoue) : cibleur un
  appelant. `nm` + `dump memory` sur l'ELF (sans remote) donnent les octets
  — pratique pour décoder tilemap/palette/gfx hors émulateur. **Ne pas dump
  la texture de render target depuis le CPU** : le canal alpha n'est jamais
  écrit par le compositeur → indécodable. ⚠ `pkill -f <motif>` se tue
  lui-même si le motif figure dans sa propre ligne → utiliser `[m]otif`.
