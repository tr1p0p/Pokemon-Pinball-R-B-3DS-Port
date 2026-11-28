# PRATIQUES — Pokémon Pinball RS (port 3DS/DS)

> Adapted from `PRATIQUES.md` of the T2K project (Tempest 2000), reduced to the rules
> that apply to this port. The rules marked **[T2K]** are specific to
> T2K and do not apply here; they are listed for clarity.

## Guiding principle

The game code is **pure fixed-point**: no float in the 77
files of `src/`. This is verified (see §2). This greatly simplifies the
numeric constraints: R2, R3, R4, R6, R7, R9 (the VFP rules) are
**structurally inapplicable** to the game code.

They remain applicable to **our** port code (PPU, presentation,
upscaler), which manipulates integers but whose buffers are in pixels.

---

## 1. Established facts about this project (measured, not assumed)

| Fact | How measured | Consequence |
|---|---|---|
| The game uses **no floats** | `grep -rE "\b(float\|double)\b" src/ include/` → 2 hits, all `typedef`s in `include/gba/types.h` | R2/R3/R4/R6: inapplicable to the game code |
| The game uses **no division by a variable in an identified critical loop** | `nm -u` on the 77 objects: 9 objects reference `__aeabi_idiv`, 6 reference `__aeabi_uidivmod` | R11: **applicable**, see §4 |
| The game uses **neither windows nor affine BG** | `REG_BG2PA`…`REG_BG3Y` written **zero** times in `src/` | The PPU does not need affine BG support |
| The game uses the **OBJ affine** | `SetMatrixScale()` writes `gOamBuffer[].affineParam` | The PPU must support affine OBJ (it does) |
| The game uses **mosaic** on BG1-3 | `BGCNT_MOSAIC` + `REG_MOSAIC` | Mosaic support required (present) |
| The board is **448 px** tall | Dump of `ruby_board_bg3_tilemap.bin`: 4096 bytes = 32 cols × 64 lines, lines 0..55 non-empty | The split happens at 232 px |

### The 13 object files that pay an integer division (R11)

Measured with `arm-none-eabi-nm -u` on the port's objects:

```
all_board_process4.o        __aeabi_idiv
main_board_center_capture_hole.o  __aeabi_idiv, __aeabi_uidivmod
main_board_charge_spinner.o       __aeabi_idiv
main_board_intro_mode.o           __aeabi_idiv, __aeabi_uidivmod
main_board_pichu_entity.o         __aeabi_idiv
main_board_catch_hatch_picker.o   __aeabi_uidivmod
main_board_catch_tile_logic.o     __aeabi_uidivmod
spheal_process3.o                 __aeabi_uidivmod
util.o                             __aeabi_idiv
intro.o, titlescreen.o, high_scores.o, m4a.o   (divisions outside the hot loop)
```

**Rule for this project:** we "clean up" **none** of these divisions.
They are part of the reference code, whose behavior is the oracle.
A division replaced by a multiplication would falsify the physics.

Exception: if a division ends up in a **per-frame loop** and the
3DS profile shows a real cost, we **explicitly exempt** it (see §5),
we do not modify it.

---

## 2. Applicable numeric rules

### R2/R3/R4/R6/R7/R9 (VFP) — inapplicable to the game code

The game code is in fixed-point integer. **Do not** introduce floats into the
game code: that would break bit-for-bit equality with the reference ROM.

For **our** port code (PPU, view, upscaler), the general rule is
simple: **stay in integer**. The PPU already works in `uint32_t` (pixels
ABGR8888). The view policy (`view_policy.c`) is integer.

If a need for floats appears (interpolation, gradient), put it in a
**cold** path (configuration, menu) and not in the render loop.

### R10 — Build flags: the devkitPro baseline

The devkitPro 3DS template imposes:

```makefile
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
```

**Rule for this project:** these flags must reach the compilation
**and** linking commands of the 3DS target.

- `-mtp=soft`: selects access to the TLS pointer (`__aeabi_read_tp`).
  Do not remove it "as a floating-point optimization" — it is unrelated.
- `-mfloat-abi=hard`: safe here, **because the game has no floats**
  (cf. §1). The ABI therefore only concerns the port code.
- **Do not** add `-ffast-math` nor `-Ofast`: even without floats, these
  flags change the ABI and the code generation.

⚠️ **Point of attention for the port**: the game code must stay
**compatible with the 3DS hard-float ABI**, while being compilable
for GBA (for the agbcc oracle). There is no conflict, because there is no
float. But that means we **cannot** compile the game with
`-mfloat-abi=soft` and link with `-mfloat-abi=hard`: both compilation
and linking must use the same ABI.

### R11 — Integer division by a runtime value

The ARM11 has **no** integer division instruction: the compiler
emits `__aeabi_idiv` / `__aeabi_uidivmod` (software helpers).

