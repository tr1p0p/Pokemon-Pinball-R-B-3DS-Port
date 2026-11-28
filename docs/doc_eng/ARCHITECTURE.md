# Architecture — 3DS Port of Pokémon Pinball (Ruby & Sapphire)

*Index document — refactored in session 2026-10-30: each building block of
the architecture has its own file in `docs/arch/`. This file = project map.*
*References: `docs/PLAN.md` (decisions D1-D13), `docs/TODO.md` (tracking),*
*`docs/PRATIQUES.md` (code rules), `docs/HANDOFF.md` (session handoff).*

## 1. The project in one sentence

**Native 3DS port** (not an emulator): the pret decompilation of `upstream/pokepinballrs`
is recompiled for the ARM11; the `platform/` layer replaces the GBA hardware
(memory, DMA, inputs, Pica200 GPU rendering) and composes the 240×448 table on the 2
3DS screens (split at Y=232).

## 2. Document map

| Doc | Building block |
|---|---|
| [`arch/01-vision-et-decisions.md`](arch/01-vision-et-decisions.md) | Vision, principles, decisions D1-D13, invariants, work order |
| [`arch/02-jeu-overlay-patchs.md`](arch/02-jeu-overlay-patchs.md) | The game: decomp → overlay → `patches.json` (94 subs), layout invariants |
| [`arch/03-memoire-split-board.md`](arch/03-memoire-split-board.md) | GBA machine: `gba_mem`/`gba_ram`, split board, absolute world, parks, culling, NoSplit |
| [`arch/04-rendu-presentation.md`](arch/04-rendu-presentation.md) | Frame pipeline, native GPU rendering (Axe R), VirtuaPPU fallback, presentation, perf |
| [`arch/05-rom-identite-mods-ips.md`](arch/05-rom-identite-mods-ips.md) | **Part B/1**: ROM identity (SHA-1 profiles), IPS pipeline, hack taxonomy, source mods |
| [`arch/06-donnees-recettes-langues.md`](arch/06-donnees-recettes-langues.md) | **Part B/2**: data layer (tiers A/B/C), recipes, engine ABI, runtime languages, B0-B4 sequencing |
| [`arch/07-extraction-eu-gbarecomp.md`](arch/07-extraction-eu-gbarecomp.md) | **Part B/3**: EU ROM extraction by gbarecomp decompilation vs US base (measurements + workflow) |
| [`arch/08-etat-dette-et-outils.md`](arch/08-etat-dette-et-outils.md) | State, session log, open debt, tools |
| [`arch/09-session-2026-10-30-extraction-eu.md`](arch/09-session-2026-10-30-extraction-eu.md) | **Session 2026-10-30 (Part B)**: EU extraction done → 5 language packs generated, tools, EU structures measured, hypotheses, **B2b integration plan** |
| [`arch/10-plan-couverture-traductions-eu.md`](arch/10-plan-couverture-traductions-eu.md) | **Recovery plan**: actual EU translation coverage (banks per language), open bugs (corruption, species mixing, US/EU `.sav`), steps 1→5 — *largely superseded by the native EU base (S3)* |
| [`arch/11-roadmap-beta.md`](arch/11-roadmap-beta.md) | **ROADMAP 0.5 → 1.0** (2026-11-09): N3DS beta state, diagnostics (HOME crash fixed, grid artifact → R1 BG baking), JVPPBPort / pokepinballrsEU `pc/` assessments, lanes R0-R7 + milestones 0.6/0.7/0.8/0.9/1.0 |

## 3. The two halves of the project

**Part A — the port (status: ~95 % rendering stabilized, 30 FPS)**
Game code unchanged (overlay `02`) → GBA machine + split (`03`) → native GPU rendering
(`04`) with PPU fallback. *Declared priority 2026-10-31: **the boards on the
two screens** (D14,* `03` *§6) — order in progress:* **B1 vanilla boards on
split** (spheal/kecleon/dusclops + legends already compiled, field select L3,
Q6 BG3/frame) → **B2 perf 60 FPS** (measurement + BG baking, `04` §6) → **B3
boards PLUS** (targeted decompilation); side quests: dex numbers, save
persistence, N1 shop, straddle, R4 blend, A7 HUD, sound — tracked in
`docs/TODO.md`.

