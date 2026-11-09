# SESSION R5 — Mods & IPS : premier mod de bout en bout (prompt de démarrage)

> **Ce fichier EST le premier prompt de la nouvelle session.** Copier le bloc
> ci-dessous tel quel dans une session OpenCode neuve. **Prérequis : jalons
> 0.6+0.7 livrés.** Cadre général : `docs/arch/05` §5-7 (couches I/D/D+/S/R0,
> « Mods & langues »), `06` (recettes/ABI).

---

## Le prompt à coller

Tu es senior dev sur le port 3DS de Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branche **eu-integration**). Cette
session exécute la **lane R5 — mods/IPS** (`docs/arch/11-roadmap-beta.md`,
jalon 0.8) : faire tourner **RS PLUS v1.1.6** (classe B, patch IPS appliqué
sur la ROM US, déjà en cache `build/rom-patches/5eb14d61…/plus_v1_1_6.gba`)
de bout en bout **dans le build EU par défaut si possible**, sinon en
variante `MOD=` propre (BASE=us) — et durcir le multi-mod.

### État projet (30 s)

- BASE=eu défaut ; la data PLUS est déjà extraite (F2 :
  `extract_mod_packs.py` + `plus_regions.toml` → pack dex_extra 44 espèces +
  portraits 255, couverture 98,2 %) ; la variante `MOD=plus_v1_1_6` (F3a)
  est verte **en BASE=us** (dex 205→249, save ancré 205, cri/œufs bornés).
- `MOD=` exige aujourd'hui `BASE=us` (garde dure `build.sh`) — les 14 edits
  de `patches_mod_plus.json` visent le texte US.
- Verdicts déclarés : PLUS = **B** (rebuild), DX = **C** (fork, pas promis).

### Lecture obligatoire (ordre)

1. `docs/arch/05` §5-7 (stratégie, **§7 = le plan de cette lane**),
   `docs/arch/06` §3-4 (recettes, engine ABI) ;
2. Outils existants : `platform/tools/{apply_rom_patch.py, classify_ips.py,
   extract_mod_packs.py, gen_mod_rom1.py, plus_regions.toml}`,
   `platform/common/port/{patches_mod_plus.json, rom_profiles.toml}`,
   `mods/plus_v1_1_6/` ; build : case MOD (`build.sh:60-71`),
   `gen_spritegroup_aliases.py` ;
3. **Gaps connus** (audit 2026-11-09) : (a) F3b — pack `mon_portraits.bin`
   extrait mais **jamais incbiné**, palettes portraits non extraites
   (bloc séparé, US @0x39AB8C, à ancrer dans la ROM PLUS), tables de
   pointeurs `gMonPortraitGroupPals/Gfx` 14→17 (`data/rom_2.s:16491/16534`
   US), indexation species/15 % 15 → **OOB read** si espèce ≥210 côté
   board ; (b) F2.3 — les 13 assets modifiés ni extraits ni surchargeables
   (pas de point d'interception asset-root dans `build.sh`, promis `06` §2) ;
   (c) multi-mod codé en dur (case mono, regions mono, `classify_ips.py`
   jamais gate).

### Spécification R5

1. **F3b d'abord** (préreux OOB) : extraire les pals portraits de la ROM
   PLUS (ancre), incbiner le pack, étendre les 2 tables 14→17 via patches
   (`gen_mod_rom1.py` générique ou 2e incbin), vérifier vanilla bit-exact ;
2. **F2.3** : extraire les 13 assets modifiés (ancrage par sous-bloc —
   méthode tête/queue déjà écrite dans `extract_mod_packs.py`) + créer le
   **point d'interception asset-root** dans `build.sh` (override des
   `.incbin` entre build_assets et assemble_data — `06` §2) ;
3. **Variants `eu` de la pile MOD** : appliquer le mécanisme S3 (sauts +
   variants générés) à `patches_mod_plus.json` → si vert, lever la garde
   `MOD=` exige `BASE=us` et valider PLUS **sur base EU** (dex 249 +
   langues EU — vérifier `gLangSpeciesInfo`/tables langues vs les 44
   espèces ajoutées : l'EU native n'a PAS de couche pack, décider avec
   `05` §7.3 : noms EN pour les espèces du mod en attendant le « pack
   mod text ») ;
4. **Durcissement multi-mod** : convention `platform/tools/regions_<mod>.toml`
   (ou table), case `build.sh` générique (nom → pile+macro+regions),
   `classify_ips.py` gate du build sur tout `mod.*`, conventions
   `gen_mod_rom1` écrites (README outils) ;
5. Si le temps le permet : squelette `mods/<hack>/` (05 §M4) rempli pour
   PLUS (recettes + patches source documentés).

### Validation / livrables

`MOD=plus_v1_1_6` vert **aux deux bases** (ou verdict documenté si l'UE
réserve), vanilla 161/0 intact, OOB portraits corrigé (test : capturer une
espèce ≥210 → portrait/nom/cri corrects), docs (`11` R5 ✅, `05` §7 état,
`06`, TODO/HANDOFF), commit + ff master. Périmètre négatif : pas de DX
(classe C — refus documenté), pas de « pack mod text » (décision séparée),
pas de boards du mod (voie S/R1, lane plus tard).

---
*(Généré 2026-11-09 — `7039c95`.)*
