# 05 — ROM identity, mods & IPS patches

*Doc "Part B" subject 1 — modified/extended in session 2026-10-30.*
*Companion: `06-donnees-recettes-langues.md` (data/languages layer),*
*`07-extraction-eu-gbarecomp.md` (EU extraction).*

## 1. Starting state

- The build **consumes no ROM**: assets generated from the decomp's PNG/WAV
  (gbagfx/wav2agb); the USA ROM (`sha1 9fec81ce…`) serves only as an oracle.
- The port is **recompiled from the decomp**: the ROM's ARM code **does not exist**
  in our binary — a direct consequence for the scope of IPS patches.
- **B0 + B1 DELIVERED (F1 campaign, 2026-10-30)**:
  - `platform/common/port/upstream.lock` — decomp pinned (commit
    `33ad42e8…`) + built ROM == USA oracle, verified at launch of
    **every** target of `build.sh` (except `clean`) via
    `rom_identity.py check`;
  - `platform/common/port/upstream_eu.lock` — **S2 (2026-11-09)**: EU decomp
    pinned (commit `29ae6f4c…`, `upstream/pokepinballrsEU`, `make compare`
    byte-exact == `rom.EU` `b8b7881e…` verified) — **source of truth for
    data/languages** (`07` §0); same strict verification at every build,
    oracle declared in the lock (`oracle = "EU"`);
  - `platform/tools/rom_identity.py` — strict loader for both locks
    (strict schema + SHA-1) + dump resolution (`roms/` first,
    repo root as fallback); the dex/languages/index tools go through it;
  - `platform/common/port/rom_profiles.toml` — append-only `mod.*` table
    (base/patch/output in SHA-1 + **declared verdict**, §3);
  - `platform/tools/apply_rom_patch.py` — IPS **and BPS** pipeline on a
    copy, cache `build/rom-patches/<patch_sha1>/`, source and patch
    **never rewritten**, output re-verified by SHA-1 at every reuse;
  - `platform/tools/classify_ips.py` — metrics auditor (§3).
- `patches.json` remains the **source** patch file (94), distinct
  from the ROM patches.

## 1.bis Runtime (PLAYER lane, 2026-12)

The build-time gates above still apply to rebuilding the port. In a PLAYER build
the embedded GBA data objects become zero-filled stubs and the console refills
them from the player's own ROM at boot (`sdmc:/3ds/pinball/rom.gba`). Identity is
then checked **on the console**: exact file size + game code at 0xAC (`BPPP` EU,
`BPPE` USA, matching the built base) + strict SHA-1 of the raw file. A mismatch
shows an error screen instead of starting the game.

An optional same-basename `rom.ips` sidecar is applied generically over the
genuine base image; the patched hash triggers an informational note for known
mods (PLUS, DX) or "unknown patch accepted". **BPS is unsupported** (`rom.bps`
is rejected), and an IPS that changes the ROM size cannot be represented — see
the `shortcut:` note in `platform/3ds/source/rom_loader_3ds.c`.

## 2. Studied references (`upstream/`, sessions 2026-10-29 / 2026-10-30)

### 2.1 emerald-3ds — 4 pillars

