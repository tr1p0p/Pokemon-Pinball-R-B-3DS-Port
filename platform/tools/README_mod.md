# MOD variants — multi-mod conventions (lane R5)

A mod build is `BASE=<base> MOD=<name>` where `<name>` is a `mod.<name>`
profile in `rom_profiles.toml` (verdict + base/patch/output SHA-1 gates).
`build.sh` derives every file by convention:

| Artifact | Convention |
|---|---|
| patch stack (C + data) | `platform/common/port/patches_mod_<name>.json` |
| region gates (packs) | `platform/tools/regions_<name>.toml` |
| asset overrides (spec) | `platform/tools/plus_assets.toml` (per-mod, when assets are extracted) |
| C macro injected | `-DPORT_MOD_<first token of <name>, UPPERCASE>` (e.g. `plus_v1_1_6` → `-DPORT_MOD_PLUS`) |
| packs | `build/mod_packs/<name>/` + `manifest.json` + `assets_manifest.json` |
| overrides | `build/mod/overrides/<decomp path>` (materialized at build) |
| recipes | `mods/<name>/recipes/*.json` |

The C-side hooks (species caps, dex list, save anchoring…) live INSIDE the
patch stack as `#ifdef PORT_MOD_…` insertions — the injected macro carries no
C code of its own, so a new mod only adds its stack + regions file.

Pipeline per MOD build (build.sh order):
1. `rom_identity.py check` — base/patch dumps + profile SHA-1 (B0);
2. `classify_ips.py --gate <mod>` — the name is a classified `mod.*` profile;
3. `apply_rom_patch` (via `extract_mod_packs.py`) — re-applies the IPS and
   revalidates every region by content (boundaries + decoding): any ROM shift
   = explicit error, never a silent stale pack;
4. `extract_mod_assets.py <mod>` (manual/refresh, not per-build) — anchored
   byte-slices of the modified assets (F2.3);
5. `gen_mod_rom1.py <mod> [us|eu]` — regenerates `build/mod/data/rom_1.s`:
   US = dex pack `.incbin` insert; EU = `gen_mod_dex_eu.py` synthesized
   EU-format entries (EN text in every language slot — 05 §7.3 fallback);
   both = portrait includes replaced by generated 17-group blocks (`.incbin`
   slices of the packs; group = `per × stride` bytes, gfx 15×768, pals
   16×32 — measured on PLUS: vanilla groups are contiguous in the decomp
   build, the original-ROM `@` gaps in the .inc comments are documentation
   only);
6. `gen_mod_assets.py <mod> [us|eu]` — materializes `plus_assets.toml`
   overrides (hatch: PLUS 224 B head + vanilla tail → 416 B, layout-neutral)
   and rewrites each `.incbin` to its override (carrying `.inc` copied under
   `build/mod/data/` once, `.include` repointed). EU applies PLUS art to all
   5 language variants (all size-verified 1:1).

`classify_ips.py [mod…]` (no `--gate`) stays the slow verdict audit
(layout/content/code mobility) feeding the `verdict_note` in rom_profiles.

shortcut: portrait regeneration is PLUS-shaped (17 groups, two known packs);
a mod with different portrait layout needs gen_mod_rom1.py extension.
