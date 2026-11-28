# PIÈGES GBA — ce que gbarecomp nous apprend (et ce qu'on exclut)

> Source : `upstream/gbarecomp/` (GBARecomp, © Matthew Stanley, **PolyForm
> Noncommercial 1.0**). Analyse du 2026-10-27.
>
> **Licence** : PolyForm NC = incompatible GPL-3.0-or-later → **aucun code
> gbarecomp dans notre arbre**. Utilisation en **référence de conception et
> en outil externe uniquement** (usage local non commercial = autorisé).
> Seule exception MPL-2.0 de leur dépôt : `bios_hle.{h,cpp}` (port mGBA) —
> inutile, notre `gba_bios.c` est meilleur.

## 0. En une phrase

GBARecomp recompile la ROM ARM7TDMI en C++ avec un runtime matériel GBA
(PPU/DMA/IRQ/audio) — l'approche inverse de la nôtre (sources décompilées
recompilées nativement + VirtuaPPU logiciel). Leur force : le **widescreen
adaptatif** produit (TMC, vues étendues 480×160) et un **arsenal d'oracle
mGBA** réutilisable.

---

## 1. Pièges APPLICABLES à notre port (avec action)

### P-a. Phase de capture vidéo → faux diffs de pixels
Un jeu écrit des registres PPU (BLDALPHA, scroll…) une fois par frame en
VBlank ; deux captures décalées d'1 frame diffèrent de ~12 000 px alors que
les deux compositeurs sont corrects. Leur fix (`oracle/diff_video_nba.py`) :
**reconstruire les registres PPU écrits depuis le flux MMIO** et ne
verdicter que sur frames « phase-alignées » (verdicts
COMPOSITOR-FAITHFUL / COMPOSITOR-BUG / NOT-PHASE-ALIGNED).
**→ Action Phase B** : appliquer à notre comparaison mGBA. Explication
directe de nos **9 échecs sur 83** (VCountIntr écrit `REG_BG1VOFS` en zone
visible pendant le rendu) : ce n'est pas un bug du compositeur, c'est
l'artefact de phase.

### P-b. Sync par IRQ VBlank, JAMAIS par index de frame
Règle de `oracle/README.md` et `DEBUG.md`. Nos scripts de goldens
s'aligneront sur le **compteur d'interruptions VBlank**, pas sur un
numéro de frame brut.

### P-c. Open-bus sur registres write-only
Lectures de MOSAIC/BLDY/WIN/BGxHOFS renvoient du garbage open-bus des
deux côtés → **ignorer ces registres dans tout dump comparatif** (diffs
non significatifs).

### P-d. Écritures MMIO mid-scanline
Leur PPU est scanline-accurate (registres figés en fin de ligne) ; des
écritures en pleine ligne visible ne sont pas rendues. **Notre cas réel** :
`VCountIntr()` écrit `REG_BG1VOFS` à mi-image. VirtuaPPU a **déjà** le
mécanisme adapté : `virtuappu_mode1_pre_line_callback` + `io_snapshots[]`
(snapshot par scanline). → **Action** : l'activer en Phase B (callback =
snapshot par ligne) pour reproduire fidèlement, puis comparer en
phase-aligné (P-a).

### P-e. Mosaïque = le seul vrai gap PPU de gbarecomp
Aucune implémentation mosaic dans `src/gba/gba_ppu.cpp` (leur gap Axis 5
documenté). Notre jeu **utilise la mosaïque** (REG_BGxCNT BGCNT_MOSAIC
partout) → **mGBA fait foi** (c'est aussi leur oracle). Ne rien emprunter
ici.

### P-f. Règle « OFF = identique octet à octet »
Leur règle d'or widescreen : le rendu natif ne doit **jamais** changer
quand l'extension est éteinte. **→ Notre invariant d'acceptation A3/A4** :
une bande rendue avec les réglages de la fenêtre GBA (scroll 0, géométrie
240×160) doit être **pixel-identique** à la capture mGBA.

### P-g. « Fail closed »
Dès que le contenu étendu n'est pas vérifié → fallback (pillarbox /
rendu natif). **→** Pour nous : si la reconstruction d'une bande échoue
(atlas introuvable, OAM hors bornes), afficher plutôt le contenu natif
connu que du contenu inventé.

### P-h. Contrat de tilemap en 3 états
Leur `g_ws_tilemap_provider` : `replace` (vraie tuile monde) /
`keep-wrapped` / `unavailable` (pixel transparent) → **jamais de seam**.
**→** Règle de conception de l'atlas A5 : jamais de tuile « par défaut »
visible aux coutures.

