# SESSION R5 — Mods & IPS: first mod end to end (startup prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisites: milestones
> 0.6+0.7 delivered.** General framework: `docs/arch/05` §5-7 (layers I/D/D+/S/R0,
> "Mods & languages"), `06` (recipes/ABI).

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**). This
session runs the **lane R5 — mods/IPS** (`docs/arch/11-roadmap-beta.md`,
milestone 0.8): get **RS PLUS v1.1.6** (class B, IPS patch applied
on the US ROM, already cached in `build/rom-patches/5eb14d61…/plus_v1_1_6.gba`)
running end to end **in the default EU build if possible**, otherwise as a
clean `MOD=` variant (BASE=us) — and harden the multi-mod support.

### Project status (30 s)

- BASE=eu default; the PLUS data is already extracted (F2:
  `extract_mod_packs.py` + `plus_regions.toml` → dex_extra pack 44 species +
  255 portraits, 98,2 % coverage); the `MOD=plus_v1_1_6` variant (F3a)
  is green **in BASE=us** (dex 205→249, save anchored at 205, cries/eggs bounded).
- `MOD=` today requires `BASE=us` (hard guard in `build.sh`) — the 14 edits
  of `patches_mod_plus.json` target the US text.
- Declared verdicts: PLUS = **B** (rebuild), DX = **C** (fork, not promised).

### Mandatory reading (order)

1. `docs/arch/05` §5-7 (strategy, **§7 = the plan of this lane**),
   `docs/arch/06` §3-4 (recipes, engine ABI) ;
2. Existing tools: `platform/tools/{apply_rom_patch.py, classify_ips.py,
   extract_mod_packs.py, gen_mod_rom1.py, plus_regions.toml}`,
   `platform/common/port/{patches_mod_plus.json, rom_profiles.toml}`,
   `mods/plus_v1_1_6/` ; build: case MOD (`build.sh:60-71`),
   `gen_spritegroup_aliases.py` ;
3. **Known gaps** (audit 2026-11-09): (a) F3b — pack `mon_portraits.bin`
   extracted but **never incbinned**, portrait palettes not extracted
   (separate block, US @0x39AB8C, to anchor in the PLUS ROM), pointer tables
   `gMonPortraitGroupPals/Gfx` 14→17 (`data/rom_2.s:16491/16534`
   US), species/15 % 15 indexing → **OOB read** if species ≥210 on the
   board side; (b) F2.3 — the 13 modified assets neither extracted nor
   overridable (no asset-root interception point in `build.sh`, promised
   in `06` §2); (c) multi-mod hard-coded (mono case, mono regions,
   `classify_ips.py` never gated).

### R5 specification

1. **F3b first** (OOB prerequisite): extract the portrait pals from the PLUS
   ROM (anchor), incbin the pack, extend the 2 tables 14→17 via patches
   (`gen_mod_rom1.py` generic or a 2nd incbin), verify vanilla bit-exact ;
2. **F2.3**: extract the 13 modified assets (anchoring per sub-block —
   head/tail method already written in `extract_mod_packs.py`) + create the
   **asset-root interception point** in `build.sh` (override of
   the `.incbin` between build_assets and assemble_data — `06` §2) ;
3. **`eu` variants of the MOD stack**: apply the S3 mechanism (jumps +
   generated variants) to `patches_mod_plus.json` → if green, lift the
   `MOD=` requires `BASE=us` guard and validate PLUS **on the EU base** (dex 249 +
   EU languages — check `gLangSpeciesInfo`/language tables against the 44
   added species: native EU has NO pack layer, decide with
   `05` §7.3: EN names for the mod species while waiting for the "mod text
   pack") ;
4. **Multi-mod hardening**: convention `platform/tools/regions_<mod>.toml`
   (or table), generic `build.sh` case (name → stack+macro+regions),
   `classify_ips.py` gating the build on any `mod.*`, `gen_mod_rom1`
   conventions written (tools README) ;
5. If time allows: skeleton `mods/<hack>/` (05 §M4) filled in for
   PLUS (recipes + source patches documented).

### Validation / deliverables

`MOD=plus_v1_1_6` green **on both bases** (or a documented verdict if the
EU side reserves it), vanilla 161/0 intact, OOB portraits fixed (test: catch a
species ≥210 → correct portrait/name/cry), docs (`11` R5 ✅, `05` §7 status,
`06`, TODO/HANDOFF), commit + ff master. Negative scope: no DX
(class C — refusal documented), no "mod text pack" (separate decision),
no mod boards (S/R1 path, lane later).

---
*(Generated 2026-11-09 — `7039c95`.)*
