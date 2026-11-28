# 08 — État, journal de sessions & dette ouverte

*Extrait de `docs/ARCHITECTURE.md` §5-6 — état fin de session 2026-10-29 (2),*
*conservé tel quel ; l'architecture correspondante est déplacée dans `02`-`04`.*
*(redirige plutôt que de dupliquer).*

## 1. Fait

Phase C Citro2D (blit 23,5 → 7,9-12,9 ms), P4 mix de sprites corrigé (padding
`OamDataSimple`), A4 split 2 bandes opérationnel (restage OAM, pages de tuiles,
store d'écritures), caméra neutralisée, parks corrigés, matrices dans blocs
réservés. 95 % de rendu correct côté jeu (constat utilisateur) ; résidu :
bille derrière le cadre pendant le *ball save* (priorité OBJ/BG).

**MAJ 2026-11-08 (commit `bc51130`, 126 patchs / 0 échec)** : D15 présentation
(canvas 256, échelle uniforme k=240/232, HUD extrait `GpuRender_DrawHudBoard`),
fix plans (« force prio » sur BG2CNT = rampes → bille au-dessus des couloirs),
fix panneaux (parks écran 180 → monde 600 ×5). User : « bille/couloirs
corrigée, board pleinement jouable, très bonne stabilisation ». ⚠️ Le résidu
« bille derrière le cadre pendant le ball save » ci-dessus est une dette
**antérieure au fix priorités** : à revalider en jeu avant de le maintenir.

**MAJ 2026-11-13 (lane R2 partie 2 — code livré, validation en attente)** :
les bugs panneau **3.1** (texte qui « garde l'ancien choix »), **3.2**
(fond rose) et **3.3** (fragment « OPTIONS » en bas) sont corrigés à la
racine — box opaque lignes 20..31 + glyphes opaques (le vidage en tuile
31 laissait transparaître le backdrop rose) + `GBA_CONT_DRAW_H = height-8`
(contre le `H = height + 8` du cook, qui débordait au-delà de la ligne 31
et wrappait sur la ligne 0) ; le panneau descend sous la fenêtre (la
ligne 19 porte l'art du cadre vanilla) donc **la fenêtre reste
vanilla-exacte**. **Dette ajoutée** : (a) validation A/B non faite
(émulateur occupé en fin de session) ; (b) seuils et sens du gyro (±3 px,
hystérésis ≈40 raw @512/g) à caler sur **console** ; (c) grille LCD =
UV > 1 + WRAP REPEAT sur tuile 8×8 → à confirmer à l'écran (si C2D borne
les UV : motif unique 8×8, visible en coin) ; (d) repli PPU = ni modes
ECRAN, ni canvas Options, ni filtres, ni overlays (dégradé assumé) ;
(e) la régression **US** cassait le lien (`gOptionsCursorPositionTable_
Default` n'existe qu'en EU) → guard `PORT_BASE_EU` : relancer
`BASE=us MOD=plus_v1_1_6 build.sh` après tout patch touchant un symbole du
décomp.

## 2. Journal (contenu archi déplacé)

- **Axe R** (racines « rouge plein / bas noir », probes GDB, atlas reset) →
  **`04-rendu-presentation.md`** §3.1.
- **Objectif NoSplit + autopsie Pinball-NS** → **`03-memoire-split-board.md`** §5.
- **Split board restructuré** (fills/draws dans la frame native, A/B PPU/natif) →
  **`04-rendu-presentation.md`** §2.
- **Axe S pipeline sprites natif + gel caméra (et sa suppression)** →
  **`03-memoire-split-board.md`** §2.4-3.

### 2.1 Session 2026-10-29 — stabilisation visuelle (7 racines, tous confirmés par dump/recon offline)

1. **Bruit BG = `flipH`/`flipV` non-GBA** dans `board_split.c` (nibble-swap sans
   ordre d'octets / 16 premiers octets) — canon auto-cohérent mais faux à
   l'affichage, **identique PPU et natif** → flips GBA réels (509/928 cellules
   réparées en bande 0).
2. **FPS 30→20 = `ApplyBg1Art`** O(tuiles sales × cellules) ×4 fills après
   l'ouverture des gates indicateurs → inversé en O(cellules).
3. **Sprites manquants = gates `cameraYViewport >115/>130/>168`** de
   `ruby_process3_entities.c` (boxer/linoone/lanceur jamais appelés à YV=80) +
   saphir ×7 dont **formes inversées `if (0x76 < YV)`**.
4. **Softlock catch/cases absentes = gel YV** (scroll bannières + seuil >138) →
   gel supprimé ; vérifié : `cameraYViewport` ne sert qu'aux gates/
   `hudSpriteBaseY`/debug, **jamais aux positions**.
5. **Ghosts = force-TRUE A4** (tous groupes actifs chaque frame = écrasement de la
   machine d'état GBA) → patches force-TRUE **supprimés**, sémantique d'origine
   restaurée + culling ouvert : process0 ×14, indicateurs ×81 `hudSpriteBaseY`,
   edge/lanceur, ruby/saphir process3.
6. **Wipe VRAM (`FadeOutScreen` 0x18000) routé sans la taille** → memset 96 Ko
   depuis `sOrig3` = smash BSS + store zéro → `gba_ResolveCopyDest(addr,size)` :
   routé seulement si l'écriture tient dans la zone (sinon gVram display).
7. **Durcissement pool** : 1023 tuiles (10 bits − bucket libre), slot 0 = tuile
   zéro réservée, OOM → sentinelle 0xFFFF, re-capture **par zone** gardée par
   invariant (`ZoneMapsPristine`, mesuré sur les binaires des 2 champs).
   Outils : `platform/tools/gdb/` (`dump_board.gdb` + `check_board_data.py` =
   **assert de la couche données BG** — invisible au diff PPU-vs-GPU, `obj_state`
   + `parks_audit`, `dma_obj_watch`).

Résultat utilisateur : « Quasi tout est réglé, le jeu se joue, plus de ghost,
évolution massive » — capture `session_finale_2026-10-29.png`, 30 FPS constants
(`frame = 33441`).

### 2.2 Session 2026-10-29 (2) — lanciers board (94 patchs / 0 échec)

1. **L1 lanceur « sprite alpha » clos** : X OAM identiques oracle/port (la coupure
   x=240 est légitime GBA) ; racine réelle = **palette slot 11 partagée**
   (`PAL_IX_HATCH_EGG == PAL_IX_SPOINK == 11`, un seul gagnant par frame choisi
   par `if (cameraYViewport < 170)`) — 2 patchs « culling » déguisés forçaient la
   mauvaise frame → restauration. Glitch ~1 s pendant l'envol = GBA-pur (oracle
   identique ; visible seulement chez nous car les 2 écrans montent tout) →
   **accepté** (même racine que les bugs « feu du nid »).
2. **Grille capture** : seuil de culling `baseY >= 200` exprimé en écran GBA
   (160 px) devenait un park en coord **monde** avec `cameraYOffset=0` → positions
   monde [200,448) parkées 600. **13 sites → `>= 448`** (portrait/catch/launcher) —
   cases à Y monde 292-333 retrouvées.
3. **Blinks board** : `build.sh` assemblait `data/*.s` avec l'include décomp
   **non patché** → macro anneau morte `0x6008xxx` (zone non routée, réécrite par
   `Fill`) ; fix = includes overlay + guards `__ASSEMBLER__` sur les 3 surcouches +
   macro sans suffixes C (GAS) → **149 clés `0x0602xxxx` dans `rom_2.o`** (preuve),
   lamps/holes/trap/power-up/saver/flèches clignotent.
4. **Jauge pikachu** : park GBA `baseY=180` (OAM y=164 ≥ 160 = caché) hors du
   sweep A4 `200→600` → repos `180→600` (l'event slide reste) ; `parks_audit`
   élargi `{160,164,168,180,184,200,244}`.

## 3. Dette ouverte (état fin session 2026-10-29 (2))

- **N1 — Barre UI magasin (evo shop) collée sur l'écran bas** : persiste jusqu'à un
  événement « clean » (catch'em) → **1er item prochaine session** (scène à faire
  reproduire ; suspect = groupe UI shop jamais désactivé à la sortie du shop).
- **Field select : éléments manquants** — scène non-split, jamais investiguée (L3).
- **Famille de parks non convertie** (surveillance) : `to_be_split` 632/672/674/711/…,
  `pichu_entity` 283/391, clamps `>=180` de `portrait_display`,
  `groudon/kyogre/rayquaza` (`>= 200` en écran, scènes bonus non exposées) —
  voir HANDOFF §6 ; `parks_audit` élargi.
  **→ `portrait_display` : clamps `>=180/200` RÉSOLUS le 2026-11-08**
  (5 patchs → 600 ; ancres de scène 267/300/333 conservées = positions
  monde correctes du trou central).
- **Straddle couture Y=232** (sprites traversants — cas Pinball-NS).
- Validation **saphir** (gates inversées + FX 44-47) et confirmation wipe fin de
  partie (`watch &sOrig3` muet, `RECAP=0`).
- **Bumpers invisibles** (item 6 §5.5 ARCHITECTURE — **confirmé ouvert par
  l'utilisateur 2026-11-08**) : zones de bump actives alors que les Pokémon
  bumpers ne sont plus « dans la zone étang » — logique d'activation
  (`ruby/sapphire_collision.c` + `main_board_bumpers.c`), pas un fix d'affichage.
- **Grotte (hatch cave)** : affichage toujours faux — héritier du décalage 8 px
  (suspects : ancres asm des tables / tilemap saphir `defines.h:89` /
  composition renderer).
- **Cadre « BALL SAVE » → écran bas** (décision utilisateur) = **P2** : pendant
  `MODE_CHANGE_BALL_SAVER` la popup est camera-framed → spot popup en bande
  basse (modèle jvppbport).
- **Aspiration torrent du trou central absente** : écritures jeu directes dans
  l'anneau (0x8000..0xD800) — ni routées ni dirty → contenu de la fenêtre
  centrale jamais rafraîchi (« purge VRAM qui reste »).
- **P2 (couche popup) puis P3 (OAM 16 bits)** = leviers des items N1 / field
  select / bords / BALL SAVE — voir TODO bloc (7).
- **Partie B — IPS/data/langues** : `05`/`06`/`07` ci-dessus, à implémenter après
  les items visuels.

## 4. À venir (ordre Partie A → B)

**P2 (couche popup : N1 + BALL SAVE + bannières/portraits) → P3 (OAM 16
bits : field select + bords)** → bumpers (logique) → torrent (écritures
anneau) → straddle → blend BLDCNT/BLDY (R4) → batching
FastCells si Old3DS (R6) → A7 HUD natif + view_policy (Axe 4) → son (agbplay) →
**Partie B** (`06` §6 : B0 → B1 → B2 → B2b → B3 → B4).

## 5. Outils

- `platform/tools/build.sh` — chaîne complète (assets/overlay/compile/data/link/3dsx) ;
  patchs dans `platform/common/port/patches.json` ; lien `-lcitro2d -lcitro3d -lctru`.
- `platform/tools/azahar_debug.sh` — run/shot/stop (⚠️ jamais `pkill -f azahar`,
  utiliser les motifs `[a]zahar` ; captures vers `/tmp/opencode/azahar_shots/`).
- `/tmp/opencode/b3/` — harness B3 vs mGBA (`b3_compare.py`, `--offset 370`),
  probes GDB (`probe_a4s1.gdb`, stub `:34567`, symboles `gPort*`).
- `platform/tools/gdb/` — `dump_board.gdb`, `check_board_data.py` (assert couche
  données BG), `obj_state`, `parks_audit`, `dma_obj_watch`.
- `platform/tools/gen_parks.py` — sweep des parks `baseY` littéraux (règle
  portrewrite r.3) ; `platform/tools/gfx_segmenting/` — découpe d'assets gfx
  (Partie B) ; `platform/tools/gdb/probe_state|probe_sprites|probe_bd.gdb` —
  sondes ciblées (états/actifs, sprites, bandes) sur le stub :34567.
- **Capture Azahar sans vol de focus** : Ctrl+P interne →
  `~/.local/share/azahar-emu/screenshots/` (lancer `AZAHAR_QT_PLATFORM=xcb`
  pour xdotool — fenêtre « Azahar <ver> », pas « Qt Selection Owner »).
- Références : `upstream/emerald-3ds` (moteur vidéo natif + builder), `upstream/gbarecomp`
  (recompilation statique, IPS launcher), `upstream/zelda-tmc-3ds` (VirtuaPPU,
  patterns Citro3D, dual-region EU), `upstream/Pinball-NS` (split GBC), `upstream/3dbrew`.