# HANDOFF — Pokémon Pinball RS → 3DS · Session 2026-11-01/02 (langues : B2b + écran de langue + audit EU)

> Lis aussi `docs/ARCHITECTURE.md` (carte des docs), `docs/arch/` (briques :
> état/dette `arch/08`, **Partie B `arch/05-07`**, **plan de reprise
> `arch/10`**), `docs/TODO.md` (suivi). PRATIQUES = règles du projet.
> **Prochaine session = exécute le plan `arch/10`** (Étapes 1→5).
>
> REBASE 2026-11-08 : master (portage US + render jvppbport + ancres OAM)
> merged INTO this branch (`dbf2e2d` + fix `622e5cb`) — branch = base US
> current + layer langues. builds vanilla 159/0, plus_v1_1_6 173/0.
> `docs/arch/03,04,08` = master side (render up to date). Work ONLY here
> until end of campaign (no reverse merge).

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
