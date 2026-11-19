# SESSION R7 — Longevity & 1.0: persistent SRAM, engine ABI, parity, packaging (prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisite: lanes
> R1-R6 delivered** (milestone 0.9); this is the final lane towards 1.0.

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**). This
session runs the **lane R7 — longevity & 1.0** (`docs/arch/
11-roadmap-beta.md`): data must no longer be lost, `.pak`/SD transport
becomes possible, the player gets a doc, parity is measured.

### Project status (30 s)

- BASE=eu default, R1-R6 delivered (BG baking, options/filters/gyro, UI
  screens, mods, 60fps). The HOME exit is clean (fix 2026-11-09) but
  **no data is persisted**: `loadUserSav` reads `sdmc:/3ds/
  pinball.sav` at boot, nothing is written (P1 debt acknowledged).
- The `.cia` (RSF `platform/tools/pinball_cia.rsf`) only grants
  `DirectSdmc` (read) — **`DirectSdmcWrite` required for P1**.

### Mandatory reading (order)

1. `docs/arch/05` §5 (layer I), `docs/arch/06` §3-4 (recipes + **engine
   ABI**: CRC digest over path+size+crc of all data files,
   embedded `abi.bin`, verified at load — "divergence = explicit
   failure"), `docs/arch/11` §3 R7 ;
2. **Persistence prior art** — `Refs/jvppbport/JVPPBPort/src/{sram.c:86-112
   (atomic .tmp+rename write), save_and_restore_game.c:246-297
   (PortSaveGameInProgress: snapshots the live state, simulates the SAVE unpause,
   writes SRAM, RESTORES the live state — to save a game in
   progress), platform.c:428-468 (InBackground: save when going to
   background)}`; our `platform/3ds/source/main_3ds.c`
   (`loadUserSav`, `Platform_Shutdown` called before `gfxExit`);
   `platform/common/port/gba_ram.c` (`gPortSram`), the game writes the save
   into `gPortSram` via the `SRAM → gPortSram` patch ;
3. 3DS lifecycle: `aptHook` ONSUSPEND/ONSLEEP/ONEXIT (emerald model
   `3ds_platform.c:24-45` — not wired on our side, optional but useful for
   P1); save checksum/signature: the game re-validates it itself (save.c).
   **Debug harness (added 2026-11-19)**: `docs/doc_eng/LOTUS.md` — the LOTUS
   MCP tools (logs/events/perf/backtrace/state_hash, `run_until`, captures,
   `lotus_gdb`) are live in every session; for P1 the atomic `.tmp`+rename
   write and the `gPortSramGuard` check can be probed through
   `lotus_debug {read_memory}` / gdb without attaching our old stub.

### R7 specification (internal order)

1. **P1 — flush `.sav`**: write `gPortSram` (0x10000) to
   `sdmc:/3ds/pinball.sav` (a) at exit (HOME — BEFORE
   `Platform3DS_Presenter_Exit`), (b) at sleep (APT hook), (c) periodic
   lightweight (e.g. every 30 s if saveChangeCounter moved — the counter
   exists in the save); **atomic `.tmp`+rename** write; RSF
   `DirectSdmcWrite`; re-test both load formats (US/EU per base);
2. **Saving a game in progress on HOME** (optional, if P1 green): port
   `PortSaveGameInProgress` via dual-tree patches (HOME = save
   like the pause SAVE then quit — product choice, document it);
3. **Engine ABI** (`06` §3): digest generator (build-time, over all
   embedded/extracted data files), embedded `abi.bin`,
   boot-time verification → readable explicit failure; prerequisite for
   `.pak`/SD transport (future text mods packs);
4. **Lightweight CI**: script that builds both bases + `MOD=` and runs the
   existing checks (`rom_identity check`, `a4_budget_vram`, corrupted
   IPS/BPS fixtures for `apply_rom_patch.py`, `strict_profiles` tests);
5. **F5 parity**: console captures (screenshot.sh) vs oracle on the key
   screens, written matrix;
6. **Player doc**: install README (.cia via FBI / .3dsx via Homebrew
   Menu), `.sav` (US for BASE=us, EU for BASE=eu), default controls +
   options mapping, options explained; release note.

### Validation / deliverables

A saved game survives a kill/relaunch (HOME + sleep + battery
test), GBA `.sav` portable (injectable into an emulator), ABI fails
cleanly if a file is corrupted, green CI, player doc re-read, docs
(`11` R7 ✅, `05`/`06` status, TODO/HANDOFF), commit + ff master. Negative
scope: no new game feature, no netlink, no replay
(recording/replay — future option documented only).

---
*(Generated 2026-11-09 — `7039c95`.)*