**Part B — ROM management, mods & languages (started 2026-10-30, F1-F3a
shipped; mod code is ported via the B1-B3 lanes of Part A)**
Modules added **without touching** the game or rendering:

```
B0 ROM identity (strict rom_profiles.toml, upstream*.lock US+EU)   → 05 §M1   [✅ 2026-10-31: upstream.lock + rom_identity.py hook build.sh → ✅ 2026-11-09 S2: upstream_eu.lock, EU decomp = source of truth 07 §0]
B1 build-time IPS/BPS pipeline + classify_ips (verdicts A/B/C)  → 05 §M2   [✅ 2026-10-31: apply_rom_patch.py + classify_ips.py]
B2 recipe extraction + engine ABI (hook build.sh)               → 06 §3-4   [PARTIAL: build_asset_index + recipes; remaining: hook build.sh + ABI]
B2b lang_data stitching (text/art buffers, English fallback)    → 06 §5.2   [✅ 2026-11-01: lang_data + language screen + packs in romfs → ℹ️ neutralized in EU base (S3): the game reads its 5 languages natively]
B3 EU extraction → 5 runtime language packs                     → 07        [✅ superseded by S3 (2026-11-09): build on the native EU decomp (BASE=eu, default) — translation bugs fixed at the root; the lang_data pattern remains available for the "mod text" packs (05 §7)]
B4 mods/<hack>/ skeleton (recipes + source patches)             → 05 §M4    [✅ skeleton opened for PLUS: mods/plus_v1_1_6/]
```

> **Part B state after sessions 2026-10-30/31**: the **PLUS v1.1.6** campaign
> (**class B**) is underway: **F1** identity + IPS/BPS pipeline (cache,
> strict SHA-1); **F2** data pack (`extract_mod_packs.py`: dex_extra 44
> species + 255 portraits, 98.2 % coverage, recipes); **F3a** variant
> `MOD=plus_v1_1_6 ./build.sh all` (dex 205→249, 108 patches/0, vanilla
> 94/0 bit-exact). **DX v1.2.1 = class C (declared fork)** — documented, not
> promised. F2.3/F3b (data) still to come, plus the code porting (boards = lane B3).

Part B principles (decisions 2026-10-30, completed 2026-10-31):
- **Build-time + ABI hybrid**: base assets embedded (build without ROM,
  unchanged); optional ROM extraction at build; recipe format +
  engine ABI adopted from emerald-3ds (future `.pak` migration = transport only).
- **Languages = runtime packs** (single build, 3DS system language + override;
  bit-exact English fallback).
- **Hacks**: the A/B/C verdict is **declared** (semantic analysis, never
  inferred from a byte measurement — proven on 2026-10-30); data = recipes;
  code = **source port** (targeted decompilation), never executed. PLUS = **B**
  (rebuild, campaign in progress); DX = **C** (fork, not promised).
- **A ROM is never rewritten**; strict SHA-1, readable failure, never
  default acceptance.

## 4. Frame pipeline (reminder)

```
game (decomp, logic unchanged)
  │ GBA RAM writes (gba_mem.c) → dirty + shadow keys
  ▼
  ACTIVE : gpu_render_3ds.c — native Pica200 quads      (04)
  FALLBK : VirtuaPPU 2 CPU passes (232/216) → GX
  ▼
presenter_3ds.c : 2 Citro2D targets (top 400×240 / bottom 320×240)   (04)
```

## 5. State & debt

See [`arch/08-etat-dette-et-outils.md`](arch/08-etat-dette-et-outils.md) —
top-of-list debt: N1 shop bar, field select, unconverted parks, straddle
Y=232, sapphire validation.
