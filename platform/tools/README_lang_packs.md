# Packs langues EU — contrat d'extraction / intégration

*Générés par `platform/tools/extract_lang_packs.py` (docs 06 §4-5, 07 §4.1).
Régions: `platform/tools/eu_regions.toml` (sha1-gated via `rom_profiles.toml`).*

## Sortie

```
build/lang_packs/<en|fr|de|it|es>/
  manifest.json                              # contrat: {path, size, crc32, eu}
  data/pokedex_entries/gPokedexEntries.bin   # 205 × 0x23C, format struct PokedexEntry US
  data/ereader/ereader_text_glyph_table.bin  # 15 pages × 3 × 25 u16, stride 0x8CA
  graphics/...                               # 24 fichiers EU communs aux packs
  graphics/titlescreen/sprites_{saved,no_saved}_game.4bpp   # ×5 langues (pas 0x7020)
  graphics/titlescreen/titlescreen_bg_tilemap.bin           # ×5 (0x800)
  graphics/high_score/high_score_table_text_tilemap.bin     # ×5 (0x1000)
  graphics/stage/main/catch_mode_banner.4bpp                # ×5 (0x4420, 2 frames)
  data/board_data/{gBonusSummaryTextTemplates,gCaughtTextChars}.bin  # ×5
  data/species/gSpeciesInfo.bin                             # ×5 (nom par slot EU)
```

- **34 fichiers/pack** : 24 communs (identiques dans les 5) + 10 par langue.
- Chaque pack est **autonome** (06 §5.1 : contenu cohérent, atomique).
- Fichiers aux **chemins décomp** : un asset-root de pack = les `.incbin` du
  décomp remplacés, ou mapping direct vers les buffers `lang_data` (06 §5.2).

## Intégration (B2b) — faite le 2026-11-01

1. **Chargeur** (`platform/common/port/lang_data.c`) : un buffer RAM par
   fichier, rempli au boot — repli anglais (copies des `.incbin` US) puis
   `fopen("romfs:/<lang>/<path>")` ; `len == size` par fichier (sinon repli
   complet : pack atomique, 06 §5.1).
   *Écart assumé* : pas de parseur JSON runtime — la table {path → buffer,
   tailles} vit dans `lang_data.c` et les **CRC32 sont vérifiés au build**
   (`extract_lang_packs.py --verify`, hook `build.sh`) : les packs voyagent
   dans le `.3dsx` (romfs immuable), le drift extraction↔binaire est impossible.
2. **Buffers consommateurs** : redirection par macros
   (`lang_data_redirect.h`, inclus en tête des fichiers décomp via
   `patches.json`) — `gPokedexEntries`, `gPokedexTextGlyphs_Gfx`, titlescreen,
   high_score, field_select, end_of_ball, catch_tile, zigzagoon,
   `gMainCatchModeBanner_Gfx` (bandeau MODE CAPTURE : macro locale insérée
   devant `gModeBannerTilemaps` dans `data/rom_2.s` — le header entier y
   renommerait aussi les définitions `gCaughtTextChars` /
   `gBonusSummaryTextTemplates` ; ordre des banques décodé par rendu des
   tiles 2026-11-08, pal EU = bit-exact US, pas de pal par langue). Taille de
   buffer = max(span de lecture US, fichier pack) : les over-reads historiques
   (DMA 0xA000 pour 0x8000 de données, etc.) sont reproduits bit-exact.
   **Famille e-reader différée** (table EU 15p×25col vs code US 14p×24 +
   pagination non extraite) ; fichiers anomalies sans consommateur direct
   (slot_options, mon_portraits/207, compressed_numbers, debug_ascii_font) :
   US conservé.
3. **Sélection** : `CFGU_GetSystemLanguage` → index 0..4 (en,fr,de,it,es),
   défaut anglais ; surcharge en jeu = `Port_LangDataLoad()` (UI à venir).
   Embarquement : `3dsxtool --romfs=build/lang_packs` (génération auto si la
   ROM EU est présente, sinon build sans packs = anglais seul).
4. **Re-génération** : `python3 platform/tools/extract_lang_packs.py`
   (déterministe ; `--verify` = revérif manifeste sans ROM).

## Re-calage des feuilles sprites (extraction)

Les feuilles EU re-layoutent les mots du menu (colonne 13, 5 entrées) alors
que les sprite sets OAM US (`rom_2.s`, tileNums figés) attendent la grille US
(colonne 15, 4 entrées) : `realign_menu_words()` (extract_lang_packs.py)
recale la colonne centrale (+2 tuiles) et vide la 5e entrée (item LANGUAGE,
absent du menu US). Validé écran pour les 5 langues.
`shortcut:` 2e bloc (lignes 13-22) et colonne droite non recadrés, variantes
saved non vérifiées écran — à reprendre si affichés.

## Hypothèses (07 §5) — état après premier rendu intégré (2026-11-01)

| Hypothèse | Résultat |
|---|---|
| ordre des banques = [en,fr,de,it,es] (dex, e-reader, sprites ✔; tilemaps = ordre de layout) | **Vrai pour dex (EN≡US), e-reader et tilemaps** (titlescreen vérifié écran : titres localisés corrects). **Faux pour les sprites** : ordre réel **[de,en,fr,it,es]** → `lang_order` dans `eu_regions.toml` (corrigé) |
| sprites groupes 0-4 = no_saved, 5-9 = saved (ordre des loaders EU vs US) | **Vérifié écran** (menu no_saved affiché depuis les groupes 0-4) ; paires (k,k+5) = même langue (mots partagés : diagonale 10-11 vs 4-6) |
| têtes `heightWeight` EU ignorées (tête US retenue) | Non vérifié (écran dex non atteint sans entrée) |
| anomalies contenu-changé extraites par contiguïté/delta (portrait 207, slot 97, compressed_numbers, debug font) | Non vérifié — hors packs affichés (US conservé) |
