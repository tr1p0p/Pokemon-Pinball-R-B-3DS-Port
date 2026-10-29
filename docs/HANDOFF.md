# HANDOFF — Pokémon Pinball RS → 3DS · Session 2026-10-29

> Lis aussi `docs/ARCHITECTURE.md` (pipeline, état §5), `docs/TODO.md`
> (suivi détaillé). PRATIQUES = règles du projet (C gnu11 pur, R10 flags,
> hot paths, pas de div flottant dans les boucles lignes).

## 1. RÉSULTAT DE LA SESSION (validé par l'utilisateur)

**« Quasi tout est réglé ! La board s'affiche bien et le jeu se joue !
Plus de ghost, plus de glitch étrange. L'évolution est massive. »**

- **Bruit BG = ÉLIMINÉ** (racine : flips non-GBA, §2.1) sur les 2 écrans.
- **FPS 30 constants en jeu** (probe `frame=33441`, blit≈27 ms) — le
  retour à 20 FPS de milieu de session a été root-cause + corrigé.
- **Launcher + boxer + linoone/bumpers latéraux revenus**, panneau
  ball-save revenu, **plus de ghost** (FX Jirachi, textes de mode),
  **softlock de la séquence catch corrigé**.
- Capture de clôture : `azahar_shots/session_finale_2026-10-29.png`
  (board jouable, flippers/bille/HUD/entités OK).
- État probes fin : `NATIVE=1 REBUILD=2 OOM=0 RECAP=0`, 82 patchs
  appliqués / 0 échec.

**Reste pour la prochaine session (ordre) :**
1. **Lanceur « sprite alpha »** : positions monde (231,376)/(247)/(235)
   coupées par le bord monde x=240 — **le même calcul tourne sur GBA**
   (camX≈0) → comparer avec l'oracle mGBA (`b3_compare`) AVANT de
   patcher ; soit c'est légitime GBA, soit cameraXOffset/frame.
2. **Placements d'éléments de board + animations placées en haut au
   lieu d'en bas** (constat utilisateur) — Y monde/straddle suspect.
3. **Écran de terrain (field select) : éléments manquants** — scène
   non-split, investigation dédiée (jamais regardée cette session).
4. Re-vérifier traînées/cadres FX_BASE + **straddle Y=232** après les
   fixes de cette session.
5. Valider **saphir** (gates inversées ouvertes ; FX saphir 44-47 =
   JIRACHI_STAR_TRAIL/HATCH_LIGHT_SPARK — pas de force-TRUE désormais,
   mais à confirmer visuellement).
6. Puis : blend R4, HUD natif A7, view_policy/xBRZ, son (agbplay).

## 2. CAUSSES RACINES RÉSOLUES (2026-10-29)

**2.1 Bruit BG massif = `flipH`/`flipV` de `board_split.c` n'étaient
pas les flips GBA.** flipH = swap de nibbles SANS inversement d'octets ;
flipV = renverse les 16 PREMIERS octets seulement (`i<16`). Le canon +
`flipsToGet` étaient auto-cohérents entre eux mais le renderer (et le
PPU) appliquent les VRAIS flips miroir → 509/928 cellules (bande 0)
affichées transformées à l'envers = bruit en régions, **identique PPU et
natif** (les deux lisent la même entrée → le diff A/B ne peut PAS le
voir). Fix : flips GBA réels (H = ordre octets inversé + nibble swappé,
pix0 = nibble BAS ; V = échange des rangées 0..7). Méthode de preuve qui
a trouvé le bug : dump `gVram/sMap/sOrig/sPage/buffers/pltt` + recon
offline cellule-par-cellule (`check_board_data.py`).

**2.2 FPS 30 → 20 = `ApplyBg1Art` O(tuiles sales × 928 cellules) ×4
fills/frame.** L'ouverture des gates indicateurs (§2.5) a fait passer
les DMA d'art 0xD800 de ~7 à ~150 par frame → ~25 ms/frame. Fix :
boucle inversée en O(cellules) (chaque cellule a au plus un t = idx-704,
résultat identique).

**2.3 Sprites manquants (launcher/boxer/linoone) = gates
`cameraYViewport` dans `ruby_process3_entities.c`** : `>115` (boxer),
`>130` (linoone), `>168` (spoink launcher) — le gel à 80 fermait les
CALLS de dessin (les groupes actifs restaient en position template
(0,0)). **Le HANDOFF précédent avait tort** : il ne listait que les
gates Process0. Fix : les 7 gates du fichier ouverts. Saphir : 7 gates
dont **2 en forme inversée `if (0x76 < YV)`** (ratés par un scan naïf —
l'un d'eux gated le lanceur saphir !).

