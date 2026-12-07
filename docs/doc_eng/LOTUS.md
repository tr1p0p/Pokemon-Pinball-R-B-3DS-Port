# LOTUS — AI-agent debug harness (MCP) on this repository

> **Status: integrated 2026-11-19** (session "LOTUS evaluation + integration");
> **updated 2026-11-26** with headless visual-verification lessons (§7);
> **upgraded 2026-12-07** to LOTUS v0.1.4 (28 MCP tools, new worker pins).
> Reference for any session that wants to debug the port through an agent.
> Verified claims are marked *(verified)*; everything else is a proposal.
> Official support of the upstream project: **Windows 11 x64 only** — on our
> Linux box it runs but nothing is guaranteed (pitfall `PIEGES`/memory #46).

## 1. What it is

`platform/tools/LOTUS-v0.1.4-linux-x86_64.AppImage` (53 MB, untracked,
gitignored; sha256 checked against the release `.sha256` and the extracted
`release-manifest.json`) = a fork of Azahar built for agent development. It bundles:

- `lotus-mcp` — an MCP server (28 tools) speaking JSON-RPC over stdio;
- `ctr-cli` — the same debug palette over JSON lines;
- two worker runtimes (`lotus/runtimes/{azahar,citnlo}`), i.e. **upstream
  Azahar builds at fixed pins** (CITnLO `64883d29…`, AZAHAR `7b45415d…`), **not**
  our `azahar.appimage` — a LOTUS diagnosis must be cross-checked in our own
  emulator before being trusted.

The AppImage is extracted once (no FUSE needed, `platform/tools/lotus/`,
192 MB, gitignored):

```sh
cd platform/tools && ./LOTUS-*.AppImage --appimage-extract && mv squashfs-root lotus
```

## 2. Entry point — `platform/tools/lotus_mcp.sh`

The wrapper regenerates `platform/tools/lotus-data/host.json` on every start
so the worker path and the approved assets always match the tree:

- `worker` = `lotus/runtimes/citnlo/ctr-worker` (CITnLO backend, see §3);
- `assets` = `pinball` → `build/3ds/pinball.3dsx`, `elf` → `build/pinball_port.elf`;
- `storage_root` = `platform/tools/lotus-data/sessions` (cards, logs, captures —
  gitignored, survives restarts);
- `allow_control` = true.

OpenCode is wired to it in `~/.config/opencode/opencode.json`
(`"mcp": { "lotus": { … } }`) → the 28 tools appear as `tools.lotus.*`
inside `execute` in every session *(v0.1.4 verified by a standalone JSON-RPC
smoke test: 28 tools, load → 60 frames → capture → new tools)*. OpenCode keeps
the MCP process started at boot: **restart OpenCode / reconnect `lotus`** to
pick up the new tool list. Session handles expire with that process, cards do
not. No new host.json keys are required: v0.1.4's `scenarios`, `source_roots`,
`build_profiles`, `policy`, … are optional.

## 3. Backend split — why CITnLO (verified 2026-11-19, both probed live)

| | AZAHAR (LOTUS default) | CITnLO (our config) |
|---|---|---|
| registers, read_memory, threads, memory_map, perf, run_until, capture_scaled | ✅ | ✅ |
| logs / events / backtrace / gpu_draws | ❌ `requires CITnLO experimental backend` | ✅ structured: category, file:line, severity, ticks; backtrace = frame pointers |
| `state_hash` | ❌ `worker AZAHAR does not support state_hash` | ✅ per core |
| `lotus_gdb` | ❌ | ✅ loopback RSP server |

## 4. The card `pinball`

A **primary session** mounts a persistent card whose guest `sdmc/` survives
restarts. Ours is seeded with our cfg files and save:

```
platform/tools/lotus-data/sessions/cards/pinball/sdmc/3ds/
  pinball.cfg         (view=2, filter=2 …)
  pinball_debug.cfg   (warps — keys commented = plain boot)
  pinball.sav         (EU save, signature POKEPINA @0x26C)
```

Without them the cfg keys are **silently ignored** (paid pitfall, memory #2) —
the debug warps of lane D would just not happen.

## 5. Verified workflows

- **Run**: `lotus_create_session({kind:"primary", card:"pinball"})` →
  `lotus_load({asset:"pinball"})` → `lotus_run_until({frames:600})`
  (leaves the session paused at an exact frame).
- **Probes**: `lotus_debug {operation: perf|logs|events|threads|backtrace|state_hash}`.
- **Symbols**: `load_symbols {asset:"elf"}` (symbol count changes with every
  rebuild, returns the ELF sha256) → `symbolize {addresses:[…]}` resolves DWARF
  file:line; `resolve_symbol {query:"…"}` works for **static** globals too
  (e.g. `sObjWin`). `resolve_symbol` refuses to work until `load_symbols` has
  run in the current session, and the symbol table must be reloaded after every
  rebuild or the addresses will not match the running build.
  Line tables are now real for our code: `build.sh` compiles with **`-g1`**
  (added 2026-11-19; verified `0x18e158` → `platform/3ds/source/gpu_render_3ds.c:543`).
  Rebuild any old ELF before expecting file:line on port frames — libctru's
  own DWARF resolves regardless, which is what made the gap look partial.
- **Screens**: `lotus_capture({session})` → two `lotus://artifact/…` resources
  (**first = top screen, second = bottom**); `capture_scaled {scale:2}` →
  800×480 bytes + sha256. Artifact files live under
  `platform/tools/lotus-data/sessions/artifacts/<id>.bgra`.
  Decode the raw bytes as BGRA8 → RGBA before viewing:
  `a=np.frombuffer(raw,np.uint8).reshape(-1,4); px=np.stack([a[:,2],a[:,1],a[:,0],a[:,3]],1)`
  then `Image.frombytes("RGBA",(400,240),px.tobytes())` for the top artifact and
  `(320,240)` for the bottom. **Artifacts are BGRA: top = 400×240,
  bottom = 320×240** (verified by decoding live captures 2026-12-01) — using
  the old RGBA 320×300 assumption produces rainbow scanline garbage that looks
  like a render bug but is only a decode error. Pin channel order and sizes on
  a golden frame before any `frame_hash` regression.
  Screens feed the *user's* eyes verdicts (rule #16). When the user explicitly
  grants self-verification (rule #85), decode the capture to a PNG and **view it
  yourself**; a sub-agent's text description of a capture is not visual proof.
- **GDB**: `lotus_gdb {operation:"start"}` → `127.0.0.1:<port>` loopback_only →
  `arm-none-eabi-gdb build/pinball_port.elf` + `target remote <addr>`
  *(verified: named frames, `Platform_PresentFrame`)*. The lease is
  **exclusive**: no `run_until`/input while gdb is attached. `disassemble`
  shells out to `llvm-objdump` (absent on this box) — use gdb `x/i` or install
  llvm; `arm-none-eabi-objdump` alone does not satisfy it.

### New in v0.1.4 (smoke-tested 2026-12-07, headless CITnLO)

- **`lotus_capture_image {session, scale:1..4}`** → two inline PNG images
  (top then bottom, labelled with dimensions), no `.bgra` decoding needed.
  Prefer `lotus_capture` when keeping bounded artifact links matters.
- **`lotus_record_test`** `start`/`mark`/`stop`/`status`/`export` records input
  and frame-boundary screen/memory marks from a live session; `export` writes
  `recorded-tests/<name>/scenario.yaml` + `manifest.json` under `storage_root`.
  Not adopted for CI here (no suite runner); recording itself is available.
- **`lotus_investigation`** (list/get/attach/create/update/export/…) keeps
  durable records under `storage_root`, attached per MCP connection;
  `lotus_investigation_restore_breakpoint` re-applies a saved breakpoint to a
  paused session with matching ELF/content hashes. Source excerpts would need
  optional `source_roots` in host.json — not configured.
- **`lotus_regression_history`** reads `storage_root/regressions` (empty until
  suites are written there). Suite/bisect flows remain Windows-focused.
- `lotus_status` now also reports `frontend_pid`, `gpu_memory` admission and
  richer `policy` fields; `protocol_version` stays `1.0`.

## 6. Scope decision (this integration)

**Adopted**: GDB (replaces the read-only half of `azahar_debug.sh`),
CPU/state probes, structured logs/events, screen capture as a transport to the
user, `-g1` line tables.

**Deliberately not adopted** (cost > need): scenario/matrix/fork/rewind/movie
(multi-instance regression harness — we have no CI and our visual validation is
human), and `gpu_draws` stays in reserve (it must be armed with
`gpu_configure` *before* playing or it returns `draws:[]`; rule #13 — gdb bypass
+ vanilla comparison — still covers rendering bugs).

**Unchanged**: `azahar_debug.sh` and `platform/tools/screenshot.sh` remain our
harness on our own emulator; `disassemble` via llvm and `surface` (needs a known
framebuffer address) are the known untested corners.

## 7. Hard-won lessons from the 2026-11-26 roulette session

All verified live on the CITnLO worker unless marked otherwise.

- **Session handles expire when the LOTUS server restarts.** A stale handle
  fails with `unknown session for this host` — call `lotus_create_session`
  again. A **primary** session (`card:"pinball"`) keeps guest SD storage across
  restarts; a secondary is disposable and cannot mount a card already held by
  another process.
- **Rebuilding the `.3dsx` does not update a running session.** After
  `platform/tools/build.sh all` (or `DEBUG=1 … all` for the debug lane), call
  `lotus_load {asset:"pinball"}` on the session and `load_symbols {asset:"elf"}`
  again, or the worker runs old code and symbol addresses are from a different
  ELF. Debug and normal ELFs link at different addresses — always resolve
  symbols in the **exact ELF of the running build** (memory #67); in the debug
  ELF `gCurrentPinballGame` was `0x00AC6FBC`, instance `0x00AEA284` after
  loading the pointer.
- **Headless input is never delivered** (`input.submitted=0` even while
  running; input is a windowed-frontend feature). Do not try to tap menus or
  launch the ball headlessly — reach target states with `pinball_debug.cfg`
  warps: `mode=none` is a fresh game and reaches the **real area roulette**
  automatically during the board intro; `mode=bonus_hole` warps to the RUBY
  center-hole board. Restore the cfg to its commented plain-boot state and
  rebuild the normal lane afterwards — the deliverable must not be left as a
  debug build.
- **`write_memory` works on the CITnLO worker** (the AZAHAR worker has none),
  so a state can be forced by writing a struct field — but the game writes that
  field only on transitions, so the value persists across frames. Useful fields
  of the `gCurrentPinballGame` instance: `portraitDisplayState` at `+0x6C4`
  (`1` = ROULETTE), `rouletteSubOffset` at `+0x6E0` (`0..31`, the settled reel
  result is `0`). Forcing a state on a stand-in scene is **not** verification —
  it does not exercise the real animation (memory #70/#74/#86).
- For a transient field value, a `run_until {predicate:{kind:"memory"}}` on an
  exact equality can miss the frame. A bounded `advance({frames:1})` loop that
  reads the field after each step is reliable (used to stop exactly at
  `rouletteSubOffset == 0`).
- **Static arrays are probeable**: `resolve_symbol` found `sObjWin`, and
  `read_memory` is capped at 4096 bytes per call — read a large table in chunks
  (`address + n*4096`). Parsing a 16-byte-per-entry struct this way showed which
  sprite groups were actually staged, which settled a disputed root cause.
- **Verify the exact frame you are looking at.** A capture of the board with
  `portraitDisplayState=0` is a normal board scene, not the roulette; and a
  forced `ps=1` on a board-play scene has an arbitrary `rouletteSubOffset`, so
  it shows a mid-scroll reel, not the settled result. Read the state fields at
  the paused frame before trusting any pixel verdict.
- **A sub-agent's text description of a screenshot is not visual proof.** The
  primary must decode the artifact to a PNG and view the pixels itself; this is
  what caught a fix that had been declared verified from narration alone.
