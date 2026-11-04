# 07 — Extraction de la ROM Europe : stratégie par décompilation (gbarecomp) vs base décomp US

*Doc dédié — session 2026-10-30. Partie B, dépend de B0/B2 (`06` §6).*
*Références : `Refs/gbarecomp/` (pipeline de recompilation statique), `Refs/pokepinballrs/` (base US), `Refs/emerald-3ds/builder/` (format recettes).*

**Objectif** : récupérer fichiers / sprites / code-langues de la ROM EU
(`(En,Fr,De,Es,It)`, `sha1 b8b7881e…`, 16 Mo) pour la couche langues runtime
(`06` §5), en comparant avec la base décompilée US (`Refs/pokepinballrs`,
USA mono-langue, `sha1 9fec81ce…`).

---

## 1. Vérité binaire — ce que la comparaison US↔EU a montré (mesures 2026-10-30)

### 1.1 L'EU est un **rebuild complet**, pas la USA + traductions

| Mesure | Valeur |
|---|---|
| Taille | USA 8 Mo → EU 16 Mo |
| Octets identiques USA↔EU (1er 8 Mo) | **12 Ko seulement** ; diff par blocs 4 Ko = **99,9 %** |
| Blocs 256 o USA retrouvés bit-identiques dans l'EU (quels offset) | 25,9 % → le code a été **recompilé/redéployé** |
| `game_code` | `BPPE` (USA) → `BPPP` (EU) |

Conséquence : **aucun offset US n'est valable en EU**. Le « décalage d'un segment »
ne suffit pas pour tout.

### 1.2 …mais les assets sont presque tous intacts

Sur les 1476 assets générés du décomp (≥ 256 o, `.4bpp/.gbapal/.lz/.bin…`):

| Verdict | Compte | % |
|---|---|---|
| Bit-identique trouvé **dans les deux** ROMs | 1435 | **97,2 %** |
| Trouvé **uniquement USA** (traduit/rendu différent en EU) | 28 | 1,9 % |
| Introuvable (stockés **LZ77** en ROM → chercher le `.lz`, op `Z`) | 13 | 0,9 % |

- Les matches se répartissent en **clusters de décalage constant par segment**
  (ex. vérifié : portraits `+0x235460`, noms d'espèces `0x6A3707 → 0x935107`
  = `+0x291A00`) → validation croisée automatique (un delta par segment, tout
  écart = alarme).
- Les 28 « traduits » sont exactement le **contenu linguistique** : feuille de
  glyphes dex, texte e-reader, art de texte (titres, high score, game over,
  field select), palettes/tilemaps associés — liste complète : voir §4.1.

### 1.3 Textes EU

- La description dex **anglaise** est présente bit-identique dans l'EU (même
  encodage `u16` glyphe|largeur) — la feuille de glyphes EU est **étendue**
  (accents), l'anglais y reste décodable → ancre de matching.
- La **structure** `PokedexEntry` n'est pas conservée (tête d'entrée introuvable
  aux offsets USA) → tables EU restructurées (par champ / par langue) ;
  `PIKACHU` ×3 dans l'EU vs ×1 USA = **copies par langue**.
- Donc : impossible de recopier les textes EU par offset US — il faut les
  **localiser** (M3) ou les retrouver par symboles (M2).

### 1.4 Carte de l'EU (16 Mo)

```
0x000000-0x5A0000   code + data rebuild (layout différent de la USA)
0x5A0000-0x6BC000   gros bloc data (équiv. du gros bloc data USA final)
0x6BC000-0x800000   data + padding
0x800000-0x95A400   ~1,4 Mo de données non-padding → banques de langues probables
0x95A400-0xFE0000   padding (83 % de 0xFF sur 8-16 Mo)
0xFE0000-0xFE4000   ~8 Ko de code ARM (vecteurs/routines — à identifier, sans
                    intérêt probable pour nous)
```

---

## 2. La base de décompilée US — ce qu'elle apporte

`Refs/pokepinballrs` : cible **USA rev0 mono-langue** (aucun define
`GAME_LANGUAGE`, README = un seul sha1). Elle apporte :

1. Le **code source nommé** (logique identique EU/USA, même jeu) ;
2. La **table de symboles** (`pokepinballrs.map`, `readelf -sW`) → offset US de
   chaque table de données (`gPokedexEntries @ 0x0805C8B4`, `gEReaderTextGlyphTable`,
   `gEReaderText_Gfx`, fonts, etc.) ;
3. Les **assets source** (PNG/WAV) et leurs `.lz` → tier A du build.

Ce qui lui manque : tout ce qui est EU (5 langues, art traduit, tables
restructurées). → §3.

---

## 3. Stratégie : décompilation EU avec gbarecomp, comparée à la base US

### 3.1 Pourquoi gbarecomp

`Refs/gbarecomp` est un **recompilateur statique GBA générique** : il découvre les
blocs de code d'une ROM, les relève en C (`fn_arm_<hex>` / `fn_thumb_<hex>`, un
symbole par fonction), avec vérification d'identité `[identity].sha1` **une config
par binaire**. Il ne dépend d'aucun support officiel du jeu pour le *lifting* (son
profil gen3 sert l'affichage). Donc : **on peut le faire tourner sur la ROM EU** —
il produit une **carte structurelle de l'EU** (frontières de fonctions, littéraux
pointés, tables), exactement ce qui manque au matching par contenu.

Côté US, la même pipeline + l'overlay symboles du décomp
(`tools/symbol_import/import_decomp_symbols.py` : `readelf` → `imported_symbols.tsv`
→ TOML, **sha1-gated**) **nomme** les fonctions US.

