# 06 — Couche données : recettes, engine ABI, langues runtime

*Doc « Partie B » sujet 1/2 — validé avec l'utilisateur le session 2026-10-30.*
*Companion : `05-rom-identite-mods-ips.md` (identité/IPS), `07-extraction-eu-gbarecomp.md` (extraction EU).*

## 1. Décisions (2026-10-30)

| Sujet | Décision |
|---|---|
| Modèle de données | **Hybride build-time + ABI** : assets de base embarqués (build sans ROM, état actuel conservé) ; extraction ROM optionnelle **au build** ; mais **format de recettes + engine ABI d'emerald-3ds adoptés dès maintenant** → migration future vers `.pak` chez le joueur = changement de transport, pas de réécriture. |
| Langues EU | **Packs runtime multi-langues** : un seul build ; les packs (textes + art traduits) sont des fichiers de données chargés à l'exécution ; fallback = anglais embarqué bit-exact. |
| Source de vérité EU **(S2, 2026-11-09)** | décomp EU `upstream/pokepinballrsEU` (byte-exact `b8b7881e…`, épinglé `upstream_eu.lock`) : charmap, tables par langue, ordre des banques, structs save — **les packs restent extraits de la ROM**, la source sert de carte et de vérité (`07` §0) ; pas de RE quand la source existe. |
| Mods IPS code | **Squelette documenté seulement** (`mods/<hack>/`, `05` §M4) — aucun travail tant que non prioritaire. |

## 2. La donnée en 3 tiers

| Tier | Contenu | Quand | ROM requise ? |
|---|---|---|---|
| **A — défaut** | assets générés du décomp (PNG/WAV → gbagfx/wav2agb), `.incbin` | toujours | non |
| **B — extraction** | octets ROM d'un profil (EU, hacks data) **overrident** les fichiers du tier A | build optionnel | oui (profil) |
| **C — IPS** | idem B mais contre la ROM **patchée** (cache `build/rom-patches/`, source jamais réécrite) | build optionnel | oui + `.ips` |

