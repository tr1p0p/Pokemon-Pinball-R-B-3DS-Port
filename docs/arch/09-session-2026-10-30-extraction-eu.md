# 09 — Session 2026-10-30 : extraction EU réalisée → 5 packs de langues + plan d'intégration B2b

*Doc de session (Partie B) — exécute `07` (extraction EU, méthodes M1 + M3),
consomme `05` §M1 et `06` §3-5, et prépare l'intégration B2b (`06` §5.2).*
*Contrat technique détaillé : `platform/tools/README_lang_packs.md`.*

## 1. Résultat de la session

**Les 5 packs de langues EU existent et sont auto-validés** :

```
build/lang_packs/<en|fr|de|it|es>/     5 × 29 fichiers × 334 230 o
  manifest.json   {path, size, crc32, eu}   ← contrat d'intégration
  …               23 fichiers communs + 6 fichiers par langue
```

Ordre d'exécution respecté (07 §3.2) : **M1 d'abord**, puis **M3 ancrée** sur
le résidu. **gbarecomp (M2) n'a jamais été nécessaire** — l'ancre a couvert
100 % des « 28 traduits » et des banques de textes. Le toolchain est
re-déterministe : `python3 platform/tools/extract_lang_packs.py` régénère tout.

## 2. Livrables

| Fichier | Rôle |
|---|---|
| `platform/common/port/rom_profiles.toml` | B0 partiel : profils SHA-1 USA/EU + **contrat de 63 deltas de segment** EU↔USA (05 §M1) |
| `platform/tools/build_asset_index.py` | M1 (06 §4) : index des 1476 assets → recettes `C`/`Z` auto-vérifiées + clustering des deltas |
| `platform/tools/extract_dex_packs.py` | dex 5 langues (205 × 0x23C, format US) + feuille de glyphes EU, ancre masquée `0xFFF0` |
| `platform/tools/eu_regions.toml` | **vérité des régions EU** (sha1-gated) : adresses, tailles, ordres, exclusions, hypothèses |
| `platform/tools/extract_lang_packs.py` | assemble les 5 packs complets + manifests |
| `platform/tools/preview_tiles.py` | QA : décode 4/8bpp → PNG (contrôles visuels de la session) |
| `platform/tools/README_lang_packs.md` | contrat d'intégration B2b (fichiers, buffers, hypothèses) |

Sorties (gitignorées) : `build/asset_index.json`, `build/lang_packs/`.

## 3. Ce que la ROM EU a révélé (mesures 2026-10-30)

Reproduit **07 §1.2 au chiffre près** : 1476 assets = **1435 bit-identiques
US+EU, 28 us_only (contenu linguistique), 13 LZ** ; 63 deltas de segment
clustérisés.

Structures EU nouvelles (au-delà de `07`) :

| Structure | Mesure |
|---|---|
| **Bloc dex/espèce** | `0xAAC` = tête 42 o (21w) + **3 slots de noms 60 o** (EN, FR, DE — ES/IT réutilisent EN) + **5 catégories 110 o** + **5 × 504 o** de descriptions (6 lignes × 42w), ordre **EN, FR, DE, IT, ES** |
| Échec du match bit-exact | cause = **nibbles de largeur** (`k` = 0x3266 US vs 0x3265 EU), glyphes identiques → recherche masquée `& 0xFFF0` |
| **Feuille de glyphes** | EU `0x136D3C + 20448` (US 16416 + **4032 insérés**, somme exacte ; accents `Ü=0x4046`… hors table US) |
| **Texte e-reader** | table EU `0x937700`, **5 × `0x8CA`** = 15 pages × 3 lignes × 25 colonnes (US 14×3×24) ; page EN bit-identique US ; ordre **EN, FR, DE, IT, ES** (décodées et vérifiées) |
| **Fonte e-reader** | EU `0x18781C + 0x7C00` — borne dérivée du voisin structurel (`intro/scene1torchic/sprites.gbapal` EU `0x18F65C` − `.space 0x240` de `rom_1.s`) |
| **Sprites titlescreen** | **10 sheets** = 2 variantes × 5 langues : `0x20D6BC` (no_saved) et `0x23075C` (saved), pas `0x7020`, taille `0x7000` ; paires `(k, k+5)` = même langue (tranche de titre bit-identique) ; langues 0..4 = **en, fr, de, it, es** (lectures écran : « FIELD SELECT », « LANGUE », « Bereit/SPIELAUSWAHL », « Giocatore », espagnol) |
| **Tilemaps ×5** | titlescreen `0x202CBC + {0, 0x800×3…}` (5 × `0x800`, seules différences = ligne de titre) et high_score `0x13BD5C, 0x14457C, 0x14557C, 0x14657C, 0x14757C` (5 × `0x1000`) |
| **Fonte high_score** | EU `0x13CD5C + 0x7800` (DMA 2 × `0x3C00` lu dans les pools, fermeture de layout exacte) |
| Fonts/dex/animations | **1 seule copie EU** partagée par les 5 langues (auto-ancrage : 1 hit) — accents intégrés à la copie unique |

