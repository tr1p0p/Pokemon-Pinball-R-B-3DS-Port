# HANDOFF — Pokémon Pinball RS → 3DS · Session 2026-11-09 — **base EU = défaut du port, alpha → beta**

## Clôture 1.2 — 2026-12-07 — **optimisation FPS**

**Statut : v1.2 publiée.** L'user a validé **59 i/s de base sur sa N3DS, sans
interpolation** (avant ~18 i/s en mode normal). Leviers FPS (détail + mesure :
`docs/TODO.md`, section « Session 2026-12-07 — optimisation FPS / rendu ») :
**L1** cook BG actif sur le board · **L2a** speedup New 3DS (`osSetSpeedupEnable`,
gardé par `APT_CheckNew3DS`, ×2-3 CPU, `svcGetSystemTick` reste 268 MHz → pacer sûr) ·
**L2b** flush noyau direct-SVC (`--wrap=GSPGPU_FlushDataCache` →
`svcFlushProcessDataCache`, nouveau `cache_flush_3ds.c`) · **L2c** tas linéaire
16 Mio (`__ctru_linear_heap_size` + `__system_allocateHeaps` version Emerald ;
mesuré 7,4 Mio utilisés / 16) · **L3** décode 4bpp par paires dans `getTileSlot`.
**L4/L5 écartés** (Emerald a retiré `GpuStartEarly` ; citro3d mono-thread).
Aussi : icône .cia sur **fond blanc** (composite `icon-48.png`). **Piège makerom
payé** : le binaire v0.19.0 zeroit la version *mineure* du titre CIA (collision
macro/enum `VER_MINOR`) → fix = renommer les macros + rebuilder ; titre bumpé
**v1.2.0 (0x420)** (détail du piège dans `docs/TODO.md`). Builds :
`PLAYER=1 build.sh compile→link→3dsx` puis `cia` et `3ds` (`all` ne fait que le
.3dsx). Publiée sur forgejo (tag `v1.2`).

## Clôture 1.0 — 2026-12-01

**Statut : v1.0.1, publiée le 2026-12-01.** Version stable, sortie HOME corrigée.
Livrés : le mode d'exécution **PLAYER** (ROM GBA du joueur découverte sur la SD
par taille + code du jeu + SHA-1, cache `gamedata.bin` + barre de chargement),
la **persistance SRAM** vers `sdmc:/3ds/pinball.sav`, la présentation **60 i/s**,
la parité **Ruby/Sapphire** complète, et le polish final de présentation : titre
et options pixel-perfect plein écran, options en boîtes style jvppbport,
correction des palettes partagées Spoink/caverne, et bannière **BALL SAVE** qui
suit la balle dans les griffes de Latios. Builds verts ; dépôt nettoyé des notes
de kickoff terminées ; arbre propre, prêt pour la publication.

Travaux à venir : `docs/doc_eng/ROADMAP-1x.md` (FR `docs/ROADMAP-1x.md`).
**Tout ce qui suit est de l'historique** — les lanes bêta D→R7 sont terminées.
Les notes `SESSION-*-KICKOFF`/`-PLAN` et les anciennes notes `arch/09`/`arch/10`
citées dans cet historique ont été supprimées lors du nettoyage 1.0.

