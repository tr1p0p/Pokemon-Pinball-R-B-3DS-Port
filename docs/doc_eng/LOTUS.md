# LOTUS — AI-agent debug harness (MCP) on this repository

> **Status: integrated 2026-11-19** (session "LOTUS evaluation + integration").
> Reference for any session that wants to debug the port through an agent.
> Verified claims are marked *(verified)*; everything else is a proposal.
> Official support of the upstream project: **Windows 11 x64 only** — on our
> Linux box it runs but nothing is guaranteed (pitfall `PIEGES`/memory #46).

## 1. What it is

`platform/tools/LOTUS-v0.0.7-linux-x86_64.AppImage` (48 MB, untracked,
gitignored) = a fork of Azahar built for agent development. It bundles:

- `lotus-mcp` — an MCP server (23 tools) speaking JSON-RPC over stdio;
- `ctr-cli` — the same debug palette over JSON lines;
- two worker runtimes (`lotus/runtimes/{azahar,citnlo}`), i.e. **upstream
  Azahar builds at fixed pins** (CITnLO source `c3422b0a…`), **not** our
  `azahar.appimage` — a LOTUS diagnosis must be cross-checked in our own
  emulator before being trusted.

The AppImage is extracted once (no FUSE needed, `platform/tools/lotus/`,
169 MB, gitignored):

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
(`"mcp": { "lotus": { … } }`) → the 23 tools appear as `tools.lotus.*`
inside `execute` in every session *(verified — full smoke test: load →
600 frames → perf → load_symbols → 2 captures → stop)*.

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
- **Symbols**: `load_symbols {asset:"elf"}` (8764 symbols, returns the ELF
  sha256) → `symbolize {addresses:[…]}` resolves DWARF file:line.
  Line tables are now real for our code: `build.sh` compiles with **`-g1`**
  (added 2026-11-19; verified `0x18e158` → `platform/3ds/source/gpu_render_3ds.c:543`).
  Rebuild any old ELF before expecting file:line on port frames — libctru's
  own DWARF resolves regardless, which is what made the gap look partial.
- **Screens**: `lotus_capture({session})` → two `lotus://artifact/…` resources;
  `capture_scaled {scale:2}` → 800×480 bytes + sha256.
  **Channel order: the artifacts are named `.bgra` but the pixels are RGBA**
  (verified: RGBA decodes the boot art correctly, BGRA turns Mudkip yellow) —
  pin this on a golden frame before any `frame_hash` regression.
  Screens feed the *user's* eyes verdicts (rule #16): the agent transports the
  image, never declares the render correct.
- **GDB**: `lotus_gdb {operation:"start"}` → `127.0.0.1:<port>` loopback_only →
  `arm-none-eabi-gdb build/pinball_port.elf` + `target remote <addr>`
  *(verified: named frames, `Platform_PresentFrame`)*. The lease is
  **exclusive**: no `run_until`/input while gdb is attached. `disassemble`
  shells out to `llvm-objdump` (absent on this box) — use gdb `x/i` or install
  llvm; `arm-none-eabi-objdump` alone does not satisfy it.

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