- L'override se fait **entre `build_assets` et `assemble_data`** dans
  `platform/tools/build.sh` : les `.incbin` du décomp résolvent leurs chemins
  depuis l'arbre — un *asset root* privé où les octets extraits remplacent les
  fichiers générés suffit (point d'interception à définir en B2).
- Le décomp reste la base bit-exacte pour **tout ce que le hack/la ROM EU n'a pas
  touché**.

## 3. Format de recettes (modèle emerald-3ds, `builder/emerald3ds_builder/recipe.py`)

Chaque fichier de données = `{path, size, crc32, ops}` appliquées de gauche à droite :

| Op | Signification |
|---|---|
| `["C", rom_offset, length]` | copie depuis la ROM |
| `["F", byte, length]` | remplissage |
| `["L", literal_offset, length]` | littéraux (hors ROM : pointeurs, données du port) |
| `["Z", rom_offset]` | LZ77 GBA (BIOS 0x10) — cible les `*.lz` du décomp |
| `["R", rom_offset, …]` | copie de records avec remap de bits (layout agbcc ↔ GCC) — à évaluer : notre décomp = même compile chain que l'USA, peut-être inutile ici |

- **Vérification par construction** : `len(data) == size` et `zlib.crc32(data) ==
  crc` à chaque rebuild — sinon erreur.
- **engine ABI** : digest CRC sur `path+size+crc` de **tous** les fichiers de
  données du build, stocké dans le binaire (`abi.bin`). Toute divergence
  extraction ↔ binaire attendue = **échec explicite**, jamais un crash muet.
  C'est le verrou hybride : le binaire embarqué et les recettes générées doivent
  être d'accord.

## 4. Génération des recettes — `build_asset_index.py`

1. Indexer chaque asset généré du décomp (`.4bpp/.1bpp/.8bpp/.gbapal/.lz/.bin`,
   ≥ 256 o) et le rechercher **bit-identique** dans la ROM cible →
   table `{asset → (offset, size, crc)}`. **Mesuré : 1435/1476 = 97,2 % auto-matchables**
   EU↔USA à delta constant par segment (voir `07` §3).
2. Résidu non matché (textes traduits, tables restructurées) → **lu dans la
   source EU** (`upstream/pokepinballrsEU`, `07` §0) puis localisé dans la ROM
   (ancre/stride) ; M2/M3 = secours pour les ROMs sans source.
3. Un op `Z` pour les assets stockés LZ77 en ROM (13 fichiers `*_board_bg_tiles`).
4. Recette auto-vérifiée (§3) + entrée dans l'ABI.

## 5. Couche langues — packs runtime

### 5.1 Contenu d'un pack = un ensemble cohérent

Un pack FR (…) contient **tout le contenu traduit d'un coup** — jamais partiel :

- **Feuille de glyphes** (`pokedex/text_glyphs.4bpp` — l'EU agrandit la feuille
  pour les accents) + **textes encodés** (`s16` u16 = offset de glyphe | largeur ;
  dex `.dexName/.dexCategory/.dexText`, e-reader).
- **Art de texte pré-rendu** (les 28 assets « traduits » mesurés EU — liste dans
  `07` §4.1) : `titlescreen/sprites_*.4bpp`, `titlescreen_bg.8bpp/.gbapal`,
  `high_score/text.4bpp`, `field_select/window_tiles.4bpp`,
  `end_of_ball_summary_text_chars.4bpp`, `ereader/text.4bpp`,
  `debug_ascii_font.4bpp` + tilemaps/palettes associés.
- **Tilemaps où le texte est incrusté** (`high_score_table_text_tilemap.bin`,
  `field_select/*_tilemap.bin`, `ereader_text_tilemap.bin`).

Tout le reste (board art, portraits sauf exception, sons) est **langue-neutre** →
reste dans le tier A embarqué.

### 5.2 Couture dans le jeu (`lang_data`) — B2b

- Les familles textes/art traduits lisent via des **buffers `lang_data`**
  initialisés au boot : défaut = copie des données embarquées anglais (bit-exact,
  comportement actuel **inchangé** sans pack).
- Le chargeur remplit ces buffers depuis le pack sélectionné (SD, même convention
  de chemin que les données port). Chargement unique au boot ou au changement de
  langue — pas de hot-swap.
- **Choix de langue** : langue système 3DS (`osGetSystemLanguage`, ex.
  `upstream/3ds-examples/get_system_language`) + surcharge en jeu.
- ⚠️ couture dans le code jeu (dex/e-reader/titres) — à faire **avant** B3, en
  dehors des sessions de stabilisation visuelle (ne pas mélanger les régressions).

### 5.3 Pourquoi « pack » et non « par fichier »

Les textes EU référencent des **offsets dans la feuille de glyphes** (u16) : une
feuille EU + des textes USA = texte illisible. Art + feuille + textes dérivent
d'une même ROM → un fichier par langue, atomique, vérifié par CRC (§3).

## 6. Séquencement Partie B (après les items visuels, cf. TODO)

| Étape | Contenu | Dépend de | Doc |
|---|---|---|---|
| **B0** | `upstream.lock` + `rom_profiles.toml` + chargeur strict (~150 l.) | — | `05` M1 |
| **B1** | Pipeline IPS build-time + `classify_ips.py` (~250 l.) | B0 | `05` M2 |
| **B2** | `build_asset_index.py` + générateur de recettes + hook `build.sh` + engine ABI (~350 l.) | B0 | 06 §3-4 |
| **B2b** | Couture `lang_data` (buffers + chargeur, fallback anglais) — testable avec un pack bidon, **indépendant de l'EU** | — | 06 §5.2 |
| **B3** | Extraction EU (banques de texte + art) → génération des 5 packs + sélection langue | B2, B2b, `07` | `07` |
| **B4** | Squelette `mods/` (doc seule) | B0 | `05` M4 |

B0/B1/B2 se testent **sans console** : rebuild → CRC/ABI en sortie de build.