> **ÉTAT ACTUEL — v0.9.0 publiée le 2026-12-01 (`4bc2e6b`) :** mode d'exécution **PLAYER** — la ROM GBA du joueur est découverte sur la SD par taille + code du jeu + SHA-1 (`sdmc:/3ds/pinball/`, `sdmc:/3ds/`, `sdmc:/`), chargée dans les stubs du ELF avec cache `sdmc:/3ds/pinball/gamedata.bin` + barre de progression ; plus de rangée EXIT sur le titre ; CIA UID `0xFF000` ; **R4 (parité Sapphire) et R6 (60 i/s) livrées**. Ce qui suit est l'historique des sessions.
>
> **PROCHAINES SESSIONS (roadmap `arch/11`, ordre D ✅ → R1 → R4 → R2 → R3
> → R5 → R6 → R7) :** les prompts de démarrage prêts à coller sont dans
> **`docs/SESSION-Rn-KICKOFF.md`** (R1, R4, R2, R3, R5, R6, R7).
> **Lane D LIVRÉE** : `DEBUG=1 ./platform/tools/build.sh all` = build debug
> (warp vers les 8 boards + 7 modes via `sdmc:/3ds/pinball_debug.cfg`, skip
> boot screens, **menu Training in-game SELECT+↓+R** (boards → modes, modèle
> `pc/ui.c` BuildTraining/BuildTrainingModes), combo SELECT+↑+R = menu debug
> natif du jeu, trace `sdmc:/3ds/pinball_debug.log`, garde `gPortSramGuard`)
> — cf. `docs/SESSION-D-KICKOFF.md`.
>
> **R1 ✅ livrée** (cuisson BG par bande, `bg_cook_3ds.c/h`). **R4 ✅ livrée**
> (parité Sapphire, validée à l'œil le 2026-11-23). **R2 partie 1 ✅ 2026-11-12**
> (vues présentation `gPortView`, cfg `pinball.cfg`, panneau intégré à
> l'écran Options + nav validée) — **scope R2 corrigé par l'utilisateur** et
> état complet = **`docs/SESSION-R2-PLAN.md`** (lire avant le kickoff R2) ;
> suite : modes rendu type TMC + menus tous en canvas 2 écrans + bug texte
> panneau.

> Lis aussi `docs/ARCHITECTURE.md` (carte des docs), `docs/arch/` (briques :
> état/dette `arch/08`, **Partie B `arch/05-07`**, **plan de reprise
> `arch/10`**), `docs/TODO.md` (suivi). PRATIQUES = règles du projet.
>
> **COMMENCE ICI — session 2026-11-09 (la plus récente)** puis les
> sections B2b (2026-11-01/02) en dessous. Commits : `da28bbe` S2+S3
> (base EU = défaut du port, alpha→beta, .cia livrée). **Merge 2026-11-09 :
> `master` == `eu-integration` (fast-forward, `da28bbe`) — la BASE de
> travail est `eu-integration`, synchronisée sur master ; les merges
> futurs vers master sont des ff ou merges simples** (fin de la règle
> « aucun reverse merge » de campagne). Builds : EU **135/26/0 → 78/78 →
> 3dsx 9,7M + cia 4,5M**, US **161/0** (non-régression), MOD= **175/0**
> (BASE=us). Arbre propre ; `Refs/` jamais committé. Verdict runtime
> utilisateur : **succès total** (dex 5 langues, portraits/sprites) ;
> restent des bugs d'affichage (dette `08`) — beta sur le temps long.

## 0. SESSION 2026-11-08/09 — ce qu'il faut savoir en revenant

1. **Vague 2 livrée + validée écran** : `catch_mode_banner` ×5 (ordre des
   banques **décodé par rendu PNG des tiles** depuis l'US OAM
   `gMainModeStartBannerSpriteSet` : k0 EN≡US, k1 FR « MODE CAPTURE », k2 DE,
   k3 IT, k4 ES — identité LANGS ; pal EU 0x7A440C bit-exact US, pas de
   pal/langue). Intégration : buffer `gLangCatchModeBanner[0x4420]` +
   **macro LOCALE** devant `gModeBannerTilemaps` dans `data/rom_2.s` (LE
   piège : inclure `lang_data_redirect.h` entier là renommerait aussi les
   définitions `gCaughtTextChars`/`gBonusSummaryTextTemplates` présentes
   dans rom_2.s → repli anglais undefined ref). Guard extracteur : banque0
   ≡ US. Vérifié écran « MODE CAPTURE » FR ✓.
2. **Étape 2 : RACINE UNIQUE = stride `struct PokemonSpecies` 22 (GCC15)
   vs 24 (agbcc/tables)** → tous les `gSpeciesInfo[i]` lus 2×i octets trop
   tôt. Tous les symptômes d'un coup : `eggIndex`=169 → tables OOB →
   pointeur mort → slot13 zéroée = **cadre noir au hatch** ; `catchIndex`
   OOB → `0x8007F54` unmapped = **SIGSEGV dans `LoadCatchSpriteGraphics`
   (restore)** ; nom lu à cheval sur une autre fiche (cs=145 → nom lu fiche
   133 « VACILYS ») vs portrait indexé `cs` direct = **mixup
   portrait/nom/sprite**. Fix = `__attribute__((aligned(4)))` (insert
   `include/types.h`, calque OamDataSimple déjà présent) — stride 24
   vérifié in-ELF (`24×cs`, +17/+18). **Validé écran : succès.**
3. **Les portraits « ? » = VANILLA** (attendu) : seul chemin = evo-preview
   avec `pokedexFlags == SPECIES_DEX_UNSEEN` → art `SPECIES_NONE`(205).
   Avant le fix, `evolutionTarget` garbage forçait des portraits d'espèces
   quelconques.
4. **Méthode gdb qui a tout donné** (à réutiliser) : `target remote :34567`
   (stub Azahar), **breakpoints fonctionnels** (`break <sym> -ex continue`
   en `-batch` : les erreurs de commandes ne tuent pas le batch), dumps
   mémoire → décodage offline (PNG tiles + parse OAM/ELF) → résolution
   **arithmétique** des tableaux OOB (indice = (valeur-entrée)/stride) =
   ce qui a prouvé eggIndex=169 avant même le crash. Pieges session :
   `pkill -f '[a]rm-none…'` dans la MÊME commande que le lancement gdb =
   auto-SIGTERM (séparer !) ; `silent` = inconnu de ce gdb ; `readelf -S`
   en awk = colonnes foireuses → parser en python.
   - Repères ELF **(regenerer avec `nm` — valables pour ce binaire)** :
     `gCurrentPinballGame` ptr `0x81e4e4` (→ `gPinballGameState`,
     `currentSpecies` @+0x598, `portraitRenderMode` @+0x747,
     `portraitDisplayState` @+0x6C4, `catchTilePalette` @+0x6D3,
     `portraitGfxIndex` @+0x749), `gMain`+`0x2F8` = `spriteGroups` (stride
     0xB8 : active u16, baseX/Y s16, oam[22]×8), `gOamBuffer` `0x8e4f24`
     (128×8 o), OBJ VRAM = `gVram+0x10000` (tuile N = +N×32),
     `gObjPltt` `0x889b24` (slot13 = palette mon/location partagée
     PAR DESIGN), `gLangSpeciesInfo` `0x91fb08` (205×24).
5. **S2 — décomp EU intégré (2026-11-09)** : `Refs/pokepinballrsEU` vérifié
   **byte-exact** chez nous (`make compare` → `pokepinballrs_eu.gba` =
   `b8b7881e…` = `rom.EU` ; 848 fct C, textes/tables des 5 langues en source,
   symboles `_En/_Fr/…`, charmap `.dexLang`) et épinglé
   `platform/common/port/upstream_eu.lock` (commit `29ae6f4c…`) —
   `rom_identity.py` gère maintenant **2 verrous** (oracle déclaré par
   verrou, USA/EU ; mismatch = erreur dure, test négatif OK) → le hook
   `build.sh` vérifie les deux décomps. Décision : **build 1.0 = décomp US
   (inchangé), EU = source de vérité données/langues — pas de RE quand la
   source existe** (ordre des banques, e-reader, `gSpeciesInfo`, structs
   save se lisent). Docs : `arch/07` §0 (M2 remplacée, gbarecomp → forks
   fermés), `arch/05` §1/§2.3/§5/§6, `arch/06` §1/§4, `arch/10` (note S2),
   `TODO` (bloc 2026-11-09). ⚠️ **Non commité** : 5 docs + `build.sh` +
   `rom_identity.py` + `upstream.lock` + `upstream_eu.lock` (nouveau) ;
   arbre EU propre, agbcc copié depuis le décomp US (ignoré par son
   `.gitignore`).
6. **S3 — build sur BASE=eu (2026-11-09) : l'EU est le DÉFAUT** :
   `build.sh BASE=eu|us` (eu défaut ; les variants MOD tournent sur les deux
   bases depuis R5 — cf. `platform/tools/README_mod.md`) ;
   overlay/objets par base + `-DPORT_BASE_EU`. Pile `patches.json`
   dual-tree (`--base`) : **26 sauts** (redirections lang_data + was-caught
   11 c = natifs EU) + **8 variants générés** (FrameHook + 7 parks monde,
   simulateur ordre d'application, contrôles rejeu US + comptages) → EU
   **135/26/0**, US **161/0**. Layout EU **+4** (SaveData + `language`) :
   assert `gba_ram.c` + `spritegroup_aliases_eu.ld` (vérité = sym_ewram EU,
   table main.h EU périmée). `.sav` EU acceptée sans code (offsets compilés
   par base) ; `lang_data` stubbé en EU, packs romfs exclus du 3dsx.
   **Builds verts : EU 78/78 → ELF 11M → 3dsx 9,7M ; US 77/77 → 8,9M.**
   ⚠️ Non commité : `build.sh`, `apply_port_patches.py`, `patches.json`
   (34 marquages), `gba_ram.c`, `lang_data.c`, `main_3ds.c`,
   `gen_spritegroup_aliases.py` + `spritegroup_aliases_eu.ld` (nouveau) +
   docs (05/07/TODO/HANDOFF/ARCHITECTURE).
   **Verdict runtime (utilisateur) : SUCCÈS TOTAL** — dex 5 langues,
   portraits/sprites corrects, bugs de traduction disparus à la racine
   → **alpha → beta** (restent des bugs d'affichage, dette `08`).
   **Livré aussi** : cible `build.sh cia` (makerom + `pinball_cia.rsf`,
   4,5 Mo — installable FBI sur N3DS, `.sav` EU en `/3ds/pinball.sav`).
7. **Lane D — build debug / warp training (2026-11-09) : LIVRÉE** :
   `DEBUG=1 ./platform/tools/build.sh all` → `-DPORT_DEBUG` + pile
   `patches_debug.json` (1 édition `src/main.c` dual-tree, ancre après
   `InitGame()` — **jamais `PLATFORM_PC`**) ; `platform/common/port/
   trainer.c` (inert sans la macro) lit `sdmc:/3ds/pinball_debug.cfg`
   (`field=` 0-7 ou nom, `mode=` 7 modes, `lang=` EU, `seed=`) et warp
   direct en `STATE_GAME_MAIN` (modèle `ApplyRunHeader` de
   `Refs/pokepinballrsEU/pc/hooks.c`) ; le mode part quand le board est
   prêt (`subState==1` + `MAIN_BOARD_STATE_DEFAULT`, champs 0-1) ;
   **menu Training in-game** : combo **SELECT+↓+R** → liste des 8 boards →
   8 entrées de mode (modèle `pc/ui.c` BuildTraining/BuildTrainingModes),
   dessin du tilemap BG0 en début de `Port_FrameHook` (avant présentation,
   snapshot/restore des lignes), touches avalées pendant l'ouverture,
   lancement auto du board en mode ; combo **SELECT+↑+R** = menu debug
   **natif** (`MODE_CHANGE_DEBUG`) ; les combos lisent le KEYINPUT réel
   post-`PumpServices` (pas `gMain.heldKeys` — edge fantôme frame 1) ;
   trace `sdmc:/3ds/pinball_debug.log` ; garde **`gPortSramGuard`**
   (`gba_ram.c`) = rien de sauvegardé en training, **R7 devra la
   tester avant d'écrire le `.sav`**. `.cfg` absent = boot normal
   identique. Fix racine associé : KEYINPUT (`gIoMem+0x130`) initialisé à
   `0x03FF` — avant, la frame 1 voyait « toutes touches pressées » (combo
   armé au boot). Builds verts DEBUG : EU 78/78, US 77/77 ; build standard
   inchangé (135 éd., aucun symbole debug dans l'ELF).
8. **Prochaine couche — roadmap beta (`arch/11`)** :
   a. **R1 cuisson BG par bande** (2-3 s) — tue le « grillage » + débloque
      la 60fps ; invalidation par écriture VRAM (garde Q6 Spheal/Kyogre),
      registres par ligne pour les coupes ;
   b. **R4 parité Sapphire** (1-2 s) → jalon **0.6** ;
   c. R2 options/filtres/touches 3DS + gyro (tilt console), R3 écrans UI
      (pokédex à la JVPPBPort, bonus, field select) → jalon **0.7** ;
   d. R5 mods/IPS (05 §7) → 0.8 ; R6 60fps/interpolation → 0.9 **(R4 ✅ 2026-11-23, R6 ✅ livrée — v0.9.0)** ;
   e. R7 persistance SRAM + engine ABI + parité F5 → **1.0**.
   (Détail, sources et tailles : `docs/arch/11-roadmap-beta.md`.)


## 1. RÉSULTAT DE LA SESSION

**Intégration des packs de langues (B2b) livrée + écran de choix de langue +
chargeur `.sav` — et un audit qui prouve que les packs couvrent MOINS que la
traduction réelle de la ROM EU.**

1. **B2b `lang_data`** : `platform/common/port/lang_data.{c,h}` — 19 buffers
   (dex, noms d'espèces, feuille de glyphes, titlescreen, high score, field
   select, end-of-ball, catch pal, zigzagoon) + chargeur de pack
   (`romfs:/<lang>/…`, vérif `len == size`, pack atomique) + **repli US
   embarqué** (les `.incbin` du décomp, over-reads historiques reproduits :
   `gTitlescreenBg_Gfx` lit 0xA000 pour 0x8000, `gHighScoreText_Gfx` 0x7200
   pour 0x4800…). Redirection par macros (`lang_data_redirect.h`, 17
   inserts `patches.json`) — les expressions des consommateurs ne changent
   pas. `EN` = **aucun pack** (la décompilation US prime, bit-exact).
2. **Écran de langue** (`platform/3ds/source/lang_select.c`, citro2d,
   affiché à chaque boot avant l'intro) : curseur initial = langue système
   (`CFGU_GetSystemLanguage`), A valide → `Port_LangDataLoad()`. D-Pad +
   **circle pad** (ajouté aussi dans `buildKeyInput` pour le jeu).
3. **Packs** : `build/lang_packs/` = **30 fichiers/pack** (29 + la table
   `data/species/gSpeciesInfo.bin`). Corrections d'extraction : les sprites
   titlescreen sont en ordre réel **[de,en,fr,it,es]** (`lang_order` dans
   `eu_regions.toml`, mesuré écran) + `realign_menu_words()` (recalage +2
   tuiles sur la grille OAM US + suppression de la 5e entrée LANGUAGE).
   Garde-fous : `--verify` (CRC) au build, feuille de glyphes (filler
   `0x2820` identique, accents appendus).
4. **Chargeur `.sav`** (`loadUserSav()` dans `main_3ds.c`) : copie
   `sdmc:/3ds/pinball.sav` dans le SRAM émulé avant `AgbMain` ; le jeu
   valide signature + checksum par son propre chemin. Le hack de vérification
   (dex artificiel) a été **supprimé** à la demande — `.sav` réelle à la
   place (`saves/…34836.sav` = format US, installée sur la SD émulée).
5. **Audit EU (la découverte)** : la ROM EU fait **16,8 Mo vs 8,4 Mo** —
   +8,4 Mo de couches par langue que nos packs ne couvrent pas. Voir `arch/10`
   §1 : art traduit par banques de 5 copies (`catch_mode_banner` …),
   banques de chaînes (récap de fin de ball FR/IT/DE @`0x94C100`), tables.

## 2. DÉCISIONS & FAITS MARQUANTS

### 2.1 `both` ≠ « non traduit » (la leçon de la session)
L'index M1 (« trouvé bit-identique dans l'EU ») matche **la copie EN** des
banques par langue → verdict `both` → on a cru l'écran non traduit alors que
les copies FR/DE/IT/ES existent dans la ROM. Toute conclusion « l'EU garde
l'anglais » tirée d'un `both` est à **re-vérifier** (Étape 3 du plan).

### 2.2 `.sav` US ≠ `.sav` EU
`struct SaveData` : signature `POKEPINAGB` @`0x268` (US) vs `@0x26C` (EU,
struct décalé de 4 o). Une `.sav` EU injectée dans le code US = données
décalées (high scores, boutons, et l'état de partie si `saveDataValid=1` →
board corrompue). Le chargeur doit **valider le format** (Étape 1).

### 2.3 `SRAM+0x544` = l'état de partie, pas un drapeau
`SaveGameToSram`/`RestoreGameState(1)` écrivent/relisent
`gCurrentPinballGame` complet à `0x544` (champ `saveDataValid` en tête).
Un octet « valide » sur un état à zéro rend CONTINUE actif → board vide
restaurée (bug payé, corrigé). Le menu titre reste en variante « no save »
tant qu'aucune `.sav` valide n'est chargée.

### 2.4 Bugs ouverts
1. **Corruption post-partie** (écran high score, début = à l'affichage) :
   présente avec hack CAUGHT, hack SHARED, et `.sav` US. Contrôles manquants :
   partie en EN, partie sans `.sav` (Étape 1 du plan). Indices GDB : la
   bannière COMPLETION était active (chemin rare) ; atlas `sUsed` 7316/16384
   (pas de débordement) ; `gScrollXOffset = 0` (fond ruby attendu).
2. **Mélange d'espèces en hatch/catch** : sprite Pichu / nom Raichu /
   portrait Stalgimin pour une entité ; le nom s'affiche bien en français
   (le pack `gSpeciesInfo` fonctionne). Hypothèses dans `arch/10` Étape 2.

### 2.5 Ce qui est traduit et vérifié à l'écran
- Menu titre (les 5 langues, mots + titres localisés) ✓ ;
- Dex : noms/catégories/descriptions (fiche) ✓ + noms FR sur board ✓ ;
- Écran options = anglais **vérifié identique US↔EU** (`both` sans copies
  sœurs trouvées) — mais à re-vérifier par M4 (2.1).

## 3. INTERDITS (règles — consolidé)

- **`both` ≠ non traduit** : ne jamais conclure « l'EU garde l'anglais » sans
  avoir cherché les **copies sœurs** (banques par langue) de l'asset.
- **Ne jamais injecter une `.sav` sans valider** signature `POKEPINAGB`
  @`0x268` + checksum (format US) — un fichier EU = décalage de 4 o partout.
- **`SRAM+0x544` = état de partie complet** (`gCurrentPinballGame`) : ne
  jamais y poser un octet isolé.
- **Chaque banque de langues a son propre ordre** (titlescreen sprites =
  [de,en,fr,it,es]) → table d'ordre par banque dans `eu_regions.toml`,
  jamais supposée.
- **Toute boucle `i < NUM_SPECIES` qui touche `gMain_saveData`** → bornée à
  la taille réelle du champ (règle save, voir 2.2 du handoff précédent).
- Vanilla sans `MOD=` : le gate `rom_identity` + `apply_port_patches` doit
  rester vert (0 échec ; le compte d'edits monte avec les inserts
  `lang_data_redirect.h`).
- NE JAMAIS remettre de hack « dex complet » dans le code : les chemins
  rares (bannière COMPLETION) déclenchés artificiellement = faux positifs de
  debug (voir 2.4).
- GDB : lectures ciblées + `detach` immédiat ; Azahar : `run` avant `shot`.
- `Refs/` et ROMs/`.sav`/patchs jamais commités.

## 4. OUTILS & ÉTAT

- Langue : `extract_lang_packs.py` (30 fichiers/pack, `--verify` = CRC sans
  ROM) ; `eu_regions.toml` (régions + `lang_order` sprites +
  `[species_names]` — la première table de données extraite) ;
  `lang_data.c` (buffers + chargeur) ; `lang_select.c` (écran) ;
  `build.sh` (romfs dans le `.3dsx` via `3dsxtool --romfs`).
- `.sav` : `loadUserSav()` (`main_3ds.c`) → `sdmc:/3ds/pinball.sav` ;
  fichiers de test : `saves/pokemon-pinball-ruby-and-sapphire.34836.sav`
  (**US**, à charger — actuellement sur la SD émulée
  `~/.local/share/azahar-emu/sdmc/3ds/pinball.sav`) et `…34767.sav`
  (**EU**, NE PAS charger sans le correctif Étape 1).
- Build : `./platform/tools/build.sh all` (vanilla, 111+ edits/0 échec) ou
  `MOD=plus_v1_1_6 …` ; test : `./platform/tools/azahar_debug.sh run|shot`
  (captures dans `/tmp/opencode/azahar_shots/`) ; GDB :
  `arm-none-eabi-gdb -batch -ex "target remote :34567" …` (stub Azahar).
- Refs : `Refs/board-sprites-fr-ref/` = la cible visuelle (board + modes
  traduits). Provenance à confirmer (EU vs fan — certains textes absents en
  ASCII de la ROM EU).

## 5. ORDRE DE LA PROCHAINE SESSION (plan `arch/10`)

1. **Étape 1** — valider le format `.sav` dans `loadUserSav()` + **2 parties
   de contrôle** (EN avec `.sav` ; FR sans `.sav`) → isole la corruption.
2. **Étape 2** — diagnostiquer le mélange d'espèces (hatch/catch) : dumps de
   table + chemins `eggIndex`/`catchIndex`/`gCommonAndEggWeights`.
3. **Étape 3** — outil d'audit « banques par langue » (M4) → inventaire
   complet des couches traduites (art + chaînes + tables).
4. **Étape 4** — extraction + intégration par écran (modes de jeu + fin de
   ball d'abord).
5. **Étape 5** — docs (`07` leçon `both`, `README_lang_packs` matrice de
   couverture, `PIEGES.md` les 3 pièges de la session).

## 6. DETTE TRANSMISE

- Famille **e-reader** toujours différée (table EU 15p×25col vs code US
  14p×24 + pagination non extraite) — décision de la session 2026-11-01.
- Re-calage `realign_menu_words` : 2e bloc (lignes 13-22) et colonne droite
  non recadrés ; variantes `saved` non vérifiées écran.
- Persistance save réelle (P1) : `gPortSram` = RAM seule, la `.sav` est
  relue à chaque boot ; axe 8 (packaging FS) toujours ouvert.
- `gSpeciesInfo` ne couvre que les 205 espèces (les espèces bonus/œufs n'ont
  pas de noms dans cette table, comme en vanilla).
- Boards (B1-B3), perf 60 FPS, mods PLUS/DX : voir handoff 2026-10-30/31.

## 7. Passe de vérification au boot R5 — 2026-11-19 (PLUS sur US MOD)

- **title corrigé — 2 causes racines en présentation** (les données étaient
  byte-perfect depuis le début, prouvé par des dumps gdb en direct + rendus
  offline) : `lvRender` a reçu un flag `backdrop` pour la capture du fill
  (l'index 0 du BG doit se composer sur `pal[0]`, pas en alpha-0 → bandes
  plein écran), et le `fillUnder=1` de la logo piece est gated
  `PORT_MOD_PLUS` (cadre noir). Œil : title ✅.
- **Écran de langue au boot supprimé** (consigne utilisateur) : `main_3ds.c`
  appelle `Port_LangDataLoad(LANG_EN)` directement — US = EN-only, les lang
  packs romfs ne peuvent plus écraser les assets du mod. `LangSelect_Run`
  débranché, conservé.
- **Correctifs dex** : `PokedexEntry` US forcé `aligned(4)` +
  `_Static_assert` (`patches.json`, `eu: skip`) — GCC dimensionnait 0x23A
  contre 0x23C dans la ROM → dérive de 2 octets/entrée → les rangées US
  affichaient `000` ; `NUM_BONUS_SPECIES` épinglé à la formule
  indépendante de la base (pile mod + assert) — `SPECIES_NONE` 205→249 en
  avait fait 48, cassant l'invariant du scroll-wrap de exactement 44 (la
  désynchronisation rapportée par les yeux). Œil : chiffres ✅
  header=curseur ✅. Correctif bottom-up du tiroir commité aussi — œil sur
  le texte du tiroir toujours en attente (il faut une save CAUGHT).
- **Dex « numéros dupliqués » (894/895, extras 001–009) = le design propre
  du mod**, présent dans la ROM du mod elle-même ; `.dexNum` est
  affichage seul.
- **Builds** : US MOD `191/0/0 · 77/77` · régression EU vanilla
  `146/27/0 · 78/78`.
- **Ensuite** : F4 (un-anchor de la save + extension `gSpeciesInfo`) =
  l'intégration mod restante (tirets-par-conception jusque-là) ; décisions
  ouvertes : **Option A** (MOD ⇒ `BASE=us` seulement, recommandé) + la
  **mod-function-layer** (hooks + `mod_config.h` + gate de surface,
  `README_mod.md`). Enregistrement complet : bloc `docs/TODO.md`
  2026-11-19.

## 8. Harnais de debug LOTUS intégré — 2026-11-19

Référence complète : **`docs/LOTUS.md`** (miroir EN `docs/doc_eng/LOTUS.md`,
source de vérité).

- [x] **MCP câblé** : `platform/tools/lotus_mcp.sh` (régénère `lotus-data/host.json`
  = worker CITnLO + assets `pinball`/`elf` + storage de card) enregistré dans
  `~/.config/opencode/opencode.json` → les 23 outils `tools.lotus.*` natifs dans
  chaque session (E2E : load → 600 frames → perf → load_symbols → 2 captures → stop).
- [x] **`-g1` dans `CFLAGS_COMMON`** (`platform/tools/build.sh`) : nos frames
  résolvent file:line (`0x18e158` → `gpu_render_3ds.c:543`) ; vérifié sur un
  `DEBUG=1 build.sh all` frais (ELF 12M / 3DSX 9,8M).
- [x] **Card `pinball` ensemencée** avec `pinball.cfg`, `pinball_debug.cfg` et le
  `.sav` EU copiés de `~/.local/share/azahar-emu/sdmc/3ds/` — sans eux les
  warps sont silencieusement ignorés (mémoire #2).
- [x] `.gitignore` : `platform/tools/{*.AppImage,lotus/,lotus-data/}`.
- **Pièges** (détails dans LOTUS.md) : artefacts `.bgra` = **RGBA** réel (caler
  une golden frame avant tout frame_hash) ; lease `lotus_gdb` exclusif ;
  `gpu_draws` exige `gpu_configure` armé avant de jouer ; `disassemble` exige
  `llvm-objdump` (absent → `x/i` dans gdb) ; workers LOTUS = builds upstream,
  pas notre appimage (mémoire #46) — recouper avant de croire.
- **Non adopté** : scénarios/matrix/fork/rewind/movie, `gpu_draws` (réserve).
  `azahar_debug.sh` + `screenshot.sh` inchangés.

## 9. Publication Forgejo + renom `Refs/` → `upstream/` — 2026-11-28

- **Repo publié** : https://forge.enmarge.art/tripop/pokemon-pinball-RB-3DS-Port
  — branche `main` (le local `master` la tracke ; push via
  `git push origin master:main`), 56 commits ; le stub d'init Forgejo (1 commit,
  `753872de`) a été remplacé par force-push.
- **SSH** : le push passe via `forgejo@forge.enmarge.art:…` — le Forgejo YunoHost
  n'a AUCUN utilisateur `git` (cause racine du refus précédent) ; la clé publique
  doit être collée dans le profil Forgejo sous la forme complète
  `ssh-ed25519 AAAA… comment`, PAS l'empreinte SHA256 (empreinte →
  `extractTypeFromBase64Key: invalid key format: illegal base64 data at input
  byte 6`).
- **Paquet de publication** (commits `4c8f94a` correctifs de chemins, `19f6a61`
  docs) : LICENSE (GPL-3.0-or-later, texte intégral), README.md + README.fr.md,
  CREDITS.md, manuel joueur `docs/MANUAL.md` + `docs/doc_eng/MANUAL.md`,
  `.gitignore` durci (`upstream/`, ROMs, `.hexiel/`, `nano` — dépots imbriqués et
  contenu de jeu structurellement non téléchargeables), correctifs de chemins
  codés en dur dans `platform/tests/b3_compare.py` et
  `platform/tools/run_azahar.sh`.
- **`Refs/` → `upstream/` (commit `eb9e828`)** : 198 occurrences dans 73 fichiers
  suivis — racines DECOMP de `build.sh`, les DEUX fichiers `upstream.lock` (ce
  sont la vraie source lue par `rom_identity.py` — `rom_identity.py` lui-même n'a
  aucun chemin codé en dur), 16 scripts d'outils dont les formes 3 composantes
  `os.path.join(ROOT, "Refs", …)`, `.gitignore`, chaînes de commentaires
  `patches.json`, commentaires de code, READMEs, docs vivantes
  (ARCHITECTURE/PLAN/PRATIQUES/PIEGES/arch/01-08,10,11 + miroirs doc_eng). Les
  journaux datés (SESSION-*, TODO, entrées HANDOFF antérieures, arch/09,
  a4_vram_budget) gardent `Refs/` volontairement. Répertoire physique renommé sur
  le disque ; `python3 platform/tools/rom_identity.py check` vert ensuite (les 2
  verrous résolvent à `upstream/`, SHAs conformes, ROMs+patchs mod vérifiés) ;
  py_compile propre sur tous les scripts touchés ; CRLF de `segment_gfx.py`
  préservé.
- **Non fait / lacunes connues** : rebuild complet PAS relancé après le renom
  (changement de préfixe de chemin uniquement, gate de build vert) ; phase 2 =
  convertir `upstream/pokepinballrs` (`33ad42e`) + `upstream/pokepinballrsEU`
  (`29ae6f4`) en submodules git AUX MÊMES chemins (les verrous restent valides) —
  FAITE dans cette session : les deux décomps sont maintenant des submodules git
  aux SHAs épinglés ; phase 3 = tags + Releases Forgejo
  avec .3dsx/.cia — pas commencée. Le build `.3dsx` EU n'a pas besoin de ROM ; les
  packs de langues US et les builds MOD ont besoin de dumps propres + IPS non
  publiés.

## 10. LOTUS 0.0.7 → 0.1.4 — 2026-12-07

- Release v0.1.4 (`bfdf857`, 23/11) vérifiée sur le git amont : AppImage
  téléchargée, sha256 conforme au `.sha256` publié, 1126 fichiers extraits
  conformes au `release-manifest.json`. Ancienne extraction conservée en
  `platform/tools/lotus-v0.0.7-old` pour rollback, ainsi que l'ancienne AppImage.
- `platform/tools/lotus/` remplacé ; `lotus_mcp.sh` **inchangé** : le `host.json`
  régénéré reste valable (les nouvelles clés de config 0.1.4 sont optionnelles).
  Le checkout `upstream/lotus` est passé de `v0.0.7` à `v0.1.4` (fast-forward).
  Pins workers : CITnLO `64883d29…`, AZAHAR `7b45415d…`.
- MCP : 23 → **28 outils** (`lotus_capture_image`, `lotus_investigation`,
  `lotus_investigation_restore_breakpoint`, `lotus_record_test`,
  `lotus_regression_history`). Vérifié en JSON-RPC autonome : tools/list = 28,
  session primaire `pinball` → load → 60 frames → captures → nouveaux outils →
  arrêt propre. Le processus MCP déjà lancé par OpenCode sert encore l'ancien
  binaire : **redémarrer OpenCode / reconnecter `lotus`** pour voir les 28 outils.
- Nouveautés et limites documentées dans `docs/LOTUS.md` / `docs/doc_eng/LOTUS.md` §5.
