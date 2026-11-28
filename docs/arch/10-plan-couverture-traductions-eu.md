# 10 — Plan : couverture réelle des traductions EU + réparations

*Plan de session 2026-11-02+ — suite de la session 2026-11-01 (intégration
B2b livrée, `HANDOFF` §1). Companion : `06` (données/langues), `07`
(extraction EU), `09` (session d'extraction).*

> **Mise à jour S2 (2026-11-09)** : le décomp EU (`upstream/pokepinballrsEU`,
> byte-exact, épinglé `upstream_eu.lock` — `07` §0) répond une grande partie
> des étapes 1-3 **par lecture de source** : `.sav`/champ langue confirmé
> (§1 n°5), ordre des banques par symbole par langue, e-reader complet,
> `gSpeciesInfo`. Les étapes 2/3 passent de « sondes/détection » à
> « vérification ciblée » — la détection M4 reste utile pour **valider nos
> packs** contre la vérité source.

## 1. Constats de l'audit (les trous)

| # | Constat | Preuve |
|---|---|---|
| 1 | **L'EU contient l'art traduit PAR LANGUE — jamais packagé** | `catch_mode_banner.4bpp` = **5 copies EU** (@0x4420 d'écart : la FR = l'asset « MODE CAPTURE » des refs), `shop.4bpp` = 6 copies, `board_action_board_action_text_*` = banques multiples. L'index M1 a matché la **copie EN** (identique US) → verdict `both` → on a cru « non traduit » |
| 2 | **Banques de chaînes par langue** | `EU+0x94C100` = récap fin de ball en EN/FR/IT/DE (`POK^MON_ATTRAPES / SOUS-TOTAL`, `POK^MON_CATTURATI`, `GEF.POK^MON`) ; 1472 runs ASCII ≥ 40 o à inventorier |
| 3 | **Tables de données** : `gSpeciesInfo.name` (noms de board) intégré le 2026-11-01 (packs 30 fichiers) mais **mélange d'espèces** en hatch | sprite = Pichu, nom = Raichu, portrait = Stalgimin pour UNE entité |
| 4 | **Corruption post-partie** (écran high score) présente sur 3 builds : hack CAUGHT, hack SHARED, `.sav` seule | origine inconnue ; les 2 contrôles décisifs n'ont jamais été faits : **partie en EN**, **partie sans `.sav`** |
| 5 | **`.sav` US ≠ `.sav` EU** | signature `POKEPINAGB` @`0x268` (US) vs @`0x26C` (EU = struct décalé de 4 o — piste langue **présente en source EU** : `struct SaveData.language`, `main.h`, `07` §0 ; décalage exact à vérifier) |
| 6 | Erreur méthodo : **`both` ≠ « non traduit »** | M1 « trouvé bit-identique dans l'EU » = souvent la copie EN d'une banque par langue |

Échelle du problème : US = 8,4 Mo / EU = 16,8 Mo → **+8,4 Mo de couches**
(banques ×5 langues : art, chaînes, tables). Les refs
`upstream/board-sprites-fr-ref/` montrent la cible (board + modes entièrement
traduits dans l'EU français). Provenance à confirmer : quelques textes de ces
images (« RACCOURCI », « SCARHINO ») ne sont pas en ASCII dans la ROM EU →
probablement de l'art (pixels) ; si un asset introuvable même en art = hors
périmètre (pas de traduction fan).

## 2. Étapes d'exécution (ordre imposé : réparer avant d'élargir)

### Étape 1 — Sécuriser le chargeur `.sav` + isoler la corruption
1. `loadUserSav()` (`platform/3ds/source/main_3ds.c`) : **valider avant
   d'injecter** — signature `POKEPINAGB` @`0x268` (offset US du champ
   `signature` dans `struct SaveData`, `0x4+0x264`) + checksum qui plie à
   `0xFFFF` (algorithme `save.c`). Fichier invalide / format EU = log +
   boot normal (jamais d'injection muette).
2. **2 parties de contrôle** (isolation de la corruption, ≤ 2 essais) :
   - EN (repli natif, zéro pack) + `.sav` → si corrompu : pas les packs ;
   - FR **sans** `.sav` (fichier renommé) → si corrompu : pas la `.sav` ;
   - croisement → coupable identifié (packs FR de l'écran high score :
     fonte EU 0x7800 tronquée en DMA 0x7200, tilemap/palette EU ; ou bug
     d'écran préexistant : fond board + split + atlas `getTileSlot`).
3. Pistes secondaires notées : `sizeof(struct PinballGame)` vs la fenêtre
   SRAM (`SaveGameToSram` écrit à `0x544`) ; la bannière COMPLETION
   (`CheckAllPokemonCaught()`) — activée par `.sav` = 205×CAUGHT.

### Étape 2 — Diagnostiquer le mélange espèces (hatch/catch)
Hypothèses à départager (sondes GDB + dumps) — **S2 : lire la source EU
d'abord** (`gSpeciesInfo`, sélection d'œuf/poids : `07` §0) :
1. mon mapping de table EU décalé (noms versés à l'espèce voisine) ;
2. la `.sav` = 205 flags à 4 → `gCommonAndEggWeights[gMain_saveData.pokedexFlags[…]]`
   (`main_board_catch_hatch_picker.c:211`) biaise la sélection d'œuf ;
3. `catchIndex`/`eggIndex` (`struct PokemonSpecies`) qui pilotent
   portrait (`gMonPortraitGroupGfx`) et walker (`gHatchedWalkerAnimTileBuffer`).
Vérif : dump comparé table US / fichier pack / buffer `gLangSpeciesInfo`
sur 3 entrées (offsets +7/+17/+27 EU → +7 US) ; lecture des index hatch à
l'écran. Correctif minimal selon le verdict (et couper le suspect 2 en
re-testant avec une `.sav` à flags variés si dispo).

### Étape 3 — Outil d'audit « banques par langue » (M4)
Nouveau mode de `build_asset_index.py` (ou `extract_lang_packs.py --audit`) :
pour chaque asset US, trouver **toutes** les copies EU pleine-taille (pas
juste la 1re), détecter les banques à stride fixe, publier
`{asset → [offsets × 5], ordre des langues}`. Re-vérifier les 28 `us_only`
ET les `both` (options, pause, game over, high score = probablement
traduits). Sortie : l'inventaire complet des couches traduites (art,
chaînes, tables) + une table d'ordre PAR BANQUE dans `eu_regions.toml`
(leçon `lang_order` des titlescreen = [de,en,fr,it,es] : chaque banque a
son propre ordre, validé à l'écran).

### Étape 4 — Extraction + intégration par écran
Le pipeline `lang_data` est la bonne architecture (pack → buffers → macros
→ fallback US) : on ajoute fichiers/buffers/macros, rien à réinventer.
Ordre : modes de jeu (capture/évo/hatch) + fin de ball d'abord, puis
board, high score, options. Re-calage US des runs de mots quand la grille
OAM l'exige (`realign_menu_words`, leçon titlescreen). Les packs
grossiront (~+0,5–1 Mo chacun) — le prix de la couverture.

### Étape 5 — Docs
- `07` : la leçon **M1 `both` = leurre sur les banques par langue** →
  méthode M4 (banques) + validation écran par écran ;
- `README_lang_packs` : matrice de couverture écran → fichiers → statut ;
- `HANDOFF` : bugs ouverts (corruption, mélange) + dette ;
- `PIEGES.md` : les 3 pièges payés (0x544 = état de partie ; `.sav` US/EU ;
  `both` ≠ non traduit).

## 3. Architecture cible (robustesse)

- **Pipeline `lang_data`** (établi) : `extract_lang_packs.py` →
  `build/lang_packs/<lang>/` (manifest CRC) → romfs → `Port_LangDataLoad`
  (buffers, vérif taille, pack atomique) → `lang_data_redirect.h` (macros) →
  fallback US embarqué. Toute nouvelle couche = +1 fichier pack, +1 buffer,
  +1 macro, +N inserts `patches.json`.
- **Extraction** : M1 (matching) ne suffit plus → **M4 banques par langue**
  (copies à stride fixe, ordre de langues par banque, validation écran) ;
  les tables de données (C/asm) sortent de `src/` et des ROMs US/EU
  (`species_names` dans `eu_regions.toml` = le premier du genre).
- **Vérification** : matrice écran → source → statut (dans
  `README_lang_packs.md`), contrôles visuels Azahar, GDB pour l'état.

## 4. État des lieux fichier par fichier (raccourcis)

- Langue : `platform/common/port/lang_data.{c,h}` (buffers 19 + chargeur) +
  `lang_data_redirect.h` (macros) + `platform/3ds/source/lang_select.c`
  (écran citro2d, à chaque boot) ;
- `.sav` : `loadUserSav()` dans `main_3ds.c` → `sdmc:/3ds/pinball.sav`
  (émulateur : `~/.local/share/azahar-emu/sdmc/3ds/pinball.sav`) ;
  `saves/*.sav` : **34836 = format US** (à charger), **34767 = format EU**
  (à ne PAS injecter tant que le chargeur ne valide pas) ;
- Packs : `build/lang_packs/` (30 fichiers/pack, régénérés par
  `python3 platform/tools/extract_lang_packs.py`, `--verify` au build) ;
- Exécution : `./platform/tools/build.sh all` (vanilla) ou
  `MOD=plus_v1_1_6 ./platform/tools/build.sh all` ; test =
  `./platform/tools/azahar_debug.sh run` + `shot`.