### P-i. Y monde authentifié pour les OBJ hors fenêtre
Leur `g_ws_obj_attr_y_provider` : le wrap 8 bits de l'OAM reste par défaut,
seuls les objets **validés par le jeu** sortent de la bande native
(+ `g_ws_obj_native_clip`). **→** Confirme A6 : notre reconstruction
`yOffset + baseY` (s16) est exactement cette « validation », en plus
simple (sources transparentes, zéro patch).

### P-j. Méthodologie « une divergence est une hypothèse »
Leur `GBA_ACCURACY_BURNDOWN.md` : valider la sortie avant de changer le
code ; l'accord interne ne prouve pas la justesse ; **l'oracle peut avoir
tort** (cas NBA fake-SIO). → Toujours inspecter avant de « fixer ».


### P-k. Index de registre : `io[0x0C>>1]` = BG2CNT, pas BG3CNT (payé 2026-11-08)
Le split forçait « la priorité de BG3 » via `io[0x0C>>1]` — or 0x0C =
**BG2CNT** (BG0 0x08, BG1 0x0A, BG2 0x0C, **BG3 0x0E**) : la force
démontrait la couche des **rampes** (charblock 1,
`BG_VRAM_ADDR_RUBY_RAMP_TILES`) en priorité 3 → la bille « sous-rampes »
(priorité 3 dynamique, `all_board_process7.c:77-85`) faisait tie → OBJ
gagnait = bille au-dessus des couloirs. **→** Ne jamais deviner un index
de registre depuis un commentaire : s'appuyer sur `drawBg`
(`0x08 + bg*2`) ou `gba/io_reg.h`. Les priorités natives (Ruby/Sapphire
BG0=0/BG1=1/BG2=2/BG3=3) suffisent — aucune force.

### P-l. Y d'un draw APRÈS DrawScene = local à la bande (payé 2026-11-08)
`DrawScene` transforme des coordonnées **locales** (0..height par bande —
l'origine monde voyage dans le VOFS) ; un draw positionné après (HUD,
overlay) doit soustraire `worldY0`. Score à Y canvas absolu (420 en bande
basse) → 434 px = sous l'écran 240 → HUD invisible. **→** Toujours
`y_local = y_canvas − worldY0` avec contrôle de fenêtre
(`worldY0 ≤ y && y+h ≤ worldY0+height`) ; idem pour X si un découpage
horizontal apparaît.

---

## 2. Pièges EXCLUS — et pourquoi (non applicable à un port natif)

Ces pitfalls sont réels pour une **émulation cycle-exact** ; notre port
recompile les sources en C natif, cadencé par frames (VBlank simulé),
sans modèle de cycles. Ils sont listés ici pour qu'on ne perde pas de
temps à les « résoudre » — sauf si une divergence de gameplay nous y
ramène un jour.

| Pitfall gbarecomp | Pourquoi exclu chez nous |
|---|---|
| DMA cycle-stealing (coût GBATEK `1N+(n−1)S`, +42 cycles/frame, FIFO) | Aucun compteur de cycles dans le port ; le DMA est une memcpy immédiate. Cadence = VBlank 59,94 Hz. De plus le son passe par le DSP 3DS (D11), pas les FIFO Direct Sound GBA |
| WAITCNT / prefetch / skew boot +42→2 | Idem : pas d'émulation de waitstates (pas de `GBAMemoryStall`) |
| Coût `movs pc,lr` = 3 cycles (LP-005) | Pas de pipeline ARM modélisé |
| Banking R8-R12 (LP-006) | Le jeu tourne sur du vrai ARM (devkitARM), pas un interpréteur |
| Latence HALT-wake 7 cycles (MC-HP-002) | Pas de HALT : `VBlankIntrWait` = `gspWaitForVBlank()` réel, handlers IRQ appelés explicitement (`Port_IntrMain_Call*`) |
| Open-bus prefetch latch pendant HALT | Idem, pas de HALT/BIOS exécuté |
| Drift audio FIFO (LP-001/002) | DSP 3DS (Axe 7 = agbplay_core), pas de mixage DMA GBA |

Notre couche port a **déjà** ses preuves bit-exactes là où gbarecomp a des
gaps : `ArcTan2`/`Sqrt`/`LZ77` vs **393 216 points de dump matériel**
(leur HLE BIOS = port mGBA **sans aucun test de bit-exactitude**).

---

## 3. Oracle : ce qu'on a construit (Phase B)

