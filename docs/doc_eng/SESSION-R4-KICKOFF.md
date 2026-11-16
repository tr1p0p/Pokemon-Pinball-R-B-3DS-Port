# SESSION R4 — Sapphire parity (startup prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisite: lane R1
> delivered** (per-band BG baking — milestone 0.6, `arch/11` §3).
>
> ⚠️ **State 2026-11-16 — decide before pasting**: R3 was closed by the eyes pass
> but is **not validated**: 4 rendering bugs remain open in **`docs/TODO.md`**
> (dex drawer text empty, bonus board mis-composed during play, Options screen
> overlapping text on the bottom canvas, scores name-entry wiring) + the
> never-started side panel. The user may prefer a **cleanup session on those
> bugs first** (they touch `presenter_3ds.c` and the layout engine, i.e. the
> same files R4 will touch) before opening R4 — R4 also assumes the presentation
> of the bonus boards is stable, which the kyogre verdict just proved it is not.

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**). This
session runs the **lane R4 — Sapphire parity** (`docs/arch/11-roadmap-beta.md`,
milestone 0.6): the Ruby board is "rather solid", Sapphire has never been the
focus — we make it first-class.

### Project status (30 s)

- BASE=eu default, green builds (EU 78/78, US 161/0), R1 (per-band BG
  baking) delivered: no more "grid", ~10-100 quads/band. PPU fallback
  intact, `gPortCooked` toggle available.
- The patch wall exists on BOTH bases (161 US edits / 135+26+8 EU);
  the parks/indicator sapphire patches are already applied (S3 variants:
  `src/sapphire_board_indicators.c` 5 adapted edits).
- Already in the binary: full sapphire (code+data decomp), bonus boards
  dusclops/kecleon/kyogre/groudon/rayquaza/spheal compiled (out of game due to
  L3 debt/scenes — `03` §6).
- **Lane D DELIVERED (cross-cutting tool)**: `DEBUG=1 ./platform/tools/build.sh
  all` = debug build — direct warp to `field=sapphire` (+ the 7 other
  boards) and modes `mode=catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole`
  via `sdmc:/3ds/pinball_debug.cfg` (trace `sdmc:/3ds/pinball_debug.log`),
  skipping boot screens, combo SELECT+↑+R = the game's native debug menu,
  keeping `gPortSramGuard` (nothing saved in training) —
  `docs/SESSION-D-KICKOFF.md`. Used directly to browse sapphire and
  the bonus boards without the intro nor the field select.

### Mandatory reading (order)

1. `docs/arch/11-roadmap-beta.md` §3 (R4) + `docs/arch/03` §6 (R0, budgets,
   Q6) + `docs/arch/04` §5-6 ;
2. `docs/PRATIQUES.md`, `docs/arch/08` (visual debt: bumpers, cave,
   BALL SAVE→bottom screen, torrent, P2 popup, P3 16-bit OAM — check what
   is sapphire-specific) ;
3. Validation tools: `platform/tests/b3_compare.py` (differential port
   vs oracle mGBA/gbarecomp, `--split` bands mode), `platform/tools/
   {a4_budget_vram.py (calibrated RUBY ONLY — to extend), check_dma_flags.py,
   gen_parks.py}`, GDB probes (`platform/tools/gdb/check_board_data.py`,
   `parks_audit.py`, stub :34567) ;
4. Refs: `Refs/pokepinballrsEU/src/{sapphire_pond_and_zigzagoon.c,
   sapphire_seedot_egg_shop.c, sapphire_board_indicators.c, sapphire_
   collision.c, sapphire_process3.c}` + matching notes from the EU README
   (`UpdateSapphireHatchMachine`: banner inside a `do{}while(0)` —
   structure to know if we touch this code) ;
5. `Refs/jvppbport/JVPPBPort/src/bios.c`: **ArcTan2 with the exact BIOS
   rounding** — the ball speed cap depends on it; check our
   `platform/common/port/gba_bios.c` (ArcTan2/Sqrt/Div) against it (fix if
   divergent, with a test).

### R4 specification

1. **Sapphire playability**: full game (menu → board → catch/hatch →
   kyogre/spheal bonus), Azahar vs oracle captures on every screen, discrepancies
   logged then corrected (the patch wall is already applied — look for
   what is still different: HUD indicators, pond/zigzagoon, seedot shop,
   hatch machine, shared egg/Spoink palette slot 11 swapped by camera —
   cf. JVPPB `staticview.c:452-493 FixSharedPalette`) ;
   **tooling: if the `DEBUG=1` build (lane D, `docs/SESSION-D-KICKOFF.md`)
   exists, use its warp (direct bonus board + modes) to iterate fast —
   otherwise create it first (that is its whole purpose)** ;
2. **Q6 on baked base**: Kyogre/Spheal rewrite BG3 per frame → measure
   the baking cost on these boards (before/after probes), adjust
   invalidation if needed ;
3. **`a4_budget_vram.py`**: calibrate sapphire (exit 1 if discrepancy) ;
4. **Exact BIOS**: ArcTan2/Sqrt verified bit-level (unit test vs JVPPB
   `bios.c`) ;
5. **Bonus boards**: the 6 playable via field select, rendering verified (the
   "fancy" presentation is R3 — here we validate the GAMEPLAY).

### Validation / deliverables

`b3_compare.py` green on sapphire (bands), before/after captures, probes
documented, docs (`11` R4 ✅, `04`/`08` debt updated, TODO/HANDOFF),
repo-style commit + fast-forward master. Negative scope: no R2/R3,
no UI, no mods.

---
*(Generated 2026-11-09 — `7039c95`. The "30 s" status to refresh if lanes have
advanced in the meantime.)*
