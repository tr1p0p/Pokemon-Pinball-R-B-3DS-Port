# TODO — suivi de session

**BRANCHES (depuis 2026-11-04) : master = port natif US sans langues
(94 patches, 7,1 Mo — l'état « qui fonctionne ») · eu-integration = toute
l'intégration EU/langues (mixup nom/portrait/sprite NON résolu, documenté).
Les blocs EU ci-dessous = le travail de la branche eu-integration.**

**Session courante** : rendu jvppbport — P0/P1 + fixes plans/panneaux **FAITS**
(commit `bc51130`) ; prochain = **P2 popup → P3 OAM** (bloc 2026-11-08 (7) du
Journal, plus bas — bugs restants : bumpers, grotte, BALL SAVE→bas, torrent)
**Dernière mise à jour** : 2026-11-08 (Journal (7) + commit `bc51130` + docs/arch à jour)

Légende : `[ ]` à faire · `[~]` en cours · `[x]` fait · `[!]` bloqué / décision requise

---

## Session 2026-11-07 — analyse JVPPBPort + P1 (wobble tilt) ✅

**Référence intégrée** : `Refs/jvppbport/` (port PC pret — vue table statique
448 px, **toute sa couche port = CC0**). Faisceau complet analyssé
(`docs/ARCHITECTURE.md` du ref, `portrewrite.py`, `staticview.c`, `ppu.c`,
`layouts.c`, `m4a_port.c`/`audio.c`, licences). Validations d'architecture :
caméra GBA vivante + rendu décorrélé (= notre D3), OAM 512 + snapshot (=
A4), gate `mainState ∈ {GAME_MAIN, GAME_IDLE}` (= notre garde corruption),
ombre de rangées board (`sRowTiles`/`PortStreamedWrite` = notre store
`sShadow`+fill), monde − caméra aux ~146 sites `baseY` (= notre patch
`cameraYOffset`). **P1 tranché sur faits :**

- [x] **Wobble tilt Y — FAIT** (2 changements, build 94/0 · 77/77 · boot
  Azahar 0 exception, intro OK) :
  1. `patches.json` process2 : `cameraYOffset = 0` → **`= tiltYOffset`** —
     le suivi caméra reste neutralisé (monde pur), mais les sprites ancrés
     monde oscillent avec le tilt (modèle jvppbport `PortTableWobble`).
     La bille (formule propre sans `cameraYOffset`) ne bouge pas au tilt =
     **authentique GBA** (le jeu ne met pas tilt dans la formule bille) ;
     rien n'utilise `cameraYOffset` en logique (vérifié : affects/dessin
     seulement).
  2. `presenter_3ds.c` : VOFS des 2 bandes = `origine + tiltYOffset`
     (chemins PPU **et** natif, `& 0x1FF` = wrap 9 bits GBA) — le BG
     bouge au même rythme que les sprites. **HUD (BG0) ne wobble pas**
     (le jeu ne touche jamais `bgOffsets[0]` — GBA identique). Le wobble
     **X** (tilt + shake Whiscash) traversait déjà les HOFS intouchés.
  - à valider en jeu : SELECT+direction (mappe tilt, `platform_3ds.c`)
    pendant une partie — verdict utilisateur.
- [~] **FixSharedPalette = déjà réglé autrement** (L1 : palette slot 11
  HATCH/SPOINK partagée → 2 gates `YV<170` restaurés, validé user) — ne
  pas remplacer un fix validé par le mécanisme générique jvppbport ; à
  réévaluer seulement si un nouveau slot partagé apparaît.
- [x] **DrainFall = no-op sur notre géométrie** (bille drainée : le drain
  Y=448 est le bas de la table, le clamp 470 la sort déjà par le bord de
  l'écran bas — « tomber plus bas » ne rend rien au-delà de 447).
- [~] **Popup (`PortPopupWindow`) = entrée de design pour A7** : la leçon
  jvppbport = **BG0 ET sprites écran-fixe doivent bouger ENSEMBLE** au même
  spot (chez eux : fenêtre centrée sur la table, ou alignée caméra pendant
  catch/trou central/ball saver). Chez nous les sprites écran-fixe
  (bannières `baseY=44`, pause 80..108, ball-saver 20+slide, récap 64+…)
  atterrissent monde 20..160 = **écran haut**, alors que le HUD BG0 est
  ancré monde 352 = **écran bas** → incohérence entre écrans. À traiter
  dans A7 (3 modes HUD) : le mode « bas » doit déplacer BG0 **et** les
  groupes écran-fixe ensemble (coordonnée écran → monde spotHUD), pas le
  BG0 seul comme le dit le plan actuel.
- [x] **N1 (barre magasin) = inchangé, nécessite une repro** : suspect
  `arch/08` = groupe UI jamais désactivé à la sortie du shop (logic —
  les désactivations `catch_holes.c:325/718` sont sur états `catchModeEventTimer`
  sans gate caméra ; aucun patch du fichier). Scène à reproduire avec
  l'utilisateur (entrer/sortir shop sans catch'em) avant tout correctif.

**P2 audio (gareté) — implémenté mais SILENCIEUX** : chaîne `m4a_port.c`
(lecteur m4a C, origine jvppbport CC0) + `audio.c` (PSG+DirectSound GBA →
48 kHz) vendorée dans `platform/common/audio/` avec `audio_port.h` →
sortie **NDSP** (`audio_out_3ds.c`, anneau heap linéaire — NDSP **est**
la couche du DSP, cf. `Refs/3dbrew/content/DSP_Services.md` ; CSND =
legacy). Adaptations ARM32 : `ReadAddress` en absolu GBA (nos `.word
label`), registres → `gIoMem`, source DMA FIFO lue dans `REG_DMA1SAD`
(hook `PortAudioSetDmaSource` + patch m4a.c inutiles), 3 protos +
union `ToneData` via patchs `m4a_internal.h` (pin `sizeof == 12`).
`PortAudioFrame` 1×/tick avant `CallVBlank` (cadence upstream). Build
97/0, boot 0 exception — **pas de son** (constat utilisateur) →
**session audio dédiée** avant de toucher à quoi que ce soit d'autre.

**Implémentation affichage board = modèle jvppbport FAITE (session) —
pool/re-encodage supprimé, rendu à juger par l'utilisateur :**
- `board_split.c` : `port_BoardSplit_Fill` = cartes du jeu brutes
  (`sOrig3/sOrig1`, aucune ré-encodage) par plage de bandes + `sRowFull`
  = rangées board 56×1024 composées (tuiles `gBoardBGTileBuffer*` +
  lumières `sShadow` par cellule, memcmp avant copie, 1×/frame) ;
  nouveau **`port_BoardFetchTile(row, idx)`** = 32 o de tuile ou NULL
  (art BG1 `sBg1Src` si idx≥704, anneau `(idx>>5)==(row+10)%22` sinon)
  — modèle `PortStreamedTile`. Supprimés : pool dedup, `Reencode`,
  flips/canon, `ApplyBg1Art`+bits dirty, fusion ombre dans le pool.
  **La VRAM char 0x8000..0x10000 n'est plus écrite** (zone des coutures).
  Recapture/gardes `ZoneMapsPristine`/route stores conservés tels quels.
- `mode1.c` (PPU) : helper `mode1_board_tile(bg, char_base, idx, row)`
  (gate = split actif && BG≠0 && char block 2) branché sur les 2 sites
  de fetch 4bpp → lit `port_BoardFetchTile` sinon VRAM.
- `gpu_render_3ds.c` (natif) : `getTileSlotFrom(addr, src, …)` — source
  d'octets alternative + **clé d'atlas (rangée, index)** `0x20000 +
  row*1024 + idx*32` (l'indice d'anneau est partagé par d/d+22/d+44 —
  clé par addr seul = contenu ambigu) ; invalitation memcmp = source =
  `sRowFull` → lumières vues sans version dédiée.
- Build **97 patchs/0, 77/77, ELF 8,4 M, .3dsx 7,1 M, boot 0 exception
  (Azahar, process vivant)** — le rendu est à juger visuellement par
  l'utilisateur (instruction explicite : plus de boucles de vérif par
  l'agent).

**Reste ouvert** : `portrewrite.py` (migration des patchs de vue) =
non retenu pour l'instant — le modèle fetch ci-dessus couvre l'affichage
board ; N1 magasin, vignettes field select et straddle 232 restent des
bugs de rendu à traiter séparément (repro utilisateur pour N1).

---

**Session 2026-11-08 (2) — portraits → écran bas + diagnostic coutures :**
- [x] **Germignon coupé en 2 + décalages couloirs/grotte — RACINE :
  reconstruction OAM brute remplacée par Nearest (jvppbport)** : les
  offsets de pièces sont stockés u8/u9 non signés (LoadSpriteSets,
  util.c:90) — une pièce à gauche/au-dessus de son groupe (grotte
  x=-0x18/y=-0x20, pause x=-0x10, moitiés Chikorita) sort 512/256 trop
  loin avec la reconstruction naïve « y + (baseY & ~0xFF) » / wrap u9
  direct → moitiés dans 2 bandes (sprite scindé), ancres flottantes.
  Fix (jvppbport staticview.c Nearest, exact) : valeur congruente mod
  256 (Y) / mod 512 (X) ramenée au plus près de la base du groupe —
  branché dans le natif (buildObjWindow + drawOneObj via sObjWin.baseX)
  ET le fallback PPU (RestageOam). BaseX non aligné (55) couvert.
  Build 98/0, ELF 8,2 M. **À valider utilisateur** : Germignon entier
  (écran bas), grotte/couloirs alignés.