**2.4 Softlock catch + cases du Pokémon absentes = le GEL
`cameraYViewport = 80` (Axe C, patch 64).** La séquence repose sur
(1) le **scroll des bannières** (`all_board_banners.c:42/46` avance
`cameraYAdjust` vers `cameraYScrollTarget` en COMPARANT `cameraYViewport`
— gelée = attente éternelle → `bannerActive` bloqué → cases jamais
affichées) et (2) le seuil **`>138`** de `CheckCatchTileRevealState`
(jamais franchi). Fix : **gel SUPPRIMÉ** (calcul naturel restauré).
Sécurité vérifiée par grep exhaustif : `cameraYViewport` n'est consommé
que par des gates, `hudSpriteBaseY` et un affichage debug — **aucune
formule de position** (les positions entités passent par
`cameraXOffset`/`cameraYOffset`, le second toujours forcé à 0 par le
patch A4 conservé, le premier naturellement ≈0).

**2.5 Ghosts (« sprite d'une autre board » en haut) = la force-TRUE
A4.** Le patch qui forçait `active=TRUE` pour TOUS les groupes chaque
frame écrasait la machine d'état GBA (FALSE-liste par frame →
réactivation par conditions → nettoyage de mode) : groupes de mode
(FX Jirachi 44-47, bannières, textes end-of-ball) restés actifs à leurs
positions template. Fix : **suppression** des patches force-TRUE (ruby +
saphir + le `<220` + le FALSE-jirachi ajout de secours) → sémantique
d'origine restaurée + **toutes les conditions de culling ouvertes** :
process0 ×14, ruby_process3 ×7, sapphire_process3 ×7, edge ×1,
launcher ×1, + 81 gates `hudSpriteBaseY` sur les 2 fichiers
d'indicateurs (art board = tables fixes en coordonnées monde, zéro
référence caméra dans ces fichiers — vérifié). **Logique caméra NON
touchée** : scroll bannières ×2, seuil catch `>138`, debug.

**2.6 Wipe VRAM = smash BSS du split (store `sOrig3` zéro + pool).**
`FadeOutScreen`/`ClearGraphicsMemory` font
`DmaFill16(0, VRAM, VRAM_SIZE)` (0x18000) ; la route A4 renvoyait le
pointeur du store (4 Ko) **sans tenir compte de la taille** → memset de
96 Ko depuis `sOrig3` (pool/ombre smashés, store BG3 zéro — c'était le
mystère `sOrig3` tout zéro avec `REBUILD=2`). Fix :
`gba_ResolveCopyDest(addr, size)` (signature enrichie, 4 appelants) :
routé **seulement si l'écriture tient dans la zone**, sinon chute
propre en gVram display (Fill recompose, store game intact).

**2.7 Durcissement pool (fait, peu exposé)** : `POOL_MAX_TILES` 900 →
1023 (plafond utile des 10 bits d'entry, garde 1 bucket libre pour le
probing), **slot 0 réservé = tuile zéro transparente**, OOM → sentinelle
0xFFFF (jamais le slot 0 — l'ancien OOM ré-écrivait la tuile 0 en
boucle = « tuiles 8×8 parasites »), garde de re-capture **par zone** via
`ZoneMapsPristine` (invariants mesurés sur les binaires des 2 champs :
BG3 = `((d+10)%22)*32+c` sur les 56 rangées, 0 au-delà ; BG1 = idx ≥
704 partout).

## 3. INTERDITS (règles de la prochaine session — CHANGÉS vs avant)

- **NE JAMAIS remettre une force-TRUE sur tous les groupes** (= ghosts
  garantis) — laisser la machine GBA `FALSE-liste → conditions → mode`.
- **NE JAMAIS re-geler `cameraYViewport`** (= softlock logique : scroll
  bannières, seuils de séquence).
- **Gates caméra : culling → `if (TRUE)` ; logique → NE PAS TOUCHER**
  (banners scroll, catch `>138`, `randomSpriteVariantSeed`…).