Méthodes de localisation utilisées (aucune exécution ROM, 07 §3.4 respecté) :
recherche bit-identique + masquée, **littéraux/pools `(src, dst, taille)`** du
code EU, **escaliers de pointeurs** (ladders), **contiguïté US préservée**
(pad `.space` identiques), **deltas de contrat**, **auto-ancrage EU**
(sources neutres = 10 copies de cadre pour les sprites), **rendus PNG** pour
lire les langues. La fermeture structurelle (voisin connu `both` − pad) a
validé les bornes de la fonte e-reader ; le code EU charge `(base dex, bloc
0xAAC)` — validation croisée de la structure dex par le binaire lui-même.

## 4. Packs : contenu

- **29 fichiers = 23 communs** (identiques dans les 5 : glyphes, fontes, pals,
  bg/tilemaps/arts neutres, anomalies EU) **+ 6 par langue** :
  `gPokedexEntries.bin`, table e-reader, `sprites_saved_game`,
  `sprites_no_saved_game`, `titlescreen_bg_tilemap`,
  `high_score_table_text_tilemap`.
- Chaque pack est **autonome** (invariant 06 §5.1), fichiers aux **chemins
  décomp** (asset-root de pack ou mapping direct vers `lang_data`).
- `en` = fallback bit-exact US (vérifié) ; décodages d'échantillon FR/DE/IT/ES
  confirmés à l'écran (« ARCKO est doté… », « GECKARBOR… », tables e-reader).

## 5. Validations effectuées

- SHA-1 stricts USA/EU (rom_profiles) à chaque outil ; `eu_regions.toml`
  sha1-gated.
- 1448 recettes M1 appliquées = fichiers décomp bit-exacts (crc32).
- Dex : EN reconstruit ≡ US ; 5 tables e-reader décodées ; structures
  validées par le pool code EU (`base 0x63910`, `bloc 0xAAC`).
- Glyphes e-reader max référencé `0x4B20` < taille fonte.
- Manifests : paths uniques, CRC revérifiés sur disque, 23 communs identiques,
  6 variantes ≠ entre EN/FR.

## 6. Intégration à venir (B2b — plan)

Dépend de B2 (hook + ABI) pour le transport, mais **testable tôt** : les packs
sont des fichiers plats.

1. **Chargeur** : lire `manifest.json` du pack sélectionné → pour chaque
   fichier, injecter les octets dans le buffer `lang_data` correspondant,
   avec vérification `len == size` et `crc32` (06 §3 : échec explicite).
2. **Buffers consommateurs** (couture `06` §5.2, à faire avant B3 visuel) :
   `gPokedexEntries` (pokedex.c : dex), `gEReaderTextGlyphTable` +
   gésine e-reader (ereader.c), sprites/tilemaps titlescreen (titlescreen.c),
   text+tilemap high score (high_scores.c), `gPokedexTextGlyphs_Gfx` (feuille).
3. **Sélection** : `osGetSystemLanguage` → index 0..4 = **en, fr, de, it, es**
   (ordre EU), surcharge en jeu ; sans pack ou langue absente = **fallback
   anglais bit-exact** (comportement actuel inchangé, 06 §5.2).
4. **Premier rendu de contrôle** : valider les hypothèses §7 (tilemaps,
   saved/no, tête height/weight) — une permutation = 1 ligne dans
   `eu_regions.toml` + regénération.
5. **Coupure propre** : ne pas mélanger cette couture avec des sessions de
   stabilisation visuelle (06 §5.2 avertissement) ; regénérer les packs via
   `extract_lang_packs.py` (déterministe) et brancher leur CRC dans l'ABI (06 §3).

## 7. Hypothèses à valider au premier rendu (07 §5)

| Hypothèse | Si faux |
|---|---|
| ordre des banques = layout **en, fr, de, it, es** (confirmé : dex, e-reader, sprites ; supposé : les 5 tilemaps) | réordonner `offsets` dans `eu_regions.toml` |
| sprites groupes 0-4 = **no_saved**, 5-9 = **saved** (ordre des loaders EU vs US + densité) | permuter `no_saved_base`/`saved_base` |
| têtes `heightWeight` EU (18w) ignorées — tête US retenue (hypothèse langue-neutre) | vérifier l'affichage dex (unités/entiers) |
| anomalies extraites par contiguïté/delta sans vérif de contenu : `mon_portraits/207`, `slot_options_97`, `compressed_numbers`, `debug_ascii_font` | contrôle visuel de l'écran concerné (07 §5) |

## 8. Non fait / dette de session

- **gbarecomp (M2) jamais exécuté** : l'ancre M3 a suffi ; le fallback 07 §5
  reste disponible si un futur besoin de cartographie code EU apparaît
  (outils jamais installés → builder à la volée, timebox §3.3).
- **B0 complet** : `upstream.lock` + chargeur strict de `rom_profiles` restent.
- **B2 complet** : `build_asset_index.py` livre l'index + les recettes ;
  le hook `build.sh` (asset-root) et l'engine ABI restent.
- **B2b** : couture des buffers = l'intégration décrite §6 (prochaine session).
- `data/unused_rom_tail.bin` **exclus** des packs (hors liste 07 §4.1).
- `Refs/gbatek/` ajouté en cours de session mais non consulté (aucun détail
  matériel soulevé — extraction 100 % statique).