### Le binaire
`gbarecomp_oracle` = pont TCP JSON autour de **libmgba** (ROM-agnostique,
utilisable avec Pinball RS USA). Port `127.0.0.1:19843`.

Recipe de build (Fedora 44, cmake 4.3) — dans `upstream/gbarecomp/` :
```bash
# 1. sous-module recompilateur (URL relative = public finalement)
git submodule update --init external/arm-recomp-core

# 2. libmgba statique, sans les features qui tirent des libs externes
git clone --depth 1 --branch 0.10.5 https://github.com/mgba-emu/mgba.git third_party/mgba
cmake -S third_party/mgba -B third_party/mgba/build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_STATIC=ON -DBUILD_SHARED=OFF -DBUILD_QT=OFF -DBUILD_SDL=OFF \
  -DUSE_PNG=OFF -DUSE_ELF=OFF -DUSE_LIBZIP=OFF -DUSE_LZMA=OFF \
  -DUSE_MINIZIP=OFF -DUSE_LUA=OFF -DUSE_DEBUGGERS=OFF -DUSE_GDB_STUB=OFF
cmake --build third_party/mgba/build --target mgba -j"$(nproc)"

# 3. configure le dépôt gbarecomp (CMake 4 exige POLICY_VERSION_MINIMUM ;
#    -lz : branche Linux absente de oracle/CMakeLists.txt → forcé côté CMake)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DGBARECOMP_BUILD_ORACLE=ON \
  -DCMAKE_CXX_STANDARD_LIBRARIES="-lz"
cmake --build build --target gbarecomp_oracle -j"$(nproc)"
```

### Lancement + BIOS
```bash
upstream/gbarecomp/build/oracle/gbarecomp_oracle \
  --rom "Pokemon Pinball - Ruby & Sapphire (USA).gba" \
  --bios /home/tripop/.config/retroarch/system/gba_bios.bin --port 19843
```
- BIOS réel **hash vérifié** : SHA-1 `300c20df6731a33952ded8c436f7f186d25d3492`
  (identique à `upstream/gbarecomp/bios/README.md`). Sans fichier → boot HLE
  (`boot=HLE skip`), ça marche aussi (`--bios ""`).
- **Validé le 2026-10-27** : screenshot frame 600 = écran titre Pinball
  (lanceur + Treecko) ✓.

### Protocole (extrait de `TCP.md` + `oracle/main.cpp`)
JSON par ligne, réponse JSON par ligne :
```json
{"cmd":"ping"}
{"cmd":"emu_step_frames","count":600}      → {"ok":true,"frame":600}
{"cmd":"emu_screenshot"}                   → {"ok":true,"w":240,"h":160,"data":"<hex RGB888>"}
{"cmd":"emu_set_keys","keys":0x0801}       (bitmask GBA : A=0,B=1,Select=2,Start=3,Dir=4..7,R=8,L=9)
{"cmd":"emu_vblank_count"}                 → {"ok":true,"vblanks":N}
{"cmd":"read_emu_vram","addr":"0x06000000","len":1024}
{"cmd":"emu_reset"} / {"cmd":"emu_write","addr":"...","data":"..","width":16}
```
Screenshots en **RGB888** (leur conversion depuis le layout 0x00BBGGRR
natif mGBA → comparable octet à octet avec n'importe quelle autre source
RGB888). Un seul client à la fois.

Sonde de test : `/tmp/opencode/oracle_probe.py` (steps + screenshots PNG).

### Ce qu'on NE réutilise PAS de leur harness
`diff_frame.py` et compagnie sont couplés au runtime gbarecomp (côté
« native » par TCP). Notre port n'expose pas ce serveur → Phase B = notre
propre harnais **en s'inspirant de leur méthodologie** (sync VBlank,
phase-alignement), éventuellement avec un mini-serveur TCP côté port debug.

---

## 4. Ce que le modèle gbarecomp CONFIRME pour notre plan

1. **A5 atlas** : règle « jamais de seam » (P-h) + fail closed (P-g).
2. **A6 sprites sans patch** : leur `obj_attr_y_provider` valide la
   reconstruction s16 depuis les structures du jeu (P-i).
3. **A7 HUD** : ils repositionnent l'UI via 2 callbacks C — cohérent avec
   notre rendu HUD séparé + 3 modes.
4. **Phase B** : adopter P-a (phase-alignement) + P-b (sync VBlank) →
   nos 9 frames d'écart sur 83 devraient tomber à 83/83.
5. **Invariant** (P-f) : bande ≡ fenêtre GBA = critère d'acceptation
   A3/A4 à confirmer.