- [x] **Diagnostic coutures (dump GDB OK, check + composites offline)** :
  - couche données **PROPRE** : `bbuf` = art ROM byte-parfait (les « 88 %
    diff » = comparaison saphir alors que la session tourne sur **Ruby**) ;
  - les 28 « divergences » de check_board_data = **faux positifs**
    (slots > base pool ≈ 630/790 = cellules ombre/lumière `sShadow`,
    que l'outil ne modélise pas) ; 0 variante retournée = pas de bug
    flips/canon ; invariants sOrig3/sOrig1 verts ; BG2 (rampes, jamais
    couvert) = mises à jour palette runtime légitimes ; BG0 = tuile
    transparente.
  - la composite offline (BG3+BG2+BG1 du dump) **reproduit les cellules
    claires** → les données affichées contiennent ces pixels : reste
    art authentique vs bug renderer — à trancher par B3 (harnais
    mGBA) ou constat visuel utilisateur sur le build marge.
- [!] **Grotte de pierre** (capture demandée par l'utilisateur, Azahar
  était hors écran) — re-demander une capture quand visible.
- Méthode GDB : ne plus écrire de dump inline — patron `set $var` +
  `dump` DANS un fichier .gdb finissant par `detach` (le batch aborté
  a crashé le jeu une fois — user 2026-11-08).

---

## Session 2026-11-02 — Étape 1 + RACINE de la corruption post-partie ✅

- [x] **Étape 1a — validation `.sav`** (`loadUserSav()`, `main_3ds.c`) :
  signature `POKEPINAGB` @`0x268` + checksum pliant à `0xFFFF` (miroir
  `save.c`), sur les 2 copies (stride `0x2A0`) ; refus propre = log + SRAM
  à zéro + boot normal ; `.sav` EU identifiée (signature @`0x26C`).
  Vérifié hors cible ET en émulateur (US injectée bit-exact ; EU rejetée).
- [x] **Corruption post-partie CORRIGÉE (racine trouvée)** : le split
  board (`port_BoardSplit_Set(1)` à l'init Ruby/Sapphire) n'était jamais
  désactivé hors board → les écrans menu suivants (high score surtout)
  écrivent leur tilemap en VRAM `0x0000` = zone détournée par
  `port_BoardSplit_RouteVram` → avalée dans le store du split, presenter
  en 2 bandes sur maps board périmées = garbage dès l'affichage.
  Correctif `board_split.c` : split actif seulement en
  `STATE_GAME_MAIN`/`STATE_GAME_IDLE`. Vérifié : cycle attract complet
  (intro/titre/démo/high score) + re-entrées = tout propre. **Ni packs
  ni `.sav` en cause** (le plan disait « bug d'écran préexistant »).
- [~] **Parties de contrôle post-correctif** : A (EN + `.sav` US) démarrée
  (menus + board Ruby propres ; `mainState=02` = mode joueur — la remarque
  « init board → mode démo » n'est PAS reproduite sur l'état de jeu).
  Bloquée : entrée B (lancement/roulette) non reçue à
  `BOARD_INTRO_SUBSTATE_WAIT_FOR_LAUNCH` alors que A/START passent —
  piste suivante : `gMain.buttonConfigs` (la `.sav` pilote
  `SetButtonConfigInputs(buttonConfigType)`) vs masque `JOY_HELD`.
  B (FR sans `.sav`) non faite.
- [~] **Étape 2 (mixup espèces) — 2 causes sources corrigées 2026-11-02
  (nuit)** :
  1. **Mauvaise extraction (racine du mixup original)** :
     `extract_lang_packs.py` construisait `gSpeciesInfo.bin` en lisant les
     offsets US **dans la ROM EU** (octets non-coïncidents) →
     `catchIndex`/`eggIndex`/`evolutionTarget`/`speciesIdRS` garbage →
     sprites OOB (`gCatchSpriteGfxPtrs[garbage/5]`,
     `gMonHatchSpriteGroupGfx[garbage/6]`), sélection biaisée (marche
     `evolutionTarget` u8 jamais négative), crisp/cries faux. Correctif :
     record = ROM **USA** (sha1 vérifié) + nom = slot EU de la langue.
     Validé hôte : 5 packs, `bad_rest=0 bad_name=0` ; runtime GDB :
     `gLangSpeciesInfo` = ARCKO/MASSKO + têtes US.
  2. **`save_and_restore_game.c` sans redirection** (insert 112) : le
     dispatcher FX (`FX_MON_SELECTION_NAME`/`FX_MON_WAS_CAUGHT_CUTSCENE`)
     re-tamponnait les lettres depuis la table US embarquée pendant que
     `main_board_to_be_split.c` tamponnait depuis le pack FR.
  - Suspects **écartés par lecture code + données** : poids `.sav`
    full-dex bénins (`gCommonAndEggWeights=[10,10,15,15,2,0]`, flags 4 →
    poids 2, pas de div-by-0 ; `gEggLocations[...][25]` = PICHU =
    slot rare légitime) ; `gSpeciesInfo` = 205 exact (buffer pile) ;
    noms FR 100 % A-Z (lookup `c-'A'` sûr) ; ordre pick→load sprites
    correct (substates séquentiels) ; restore = post-copie snapshot.
  - Reste à confirmer **en jeu normal** (sans protocole) : cohérence
    nom/sprite/portrait sur Ruby FR ; le texte du bandeau was-caught
    (« CLTCH!!Q » vu en 02:57, avant l'insert 112) ; note : la boucle
    attract (démo) joue sur le MÊME board avec le même pipeline FR —
    ne pas confondre entité de démo et entité joueur.
- [x] **Mixup sprite/portrait — 2 mécanismes VRAM partagée corrigés
  (2026-11-02, nuit, `patches.json` 113-114)** :
  1. **Entité catch == portraits** : `CATCH_MON_ENTITY_TILES` =
     `PORTRAIT0_TILES` = tuile 101 (macros US identiques !) — la région
     101-136 appartient au dernier chargeur ; l'entité n'est (re)chargée
     que par le DMA gated `revealFrameId>2` / frames exactes du flash
     (20/24/200) / `randomSpriteVariantSeed==5` → gate manqué = l'entité
     affiche le contenu **périmé** (entité/portrait de la démo attract :
     Pichu, Torchic…). Correctif : DMA palette+tiles **dès l'activation**
     du groupe (`PlayCatchMonAppearsAnimation`).
  2. **Lettres du nom == FX_BASE** : `MON_NAME_TEXT_CHAR(0)` =
     `FX_BASE` = `TILE_INDEX(1,6,0)` (tuiles 704+) — scratchpad partagé
     avec l'art du **bandeau de mode** (re-DMA par frame,
     `all_board_banners.c:175`), burst (8-10 Ko), absorb, puff → le
     stamp unique d'`InitWasCaughtBanner` écrasé entre frames («
     CLTCH!!Q », « Vacilys » persistant au hatch suivant = tuiles du
     banner précédent). Correctif : re-stamp des 20 lettres **chaque
     frame** dans `AnimateWasCaughtBanner`.
  - Vérifié lectures code : DMA port = memcpy immédiat (ordre OK) ;
    walker hatch = re-DMA par frame (déjà robuste) ; `gEggLocations[25]`
    = PICHU (slot rare légitime) ; poids full-dex bénins.
- [!] **Divergence layout agbcc/GCC15 trouvée (non corrigée)** :
  `struct ReplayInputFrame` (3×u8) = stride **4** dans les données
  (`replay_input_*.bin` = 3600 frames × 4, octets de pad à 0) mais **3**
  compilé → le replay de la démo lit des entrées décalées/garbage. Même
  famille qu'`OamDataSimple` (`types.h`) → correctif = `aligned(4)` via
  `patches.json`. Aussi : blocs parasites sur les vignettes FIELD_SELECT
  (+ vignette Sapphire noire) et coutures blanches jonction des bandes
  board — bugs séparés à comparer aux refs.
- [x] **Piste écartée** : `sizeof(struct PinballGame)` = `0x1410` =
  correct (`game_state_*.bin` = 0x1410 utiles + 20 o padding zéro) — la
  piste « sizeof vs fenêtre SRAM `0x544` » du plan est écartée.
- [x] **RACINE « EST ATTRAP » (2026-11-04, nuit)** : `build.sh:assemble_data`
  assemblait `data/*.s` depuis le **DECOMP (lecture seule)** — les patchs
  de DONNÉES (patches.json → `data/rom_2.s`) étaient **silencieusement
  ignorés** (le sprite set 11 n'a jamais atteint le binaire, count=10
  vérifié in-ELF). Fix : `assemble_data` préfère `overlay/data/*.s` quand
  il existe. Vérifié : **count=11 in-ELF**. Leçon : un patch appliqué à
  l'overlay mais pas consommé par le build = patch muet — vérifier le
  binaire, pas le patcher.
- [~] **Suspect restant (si le 11e slot manque encore)** : budget OAM du
  restage A4 (239 candidats > 128 slots, éjection en fin d'index — les
  sprites ajoutés en fin de groupe sautent). L'observateur v3 expose
  maintenant `gPortOamBandCount` (oa0/oa1) + les flags actifs des groupes
  name/caught/entity → données pendant 1 catch + 1 hatch.
- Note Étape 4 : `Refs/board-sprites-fr-ref/` = **ROM EU officielle**
  (confirmé utilisateur) — extraction libre.
- [x] **Étape 3 — outil d'audit M4** (`platform/tools/audit_lang_banks.py`,
  2026-11-04) : TOUTES les copies EU pleine-taille par asset (fini le
  leurre `both`) → **37 banques ×5 détectées** (slot_options stride
  0x12000, HUD 0x420, travel 0x25E0, board_action 0x2420, bonus_clear
  0x2020, spheal_results 0x800 ; les `*_filler` ×5 = frontières des
  segments de langue) ; `us_only` = 28 confirmés ; **102 banques de
  chaînes candidates** (bruit graphique à filtrer). Sortie :
  `build/lang_banks_audit.json`.
- [x] **Étape 4 — 1ère vague intégrée (packs 30 → 33 fichiers, build 120/0)** :
  1. **Récap fin de ball** (`gBonusSummaryTextTemplates`, rom_2.s
     0x6B0128) : EU = 5 sections ×0x1A4 @0x94BFFC, ordre **décodé direct
     EN,FR,IT,DE,ES** (IT avant DE — règle « ordre par banque » encore !).
     Redirect + buffer 3D s8[7][3][20]. Vérifié runtime (FR chargé).
  2. **Phrase was-caught** (`gCaughtTextChars`) : **design EU DÉCODÉ du code
     (thumb @0x25D44, lift M3 ciblé sur littéraux)** : le stamp EU lit
     **11 s16** par langue (`cmp #10/ble`) depuis le début de section,
     mapping **`c-'A'`×64 sur la fonte 84 entrées**, sections partageant
     leur padding. FR = **« EST ATTRAPE » (11)** — la 1ère extraction (13,
     espaces de séparation inclus) affichait « EST ATTRA » sur 10 slots.
     Intégration coordinée corrigée sur 11 : redirect s16[11] + 4 loops
     de stamp + 3 loops de positionnement + sprite set rom_2.s 10→11.
     La catégorie d'accents = codes ASCII réutilisés 0x75+ → entrées
     52-83 de la fonte (le 'u' de l'ES = '!'/'¡' — entrée 52 rendue
     visuellement : deux barres verticales).
  3. **Fonte board EU** (`gAlphabetTilesGfx`) : 84 entrées = 52 US +
     **32 accents appendus = la catégorie spéciale FR/ES** (intuition
     utilisateur confirmée par la mesure). Commune aux 5 packs.
  - **Convention d'encodage des textes EU** (documentée) : ASCII game où
    `^` (0x5E) = é, `_` (0x5F) = espace (special-case code), `u` (0x75) =
    ¡ (ES) — les accents passent par le mapping fonte, pas par des codes
    >127.
- [~] **Vagues suivantes (détectées par l'audit, non intégrées)** :
  `catch_mode_banner` ×5 @0x78EF6C+k×0x4420 (« MODE CAPTURE », ordre à
  valider écran — rendu linéaire illisible sans tilemap/palette),
  slot_options ×5 (0x12000), HUD ×5, travel ×5, board_action ×4,
  bonus_clear ×5/×15, spheal_results ×4 ; tri des 102 banques de chaînes.

---

## Session 2026-11-01/02 — packs de langues (B2b) + écran de langue + audit EU ✅
(détail : `docs/HANDOFF.md` §1-2 · plan de reprise : `docs/arch/10`)

- [x] **B2b `lang_data`** : buffers (19) + chargeur de packs (romfs, pack
  atomique, repli US embarqué bit-exact) + redirection par macros
  (`lang_data_redirect.h`, 17 inserts `patches.json`). `EN` = aucun pack.
- [x] **Écran de langue** (citro2d, à chaque boot, curseur = langue
  système) + circle pad (jeu + écran). Packs embarqués `3dsxtool --romfs`.
- [x] **Corrections d'extraction** : ordre réel des sprites titlescreen
  `[de,en,fr,it,es]` (`lang_order`), `realign_menu_words()` (grille OAM US),
  garde-fous `--verify` (CRC) + feuille de glyphes.
- [x] **`gSpeciesInfo.name`** (noms de board) extrait + intégré (packs =
  30 fichiers) — mais mélange d'espèces en hatch à diagnostiquer.
- [x] **Chargeur `.sav`** (`sdmc:/3ds/pinball.sav`, validée par le jeu) —
  le hack « dex complet » supprimé à la demande.
- [x] **Audit EU** : +8,4 Mo de couches non packagées (art par banques de
  5 langues, chaînes, tables) — leçon : `both` ≠ non traduit.
- [ ] **Étape 1** (`arch/10`) : validation de format `.sav` dans le
  chargeur + 2 parties de contrôle (EN avec `.sav` / FR sans `.sav`) →
  isole la **corruption post-partie** (bug ouvert).
- [ ] **Étape 2** : diagnostiquer le **mélange d'espèces** hatch/catch
  (sprite Pichu / nom Raichu / portrait Stalgimin).
- [ ] **Étape 3** : outil d'audit « banques par langue » (M4) → inventaire
  complet (art + chaînes + tables, ordre par banque).
- [ ] **Étape 4** : extraction + intégration par écran (modes de jeu + fin
  de ball d'abord, puis board, high score, options).
- [ ] **Étape 5** : docs (`07` leçon `both`, `README_lang_packs` matrice de
  couverture, `PIEGES.md` : 0x544 état de partie / `.sav` US-EU / `both`).

---

## Session 2026-10-30/31 — campagne PLUS (F1-F3a) + évaluation boards ✅
(détail : `docs/HANDOFF.md` §1-2 · arch/01 D14 · arch/03 §6 · arch/04 §6 · arch/05 §5-6)

- [x] **F1 identité + pipeline** : `upstream.lock` (décomp épinglé + ROM
  bâtie == oracle, hook `build.sh`), `rom_identity.py` (chargeur strict),
  `rom_profiles [mod.*]` (base/patch/sortie SHA-1 + **verdicts déclarés**),
  `apply_rom_patch.py` (IPS+BPS, cache `build/rom-patches/`, source et patch
  jamais réécrits), `classify_ips.py` (auditeur de métriques). Découverte :
  le « classe C » de PLUS était un **faux positif** (rebuild : 91,8 % des
  chunks retrouvés déplacés) → la classe est **déclarée**, jamais mesurée :
  PLUS = **B**, DX = **C** (fork « full code rewrite » déclaré).
- [x] **F2 pack data PLUS** : `extract_mod_packs.py` + `plus_regions.toml`
  (gates sha1 + frontières revalidées par ancres) → dex_extra 44 espèces
  (`0x900A20`, format US 0x23C) + portraits 255×768 (`0x550E40`, 45 neufs)
  + recettes `mods/plus_v1_1_6/recipes/` + couverture assets **98,2 %**.
- [x] **F3a capacity dex** : `MOD=plus_v1_1_6 ./platform/tools/build.sh all`
  (`patches_mod_plus.json` 14 edits, `gen_mod_rom1.py`, `-DPORT_MOD_PLUS`)
  → dex 205→249, **108 patchs/0** mod, **94/0** vanilla bit-exact, pack
  bit-exact dans l'ELF, boot Azahar OK.
- [x] **Bug trouvé & corrigé** : 5 boucles `saveData.pokedexFlags[i<NUM_SPECIES]`
  = overflow de struct SaveData en mod (corruption save) → bornées
  `NUM_SPECIES_SAVE`. Invariant payé : **struct Main verrouillée** (alias
  `spriteGroups@0x2F8`) → save dex ancré 205, saves vanilla↔mod compatibles.
- [x] **Évaluation boards (D14)** : split = sandwich logique(mur)/jeu/
  présentation, orthogonal au board — mais les 94 patchs logique vivent dans
  le mur → exécuter les ROM patchées (R0) **écarté pour les boards** ;
  display 100 % code pur écarté → retenu : **contrat GBA + GPU natif +
  décompilation ciblée (R1)**. Découverte : **6 boards bonus déjà compilés
  dans le mur** (spheal/kecleon/dusclops + légendes). Chemin 60 FPS chiffré
  (cuisson BG statiques = levier 30→60).

**Lanes actives (ordre utilisateur : boards sur deux écrans d'abord) :**

- [ ] **B1 — boards vanilla sur split** : L3 field select → exposer
  spheal/kecleon/dusclops (`*_process3` déjà compilés, data présente) →
  scènes légendes groudon/kyogre/rayquaza → **Q6** (BG3 réécrit par frame
  sur Spheal/Kyogre = le cas dur du split). Zéro mod, zéro RE.
- [ ] **B2 — perf 60 FPS** : probes `gPortPerf*` (budget 16,7 ms) →
  cuisson BG statiques par bande (versionnée VRAM, `04` §6) → réévaluer
  présentation à chaque tick sim (59,73 Hz déjà en place).
- [ ] **B3 — boards PLUS** : anatomie ROM patchée (art non-LZ à identifier,
  dispatch + `*_process3` neufs) → **décompilation ciblée** (R1) → portage
  en patches sur le mur (le split tombe tout seul).
- [ ] Side quests (non bloquants) : numéros dex glitchés (`PrintSelectedMonDexNum`
  /`PrintDexNumbersFromListPosition` = réécrits par PLUS, couverture k-mers
  21 %/9 % → portage + F3b portraits) ; P1 persistance save + P2 `craft_sav`
  (injecter `roms/(USA).sav` = testeur dex) ; F2.3 (13 assets modifiés) ;
  N1 barre magasin.
- [ ] Surveillance : parks famille (HANDOFF §6), wipe (`watch &sOrig3`
  muet), saphir (gates inversées + FX 44-47).

## Session 2026-10-29 (2) — lanciers board ✅ (détail : `docs/HANDOFF.md` §2)

Validation utilisateur : « Les blinks marchent ! Charge pikachu normale,
cadre des terrains au bon endroit, capture fonctionne ! C'est un succès ! »
— 94 patchs / 0 échec.

- [x] **L1 lanceur « sprite alpha » CLOS** : coupure x=240 = légitime GBA
  (X OAM identiques oracle/port) ; racine réelle = palette **slot 11
  partagée** (`PAL_IX_HATCH_EGG == PAL_IX_SPOINK == 11`) + 2 patchs
  `YV<170 → TRUE` déguisés en culling → restauration. Glitch ~1 s
  pendant l'envol = GBA-pur (oracle identique, visible chez nous car
  2 écrans) → **accepté par l'utilisateur**.
- [x] **Grille capture** : seuil culling `baseY >= 200` (écran GBA
  160 px) en coord monde → `>= 448` sur **13 sites** (portrait/catch×2/
  launcher) — les cases (Y monde 292-333) étaient parkées à 600.
- [x] **Blinks board** : `build.sh` data assemblait avec l'include
  décomp **non patché** → macro anneau morte `0x6008xxx` ; fix includes
  overlay + guards `__ASSEMBLER__` (3 surcouches) + macro sans suffixes
  C (GAS) — **149 clés `0x0602xxxx` dans `rom_2.o`** (preuve).
- [x] **Jauge pikachu** : park GBA `baseY=180` (OAM y=164 ≥ 160 = caché)
  manqué par le sweep A4 → repos `180 → 600` ; `parks_audit` élargi
  `{160,164,168,180,184,200,244}`.
- [x] **Outillage** : `b3_compare.py` sFrame = pointeur à déréférencer ;
  recettes watch GDB légères (jamais watch sur champs qui oscillent à
  chaque frame).

- [ ] **N1. Barre UI magasin (evo shop) collée sur l'écran bas** — reste
  jusqu'à un événement « clean » (catch'em) → side quest (lanes B1-B3
  prioritaires, bloc 2026-10-30/31) ; scene à faire reproduire par
  l'utilisateur.
- [ ] **L2 placements Y restants** : famille des parks non convertis
  (liste HANDOFF §6) en surveillance via parks_audit élargi.
- Partie B IPS/data/mods → **bloc 2026-10-30/31** ci-dessus (F1-F3a
  livrés, lanes B1-B3).

---

## Session 2026-10-29 — stabilisation visuelle ✅ (détail : `docs/HANDOFF.md` §2)

Verdict utilisateur : « Quasi tout est réglé, la board s'affiche bien et
le jeu se joue, plus de ghost, évolution massive » — 30 FPS constants,
capture `session_finale_2026-10-29.png`.

- [x] **Bruit BG** : racine = `flipH`/`flipV` non-GBA dans `board_split.c` → flips GBA réels (preuve : `check_board_data.py`)
- [x] **FPS 30→20** : `ApplyBg1Art` O(dirty×cellules)×4 fills → inversé O(cellules)
- [x] **Sprites manquants** (lanceur/boxer/linoone) : gates `cameraYViewport` de `ruby_process3_entities.c` (+ saphir ×7 dont formes inversées) ouverts
- [x] **Softlock catch + cases absentes** : gel `cameraYViewport=80` supprimé (scroll bannières + seuil >138 bloqués) — positions vérifiées indépendantes de YV
- [x] **Ghosts (FX de mode en position template)** : force-TRUE A4 supprimé → sémantique GBA d'origine + culling ouvert (process0 ×14, indicateurs ×81 `hudSpriteBaseY`, edge/lanceur)
- [x] **Wipe VRAM smash BSS** (`sOrig3` zéro) : `gba_ResolveCopyDest(addr,size)` — routé seulement si ça tient dans la zone
- [x] **Durcissement pool** : 1023 / slot 0 transparent / OOM sentinelle / re-capture par zone + invariant `ZoneMapsPristine` (binaires 2 champs)
- [x] **Outils permanents** : `platform/tools/gdb/{dump_board,check_board_data,obj_state,parks_audit,dma_obj_watch}` ; 82 patchs / 0 échec

- [x] **L1. Lanceur « sprite alpha » CLOS** (session 2) : x=240 = légitime GBA ; racine = palette slot 11 + gates `YV<170` restaurées
- [ ] **L2. Placements d'éléments/animations** : certains en haut au lieu d'en bas (Y monde / straddle 232)
- [ ] **L3. Field select : éléments manquants** — scène non-split, jamais investiguée
- [x] **L4. Traînées FX_BASE** : **sans objet — plus de traînées** (constat utilisateur, session 2) ; mix DMA inter-champs = surveillé via le même outil si régression
- [ ] **L5. Validations** : cycle end-of-ball sans `sOrig3` muet (watch) / `RECAP=0` ; saphir (gates + FX 44-47)
- [ ] Puis suite plan : straddle 232 → blend R4 → HUD A7 → view_policy/xBRZ → son

---

## Axe 2(a) — Crash Azahar (`PC = 0`) ✅ CLOS

Trois bugs en cascade, tous trouvés et corrigés (détail `docs/HANDOFF.md`) :
1. `MPlayJumpTableCopy` no-op → table de 36 pointeurs jamais remplie (`blx` vers 0). Fix : vraie copie + 16 stubs `ply_*`.
2. `NUM_MUSIC_PLAYERS` castait le nom de symbole (0xD000) → boucle hors-limite ; `SetSramFastFunc` exécutait des zéros. Fix : `platform/tools/m4a_params.ld` (symboles absolus) + 4 patches SRAM (9 patches au total).
3. Relais setjmp/longjmp aller-retour : contexte suspendu du jeu écrasé entre deux frames → `pop {r4,pc}` lit 0. Fix : refonte `game_loop.c` — `Port_FrameHook` fait présentation/horloge/interrupts **inline**, retour normal dans le jeu (aucune suspension de pile).

- [x] 5. Validation : Azahar = **0 exception, 0 unmapped** (re-vérifié après A1)

## Phase A — Fondation PPU (M1 → M2)

- [x] **A1. Vendoriser `virtuappu.c` + PPU lié dans l'ELF**
  - `platform/common/ppu/src/virtuappu.c` (copie verbatim du TMC)
  - `build.sh` : `-I ppu/include` ajouté à la compilation cible 3DS
  - `virtuappu.h` : tailles console **inconditionnelles** (divergence TMC documentée — pas de backend PC, évite une enum différente selon les flags par TU)
  - Racine `--gc-sections` : `Platform_Init()` appelle `virtuappu_reset()` + `virtuappu_mode1_bind_gba_memory({gIoMem,gVram,gBgPltt,gObjPltt,gOamMem})`
  - ✅ `virtuappu_reset` + `virtuappu_mode1_bind_gba_memory` dans l'ELF ; bss 682 712 → 1 036 016 o (tampons console : frame_buffer 150 Ko + vram 96 Ko)
  - ⚠️ Note : les sections du **rendu** (`virtuappu_mode1_render_frame`…) ne sont racinées qu'à A3 (premier appel depuis `Platform_PresentFrame`) — `--gc-sections` écarte ce qui n'est pas appelé
  - ✅ Azahar post-A1 : 0 exception (10 s)
- [x] **A2. Paramétrer la hauteur du PPU** ✅ (voir journal)
  - `-DMODE1_GBA_HEIGHT=232` (blocs build.sh PPU **et** cible 3DS — cohérence inter-TU) = plafond `set_frame_geometry` ; hauteur réelle = runtime `virtuappu_registers.frame_height` (232 bande 0 / 216 bande 1 à A4)
  - `io_snapshots` était **déjà static** (19 952 o .bss à 232 — le plan avait tort) ; les **7 tableaux en pile** de `render_frame` (5 104 o) passés statics (divergence TMC documentée dans le code)
  - `mode1_obj_y_wrap_threshold()` = `max(frame_height,160)` → **232** avec frame_height 232 ✅ comportement voulu bande 1
  - Audits : `mode1_pre_line_source_for_output` (plafond 160) inutile — pas de HDMA ; usages NATIVE dans `render_affine_obj_overlay` = fonction séparée (gc-sections) hors chemin
  - ✅ vérifié via `nm -S` objet (io_snapshots 0x4DF0=19952) + préprocesseur ; Azahar 0 exception
- [x] **A3. Premier rendu** ✅ : rendu branché dans `Platform_PresentFrame()`, intro affichée **droite et aux bonnes couleurs** (rotation LCD corrigée), puis **0 pixel de diff vs mGBA** (B3 : field-select + titre)
- [x] **A4. 2 bandes** (232 + 216) + géométrie — **opérationnel** (split restagé dans la frame native, `RestageOam` 2 phases : sign-extension `yOffset` + cap dynamique 2026-10-28 ; reste straddle couture)
- [ ] **A5. Fond — atlas statique par bande** (décision Q1) : `gen_board_atlas.py` (598 + 493 tuiles), test hôte `test_board_atlas.c`, reconstruction de l'index avant chaque rendu
- [ ] **A6. Sprites — 2 tampons OAM, Y monde reconstruit, SANS patch** (décision Q2) : `Y monde = oamSimple->yOffset + group->baseY` (s16), élagage par bande (41/36 sur 128), duplication à cheval sur 232, gabarit caché par bande, test hôte `test_oam_band.c`
- [ ] **A7. HUD — 3 modes** (décision Q3) : rendu séparé BG0 seul 240×160 + surimpression C2D, policy dans `view_policy.c`

## Phase B — Oracle (partiellement fait)

- [x] **B1. Outil `gbarecomp_oracle` construit et validé** (ref `Refs/gbarecomp/`, licence PolyForm NC = outil externe, aucun code vendorisé)
  - libmgba 0.10.5 statique (sans PNG/ELF/ZIP/LZMA/LUA), sous-module `arm-recomp-core` initialisé, `-DGBARECOMP_BUILD_ORACLE=ON` + `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` + `-DCMAKE_CXX_STANDARD_LIBRARIES=-lz` (CMake 4 + branche Linux absente)
  - ROM USA + **BIOS réel** (`~/.config/retroarch/system/gba_bios.bin`, SHA-1 `300c20df…` conforme) → boot LLE ; screenshot frame 600 = écran titre ✓
  - Protocole TCP JSON `127.0.0.1:19843` (`emu_step_frames`, `emu_screenshot` RGB888, `read_emu_*`, `emu_set_keys`, `emu_vblank_count`) ; sonde `/tmp/opencode/oracle_probe.py`
- [x] **B2. `docs/PIEGES.md`** : pitfalls applicables (phase de capture vidéo, sync VBlank, open-bus, mid-scanline, mosaïque, « OFF = octet-à-octet », fail closed, seam-free, Y monde authentifié) + exclus justifiés (cycles/waitstates/HALT — port natif frame-cadencé) + licence + recipe de build
- [ ] **B3. Harnais de diff phase-aligné** (notre côté) : sync IRQ VBlank + reconstruction des registres PPU écrits → replay 74/83 → 83/83 (méthodo `diff_video_nba.py`)

## Phase PERF — 60 Hz logique (validée 2026-10-27)

Contexte : à 20 FPS le jeu ralentit aussi — 1 loop = 1 tick = 1 VBlankIntrWait (constat TMC identique sur New3DS : rendu 50 ms = jeu à 1/3). Leviers tirés des sous-agents `Refs/zelda-tmc-3ds` :

- [~] **P1. `-O3 -flto` sur le PPU** (parity TMC `CMakeLists.txt:130-150`) — fait, + `-O3` global (CFLAGS) — gain net non prouvé (voir profil), gardé en parity
- [x] **P1b. Instrumentation** : `gPortPerf{Frame,Render,Blit}Us` (moyennes 120 f, `svcGetSystemTick`) — probe GDB ; profil : frame 58,5 ms / render 14,3 / blit 23,5 / logique+vsync ~20
- [x] **P3 (APPROUVÉ, fait). Pacer frameskip** ✅ — `platform/common/port/frame_pacer.{c,h}` (modèle TMC `old3ds_frame_pacer.c`, dette/clamp 4 périodes/max 3 sauts/sommeil compensatoire, période GBA 16,7427 ms), branché : `port_WaitForNextFrame` (frontière = BeginTick + saut sans vsync), `Port_FrameHook` (present+counter si `Platform_ShouldPresentFrame()`), test hôte **OK** (`platform/tests/test_frame_pacer.c`). **Mesure : 344 ticks/6,3 s ≈ 59,3 Hz de simulation avec seulement ~18,6 FPS présentés (1 présent / 3 ticks)** — jeu à pleine vitesse même si le rendu est lent
- [x] **P2. Multi-thread rasterizer** ✅ : `-DTMC_3DS` dans les 2 blocs de `build.sh` (avec includes libctru au bloc PPU — `mode1.c` inclut `<3ds.h>`) active la branche déjà présente dans notre copie (chunks 8 lignes, 2 workers, dispatch atomique) — `Platform3DS_IsNew3DS()` / `Platform3DS_CanUseCore1()` fournis par `platform_3ds.c` (`APT_CheckNew3DS` + quota `APT_SetAppCpuTimeLimit` candidats {80,70,50,30}, échec = mono-thread). **Mesuré : `render_us` 14 268 → 7 932 → 4 157 µs (×3,4)**, ~29 FPS présentés (vs 18,6), sim 58-59 Hz intacte, 0 exception
- [x] **P3. Pacer frameskip** (modèle TMC `old3ds_frame_pacer.c:92-160`) — fait, cf. P3 ci-dessus
- [x] **P4. Sprites manquants + glitches restants** ✅ **(2026-10-27, cause racine corrigée)** — symptômes utilisateur (bille = pictogramme, lanceur absent) : **`struct OamDataSimple` faisait 6 o sous GCC 15 vs 8 o agbcc** → `SpriteGroup` 0x8A au lieu de **0xB8** → les tables asm `spriteGroupAddrs` (pas littéral 0xB8 dans `data/rom_2.s`) lisaient au milieu des groupes voisins = « mix » de sprites. Fix : 10e patch (`patches.json` → `include/types.h`) `__attribute__((aligned(4)))` sur `OamDataSimple` (reproduit le pad agbcc) + **4 `_Static_assert`** dans `gba_ram.c` (8 o / `oam@0x08` / 0xB8 / `spriteGroups@0x2F8`) qui font échouer le build si un upgrade GCC recloue le layout. Validé par l'utilisateur : **« 95 % de rendu correct, plus rien de glitché, tout ce qui manquait est apparu »**.
  - [ ] **Résidu P4** : pendant le *ball save*, la bille passe **derrière le cadre** → problème de priorité de calques (OBJ vs BG / fenêtre) sur ce point précis — à traiter avec A4/A7 (ordre des couches).
- [ ] **P5. Répartition des éléments sur les 2 écrans + retouche du code** (titre logo en haut / press-start+menu en bas, HUD 3 modes — **Phase C faite**, fondations prêtes)

Mesures courtes : FPS = barre de statut Azahar (« App: N FPS ») sur `azahar_debug.sh shot`.

## Phase C — Présentation 2 écrans (Citro2D) ✅ 2026-10-27

- [x] `platform/3ds/source/presenter_3ds.c` réécrit : `C3D_Init` + `C2D_Init(128)` + `C2D_Prepare`, cibles **`C2D_CreateScreenTarget`** (haut/bas — coordonnées paysage gérées par la projection tiltée citro2d), texture `C3D_TexInitVRAM` **512×256** RGBA8 + sous-texture 240×160 (formule TMC `top=1…`), transfert `C3D_SyncDisplayTransfer(GX_BUFFER_DIM(512,256))` **à l'intérieur** de la frame (`C3D_FrameBegin(C3D_FRAME_SYNCDRAW)` → `C3D_FrameEnd(GX_CMDLIST_FLUSH)`), **TEV ABGR 3 étapes** (`configureAbgrTexEnv`, copié TMC), cache CPU `svcStoreProcessDataCache(CUR_PROCESS_HANDLE,…)` avant le DMA GPU.
- [x] **Écran bas = miroir du board** (choix utilisateur — remplacé par le HUD en A7/D8). Repli conservé : si l'init GPU échoue → ancien blit CPU (message `PHASE_C` sur stdout, jamais d'écran noir muet).
- [x] `platform/tools/build.sh` (`link_elf`) : `-lcitro2d -lcitro3d` avant `-lctru` (devkitPro citro2d 1.7.0 / citro3d 1.7.1, headers dans `libctru/include` avec `citro2d.h`/`tex3ds.h`).
- [x] **Piège payé** : `sFrame` en `.bss` (codebin à 0x0091B200) → échec **à chaque** transfert GX (`Unknown virtual address @ …`, Azahar `gpu.cpp VirtualToPhysicalAddress`) → texture vide → **les 2 écrans noirs**. Fix : `linearMemAlign(…,128)` (heap linéaire = le seul que GX sait traduire — même choix que TMC `linearMemAlign`).
- [x] Mesures : `blit_us` **23 500 → 7 866-12 858 µs** (le restant est majoritairement l'attente GPU/vsync), `render_us` 4 106-4 137 (P2 intact), `frame_us=33441` = cadence **30 FPS verrouillée** (vs 20-31 avant = non-régression ; le verrouillage à 2 variances de vsync est à creuser avec P5).
- [x] Validé Azahar (shots `phase_c_01→03`) : les 2 écrans rendent, texte droit (« SAVER »), couleurs justes (TEV OK), 0 erreur GX, 30 FPS.

## Phases suivantes (rappel du plan)
- ~~**C** : présentation 3DS (citro2d, 2 textures 512×256, TEV ABGR)~~ — **✅ faite (section ci-dessus)**
- **D** : zoom sharp-bilinear 2 passes (décision Q5)
- **E** : caméra/scroll/HUD/registres (§4.2 du PLAN)
- **F** : gyro, audio (agbplay_core), packaging

## En parallèle / reporté

- [ ] Mettre à jour `docs/HANDOFF.md` (journal de session) en fin de session
- [~] To-dos tenus à jour dans `docs/TODO.md` à chaque étape
- [!] Q4 échelle par défaut (FIT/PIXEL_1X/XBRZ2_CROP) — quand le rendu est visible
- [!] Q6 bonus boards (Spheal/Kyogre réécrivent BG3 par frame) — après Ruby/Sapphire

---

## Journal

| Heure | Événement |
|---|---|
| reprise | Session renommée ; crash PC=0 diagnostiqué en 3 bugs (audio jump table, symboles absolus m4a, relais setjmp/longjmp) et corrigés — Azahar 0 exception |
| — | Mode plan : PRATIQUES.md intégré, 6 sous-agents (3dbrew, TMC, sprites, BG/scroll, PPU), 3 décisions utilisateur (Q1 atlas / Q2 zéro patch / Q3 3 modes HUD / Q5 sharp-bilinear), plan rédigé |
| 07:26 | **A1 fait** : virtuappu.c vendorisé, tailles console inconditionnelles, racine gc-sections (reset+bind dans Platform_Init), PPU lié, build 77/77, Azahar 0 exception |
| 07:40 | Correctifs écran : **clignotement** (damier peint dans 1 seul des 2 buffers → peint dans les 2 à l'init) + **FPS 30** (double `gspWaitForVBlank` : jeu + plateforme → garde « 1 seul blocage VBlank/frame ») — Azahar ~60 FPS stable |
| 08:05 | **A2 fait** : `-DMODE1_GBA_HEIGHT=232` (blocs build PPU + 3DS), 7 tableaux de `render_frame` pile→static (5 104 o), wrap threshold OBJ → 232 vérifié |
| 08:16 | **Phase B** : gbarecomp analysé (2 sous-agents) → `docs/PIEGES.md` (applicables + exclus) ; **`gbarecomp_oracle` construit et validé** (libmgba statique, BIOS réel hash-vérifié, screenshot = écran titre Pinball) |
| 09:30 | **Rotation LCD corrigée** : le framebuffer haut est PORTRAIT 240×400 (`fb[X*w + w-1-Y]`, formule dérivée de `Refs/3ds-examples`) — l'ancien blit paysage tournait l'image de 90° ; **outil `platform/tools/azahar_debug.sh`** (stop/run/shot/loop timers) — intro affichée droite, couleurs justes (shots 003-007) |
| 09:37 | Probe GDB : mainState=9 (STATE_SCORES_IDLE), DISPCNT=0x1C00 (BG2+BG3+OBJ), scrolls=0, palette non vide, frame 6708 — écrans noirs = phases de transition/attract → à trancher par comparaison oracle (B3) ; écran bas vide = **normal** jusqu'à Phase C (Citro2D, refs `Refs/3dbrew` + `Refs/3ds-examples`) et A7 (HUD bas) |
| 10:17 | **Audit 2 sous-agents (port + règles GBA) → D1 + D2 corrigés** : (D1) toute DMA vers un symbole natif du jeu était **ignorée silencieusement** (~200 sites : templates OAM → sprites cassés, tilemaps → BG cassés, fondus) → `gba_ResolveCopyDest()` miroir de la source (gba_mem.c/h, gba_dma.c) ; (D2) gBgPltt/gObjPltt en .bss pas dans l'ordre GBA → DMA `PLTT_SIZE` débordait en IWRAM sans jamais écrire la palette OBJ → **bloc contigu `gPltt[512]`** + alias `gBgPltt`/`gObjPltt` dans m4a_params.ld. Vérifs : build 77/77, nm (`gPltt`=0x817db0, `gObjPltt`=0x817fb0=+0x200, `gIwram`=0x8181b0=+0x400 ✓), Azahar relancé (shots postfix_01/02 : boule+ciel BG rendus) |
| — | **Différés (audit)** : D3 cadence VCountIntr 2×/frame (shop/cutscenes), D5 `DmaCopy16` src=0 (intro.c:304), D6 DMA via regs bruts (gbplayer, dormant), D7 `CpuSet` dest 0x07000000 (link, dormant) ; D1/D2 à **valider par dumps vs oracle** (B3) par zone OAM/tilemap/PLTT |
| 15:3x | **Phase PERF** : P1 `-O3 -flto` PPU fait ; **profil instrumenté** (`gPortPerf*`, moyennes 120 f, probe GDB) : `frame_us=58521 render_us=14268 blit_us=23537` → le **blit provisoire (23,5 ms) pèse plus que le PPU (14,3)**, reste ≈20 ms = logique jeu + vsync ; `-O3` global (parity TMC) + clear bas unique à l'init : aucun gain net mesuré à ce stade (échantillon bruité 14-19 FPS) — gain structurel attendu = **P2 threads PPU, P3 pacer, Phase C citro2d** (remplace le blit) |
| 16:0x | **P3 ✅** (59,3 Hz sim mesuré, animations fluides validées par l'utilisateur) puis **P2 ✅** : `-DTMC_3DS` + `Platform3DS_{IsNew3DS,CanUseCore1}` (quota APT {80,70,50,30}) — `render_us` 14268 → **4157 µs (×3,4)**, FPS présentés ~18,6 → **~29**, sim 58-59 Hz, 0 exception — **reste : blit provisoire 23,5 ms = 67% du frame → Phase C citro2d (avec répartition 2 écrans)** |
| 15:3x | **Outils** : env GUI harnais dépouillé (DISPLAY/XDG/WAYLAND absents) → `run_azahar.sh` default `XDG_RUNTIME_DIR=/run/user/$UID` + `WAYLAND_DISPLAY=wayland-0` + plugin **wayland** natif (`AZAHAR_QT_PLATFORM=xcb` en secours) — relance validée PORT_OK ; stdout invité ≠ log hôte → perf publiées en globaux `gPortPerf{Frame,Render,Blit}Us` lus par GDB |
| 17:0x | **B3 validé** : `b3_compare.py --offset 370` (l'auto +341 était faux : ancre bytes ambiguë sur boots statiques ; vraie valeur mesurée via systemFrameCount) → **mémoire octet à octet identique** aux ticks 700/2100/3000/3500 (VRAM/palettes/OAM/IO) ; replay `300:A,700:START,900:A,1300:A` = field-select des deux côtés |
| 17:3x | **Diff pixel M2 : 0 px de différence** après 2 correctifs PPU prouvés : (1) expansion couleur `v<<3` → `(v<<3)\|(v>>2)` (mGBA) — 91 % des pixels divergeaient, delta = `v>>2` par canal ; (2) fondu BLDALPHA en 5 bits (fidèle GBATEK) → **8 bits** comme mGBA (`(a*eva+b*evb)>>4`) — panneau field-select port 120,80,40 vs oracle 127,86,41 = formule 8 bits exacte. `b3_compare.py` gagne `--offset` + dump automatique `sFrame` |
| fin | **Fin de session** — symptômes board NON traités (bille wireframe, lanceur, HUD, écran bas) : le replay n'atteint pas la board (le 2e A ne confirme pas) ; prochaine session = voir **HANDOFF §2-§4** ; repo git initialisé (66 fichiers, Refs/build/ROMs ignorés) |
| 21:5x | **Constat utilisateur (reprise)** : terrain corrigé entre-temps par D1/D2/couleur/fondu — « **85 % du jeu rend correctement ; il manque juste la bille (pictogramme = swap) et le lanceur** » → P4. **Instruction : passer à la suite du plan, fini l'instrumentation/oracle — l'utilisateur fait foi.** `.gitignore` : `Refs/` retiré de l'ignore (demande utilisateur — visible pour ses prompts ; projet pas encore poussé) |
| 22:0x | **Phase C ✅** : `presenter_3ds.c` réécrit (citro2d : `C2D_CreateScreenTarget` 2 écrans, texture 512×256, transfert GX `GX_BUFFER_DIM(512,256)` dans la frame, TEV ABGR 3 étages TMC, `svcStoreProcessDataCache` avant DMA), `build.sh` `-lcitro2d -lcitro3d`, écran bas = **miroir** (choix utilisateur). **Piège payé** : `sFrame` en `.bss` codebin → `Unknown virtual address` à chaque transfert GX → 2 écrans noirs ; fix = `linearMemAlign` (GX ne traduit que le heap linéaire). Mesures : blit **23 500 → 7 866-12 858 µs**, render 4 106-4 137 (P2 intact), cadence 30 FPS (vs 20-31 avant). Validé Azahar : 2 écrans, texte droit, couleurs justes, 0 erreur GX (shots `phase_c_01→03`) |
| 22:3x | **P4 ✅ cause racine corrigée** : 4 `_Static_assert` ajoutés (`gba_ram.c`) → **`OamDataSimple` = 6 o chez GCC 15 vs 8 o agbcc** → `SpriteGroup` 0x8A vs **0xB8** → tables asm `spriteGroupAddrs` (pas 0xB8) au milieu des groupes voisins = « mix bille/pictogramme ». Fix = 10e patch `include/types.h` `__attribute__((aligned(4)))` ; build 77/77. **Validé utilisateur : « plus rien de glitché, tout ce qui manquait est apparu » → 95 % de rendu**. Résidu noté : bille **derrière le cadre pendant le ball save** (priorité de calques) |
| 23:0x | **A4 analysé, code non commencé** (contexte de session épuisé) : cartographie complète (5 sites caméra, culling seuils, VCountIntr HUD, budget OAM 364>128, formule OAM uniforme `y = yOffset + baseY`) → **brief d'implémentation complet = `docs/HANDOFF.md` §6** ; prochaine session = A4 dans l'ordre 1→6 du brief |

### Session 2026-11-08 (3) — probe GDB : l'écran était le FIELD SELECT
- Sonde `platform/tools/gdb/probe_state.gdb` (adresses ELF nm, format
  court, finit par `detach`) : mainState=0 (INTRO — le jeu venait de
  booter), grp53 (Chikorita) = baseY 252 ✓ patch appliqué, oam[60].y=8
  (≈252 mod 256 ✓ Nearest en place).
- **Germignon plus coupé mais mal positionné** (user) + bug visible du
  field select → captures système prises sur les fenêtres du navigateur
  (Twitch) : la fenêtre Azahar n'était pas au premier plan au moment
  du shot. Demander à l'utilisateur d'amener Azahar AVANT chaque shot.
- Découverte en relisant le patch de culling Ruby : le motif s'arrêtait
  à `> 216` → la branche flippers/lanceur (SG_MAIN_BOARD_*_FLIPPER,
  SPOINK_LAUNCHER, KICKBACK) n'était plus activée par le patch →
  ajoutée au new (build 98/0). Si les flippers ont disparu, c'était ça.

### Session 2026-11-08 (4) — RACINE décalage couloirs/grotte : le '+1' de la clé-ombre
- Screenshot obtenu (s3_left.png, Azahar devant) : Germignon entier mais
  mal positionné, grotte décalée, cibles/flèches HATCH/CATCH/SAVER
  décalées d'UNE rangée de tuiles (8 px) vs le terrain.
- Sonde OAM (probe_sprites.gdb, gOamBuffer @0x8d5664, nm) : grotte
  grp52 baseY=144, oam y=112/144 x=48/80 = **coordonnées correctes** ;
  Chikorita grp53 baseY=252 oam y=28 (284 mod 256 ✓). Les SPRITES sont
  bons → le décalage vient du **BG (couche dynamique ombre)**.
- Décodage `gScrollTileUpdateTable` (rom_2.s:8487, 35 entrées
  `(bufRow, slotDown, bufRowUp, slotUp)`) : **slot(y) = (y+10) % 22**
  (T[21] charge la rangée 21 au slot 9 ; T[34] la rangée 34 au slot 0).
  La macro ombre `BG_ADDR_FOR_BOARD_WRAP(y,x) = 0x06020000+(y+1)*1024+x*32`
  avait un **+1 erroné** (note « d = y+1 ») : le y passé par les tables
  asm est DÉJÀ la rangée board → toute la couche dynamique (flèches
  HATCH/BUMPER, lumières catch, trap, SAVER, power-up) était rendue
  8 px décalée. **Fix : +1 supprimé** (preuve in-ELF : les 6 clés
  littérales BallPowerUp = y*1024 sans +1, 12*1024+14*32=0x31C0).
- Invariant `ZoneMapsPristine` (`(d+10)%22`) déjà cohérent avec la
  table → le BG3 statique était aligné, seul l'ombre décalait.
- Build 98/0, ELF 8,2 M. **À valider utilisateur** : cibles/flèches/
  grotte alignées sur le terrain.

### Session 2026-11-08 (5) — Régression s4 + rollback du retrait du +1
- s4 (macro sans +1) : board démonté (tuiles terrain remplacées par du
  contenu catch, SAVER doublé, Germignon déplacé) = la combinaison
  macro-nouvelle + pool ancien (clés ambiguës entre les 2 conventions)
  → **rollback : `d = y+1` reposé** (convention éprouvée s3, décalage
  8 px cohérent et reproductible).
- Analyse d'échelle screenshot (échelle bande ~2.05) : SAVER à Y monde
  ~360 = rows 44/45 ✓ SA PLACE avec le +1. hatch arrow (25..28) avec
  +1 = rows map 26..29 = Y 208..240, couloir au-dessus du trou B
  (214..226) ✓ plausible. **Le +1 est la bonne convention.**
- Le décalage d'UNE rangée vu en s3 n'est donc PAS un bug de la macro
  ombre — reste 2 suspects : (a) les ancres 25..28 des tables asm
  codent la rangée MAP-1 d'une convention différente (asset vs écran),
  (b) le vrai bug = la grotte catch (catch tile reveal, contenu BG3
  écrit PAR le jeu dans l'anneau via DmaCopy vers BG_VRAM_ADDR_*,
  pas via la macro) — à investiguer côté catch_tile_logic (DmaCopy16
  vers OBJ_VRAM_ADDR_FX_BASE = SPRITES, pas BG).
- État build : 98/0, retour s3 fonctionnel. Germignon entier (Nearest ✓)
  mais position à re-valider sur l'écran haut/bas.

### Session 2026-11-08 (6) — diagnostic par sous-agents (le code décomp fait foi)
- **2 sous-agents d'exploration lancés** (leçon retenue : utiliser les agents,
  pas des boucles de capture) — verdicts :
  1. **Couche dynamique (ombre)** : décodage tilemap ruby (base rangée map
     r = (r−12) mod 22) + scroll table + restore : la macro
     `BG_ADDR_FOR_BOARD_WRAP(y,x)` (WRAP_ROW=+11) affiche le contenu à la
     rangée map **y+1** ; notre port `d=y+1` est **FIDÈLE au décomp**.
     (L'agent a d'abord cru y+1=fix, la re-croisée numérique confirme le
     rollback : le +1 était bon.) Le ring général (scroll/restore) est en
     +10 mais UpdateScrollingBackgroundTiles est no-op chez nous — non concerné.
  2. **Catch/grotte** : le visuel des trous = tuiles board des buffers
     (streamées par l'anneau), les FX reveal = **OBJ sprites**
     (OBJ_VRAM_ADDR_FX_BASE, baseY=296−camera) — jamais l'ombre. La
     grotte décalée/dupliquée ≠ couche ombre non plus.
- **Conséquence** : le décalage 8px s3 n'est NI la macro NI le ring.
  Suspects restants (ordre) : ancres sprites des scènes (portrait/catch
  display), le tilemap saphir (« 1 ligne plus tôt », defines.h:89),
  la composition renderer (fetch rangées / flips).
- Harnais B3 : `--split` implémenté (dumps bandes + diff bande 0 vs
  oracle) ; nécessite fallback PPU forcé (natif ne rasterise pas CPU) ;
  replay field select corrigé en cours (START+3×A, séquence utilisateur).

### Session 2026-11-08 — CLÔTURE (verdict utilisateur : échec)
- **Régression corrigée avant fermeture** : mes 3 patchs « portraits à
  gate de scène » (process0) réactivaient les groupes portrait dont les
  TUILES ne sont chargées que pendant les vraies scènes → débris au
  centre de l'écran bas (« grotte saturée »). **Entrées retirées** →
  build 121/0 = état pré-portraits (culling régénéré intact, prouvé
  par le haut d'écran complet). Le diagnostic reste bon : les cadres du
  centre = portraits `active` entre scènes (GBA les masquait par caméra)
  → à résoudre au prochain round par le chargement des tuiles
  (LoadPortraitGraphics) ou un park scene-aware, pas par l'activation.
- **Regressions évitées/revertées cette session** : retrait du +1 ombre
  (rollback), fetch-rangées (rollback), portraits (rollback),
  `if (TRUE)` régénéré après écrasement de liste du script.
- **Ce qui reste dans le build (validé par l'utilisateur ou neutre)** :
  parks-monde (35 patchs, règle portrewrite jvppbport), Nearest X/Y
  (jvppbport staticview), DrainFall + marge 24px, timer HUD (extracteur
  jvppbport), wobble tilt, exclusivité bumpers/Whiscash, Chikorita ancre.
- **Ouvert pour le prochain round** : bug field select (jamais capturé —
  un « go » + 1 screen), décalage 8px couloirs (racine non trouvée par
  les 2 sous-agents — ni macro ombre ni ring), cadres portraits
  (tiles), N1 magasin, B3 --split (construit ; comparaison présentation
  à repenser pour le design 2 écrans — remarque utilisateur).

### Session 2026-11-08 (7) — intégration rendu jvppbport (P0→P3)

**Objectif** : atteindre `Refs/img/` (vue table statique complète).
**Décisions utilisateur** (2026-11-08) : **échelle uniforme ~1.03×**
(aspect Refs/img, pas d'étirage 400/320) + **modèle popup jvppbport**
(spot centré ou aligné caméra, straddle assumé). Référence CC0 =
`JVPPBPort/src/ppu.c` (HUD), `staticview.c` (popup, OAM 16 bits).

**Faits acquis de l'analyse (base de P0)** : la board BG fait **256 de
large** (32 cols, art 0..255, centre 128 — le GBA affiche une fenêtre
240 qui **panne** avec `cameraBaseX ∈ [0,16]` suivant la bille,
process2:148-156) ; le canvas jvppbport = la map entière à scroll 0,
sprites table = position **monde** (`worldX − cameraXOffset` écrit par
le jeu), HUD/popup = écran GBA **+8** (POPUP_SPOT_X, centré dans 256).
`gMain.bgOffsets[1..3]` = `cameraBaseX + tiltX + shakeX` par frame
(process2:160-175) ; `cameraXOffset` NON patché (tilt X + shake vivent
dans les écritures sprite).

- [x] **P0 — présentation : canvas 256 + échelle uniforme — FAIT**
  (build 126/0 · capture validée : contenu 536 phys = 264,8 log aligné
  sur les 2 écrans, couture invisible, aspect = Refs/img) ;
  - [x] `gpu_render` : paramètre `width` (drawBg/DrawScene), translation
    écran (ox,oy) via transform statique, **delta sprite X =
    cameraBaseX** (compense la fenêtre pan GBA → sprites = monde,
    alignés sur l'art à scroll 0), **clip canvas [0,256)** des tuiles
    sprite (règle RenderSprites jvppbport — Chikorita à x≈−13 dans la
    marge avant fix) ;
  - [x] `presenter` : HOFS BG1-3 des bandes = `tiltX+shakeX` seul
    (cameraBaseX retiré du BG, reporté sur les sprites), bandes
    centrées `k = 240/232` (haut 264.8×240 marge 67.6 ; bas top-aligné
    264.8×223.5, marge basse 16.5 = drain) ; non-split haut FIT 1.5×
    centré, miroir bas inchangé ; fallback PPU même projection
    (art 240 source, centré = position écran identique au natif).
- [x] **P1 — extracteur HUD — FAIT** (timer « 1:47 » visible en haut
  droit de l'écran haut) : `GpuRender_DrawHudBoard` remplace
  `DrawHudTimer` — score map BG0 rows 62-63 →
  `(8 + col·8 + décalage, hudY + 144)` avec `hudY =
  cameraScrollMaxY − 80 = 276` (→ rangées 420..435 ; mesuré sur
  Refs/img : glyphes score ≈ 425..432), décalages +8 (cols 17-28) /
  +4 (bolt col 29) ; timer rows 11-12 cols 25-28 → `(216, 8)` si
  `eventTimerType` actif ; **BG0 coupé des 2 bandes** (l'échantillonnage
  « VOFS figé » + score à faux partent).
- [x] **FIX couches/plans (bille au-dessus des couloirs) — RACINE
  TROUVÉE, CORRIGÉE** : `presenter_3ds.c` forçait
  `io[0x0C>>1] = priorité 3` en croyant toucher **BG3CNT** — **0x0C =
  BG2CNT** ! BG2 = la couche des **rampes/couloirs** (charblock 1 =
  `BG_VRAM_ADDR_RUBY_RAMP_TILES`, `TILE_INDEX(1,0,0)` = 0x4000, prio 2
  native) : la bille « sous-rampes » (prio 3 dynamique,
  `all_board_process7.c:77-85`) faisait tie → OBJ gagnait → bille au-
  dessus. BG3 est **déjà** en prio 3 natif (`SetupDisplayRegistersForField`
  l.216) → force inutile et au mauvais registre : **supprimée des 2
  blocs** (natif + fallback PPU = à nouveau fidèle aux registres GBA,
  c'est l'oracle pixel). Réponse à « ce que jvppbport fait » : RIEN de
  spécial — priorités brutes, `Composite` = OBJ > BG0 > BG1 > BG2 > BG3
  à égalité (ppu.c:339-368) — notre boucle painter (BG puis OBJ dans
  chaque pas de priorité) est déjà équivalente.
- [x] **FIX panneaux persistants (portraits/BANNER/SHOP) — parks
  écran→monde** : `ClampPortraitSpritesToOffscreen` (pause/idle/
  transitions) + états BANNER/SHOP utilisaient des parks constants
  **`180`** = coordonnées ÉCRAN GBA (hors 160 = caché GBA) → **visibles
  en monde** (au centre du tableau) → 5 patchs → **600** (règle
  parks-monde r.3, sens = masquer = fidèle GBA, zéro-risque) ;
  `rouletteBasePos.y` suit (satellites +36/+52 parkés aussi). Les
  ancres de scène (267/300/333 − `cameraYOffset` ≈ monde 267-333) sont
  **correctes** (position monde du trou central) — le contenu visible
  du BANNER (texte/picture « X WAS CAUGHT ») est du contenu **écran =
  P2 popup**.
- [~] **Repro résidu panneaux** : si des débris persistent après le fix
  parks (état entre scènes ≠ BANNER/SHOP) : 1 coup GDB au moment du
  bug — `portraitDisplayState` + `fieldSpriteGroups[…].active/baseY`
  (PORTRAIT0/1/TRIM/MAIN_BOARD_PORTRAIT) — **avec l'utilisateur** (il
  est devant le PC ; ne jamais voler le focus — captures = Ctrl+P
  interne Azahar → `~/.local/share/azahar-emu/screenshots/`,fenêtre
  principale WID « Azahar 2126.2 »).
- [ ] **P2 — couche popup (PortPopupWindow)** : BG0 non-HUD + groupes
  SCREEN dessinés au spot monde (8,144) ou camera-framed (capteur =
  `gMain.bgOffsets[3]` ou `cameraBaseY + cameraScrollOffset +
  cameraYAdjust`), slide 8 px/frame, dessin **par bande** (straddle =
  même mécanique) ; couvre N1, bannières écran haut, popups capture/
  BALL SAVE, panneau pause (`PortPauseSpot`), field select — ET le
  replacer des panneaux d'événement (Refs/img les montre à la popup,
  pas au centre du tableau).
- [ ] **P3 — OAM 16 bits** : rewrite `PortOamSetX/Y` adapté de
  `portrewrite.py` (CC0) + tag « expression caméra » → classification
  TABLE/SCREEN/HIDDEN ; retirer la reconstruction `NearestMod`
  (racine item 1 field select : `baseY=200 → &~0xFF = 0`), wrap Y
  SCREEN seul. Validation : repro field select (« go » + 1 screen) +
  bords terrain (item 2, précision utilisateur à demander).
- [ ] **Validation globale** : captures vs Refs/img (titre, table,
  timer, catch « DODUO WAS CAUGHT », « BALL SAVE »), rejeu field
  select, budget quads C2D en scène chargée (P6), A/B `gPortNativeGpu`.

**Retour utilisateur (2026-11-08, après fix plans)** : bille/couloirs
**corrigée** — « board pleinement jouable, très bonne stabilisation ».
**HUD score re cassé par P1** (corrigé le jour même, à valider) : le Y
du score était en coords **canvas absolues** (420) transformé comme Y
**local bande** (bande basse origine 232) → 434 px = sous l'écran →
invisible ; fix `− worldY0` dans les 2 branches
(`GpuRender_DrawHudBoard`) — le marchait par chance
(worldY0=0).

**Bugs restants déclarés par l'utilisateur (ordre de traitement
proposé)** :
1. [ ] **Bumpers invisibles** = item 6 ARCHITECTURE §5.5 **confirmé
   toujours ouvert** : zones de bump actives alors que les Pokémon
   bumpers ne sont plus « dans la zone étang » — diagnostic logique
   (`ruby/sapphire_collision.c` + `main_board_bumpers.c` : qui
   active/désactive la zone, quel gate maison) — pas un fix d'affichage.
2. [ ] **Grotte (hatch cave)** : affichage toujours faux — héritier du
   décalage 8 px (suspects : ancres asm tables / tilemap saphir
   `defines.h:89` / composition renderer).
3. [ ] **Cadre « BALL SAVE » → écran BAS** (décision utilisateur) :
   c'est P2 — le panneau est écran-fixe (`SG_BALL_SAVE_BANNER`,
   baseX=88, baseY=20+slide) et pendant `MODE_CHANGE_BALL_SAVER` la
   popup est **camera-framed** → caméra en bas de table → spot popup =
   bande basse ✓ le modèle jvppbport donne exactement la demande.
4. [ ] **Aspiration torrent manquante** : l'effet d'aspiration du trou
   central (pokeball) qui aspire la bille n'apparaît pas — contenu
   dynamique BG de la fenêtre centrale (écritures jeu dans l'anneau /
   `BG_ADDR_FOR_BOARD_WRAP` → store ombre → merge Fill) — vérifier le
   chemin de ces écritures (famille grotte/B3, écritures directes
   0x8000..0xD800 jamais routées = « purge VRAM qui reste » de
   l'utilisateur).

**Notes** : `view_policy` (common/view) existe mais son FIT = remplissage
d'écran (≠ choix uniforme) → non branché ici, à réconcilier en Axe 4 ;
`BOARD_WIDTH 240` = monde (jouabilité), le 256 est la **canvas
d'affichage** (constante presenter). `test_view_policy` inchangé.
**Reste ouvert (hors P2/P3)** : décalage 8 px couloirs/grotte (racine
non trouvée — distinct du fix plans ci-dessus), coutures blanches à la
jonction, N1 (repro requise), item 6 bumpers (logique), validation
saphir.
