# SESSION R7 — Save data preservation (startup prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisite: lanes
> R1-R6 delivered** (milestone 0.9) — only R7's save-data slice here.

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **master**, remote = Forgejo). This
session runs **lane R7 — save data conservation only**
(`docs/arch/11-roadmap-beta.md`): game data must survive a session; the rest of the
lane (.pak/SD transport, player doc, parity) is OUT — it stays in the roadmap for
other sessions.

### Project status (30 s)

- SRAM shim: `patches.json:184-188` redefines `#define SRAM 0x0E000000` →
  `((u32)gPortSram)` (+ 1 raw literal `patches.json:256-258`: titlescreen.c `SRAM +
  0x544`); `gba_ram.c:145-153` `u8 gPortSram[0x10000]` = 64 KB BSS, RAM only, never
  persisted — plain SRAM writes (`WriteAndVerifySramFast` ×3), no flash sequence, no
  runtime trap.
- Boot load EXISTS: `loadUserSav()`/`savCopyIsValid()` (`main_3ds.c:48-116`) reads
  `sdmc:/3ds/pinball.sav`, validates BOTH copies at `+0x4 + copyNum*0x2A0` (10-byte
  `POKEPINAGB`, US @0x268 / EU @0x26C, folded u16 sum = 0xFFFF), reject → memset 0;
  `main_3ds.c:83-84`: cold copy every boot, real persistence = this session.
- NOTHING writes: no `.sav` write path anywhere; RSF `pinball_cia.rsf:24-28` grants
  only `DirectSdmc` (read) — **`DirectSdmcWrite` must be added** (comment
  anticipates it); single RSF (`build.sh:636`).
- Guard: `gPortSramGuard` (`gba_ram.c:155-159`, set by `trainer.c` ApplyWarp) —
  every flush MUST test `== 0` ("nothing saved in training mode",
  `SESSION-D-KICKOFF.md:37-39,94-95`: `.sav` unchanged after a training game). GC'd
  in non-DEBUG builds today (`trainer.o` empty, `TODO.md:400-407`) → flush = keeper
  of the symbol (0 = allowed to flush).
- Reuse: `Config3DS_Save()` (`config_3ds.c:118-145`): `CFG_PATH ".tmp"` →
  fopen/fprintf/fclose → `rename()` (JVPPBPort sram.c); caveat: no fwrite/fclose
  checks — `PRATIQUES.md` P5 requires a failed write/close to be detectable: the
  flush MUST check.
- Exit ready, unconsumed: `Port_TitleExitRequested()`
  (`title_layout_3ds.c:16,130,213-243`, "no SRAM write here"). Sleep: NO `aptHook`
  in `platform/` — only `aptMainLoop()` polled in `Platform_PumpServices()`
  (`platform_3ds.c:270-295`); `Port_FrameHook` longjmps to main() on pump 0
  (`game_loop.c:110-138`); `Platform_Shutdown()` (`platform_3ds.c:258-268`); prior
  art `upstream/emerald-3ds` `3ds_platform.c:24-45`.
- SIZE pinned: flush **0x8000 bytes** — every fixture is 32 KB:
  `saves/pokemon-pinball-ruby-and-sapphire.34836.sav` (US, sig @0x268),
  `...34767.sav` (EU, sig @0x26C), live seeds `~/.local/share/azahar-emu/sdmc/
  3ds/pinball.sav` + LOTUS card `platform/tools/lotus-data/sessions/cards/
  pinball/sdmc/3ds/pinball.sav`; 64 KB stays in RAM (on disk = non-standard).
- Game side (`upstream/pokepinballrsEU` @29ae6f4 `src/save.c`): 2 copies stride
  0x2A0; `SaveFile_WriteToSram()` bumps `saveChangeCounter` then rewrites both;
  `SaveGameToSram()` writes `gCurrentPinballGame` @SRAM+0x544; `hasSavedGame` @0x544
  → no-save title if absent. Triggers: high_scores.c, options.c:621,
  language_select.c:198, pokedex.c:937/971, field_select.c:248, titlescreen delete,
  pause SAVE→CONTINUE (`all_board_pinball_game_main.c:828`); `saveChangeCounter` ∈
  `gMain_saveData` → periodic-flush trigger.
