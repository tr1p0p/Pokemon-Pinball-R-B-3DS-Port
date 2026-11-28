# 01 — Vision & key decisions

*Extract from `docs/ARCHITECTURE.md` §1 and §4 — updated in session 2026-10-30.*
*References: `docs/PLAN.md` (decisions D1-D13, §4-6), `upstream/emerald-3ds/docs/ARCHITECTURE.md` (model).*

## 1. Vision

A native **port**, not an emulator: the pret decompilation (`upstream/pokepinballrs`,
same author as pokeemerald) is recompiled for the ARM11 and runs **as is**.
The `platform/` layer provides what the GBA hardware did: GBA RAM (registers,
VRAM, OAM, palettes), DMA/inputs, and above all the **rendering**.

Two principles:

1. **100 % Pica200 GPU rendering** (Citro2D/Citro3D), a native engine inspired by
   emerald-3ds. The software PPU (VirtuaPPU, sold off from zelda-tmc-3ds) remains
   as the **fallback** and pixel reference (internal PPU vs GPU diff).
2. **Split board**: the flipball table is 240×448 px. It is composed across
   the 2 3DS screens: top = world 0..231, bottom = world 232..447 + GBA HUD
   (D2 boundary at Y=232 tile-aligned). Classic scenes: GBA image 240×160
   stretched at the top (FIT), mirror below (the native A7/D8 HUD replaces it).

## 2. Key decisions (PLAN reminder)

- **D2** split Y=232 (tile-aligned boundary, 2 bands: world 0..231 / 232..447).
- **Camera removed**: absolute world (`cameraYOffset = 0`), `baseY` in world coordinates.
- **xBRZ / view_policy = Axe 4** (upscaling: single axis, no mixed policy).
- **HUD 3 modes (D8)**, default = bottom strip; A7 = native HUD at end of run.
- **Audio: NDSP native-rate output chain** (supersedes `agbplay_core`: GBA m4a engine unchanged via `m4a_port.c`, enabled 2026-11-28).
- **Target: 3DS + USA ROM** as the bit-exact reference (Europe is the languages
  layer, see `07-extraction-eu-gbarecomp.md`).
- **PRATIQUES.md is authoritative**: whole hot paths, no floating-point division,
  arch flags R10.
- **D13**: the decomp targets mono-language USA; the EU languages are a data
  layer on top (see `06-donnees-recettes-langues.md`).
- **D14** (evaluation 2026-10-31): **the boards architecture = GBA contract
  kept + native backend**. The 240×448 split is orthogonal to the board's
  identity: any board respecting the VRAM/OAM/palette contract inherits the
  split — **but the 94 logic patches (world camera, culling, parks) live in the
  source wall**, a mod binary does not have them. Hence: (a) running patched ROMs
  (recomp of the gbarecomp/Pinball-NS type) = ruled out for the boards
  (re-implanting the split in hooks **per binary**); (b) display 100 % pure code
  (dropping the VRAM/OAM model) = ruled out (breaks the PPU oracle + data mod
  injection); (c) retained: **GBA gate (semantics) + native rendering (already
  active, Axe R) + porting of the mod boards through targeted decompilation**.
  Figures from the evaluation (functional diff vanilla↔PLUS, map as a name
  table): 215 bit-identical functions (the diff is reliable), dex 22/41
  rewritten, boards ~50 % "rewritten" (±15 %: k-mers threshold contaminated by
  address literals), 0 new 32 Kb LZ block (art of the new boards to be
  dissected). Details: `03-memoire-split-board.md` §6, `04-rendu-presentation.md` §6.

## 3. Project boundaries (invariants)

| Invariant | Why |
|---|---|
| `upstream/` is **never** modified — the decomp is the bit-exact base | regenerability, oracle |
| The code that runs = **only** the C of the recompiled decomp | no emulation, no ROM running |
| The base build **consumes no ROM** (assets = PNG/WAV from the decomp) | dev without ROM, clear provenance |
| A ROM only serves as an **extraction source** or an oracle — never rewritten | gbarecomp/emerald rule |
| Any data derived from a ROM goes through a **verified recipe** (CRC) | reproducibility |

## 4. Work order

**Priority declared by the user (2026-10-31): the boards on the two screens** —
that is the port's advantage. Everything else follows from there (D14):

1. **B1 — vanilla boards on the split**: expose the bonus boards already
   compiled in the wall (spheal/kecleon/dusclops + legend scenes
   groudon/kyogre/rayquaza) via field select (L3); handle Q6 (BG3 rewritten per
   frame). Zero mod, zero RE — the code and the data are already in our binary.
2. **B2 — 60 FPS performance** (without speeding up the game): measure the
   16.7 ms budget (probes `gPortPerf*`) → baking of static BGs per band
   (30→60 lever identified, `04` §6).
3. **B3 — PLUS boards**: dissection of the patched ROM (art + dispatch + new
   `*_process3`) → porting by **targeted decompilation** (R1) as source patches
   on the wall — the split falls into place by itself.
4. Side quests (non-blocking): glitched dex numbers + portraits (29 dex
   functions rewritten by the mod + F3b), save persistence (P1) + `.sav`
   injection (P2), F2.3 (13 modified assets), residual visual debt (N1 shop,
   straddle, R4 blend, HUD A7, agbplay sound) — tracked in `docs/TODO.md`.

**Part B** (identity/IPS/data/languages): started 2026-10-30 — F1+F2+F3a
delivered (see `05-rom-identite-mods-ips.md` §5-6); the rest follows the needs
of the B1-B3 lanes.