| Pillar | Mechanism |
|---|---|
| Pinned upstream | `upstream.lock`: exact git commit + ROM SHA-1 + `[pack] schema`. `tools/bootstrap.py`: `git fetch --depth 1 <commit>` → `git apply` of the patches (lexicographic order, SHA-256 digest for re-patching) → port overlay → build. |
| Patch stack | 56 diffs `patches/pokeemerald/00NN-*.patch`, **append-only**, exported by topic from the bootstrapped tree (`git diff` vs pinned commit, tool `public_export.py` — ⚠️ absent from the checkout: keep it in-tree if we draw on it). |
| Data = recipes | **No game data in the 3DSX.** `emerald3ds.recipe` describes each file in ops `C` copy / `F` fill / `Z` LZ77 / `R` bit remap / `L` literals + CRC-32/file; the builder (desktop/web, on the player's machine) replays the ops on **their ROM** → `emerald3ds.pak`, verified by an **engine ABI** (CRC digest over `path+size+crc` of all files) against `romfs:/engine/abi.bin`. Literals capped and ranked (`gen_recipe.py --max-literal`) — the ROM never travels. |
| Language = build variant | `GAME_LANGUAGE` compiled + one recipe per language; choice by SHA-1 of the player's ROM (`ROM_PROFILES = {BPEE, BPES, BPEF, BPEI}`), three-level refusal (builder, pak header, console). |

**Most importantly**: `README.md:169` — *"Other languages (German, Japanese) and **ROM hacks
are not supported**."*; `rom.py`: *"Patched, hacked or bad dumps are not
supported."* — **emerald-3ds has no IPS mechanism**: its answer to hacks is
refusal (at 3 SHA-1 verification levels).

### 2.2 gbarecomp — the only one handling IPS

- IPS/IPS32/BPS engine in **recomp-ui** (external), surface wired by
  `src/runtime/launcher_seam.h` via `RunOptions` (`runtime.h:287-297`):
  ```cpp
  bool launcher_enable_rom_patches = false;
  const char* launcher_source_rom_sha1 = nullptr;   // required source SHA-1
  const char* launcher_required_patch_sha1 = nullptr; // exact output SHA-1
                                                     // (translation build) ;
                                                     // null = open data-only
  ```
- **Cache `mods/rom-patches/`**: the patch is applied to a copy; the source
  ROM and the `.ips` file **are never rewritten**; `rom.cfg` memorizes the
  *source* to re-derive the patch at every launch (not the output as identity).
- Rule: **data-only = open output; code patch = corpus to regenerate**
  (an AOT build is tied to the code bytes of the target ROM).
- Hash-anchored identity: `[identity].sha1` per TOML, *one TOML per binary*,
  mixing TOMLs = hard error.

### 2.3 pokepinballrsEU — the EU decomp (integrated S2, 2026-11-09)

`upstream/pokepinballrsEU`: decompilation of the EU release (BPPP), **byte-exact
rebuild** (`make compare` == `b8b7881e…`, verified on our side), 848 functions
in C, **no binary blobs** — texts/tables of the 5 languages in source
(`data/src/*.inc`), per-language symbols (`_En/_Fr/…`), in-house diff/xref
tools (`tools/eu_port/`). Pinned in `upstream_eu.lock` (§1).

- **Role**: source of truth for EU data/languages (`07` §0) — replaces the
  M2 method (lift + US↔EU matching) and a large part of the M3 RE.
- **Not to be confused with** §2.2: it is a code base, not a patch
  executor; it involves no IPS mechanism.
- **Trust**: third-party repo (0★, no license displayed) → only the
  byte-exact verification + git pinning are authoritative; its code is never
  shipped, the packs remain extracted from the ROM.

## 3. Our 4 modules (structure validated, decisions extended 2026-10-30)

The modules are added **without touching** the game / GBA machine / host (`02`-`04`).

### M1 — ROM profile (B0): `platform/common/port/rom_profiles.toml`

```toml
[rom.USA]
sha1      = "9fec81ce2c5df589e0371a0bf2f92a5fe8db730b"
game_code = "BPPE"
size      = 8388608
oracle    = true

[rom.EU]
sha1      = "b8b7881eaa9856b5ada99078ad1053d31cb79827"
game_code = "BPPP"
size      = 16777216
langs     = ["EN", "FR", "DE", "ES", "IT"]
```

- **Append-only** table: any addition (Europe, revision, data hack) = one line.
- **Strict SHA-1, never a default acceptance**: mismatch → readable message
  ("modified/patched/hacked ROM not supported — clean dump required", the
  `rom.py` model from emerald), displayable in console.
- Also serves as the table of **per-segment deltas** EU↔USA (see `07` §3) for
  extraction validation.

### M2 — IPS pipeline (B1): `apply_rom_patch.py` + `classify_ips.py` — **delivered**

- Format: **IPS / IPS32 / BPS** applied to **a copy** of the baserom, cached
  in `build/rom-patches/<patch_sha1>/` (gbarecomp's `mods/rom-patches/`
  convention adapted to the build) — source and patch **never rewritten**.
- SHA-1 gates: **base** = `rom.*` profile (clean dump required); **patch** =
  `mod.*.patch_sha1`; **output** = `mod.*.output_sha1 + output_size`. An
  existing cache is re-verified before reuse, corrupted → re-applied (never
  silent reliability on the output).
- **The A/B/C verdict is not inferred automatically** — it is **declared** in
  `rom_profiles.toml` (`mod.*.verdict` + `verdict_note`, strict fields).
  Demonstrated on 2026-10-30: a byte measurement does not separate B from a C
  fork (the `.text` k-mers of DX are found in **higher** proportion than
  those of PLUS — 71 % vs 57 % — even though DX is the advertised fork). The
  class is a **semantic analysis** (provenance, author sheets, hack
  inconsistency without its code), frozen in TOML with its note.
- `classify_ips.py` = **auditor**: applies (SHA-1 gates included), then
  publishes the metrics that tool F2/F4 and checks consistency:
  - **layout**: 4 KiB blocks still at their offset → "preserved" (A) /
    "rebuilt" (B/C) — class A declared with rebuilt layout = `[!]`;
  - **content**: 2 KiB chunks of the base found in the output
    (same-offset/moved/absent) → feasibility of content-based extraction;
  - **code**: 8-byte k-mers of vanilla `.text` present (4-aligned index) →
    code volume retained for the S path;
  - info: IPS writes ∩ vanilla `.text`, ARM entry point.

| Class | Meaning | Handling |
|---|---|---|
| **A — data-only, layout preserved** | writes outside code, stable offsets | ✅ byte extraction (M3) |
| **B — data + rebuild** (rebuild, translations) | rebuilt content, recoverable content | ⚠️ content matching + per-segment recipes (`07`) + targeted S path if code |
| **C — code fork** | the hack is inconsistent without ITS code | ❌ source fork or nothing (documented, not promised) |

### M3 — Data extraction by offsets/recipes (B2)

See `06-donnees-recettes-langues.md` (tier C): recipes `{asset ↔ offset+size
+ CRC}` against the ROM (or patched ROM) — the extracted bytes **override** the
assets generated by the decomp.

### M4 — Source mods skeleton (B4) — **decision: documented only**

```
mods/<hack>/
  patches/*.patch    # stack of SOURCE patches against the pinned decomp (manual port)
  recipes/*.recipe   # recipes for extracting the hack's data
  README.md          # scope, class (A/B/C), status
```

**No work until a hack is explicitly prioritized** → condition **lifted for
PLUS** by the 2026-10-30 arbitration (§5): the `mods/plus_v1_1_6/` skeleton
serves as the container for the recipes (F2) and source patches (F4),
laid down with the first F2 deliverable. A **code** IPS will never be executed
— at best, it serves as a **specification** to port into source patches (the
`patches/pokeemerald/` model of emerald-3ds).

## 4. Honest scope & documented refusals

- ✅ **data-only** (graphics, palettes, tilemaps, texts, tables): direct if
  layout preserved (**A**), and also in **rebuild (B)** — the content matching
  of `07` finds the bytes at their new offset.
- ❌ **ARM code patches**: our executable is recompiled C, an instruction
  patch has no purchase.
- **Measurements corrected (2026-10-30) — the "class C" false positive of RS PLUS**:
  - older measurements: 96 813 records, ~15.2 MB written, extension 8 → 16 MB,
    entry point moved, 4 KiB block diff USA↔PLUS = **99.8 % of the first 8
    MB** → concluded "C — code+data rebuild";
  - **a fixed-offset diff does not prove a rewrite**: it only measures a
    **displacement**. By content: **91.8 % of the base's 2 KiB chunks are
    found in the PLUS ROM** (moved), intact blocks at their offset = 0.3 %
    → it is a **rebuild from the same decomp**, not an instruction patch.
    The entry point `0xEA00002E → 0xEA000031` = header growth, not pirate
    code (the `b start` still targets just after the header).
  - **DX, for its part, is a real fork**: source officially
    "built on the open-source **pret/pokepinballrs** decompilation"
    (romhacking.net, hack 10087) with "**full code rewrite**" declared by
    the author (audio engine 13 379 → 21 024 Hz, save format v3, intro/e-Reader
    removal, new minigames/menus) → inconsistent without its code.
  - **No public source fork** was found for either PLUS or DX (distributions
    as patches: Discord/HackDex/romhacking) → the S path goes through
    **targeted RE**, not a `git diff` of the mod.
  - **Current verdicts**: `mod.plus_v1_1_6` = **B**; `mod.dx_v1_2_1` = **C**
    (strict `verdict`/`verdict_note` fields of `rom_profiles.toml`).
- User decision (2026-10-29): priority to **data hacks / graphical tweaks /
  translations**. Arbitration (2026-10-30): **PLUS in full integration**
  (campaign F1-F5, §5); RS PLUS/DX remain "documented" at the plan
  level as long as the steps have not been passed.

## 5. Integration strategy (decided 2026-10-30)

Session arbitration: **target = PLUS v1.1.6 in full integration**, with no
public source (extraction + targeted RE). Three **cumulative** layers, not
alternatives — the "extraction by comparison with the pure US ROM" path is
layer D, it does not replace identity nor code porting:

| Layer | Principle | Scope | Status |
|---|---|---|---|
| **I — identity** (M1+M2) | strict SHA-1s, IPS/BPS pipeline, cache, verdicts | mandatory container | ✅ **F1 done** |
| **D — data** (M3) | patch applied → **content-based** extraction (EU method already proven: `07`, `09`) → tier C′ recipes against the patched ROM, bytes that **override** the generated assets | dex, sprites, portraits, cries, spawn tables, board art | **F2 ✅ 1st layer** (dex_extra + portraits pack, `extract_mod_packs.py`); F2.3 ▷ (13 modified assets) |
| **D+ — capacity patches** | engine constants overflowed by the mod (dex 205 → N, pools, ball tiers) stretched **in our own source patches**, vanilla bit-exact without the pack | unlocks bulky data | **F3 ✅ a** (dex 205→249, `MOD=` variant); F3b portraits ▷ |
| **S — code** (M4) | the patched ROM is a **rebuild of the same decomp** → **function-by-function** diff vs vanilla (map = name table: 215 bit-identical functions prove the reliability of the diff), porting by **targeted decompilation** (R1: Ghidra-assisted disassembly → re-typed C with our structs) + patch appended to `patches.json` | bonus boards, PokéNav, modes, dex logic | **F4/B3** (method R1 chosen 2026-10-31) |
| **R0 — execute the patched ROM** (recomp of gbarecomp/Pinball-NS type) | the mod's code runs as-is | everything… but **the 240×448 split exists only in our source wall** (94 logic/culling/camera patches) → to be re-implanted as **per-binary** hooks, and the PPU oracle / data injection disappear | ❌ ruled out for the boards (measured evaluation `03` §6) — documented as a separate "Pinball-NS GBA"-type project |

- **Verdicts**: PLUS = **B** → F2 + F3 then targeted F4; DX = **C** → fork,
  documented, not promised; future data hacks = **A** → immediate (D alone).
- **Selection mode**: **build variant per mod** — a mod containing code
  imposes its own binary (no runtime code loading), the multi-language runtime
  pack is only good for pure data (EU).
- **Dual code base (decision 2026-11-09, S2 → S3 executed)**: **the
  default build is EU** (`BASE=eu`, `build.sh` — natively multilingual, zero
  pack, game language screen); **US stays under `BASE=us`**: complete patch
  wall (161/0), `MOD=` variant (mandatory with `MOD=`), non-regression
  bench (`07` §0 detail S3, `upstream_eu.lock`). Unchanged rule:
  **no RE when the source exists** — read `upstream/pokepinballrsEU/`
  first (chars, tables, bank order, save structs).
- **Known constraints**: our 94 3DS patches touch the same board files
  as the mod (per-file merge rule from the first F4 item);
  mod updates invalidate the offset recipes → clean rejection by SHA-1
  then re-extraction (the content method survives moves).
- **Paid invariant (F3, 2026-10-31)**: `struct SaveData.pokedexFlags` lives
  in `struct Main` whose layout is **locked** (`_Static_assert`
  `spriteGroups@0x2F8` + `.ld` aliases hard-coded) → the dex SAVE stays
  anchored at 205 in mod variant (save compatibility preserved); the flags
  of added species = persistent UNSEEN, the EWRAM-only gPokedexFlags is the
  only stretchable one. Any growth of a `struct Main` field breaks the
  assembly aliases — never without re-aligning `spritegroup_aliases.ld` (F4).
- **Campaign estimate**: 8-12 sessions (F1 ✅, F2 ✅, F3a ✅, rest F2.3/
  F3b/F4/F5).
- **Re-launch boards-first (2026-10-31)**: user priority = the boards on two
  screens — the order becomes **B1 vanilla boards (already in the wall, zero
  RE) → B2 perf 60 → B3 PLUS boards (S/R1)**; the data items
  (F2.3, F3b, dex numbers) become side quests. See `01` §4 + `03` §6.

## 6. Deployment plan (status)

| Step | Content | ~Size | Depends on | Status |
|---|---|---|---|---|
| **B0** | `upstream.lock` + `upstream_eu.lock` (US/EU decomp commit + sha1 ROM + schema) + `rom_profiles.toml` (rom + **mod** + verdicts) + strict loader `rom_identity.py` + `build.sh` hook | ~200 l. | — | ✅ 2026-10-30 → **✅ 2026-11-09 (S2, dual EU upstream)** |
| **B1** | IPS/BPS pipeline (copy/cache, sha1 base/patch/output) + `classify_ips.py` (auditor) | ~400 l. | B0 | ✅ 2026-10-30 |
| **F2** | PLUS data extraction (tier C′ recipes against the patched ROM) | — | B1, `06`/`07` | ✅ 2026-10-31: `extract_mod_packs.py` + `plus_regions.toml` (sha1 gates) → pack `build/mod_packs/plus_v1_1_6/` (dex_extra 44 × 0x23C + portraits 255 × 768, anchored boundaries) + recipes `mods/plus_v1_1_6/recipes/` + **98.2 %** coverage. ▷ F2.3: 13 modified assets (anchoring), shiny-pals |
| **F3** | Capacity patches (dex/pools) — our own source patches | — | F2 | ▷ |
| **F3** | Dex capacity patches — `MOD=` variant (`patches_mod_plus.json` stack, `-DPORT_MOD_PLUS`, `rom_1.s` regenerated with pack incbin) | — | F2 | ✅ 2026-10-31: 108 patches/0, green mod ELF+3dsx, vanilla 94/0 bit-exact. ▷ F3b: portraits/pals/galleries extended |
| **F4** | S path: functional diff + targeted RE → source patches | — | F2/F3 | ▷ |
| **F5** | Gameplay parity (Azahar captures vs oracle) + final doc | — | F2-F4 | ▷ |
| **B4** | `mods/<hack>/` skeleton (recipes + source patches) | skeleton | B0 | ▷ triggered by F2 (PLUS prioritized, §3 M4) |

## 7. Mods & languages — layer to design (beta+, recorded 2026-11-09)

The beta runs on **BASE=eu** (natively multilingual). Community mods
(PLUS, DX, future ones) are built on the **US** decomp and carry EN text.
Three mechanisms to arbitrate before the mods campaign:

1. **Data (layer D)** — **base-agnostic from today**: content-based extraction
   (`extract_mod_packs.py`, SHA-1 gates on the **mod's** ROM)
   does not depend on our build base. The extracted bytes override the
   assets of both bases alike. Nothing to do.
2. **Capacity/code (F3/F4)** — written today against the **US text**
   (`patches_mod_plus.json`): each mod stack will have to gain its **`eu`
   variants** (mechanism proven by S3: jumps + generated variants, `patches.json`
   dual-tree). **R5 (2026-11-17): the PLUS stack runs on BOTH bases** — its
   patterns match the two trees verbatim (EU: 162 applied / 26 skipped /
   0 failures), the EU dex entries are synthesized by `gen_mod_dex_eu.py`
   (EN text in every language slot) and the portrait anchors are identical;
   the `MOD= requires BASE=us` guard is **lifted** (`build.sh`, plus the
   `regions_<mod>.toml` / `patches_mod_<mod>.json` / `classify_ips.py --gate`
   conventions — `platform/tools/README_mod.md`). The patch wall is now complete on both
   bases (S3: 135+8 on EU) → the S/R1 path (boards, mod code) can
   target either; the mods' functional diffs remain computed
   against US (the scene's common reference, cf. 215 bit-identical fct).
3. **Mods text (layer to design)**: in the native EU base, the
   text brought by a mod (dex names, menus, art) arrives in EN — no
   FR/DE/… translation for added content. Two options:
   - **a) "mod text" pack** (`lang_data` pattern revived, `06` §5.2):
     buffers + per-language pack, **fallback = the mod's EN text**; cost:
     re-enable the loader in EU base for only the symbols touched by
     the mod;
   - **b) simple 1.0**: mod variant = `BASE=us` (pure EN, zero work),
     the multilingual EU stays the vanilla variant.
   **Decision taken at the first beta mod (PLUS, R5 2026-11-17): a's
   fallback, at data level** — `gen_mod_dex_eu.py` synthesizes the mod's EU
   entries with the EN text duplicated into every language slot (no loader
   re-enabled, no translation); the PLUS title art is applied to all 5 EU
   language variants for the same reason. Option b is dead: `BASE=eu MOD=`
   builds and boots. A real per-language "mod text pack" (option a proper)
   supersedes this when a mod ships non-EN content.

**Scope of this doc**: identity + IPS + taxonomy + mods. The data layer
(ops, CRC, ABI): `06`. EU extraction: `07`.