**Rule for this project:**

1. **Game code**: we touch nothing (cf. §1). The reference code
   is the fidelity oracle.
2. **Port code**: avoid integer division by a variable in a
   per-frame loop. The vendored PPU (VirtuaPPU) contains such
   divisions: we measured them before deciding.

The typical case to watch: normalizing a coordinate by the
width/height of the destination, in the blit loop.

Safe form when the divisor is a **compile-time constant**: the
compiler uses multiplication + shift (no helper).

### T1 — Solve, do not search

Do not iterate toward a value whose closed form is known.

Real example from this project: the height of the displayed band. We do not compute
`while (h > 0) h--`; we compute directly
`dstH = srcH * dstW / srcW` once, outside the loop.

That is already the case in `view_policy.c`: all the ratios are computed
once, then applied.

### T2 — No floating-point comparison in a loop condition

Not applicable (no float). For the integer equivalent: a condition of a
loop should ideally have a clear **iteration bound** rather than
depending on a comparison that can run one time too many.

---

## 3. Citro2D / GPU — the pitfalls documented by T2K

> Most important section for what follows. These rules come from the
> experience of T2K on 3DS and have avoided many bugs.

### P1 — Lifecycle, sleep and resume

- The application **must** call `aptMainLoop()` regularly and exit
  when it returns `false`. Do not replace it with an infinite loop.
- Use `aptHook` for the sleep/resume specific work.
- **The game must not advance during a suspension**: we do not let
  the time elapsed during sleep advance the simulation.
  → In our case: the counter `gPortFrameCounter` is the clock, and
  it only advances by one unit per presented frame. A suspension
  therefore naturally suspends the simulation. That is the right behavior.
- Initialization failures and normal shutdown must only free
  the **acquired** resources, in dependency order.

### P2 — Ownership of the Citro3D/Citro2D frame state

- Initialize the graphics libraries **before** creating or
  using their resources; **check the calls that can
  fail**.
  → `C3D_Init` / `C2D_Init` before `C3D_TexInitVRAM` (which fails if
  VRAM is saturated). TMC documents this point: the failure of
  `C3D_TexInitVRAM` is **fatal** for the top screen.
- **A render state has a documented owner.** Workers can
  prepare data, but must not mutate the shared Citro3D/Citro2D
  state without a verified serialization design.
  → Direct consequence for us: **the PPU runs on the main
  thread**, there is no GPU worker. TMC uses a worker for
  the bottom screen (procedural UI); we do not need one at
  the start.
- Draw **only after** a successful `C3D_FrameBegin()`, and
  **pair** each successful begin with **one** `C3D_FrameEnd()`.
  → TMC documents the pitfall: `C3D_FrameBegin()` **without timeout** freezes the
  main thread if the GPU blocks; `C3D_FRAME_NONBLOCK` causes
  frame loss (and TMC dropped it: losing frames is not
  the right behavior).
- If we mix Citro2D and custom Citro3D rendering: `C2D_Flush()` before
  changing state, `C2D_Prepare()` when back to 2D.
  → We will use **only** Citro2D (pure 2D rendering). No mixing.

### P3 — GPU completion, cache visibility, pacing

- The vertex/index/texture buffers must stay **valid** until
  the GPU is done. Do not overwrite a resource in flight.
  → TMC documents the exact pitfall: `C3D_SyncDisplayTransfer()` **does
  not block** inside a frame (it only *enqueues*). The real blocking
  point is `C3D_FrameBegin()`, which waits for the
  previous queue. It is this synchronism that makes safe the fact of
  rewriting the upload buffer while the GPU reads it.
- Distinguish three obligations: CPU ownership, CPU/GPU
  cache visibility, GPU completion. A lock or a cache flush **is not** a
  GPU completion fence.
- `C3D_FrameEnd(0)` flushes linear memory before the execution of the
  queue. Changing the end flags to `GX_CMDLIST_FLUSH` changes the
  flush policy; it does not mean that every buffer written by the
  CPU is automatically covered.
  → **Mandatory cache flush** before every `C3D_SyncDisplayTransfer`:
  TMC uses `Platform3DS_CleanDataCache(pixels, pitch*h*4)`. This is
  documented as **MANDATORY**.

### P4 — Worker synchronization and shutdown

- Document the ownership and lifetime of shared data.
- `volatile` alone **is not** synchronization.
- At shutdown: signal the workers, release their waits, confirm
  their end **before** freeing the data.

→ We have **only one thread** for now (the PPU on the main
thread). This is the simplest and safest choice. A worker for
the xBRZ upscaler may be considered later (xBRZ ×2 is costly), but
then with a distinct output buffer and an explicit handoff.

### P5 — RomFS, SD access, streaming