### 3.2 Les 3 méthodes d'extraction, par confiance

| # | Méthode | Portée | Automatique ? |
|---|---|---|---|
| **M1** | **Matching de contenu** : asset US → recherche bit-identique dans l'EU → recette `C` | 97,2 % des assets (§1.2) | ✅ `build_asset_index.py` (`06` §4) |
| **M2** | **Appariement par décompilation** : recompilation GBACOMP des deux ROMs → fonctions US (nommées via décomp) ↔ fonctions EU (par similarité de code levé) → table `symbole_US ↔ adresse_EU` → localisation des tables EU référencées (littéraux pointés dans le code levé) + identification des banques de textes | textes, tables restructurées, structures « tête introuvable » en M1 | semi (outil d'appariement maison) |
| **M3** | **RE ancrée** : sur les zones identifiées par M2, motifs (stride de structure, runs de glyphes u16, headers LZ77 `0x10`), ancre anglais (§1.3) | résidu (banques de langue, tables per-langue) | ❌ manuel, une fois |

**Ordre d'exécution : M1 d'abord** (couvre presque tout, cheap) ; M2/M3 ne
traitent que le résidu (~30 assets + banques de textes).

### 3.3 Workflow M2 — détail

```
1. Écrire config/pinball-eu.toml : [identity] sha1 = b8b7881e… (16 Mo, BPPP),
   + un TOML par binaire (règle gbarecomp : jamais de conditionnel de région).

2. tools/gba_scan sur l'EU → en-tête (titre, code jeu, révision, save chip).

3. tools/cli.py build --rom <EU> --config pinball-eu.toml
   → corpus levé : fonctions EU (adresses, frontières), littéraux, jump tables.

4. Côté US : même pipeline + overlay symboles de pokepinballrs.map
   → corpus US NOMMÉ (gPokedexEntries, DrawEReaderTextPage, …).

5. Appariement US↔EU : équivalence fonction par fonction (jeu identique,
   compilateur différent) — hachage normalisé du code levé / similarité CFG.
   Sortie : eu_symbols.tsv  (nom_us → addr_eu).

6. Extraction : pour chaque table US référencée par une fonction appariée,
   suivre le littéral pointé dans le code EU → adresse de la table EU →
   recette {offset, size, crc} → tier B/lang pack (06 §3).

7. Vérification : CRC par fichier + rebuild auto-vérifié (06 §3).
```

### 3.4 Ce que gbarecomp ne nous donne **pas**

- **Aucune exécution** : le code EU ne tourne jamais chez nous (notre exécutable
  reste le décomp US recompilé). Les différences **comportementales** EU
  (écran de langue, tables d'événements) ne s'obtiennent pas par extraction →
  portées à la main, jamais, sauf besoin explicite.
- Il n'est **pas** un support de mods IPS (`05` §2.2) : les IPS restent du
  build-time extraction (tier C), pas de l'exécution.
- Un profil d'affichage gen3 existe pour Ruby/Sapphire **USA** — sans valeur pour
  l'EU.

---

## 4. Livrables de l'extraction EU

### 4.1 Contenu du pack (découpage en 5 langues)

Invariants de `06` §5 : un pack = ensemble cohérent (feuille de glyphes + textes
+ art de texte + tilemaps + palettes). Liste des 28 assets « traduits » mesurés
(à packer pour chaque langue, avec texte EU) :

```
graphics/pokedex/text_glyphs.4bpp          # feuille étendue EU (accents)
graphics/pokedex/bg.4bpp
graphics/ereader/text.4bpp + ereader_text_tilemap.bin
graphics/high_score/text.4bpp + high_score_table_text_tilemap.bin
  (+ high_score/bg.gbapal)
graphics/titlescreen/sprites_no_saved_game.4bpp
graphics/titlescreen/sprites_saved_game.4bpp
graphics/titlescreen/titlescreen_bg.8bpp + .gbapal
graphics/field_select/window_tiles.4bpp
  + frame_shadow_tilemap.bin + bonus_field_select_bg1_tilemap.bin
graphics/stage/misc/end_of_ball_summary_text_chars.4bpp
graphics/debug_ascii_font.4bpp
graphics/slot_options/slot_options_{45,46,47,48,97}.4bpp
graphics/stage/sapphire/{compressed_numbers,zigzagoon_press_button_indicator}.4bpp
graphics/stage/main/catch_tile_burst_start.gbapal
(+ banques de texte dex/e-reader localisées par M2/M3)
```

### 4.2 Table de profils mise à jour

`rom_profiles.toml` gagne le profil EU (et ses deltas par segment pour la
validation M1) — voir `05` §M1.

---

## 5. Risques & limites

| Risque | Atténuation |
|---|---|
| gbarecomp = nouveau territoire (pas de support officiel Pinball EU) | timeboxé sur la résolution de §3.3 étapes 1-3 ; si bloqué → M3 (RE directe) pour le résidu seulement |
| Appariement US↔EU imparfait (compilateurs différents) | appariement borné aux fonctions qui **référencent** des tables (on n'a besoin que des pointeurs, pas de tout nommer) |
| Textes EU : structure inconnue (per champ ? per langue ?) | ancre anglais (§1.3) + stride ; tables à décrire en recettes une fois localisées |
| Compatibilité `.sav` USA/EU | à vérifier avant de promettre l'interchangeabilité |
| `mon_portraits/207`, `slot_options_45-48` changés en EU sans raison linguistique | comprendre avant de recopier (pourrait être un fix EU à porter séparément) |

**Ordre** : exécuté en **B3**, après B2 (recettes) et B2b (couture `lang_data`) —
voir `06` §6.