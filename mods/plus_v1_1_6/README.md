# mods/plus_v1_1_6 — Pokémon Pinball: Ruby & Sapphire PLUS v1.1.6

**Classe B** (verdict déclaré `rom_profiles.toml`) — rebuild data+code modéré :
extraction par contenu (couche D) + voie S ciblée (F4). Campagne = `docs/arch/05` §5.

- base   : `rom.USA` sha1 `9fec81ce…`
- patch  : `mods/PokemonPinballRSPlus-v1.1.6.ips` sha1 `5eb14d61…`
- sortie : sha1 `edba55cdc84c…` — **image d'oracle locale, jamais distribuée**
  (cache `build/rom-patches/`, source et patch jamais réécrits)

## recipes/ — générées par `platform/tools/extract_mod_packs.py` (rejouables)

| recette | contenu | gate |
|---|---|---|
| `dex_extra.json` | 44 entrées des espèces ajoutées, format US `struct PokedexEntry` (0x23C) | `plus_regions.toml` (sha1 sortie) + décodage glyphes + frontière |
| `mon_portraits.json` | bloc 255 × 768 o = 210 portraits vanilla (5 modifiés : `question_mark` + 207-210) + 45 neufs | tête = portrait vanilla bit-exact, queue = ancre post-bloc US |

Sortie : `build/mod_packs/plus_v1_1_6/` + `manifest.json {path, size, crc32}`
(contrat `06` §6, même forme que les lang packs).

## Mesures (2026-10-30/31)

- couverture assets décomp → PLUS : **98,2 % bit-identiques** + 13 stockés LZ,
  **0 introuvable**, 13 modifiés (UI dex sprites/pal, titrescreen ×5,
  portraits 207-210 + question_mark, hatch group5 pal) → candidats override **F2.3**
  (ancrage par sous-bloc — le bit-exact ne les trouve pas, ils sont modifiés).
- bloc dex vanilla 205 déplacé intact @ `0x70C0C` (delta +0x14358) ; table
  ajoutée @ `0x900A20`.
- 44 entrées dex ajoutées vs 45 portraits apposés (le slot `question_mark`
  est réutilisé / formes doubles) — réconciliation en F3/F4, sans impact sur
  l'extraction.
- « shiny » = palettes de variantes : localisation REPORTÉE (F2.3/F4).

## Statut

- **F1** ✅ identité + pipeline IPS/BPS + verdicts
- **F2** ✅ pack dex_extra + portraits (première couche D, ci-dessus)
- **F3a** ✅ variante `MOD=plus_v1_1_6 ./platform/tools/build.sh all` :
  pile `patches_mod_plus.json` (14 edits), `gen_mod_rom1.py` (incbin dex
  extra dans rom_1.s), dex 205→249, boot Azahar OK, vanilla 94/0
  bit-exact. **Save dex ancré 205** (struct Main verrouillée, alias
  spriteGroups@0x2F8 — voir arch/05 §5) : flags des espèces ajoutées =
  UNSEEN persistants ; cri/oeufs bornés vanilla jusqu'à F4.
- **F2.3** ▷ 13 assets modifiés ; **F3b** ▷ blocs portraits/pals/galeries
  étendus dans le build mod (sans cela : placeholder pour les nouvelles
  espèces) ; **portage code** ▷ re-lané : le boards = **lane B3** de
  l'archi (`arch/01` §4, `arch/03` §6) via décompilation ciblée (R1) ;
  dex/PokéNav = side quests ; **F5** ▷ parité.
- `patches/` : pile de patches SOURCE contre le décomp pinné (port à la main,
  modèle `patches/pokeemerald/`) — s'ouvre au premier item F4.