- Flips de `board_split.c` = **vrais flips GBA** (ne pas « simplifier »
  en nibble-swap : c'était le bruit BG).
- Route **size-aware** : jamais de route pour un write qui déborde la
  zone (wipe = chemin gVram).
- Conservés : `cameraYOffset = 0` (A4), `C3D_FrameEnd(0)`, pas de
  `RestageOam`/cap en natif, subtex dans la frame appelant,
  `patches.json` count==1 (**pour un bloc identique dans 2 fichiers,
  désambiguïser par le contexte suivant** — le force-TRUE ruby/saphir
  était identique et a fait échouer un patch).
- `Refs/` = 8 repos git imbriqués : **jamais commités ici** (choix
  utilisateur, commenté dans `.gitignore`).

## 4. OUTILS (mêmes que sessions précédentes + nouveaux)

- `./platform/tools/build.sh all` — 82 patchs / 0 échec.
- `./platform/tools/azahar_debug.sh {run|shot [nom]|stop}` — captures
  `/tmp/opencode/azahar_shots/` ; **les screenshots font 3840×1080**
  (scale ×2 — les coordonnées de crop = ×2 de l'affiché !).
- **`platform/tools/gdb/` (NOUVEAU, permanent)** :
  - `dump_board.gdb` + **`check_board_data.py`** : dump des entrées de
    la chaîne split BG puis VALIDATION cellule-par-cellule (attendu =
    art jeu + flips origine vs réel = pool + flips encodés ; exit 1 si
    divergence) — l'assert de la couche données. **Un bug de cette
    couche est INVISIBLE au diff PPU-vs-GPU** (les deux lisent gVram).
  - `obj_state.gdb` + `parks_audit.py` : groupes + OAM monde, flags
    PARKED_X/LIT_Y200/OUT_WORLD (oamId des slots hors count = bruit
    connu dans la sortie, l'outil n'a pas les comptes `spriteSets`).
  - `dma_obj_watch.gdb` : log des DMA vers [0x06010000,0x06018000)
    (mix inter-terrains / FX_BASE) — prêt, pas encore déclenché.
- **Poke DISPCNT par frame** (séparer BG/OBJ) : le presenter restaure
  `savedDispcnt` lu en début de frame → un poke tient SI et seulement
  SI il est reposé à chaque frame : `break GpuRender_DrawScene` +
  `commands / set $io[0] = ... / continue` (gdb -batch en arrière-plan,
  timeout).
- GDB pièges payés cette session :
  1. symboles **typeless** (pas de debug info) : `gIoMem`/`gVram`/
     `gPort*` → TOUJOURS `&sym` (sans `&`, gdb lit le CONTENTU :
     `$io = (ushort*)gIoMem` valait 0x1f40 = DISPCNT !).
  2. binaire : `/opt/devkitpro/devkitARM/bin/arm-none-eabi-gdb`
     (pas dans le PATH du shell harnais).
  3. stub **mono-client** : un watchpoint tient le port — tuer le gdb
     (`pkill -f "[w]atch_..."`) avant tout autre attach.
  4. watchpoints matériels OK (`watch *(int*)&sOrig3` attrape les
     écritures) ; `dump memory` OK ; `x/` grand = segfault (rappel).
  5. `printf` avec cast de symbole typeless → erreur : passer par des
     variables de convenance (`set $p = &sym`).
- Probes : **`gPortSplitPoolOom` / `gPortSplitRecaptures` /
  `gPortSplitPoolCount[2]`** (nouveaux) + `gPortSplitLastWrite`,
  `gPortSplitRebuilds`, `gPortGpuStats/Dispcnt/Drops`, `gPortPerf*`,
  `gPortNativeGpu` (bascule A/B PPU/natif — testée : le bruit était
  identique des deux côtés, preuve que le renderer n'était pas en
  cause).
- Référence visuelle : `azahar_shots/session_finale_2026-10-29.png` ;
  l'ancien `session_finale_s2.png` = AVANT (bruit BG massif).

## 5. DIAGNOSTICS PRÊTS POUR LA PROCHAINE SESSION

- **Launcher alpha / placements Y** : état live = `obj_state.gdb` +
  lire `g56` (launcher, baseX/Y, ox/oy par sprite) ; comparer à l'oracle
  mGBA (`/tmp/opencode/b3/b3_compare.py`, serveur 19843) sur la même
  scène — ne PAS patcher sans ça (le calcul est GBA identique).
- **Field select** : scène non-split (Set(0)) — chercher qui n'écrit
  pas (gates ? wipe ? palette ?) — jamais investiguée.
- **Wipe** : le fix est en place, **confirmer un cycle end-of-ball** :
  `watch *(int*)&sOrig3` doit rester muet, `RECAP=0` après transitions.
- **straddle 232** : sprites injectés dans l'autre page (cas
  Pinball-NS) — les animations « en haut au lieu d'en bas » peuvent être
  ça (oy proche de 232 avec page reconstruction `baseY & ~0xFF`).
- Si le bruit BG revient : `dump_board.gdb` → `check_board_data.py`
  (30 s) dit si la couche données est fautive, sinon suspecter le
  renderer.
