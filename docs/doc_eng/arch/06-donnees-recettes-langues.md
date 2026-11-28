# 06 — Data layer: recipes, engine ABI, runtime languages

*Doc "Part B" topic 1/2 — validated with the user in session 2026-10-30.*
*Companion: `05-rom-identite-mods-ips.md` (identity/IPS), `07-extraction-eu-gbarecomp.md` (EU extraction).*

## 1. Decisions (2026-10-30)

| Topic | Decision |
|---|---|
| Data model | **Build-time + ABI hybrid**: base assets embedded (build without ROM, current state preserved); optional ROM extraction **at build time**; but **recipe format + emerald-3ds engine ABI adopted right now** → future migration to `.pak` on the player side = transport change, not a rewrite. |
| EU languages | **Runtime multi-language packs**: a single build; the packs (texts + translated art) are data files loaded at runtime; fallback = bit-exact embedded English. |
| EU source of truth **(S2, 2026-11-09)** | EU decomp `upstream/pokepinballrsEU` (byte-exact `b8b7881e…`, pinned in `upstream_eu.lock`): charmap, per-language tables, bank order, save structs — **the packs remain extracted from the ROM**, the source serves as map and truth (`07` §0); no RE when the source exists. |
| IPS code mods | **Documented skeleton only** (`mods/<hack>/`, `05` §M4) — no work until it becomes a priority. |

## 2. Data in 3 tiers

| Tier | Content | When | ROM required? |
|---|---|---|---|
| **A — default** | assets generated from the decomp (PNG/WAV → gbagfx/wav2agb), `.incbin` | always | no |
| **B — extraction** | ROM bytes from a profile (EU, data hacks) **override** tier A files | optional build | yes (profile) |
| **C — IPS** | same as B but against the **patched** ROM (cache `build/rom-patches/`, source never rewritten) | optional build | yes + `.ips` |

- The override happens **between `build_assets` and `assemble_data`** in
  `platform/tools/build.sh`: the decomp's `.incbin` resolve their paths from the
  tree — a private *asset root* where the extracted bytes replace the generated
  files suffices (interception point to define in B2).
- The decomp remains the bit-exact base for **everything the hack/the EU ROM
  has not touched**.

## 3. Recipe format (emerald-3ds model, `builder/emerald3ds_builder/recipe.py`)

Each data file = `{path, size, crc32, ops}` applied left to right:

| Op | Meaning |
|---|---|
| `["C", rom_offset, length]` | copy from the ROM |
| `["F", byte, length]` | fill |
| `["L", literal_offset, length]` | literals (outside the ROM: pointers, port data) |
| `["Z", rom_offset]` | GBA LZ77 (BIOS 0x10) — targets the decomp's `*.lz` |
| `["R", rom_offset, …]` | record copy with bit remapping (agbcc ↔ GCC layout) — to evaluate: our decomp = same compile chain as the USA, perhaps useless here |

- **Verification by construction**: `len(data) == size` and `zlib.crc32(data) ==
  crc` at every rebuild — otherwise error.
- **engine ABI**: CRC digest over `path+size+crc` of **all** data files in the
  build, stored in the binary (`abi.bin`). Any divergence between extraction
  and binary beyond expectation = **explicit failure**, never a silent crash.
  This is the hybrid lock: the embedded binary and the generated recipes must
  agree.

## 4. Recipe generation — `build_asset_index.py`

1. Index each asset generated from the decomp
   (`.4bpp/.1bpp/.8bpp/.gbapal/.lz/.bin`, ≥ 256 bytes) and search for it
   **bit-identical** in the target ROM → table `{asset → (offset, size, crc)}`.
   **Measured: 1435/1476 = 97.2 % auto-matchable** EU↔USA at constant delta per segment (see `07` §3).
2. Unmatched remainder (translated texts, restructured tables) → **read in the
   EU source** (`upstream/pokepinballrsEU`, `07` §0) then located in the ROM
   (anchor/stride); M2/M3 = fallback for ROMs without a source.
3. One `Z` op for assets stored as LZ77 in the ROM (13 files `*_board_bg_tiles`).
4. Self-verified recipe (§3) + entry in the ABI.

## 5. Language layer — runtime packs

### 5.1 Pack content = a coherent set

A FR pack (…) contains **the whole translated content at once** — never partial:

- **Glyph sheet** (`pokedex/text_glyphs.4bpp` — the EU enlarges the sheet for
  accents) + **encoded texts** (`s16` u16 = glyph offset | width;
  dex `.dexName/.dexCategory/.dexText`, e-reader).
- **Pre-rendered text art** (the 28 "translated" assets measured EU — list in
  `07` §4.1): `titlescreen/sprites_*.4bpp`, `titlescreen_bg.8bpp/.gbapal`,
  `high_score/text.4bpp`, `field_select/window_tiles.4bpp`,
  `end_of_ball_summary_text_chars.4bpp`, `ereader/text.4bpp`,
  `debug_ascii_font.4bpp` + associated tilemaps/palettes.
- **Tilemaps with the text baked in** (`high_score_table_text_tilemap.bin`,
  `field_select/*_tilemap.bin`, `ereader_text_tilemap.bin`).

Everything else (board art, portraits bar exceptions, sounds) is
**language-neutral** → stays in the embedded tier A.

### 5.2 Sewing into the game (`lang_data`) — B2b

- The translated text/art families read through **`lang_data` buffers**
  initialized at boot: default = copy of the embedded English data (bit-exact,
  current behavior **unchanged** without a pack).
- The loader fills these buffers from the selected pack (SD, same path
  convention as the port data). Single load at boot or on language change —
  no hot-swap.
- **Language choice**: 3DS system language (`osGetSystemLanguage`, e.g.
  `upstream/3ds-examples/get_system_language`) + in-game override.
- ⚠️ sewing into the game code (dex/e-reader/titles) — to do **before** B3,
  outside of visual stabilization sessions (do not mix regressions).

### 5.3 Why "pack" and not "per file"

EU texts reference **offsets in the glyph sheet** (u16): an EU sheet + USA texts
= unreadable text. Art + sheet + texts derive from a same ROM → one file per
language, atomic, CRC-verified (§3).

## 6. Part B sequencing (after the visual items, cf. TODO)

| Step | Content | Depends on | Doc |
|---|---|---|---|
| **B0** | `upstream.lock` + `rom_profiles.toml` + strict loader (~150 l.) | — | `05` M1 |
| **B1** | Build-time IPS pipeline + `classify_ips.py` (~250 l.) | B0 | `05` M2 |
| **B2** | `build_asset_index.py` + recipe generator + `build.sh` hook + engine ABI (~350 l.) | B0 | 06 §3-4 |
| **B2b** | `lang_data` sewing (buffers + loader, English fallback) — testable with a dummy pack, **independent of the EU** | — | 06 §5.2 |
| **B3** | EU extraction (text banks + art) → generation of the 5 packs + language selection | B2, B2b, `07` | `07` |
| **B4** | `mods/` skeleton (doc only) | B0 | `05` M4 |

B0/B1/B2 test **without a console**: rebuild → CRC/ABI at build output.