- Verification: LOTUS PRIMARY = persistent guest `sdmc/` card
  (`docs/LOTUS.md:24-29,42-47`, seeded); `lotus_run_until`, `lotus_debug`,
  `lotus_gdb`, `load_symbols` — symbols resolved in the running build's ELF.

### Mandatory reading (order)

1. `docs/arch/11-roadmap-beta.md` §3 — R7 row: scope in/out;
2. `docs/SESSION-D-KICKOFF.md` — guard rationale + training acceptance;
3. `platform/3ds/source/main_3ds.c` — `loadUserSav()` (load side);
4. `platform/common/port/gba_ram.c` + `patches.json` — SRAM shim, guard;
5. `platform/3ds/source/config_3ds.c` — `Config3DS_Save()` model;
6. `platform/tools/pinball_cia.rsf` — `DirectSdmc` now, write to add;
7. `upstream/pokepinballrsEU/src/save.c` — copies, checksum, counter;
8. `docs/PRATIQUES.md` P5 + `docs/LOTUS.md` (harness).

### R7 specification (internal order)

1. **Flush `.sav`**: write **0x8000 bytes** of `gPortSram` to
   `sdmc:/3ds/pinball.sav`, atomic `.tmp`+rename on the `Config3DS_Save()` model,
   fwrite/fclose/rename checks per P5 — a failed write must be observable (log at
   least); 64 KB stays in RAM.
2. **Flush points**: (a) clean exit — consume `Port_TitleExitRequested()`, flush on
   the HOME exit path BEFORE presenter teardown; (b) sleep/suspend — wire `aptHook`
   OR poll APT in `Platform_PumpServices()` — pick one, justify; (c) periodic —
   every ~30 s, only if `saveChangeCounter` moved since last flush.
3. **Guard**: gate every flush on `gPortSramGuard == 0`; make the flush the keeper
   of the symbol (non-DEBUG builds stop GC'ing it; 0 = allowed); training never
   writes — `.sav` byte-identical after a training session.
4. **RSF**: add `DirectSdmcWrite` to `FileSystemAccess` in
   `platform/tools/pinball_cia.rsf` (single RSF — check how `build.sh` consumes it).
5. **Load side**: keep `loadUserSav()`; re-test both formats (US @0x268 / EU @0x26C
   per BASE); corrupted/foreign `.sav` rejected cleanly (existing path: reject →
   zero → fresh save).
6. **Verification** (concrete): LOTUS primary session — play to a real save event
   (high score or pause-SAVE) → HOME/sleep → read back the host `.sav` (diff vs
   before) → relaunch → CONTINUE with expected state; round-trip the `.sav` through
   an emulator both ways; corrupt-byte test → clean rejection; training test →
   `.sav` unchanged. Probe `gPortSramGuard` with `lotus_debug {read_memory}`
   (symbols resolved in the running ELF — debug vs normal builds link differently).

### Validation / deliverables

A saved game survives kill/relaunch (HOME + sleep), the `.sav` is 32 KB GBA-portable
(round-trips both ways through an emulator), a corrupted file is rejected without
crashing, training never writes, failed writes are detectable, docs updated (arch/11
R7-P1 done — **only P1, not the whole R7 row**; TODO/HANDOFF; `docs/MANUAL.md:30-40`
persistence warning reworded ONLY if the feature truly lands), commit + push to
Forgejo. Negative scope: no `.pak`/SD transport, no player-manual rewrite beyond the
persistence warning, no parity work, no new game features, no extdata
(`UseExtSaveData` stays false), no netlink.

---
*(Generated 2026-11-28 — `231113a`.)*
