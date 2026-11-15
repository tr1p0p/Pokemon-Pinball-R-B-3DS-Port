# SESSION D — Debug build: warp training + native debug menu (startup prompt)

> **✅ DELIVERED 2026-11-09** — build: `DEBUG=1 ./platform/tools/build.sh all`
> (hard guard: incompatible with `MOD=`); cfg: `sdmc:/3ds/pinball_debug.cfg`
> (`field=ruby|sapphire|dusclops|kecleon|kyogre|groudon|rayquaza|spheal`
> or 0-7, `mode=none|catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole`,
> `lang=` (EU), `seed=`); **in game, on board**: combo **SELECT+↓+R** =
> **in-game Training menu** (model `pc/ui.c` BuildTraining/BuildTrainingModes:
> list of the 8 boards → 8 mode entries, A = OK, B = back/close;
> auto-launch of the board in that mode); combo **SELECT+↑+R** = native debug
> menu; trace: `sdmc:/3ds/pinball_debug.log`; code: `platform/common/port/
> trainer.c` + `patches_debug.json` (1 `main.c` edit, dual-tree). Without
> `.cfg`: standard boot, identical.

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisites: none**
> (independent of rendering — useful for R1/R4 and for all following
> sessions; do it early). Reference commit: `e74df28` or later.

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**). This
session creates the **lane D — debug build** (`docs/arch/11-roadmap-beta.md`):
a build of the game that lets you go **directly** to any zone — **the bonus
boards above all** — and trigger the modes (Catch, Hatch, Evolution, Travel,
Jirachi, bonus hole, boss hole), for fast debugging. Nothing is saved in
training mode.

### Project status (30 s)

- BASE=eu default, green builds (EU 78/78, US 161/0). The patch wall exists
  on both bases; **dual-tree** patches proven
  (`apply_port_patches.py --base`, `"eu"` variants generated).
- **Data is not persisted today** (P1 not done: `loadUserSav` reads
  `sdmc:/3ds/pinball.sav`, nothing writes) → "nothing is saved" comes for
  free; we still put the guard in place so that R7 (flush) respects it.
- The game already contains **a native debug mode**: bit `MODE_CHANGE_DEBUG`
  (x4) of `gMain.modeChangeFlags` + debug menu (ball movement,
  speed — `debugMenuCursorIndex`).

### Mandatory reading (in order)

1. `docs/arch/11-roadmap-beta.md` §3 (where D fits in) + `docs/PRATIQUES.md`;
2. **The model to port** — `Refs/pokepinballrsEU/pc/hooks.c`:
   `SetTrainingHeader` (L212-228: `sPending.field`, `isBonusField = field >=
   FIELD_BONUS_START`, forced language if UNSET), enum `TRAIN_*` (L225-227:
   TRAIN_CATCH/HATCH/EVOLUTION/TRAVEL/JIRACHI/BONUS_HOLE/BOSS_HOLE),
   `StartTrainingMode` (L229-262: `RequestBoardStateTransition
   (MAIN_BOARD_STATE_*)`; Evolution **injects a party**: Ralts + target
   from `gSpeciesInfo`), SRAM guard `Host_SetSramGuard` (set at start,
   removed in `EndRun`), `RunCommand`/`CMD_TRAINING`/`CMD_PLACE_BALL`
   (L364-432); matching menu: `pc/ui.c` `BuildTraining`/`BuildTrainingModes`
   (L399-413 — for the future R2 box);
3. **The game's native debug** —
   `Refs/pokepinballrsEU/src/all_board_mode_change_and_debug_menu.c`
   (L42-127: `MODE_CHANGE_DEBUG`, ball/speed menu) +
   `include/main.h` (struct Main comment: "x4 debug mode",
   `debugMenuCursorIndex` @0x10) — **find out where `MODE_CHANGE_DEBUG` is
   raised normally** (retail combo?) in order to arm it cleanly;
4. **Insertion anchors**: `Refs/pokepinballrsEU/src/main.c` L42/44/51/56
   (the `PcHook_SkipBootScreens/_AfterBoot/_LoopTop/_AfterKeys` of the EU
   build) — **do NOT define `PLATFORM_PC`** (their `#ifdef PLATFORM_PC`
   blocks contain x86 rewrites: DmaSet, RAM sections, VCOUNT waits —
   wrong for us): write our own `Port_*` inserts at the same anchors,
   in `eu`+`us` variants;
5. Our seam: `platform/common/port/game_loop.c` (`Port_FrameHook`),
   `platform/3ds/source/main_3ds.c` (`Platform_UpdateInput` → REG_KEYINPUT),
   `platform/common/port/gba_ram.c` (`gPortSram` — the game writes the save
   there via the `SRAM → gPortSram` patch), constants `include/constants/fields.h`
   (`FIELD_RUBY 0 … FIELD_SPHEAL 7`, `FIELD_BONUS_START 2`).

### Specification D

1. **`DEBUG=1`** in `build.sh` (composable with `BASE=eu|us`; incompatible
   with `MOD=` at first — hard guard) → `-DPORT_DEBUG` + stack
   `platform/common/port/patches_debug.json` (dual-tree, patterns to write
   for both trees — `main.c` EU ≠ US);
2. **Warp training** (`platform/common/port/trainer.c`, ~150-250 lines): at
   game boot (first frames, before/at the title screen), read
   `sdmc:/3ds/pinball_debug.cfg` (`field=kyogre|ruby|…0-7`, `mode=none|
   catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole`, `lang`,
   optional `seed`); set `gMain_saveData.language` (skip the language
   screen), `selectedField`, `isBonusField`, the state towards the game, then
   `RequestBoardStateTransition` at board-ready time (⚠️ **verify that
   `RequestBoardStateTransition` exists in both of our trees** — otherwise
   replicate via `gMain.modeChangeFlags`/equivalent transitions, documenting
   it); readable console trace;
3. **Native debug menu armed**: key combo (proposal: SELECT+↑+R)
   → `MODE_CHANGE_DEBUG` (1-2 edits patch);
4. **Skip boot screens**: 1 patch at the main.c anchor (intro skipped);
5. **SRAM guard**: `gPortSramGuard` (port) set in training — and already
   respected by the future R7 flush (note in `arch/11` R7);
6. Keyboard combo as fallback when the `.cfg` is absent (nothing configured =
   normal boot identical to the standard build).

### Work plan

0. Read docs+refs; grep `RequestBoardStateTransition`/`MODE_CHANGE_DEBUG`
   in both trees; mini-plan in the report;
1. `build.sh DEBUG` + minimal dual-tree stack (skip boot first — immediate
   gain);
2. trainer.c + cfg + field-only warp (the 8 boards);
3. training modes (catch/hatch/evo/travel/jirachi/bonus/boss);
4. native debug menu armed;
5. Validation: `DEBUG=1` green on both bases, warp of each board + each
   mode under Azahar (captures), `.sav` unchanged after a training game,
   standard build strictly unchanged (DEBUG unset), user console verdict;
   docs (`11` lane D ✅ + R7 note, R1/R4 kickoffs point to the
   tool, TODO/HANDOFF), repo-style commit + ff master.

### Negative scope

No replay/savestates (future option), no debug overlay (ball/collision
— EU `pc/ui.c` L1357-1417, noted as an extension), no R2/R3/R5/R6, no
touching rendering (the parallel R1 session does that), no `PLATFORM_PC`.

---
*(Generated 2026-11-09 — after `e74df28`. The "30 s" status to refresh if
some lanes moved forward in between.)*