- If we use RomFS: pack it for every shipped format, mount it
  with `romfsInit()` **before** access, release it after.
- Explicit paths (`romfs:/...`).
- Distinguish a full asset from a short read; distinguish a
  successful save from a failed write/close.
- **A `romfs:` path is not proof that access is free or
  resident.**

→ For this project: the assets are **re-linked into the ELF** (decision D6 of
the plan), so no RomFS for now. RomFS would only serve for
saving and configuration files.

### P6 — Evidence for platform path changes

| Changed area | Required evidence |
|---|---|
| Build / math | Clean build commands, tool versions, relevant disassembly, fidelity checks |
| Rendering / sync | Pacing under load, buffer reuse under load, clean teardown of resources |
| Lifecycle / workers | HOME return, lid sleep/wake, repeated pause/resume, clean exit, no blocked wait |
| Files / streaming | Assets packed in every format, read error handling |

→ **Especially for us:** the rendering evidence must be a
**screenshot read by eye**, not "the build is green". T2K writes
it explicitly: "Treat a green `.3dsx` as a perf pass. OG profile,
looked-at frame."

---

## 4. Code structure (T2K heritage, language)

**Rule:** pure C, no exceptions, no RTTI, no virtual, no
`std::function`/`std::bind`, no project-defined templates.

The port code is **C** (C11/gnu11 compatible), not C++.

Reasons (adapted):
- the game code is decompiled C; interop is direct;
- no inheritance: the separation of responsibilities is done by
  **files**, not by hierarchy;
- `volatile` alone is not a synchronization (cf. P4): we prefer explicit
  primitives.

Comments, explicit names, simple structures and free
functions remain allowed and encouraged.

**3DS thread stack:** if we add a worker, we respect the given
stack. No recursion, no large local arrays in a worker.

---

## 5. Exemption format

If a rule must be suspended for a given site, we use exactly
this inline form:

```c
/* @vfp-exempt R11 — <reason>. measured <cost or n/a>. Verified <YYYY-MM-DD>. */
```

In this project, the only rule likely to be exempted is **R11**
(integer division). Example:

```c
/* @vfp-exempt R11 — division by the screen width, once per
 *   frame, not per pixel. measured 0.02 ms/frame. Verified 2026-10-26. */
```

An exemption **is not** a TODO: it records an examined reason.

---

## 6. What we do NOT do

- We do not modify the game's math to "optimize": the reference
  code is the oracle, and the profile has not been captured yet.
- We do not introduce floats into the game code.
- We do not replace `ArcTan2`/`Sqrt`/`LZ77` with approximations: they
  are **bit-exact** with respect to the GBA BIOS (393 216 points, 0 discrepancy).
- We do not "clean up" the game's integer divisions.
- We do not read `mode1_memory.io_mem` directly during rendering: we
  must go through `virtuappu_mode1_io_read16/32`, which honor the
  per-thread snapshot (pitfall documented by TMC).
- We do not drop frames to "avoid a blockage": it is better to
  block cleanly.

---

## 7. Quick checks

```bash
# 1. The game still has no float (must output 2 hits: the typedefs)
grep -rE "\b(float|double)\b" upstream/pokepinballrs/src/ upstream/pokepinballrs/include/

# 2. The host tests pass
gcc -O2 -Wall -Wextra -std=c11 -o /tmp/t_bios -I platform/common \
    platform/tests/test_gba_bios.c platform/common/port/gba_bios.c \
    platform/common/port/gba_lz77.c platform/common/port/gba_mem.c \
    platform/common/port/fatal.c && /tmp/t_bios

gcc -O2 -Wall -Wextra -std=c11 -o /tmp/t_view -I platform/common \
    platform/tests/test_view_policy.c platform/common/view/view_policy.c && /tmp/t_view

# 3. The port's DMA flags are synchronized with the decomp
python3 platform/tools/check_dma_flags.py

# 4. The reference toolchain is still bit-identical
cd upstream/pokepinballrs && make -j$(nproc) && sha1sum pokepinballrs.gba
# expected: 9fec81ce2c5df589e0371a0bf2f92a5fe8db730b
```

---

## 8. References

- `PRATIQUES.md` (T2K project) — source of this document.
- `upstream/3dbrew/` — 3DS hardware documentation (ARM11, GPU, HID, DSP).
- `upstream/zelda-tmc-3ds/docs/` — PICA200/Citro2D pitfalls measured in
  the field (`OLD3DS-HANDOFF.md`, `perf-render-threads-*.md`,
  `gpu-rasterizer-parity-notes.md`).
- `upstream/pokepinballrs/DEBUG.md` — GBA debugging toolchain.
- `retrointernals/gba-bios-reference` — bit-exact behavior of the GBA BIOS
  (`ArcTan`, `ArcTan2`, `Div`, `Sqrt`, `LZ77`).
