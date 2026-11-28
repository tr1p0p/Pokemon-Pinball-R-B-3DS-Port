# GBA PITFALLS — what gbarecomp teaches us (and what we exclude)

> Source: `upstream/gbarecomp/` (GBARecomp, © Matthew Stanley, **PolyForm
> Noncommercial 1.0**). Analysis of 2026-10-27.
>
> **License**: PolyForm NC = incompatible GPL-3.0-or-later → **no gbarecomp
> code in our tree**. Use as a **design reference and
> external tool only** (non-commercial local use = allowed).
> Only MPL-2.0 exception in their repo: `bios_hle.{h,cpp}` (mGBA port) —
> useless, our `gba_bios.c` is better.

## 0. In one sentence

GBARecomp recompiles the ARM7TDMI ROM into C++ with a hardware GBA
runtime (PPU/DMA/IRQ/audio) — the opposite approach from ours (decompiled
sources recompiled natively + software VirtuaPPU). Their strength: the **adaptive widescreen
output** (TMC, extended 480×160 views) and a reusable **mGBA oracle
arsenal**.

---

## 1. Pitfalls APPLICABLE to our port (with action)

### P-a. Video capture phase → false pixel diffs
A game writes PPU registers (BLDALPHA, scroll…) once per frame in
VBlank; two captures offset by 1 frame differ by ~12 000 px even though
both compositors are correct. Their fix (`oracle/diff_video_nba.py`):
**rebuild the PPU registers written from the MMIO stream** and only
verdict on "phase-aligned" frames (verdicts
COMPOSITOR-FAITHFUL / COMPOSITOR-BUG / NOT-PHASE-ALIGNED).
**→ Action Phase B**: apply to our mGBA comparison. Straightforward
explanation of our **9 failures out of 83** (VCountIntr writes `REG_BG1VOFS` in the
visible area during rendering): it is not a compositor bug, it is
the phase artifact.

### P-b. Sync by VBlank IRQ, NEVER by frame index
Rule of `oracle/README.md` and `DEBUG.md`. Our golden
scripts will align on the **VBlank interrupt counter**, not on a
raw frame number.

### P-c. Open-bus on write-only registers
Reads of MOSAIC/BLDY/WIN/BGxHOFS return open-bus garbage on
both sides → **ignore these registers in any comparative dump** (diffs
not significant).

### P-d. MMIO writes mid-scanline
Their PPU is scanline-accurate (registers latched at end of line); writes
in the middle of a visible line are not rendered. **Our real case**:
`VCountIntr()` writes `REG_BG1VOFS` mid-frame. VirtuaPPU **already** has the
adapted mechanism: `virtuappu_mode1_pre_line_callback` + `io_snapshots[]`
(per-scanline snapshot). → **Action**: enable it in Phase B (callback =
per-line snapshot) to reproduce faithfully, then compare in
phase-aligned mode (P-a).

### P-e. Mosaic = the only real PPU gap of gbarecomp
No mosaic implementation in `src/gba/gba_ppu.cpp` (their documented Axis 5
gap). Our game **uses mosaic** (REG_BGxCNT BGCNT_MOSAIC
everywhere) → **mGBA is authoritative** (it is also their oracle). Borrow
nothing here.

### P-f. Rule "OFF = byte-for-byte identical"
Their widescreen golden rule: native rendering must **never** change
when the extension is off. **→ Our A3/A4 acceptance invariant**:
a band rendered with the GBA window settings (scroll 0, geometry
240×160) must be **pixel-identical** to the mGBA capture.

### P-g. "Fail closed"
As soon as the extended content is not verified → fallback (pillarbox /
native rendering). **→** For us: if reconstructing a band fails
(atlas not found, OAM out of bounds), rather display the known native
content than invented content.

### P-h. Three-state tilemap contract
Their `g_ws_tilemap_provider`: `replace` (real world tile) /
`keep-wrapped` / `unavailable` (transparent pixel) → **never a seam**.
**→** Design rule of the A5 atlas: never a "default"
tile visible at the seams.

### P-i. Authenticated world Y for off-window OBJs
Their `g_ws_obj_attr_y_provider`: the 8-bit wrap of OAM stays the default,
only objects **validated by the game** leave the native band
(+ `g_ws_obj_native_clip`). **→** Confirms A6: our reconstruction
`yOffset + baseY` (s16) is exactly this "validation", and
simpler (transparent sources, zero patch).

### P-j. Methodology "a divergence is a hypothesis"
Their `GBA_ACCURACY_BURNDOWN.md`: validate the output before changing the
code; internal agreement does not prove correctness; **the oracle can be
wrong** (NBA fake-SIO case). → Always inspect before "fixing".


### P-k. Register index: `io[0x0C>>1]` = BG2CNT, not BG3CNT (paid 2026-11-08)
The split forced "the BG3 priority" via `io[0x0C>>1]` — but 0x0C =
**BG2CNT** (BG0 0x08, BG1 0x0A, BG2 0x0C, **BG3 0x0E**): the force
demonstrated the **ramps** layer (charblock 1,
`BG_VRAM_ADDR_RUBY_RAMP_TILES`) at priority 3 → the "under-ramps" ball
(dynamic priority 3, `all_board_process7.c:77-85`) tied → OBJ
won = ball above the lanes. **→** Never guess a register
index from a comment: rely on `drawBg`
(`0x08 + bg*2`) or `gba/io_reg.h`. The native priorities (Ruby/Sapphire
BG0=0/BG1=1/BG2=2/BG3=3) are enough — no force.

### P-l. Y of a draw AFTER DrawScene = local to the band (paid 2026-11-08)
`DrawScene` transforms **local** coordinates (0..height per band —
the world origin travels in the VOFS); a draw positioned after (HUD,
overlay) must subtract `worldY0`. Score at absolute canvas Y (420 in the bottom
band) → 434 px = under the 240 screen → HUD invisible. **→** Always
`y_local = y_canvas − worldY0` with a window
check (`worldY0 ≤ y && y+h ≤ worldY0+height`); same for X if a horizontal
split appears.

---

## 2. EXCLUDED pitfalls — and why (not applicable to a native port)

These pitfalls are real for **cycle-exact emulation**; our port
recompiles the sources into native C, paced by frames (simulated VBlank),
without a cycle model. They are listed here so we do not waste
time "solving" them — unless a gameplay divergence brings us back
to them one day.

| gbarecomp Pitfall | Why excluded for us |
|---|---|
| DMA cycle-stealing (GBATEK cost `1N+(n−1)S`, +42 cycles/frame, FIFO) | No cycle counter in the port; DMA is an immediate memcpy. Pace = 59.94 Hz VBlank. Furthermore the sound goes through the 3DS DSP (NDSP native-rate chain, enabled 2026-11-28), not the GBA Direct Sound FIFOs |
| WAITCNT / prefetch / boot skew +42→2 | Same: no waitstate emulation (no `GBAMemoryStall`) |
| `movs pc,lr` cost = 3 cycles (LP-005) | No ARM pipeline modeled |
| R8-R12 banking (LP-006) | The game runs on real ARM (devkitARM), not an interpreter |
| HALT-wake latency 7 cycles (MC-HP-002) | No HALT: `VBlankIntrWait` = real `gspWaitForVBlank()`, IRQ handlers called explicitly (`Port_IntrMain_Call*`) |
| Open-bus prefetch latch during HALT | Same, no HALT/BIOS executed |
| FIFO audio drift (LP-001/002) | 3DS DSP (Axis 7 = NDSP native-rate chain, `audio_out_3ds.c`), no GBA DMA mixing; drift corrector capped at ±1% |

Our port layer **already** has its bit-exact evidence where gbarecomp has
gaps: `ArcTan2`/`Sqrt`/`LZ77` vs **393 216 hardware dump points**
(their HLE BIOS = mGBA port **with no bit-exactness test at all**).

---

## 3. Oracle: what we built (Phase B)

### The binary
`gbarecomp_oracle` = JSON TCP bridge around **libmgba** (ROM-agnostic,
usable with Pinball RS USA). Port `127.0.0.1:19843`.

Build recipe (Fedora 44, cmake 4.3) — in `upstream/gbarecomp/`:
```bash
# 1. recompiler submodule (relative URL = public after all)
git submodule update --init external/arm-recomp-core

# 2. static libmgba, without the features that pull in external libs
git clone --depth 1 --branch 0.10.5 https://github.com/mgba-emu/mgba.git third_party/mgba
cmake -S third_party/mgba -B third_party/mgba/build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_STATIC=ON -DBUILD_SHARED=OFF -DBUILD_QT=OFF -DBUILD_SDL=OFF \
  -DUSE_PNG=OFF -DUSE_ELF=OFF -DUSE_LIBZIP=OFF -DUSE_LZMA=OFF \
  -DUSE_MINIZIP=OFF -DUSE_LUA=OFF -DUSE_DEBUGGERS=OFF -DUSE_GDB_STUB=OFF
cmake --build third_party/mgba/build --target mgba -j"$(nproc)"

# 3. configure the gbarecomp repo (CMake 4 requires POLICY_VERSION_MINIMUM ;
#    -lz: Linux branch missing from oracle/CMakeLists.txt → forced on the CMake side)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DGBARECOMP_BUILD_ORACLE=ON \
  -DCMAKE_CXX_STANDARD_LIBRARIES="-lz"
cmake --build build --target gbarecomp_oracle -j"$(nproc)"
```

### Launch + BIOS
```bash
upstream/gbarecomp/build/oracle/gbarecomp_oracle \
  --rom "Pokemon Pinball - Ruby & Sapphire (USA).gba" \
  --bios /home/tripop/.config/retroarch/system/gba_bios.bin --port 19843
```
- Real BIOS **hash verified**: SHA-1 `300c20df6731a33952ded8c436f7f186d25d3492`
  (identical to `upstream/gbarecomp/bios/README.md`). No file → HLE boot
  (`boot=HLE skip`), that works too (`--bios ""`).
- **Validated on 2026-10-27**: screenshot frame 600 = Pinball title screen
  (launcher + Treecko) ✓.

### Protocol (extract from `TCP.md` + `oracle/main.cpp`)
JSON per line, JSON response per line:
```json
{"cmd":"ping"}
{"cmd":"emu_step_frames","count":600}      → {"ok":true,"frame":600}
{"cmd":"emu_screenshot"}                   → {"ok":true,"w":240,"h":160,"data":"<hex RGB888>"}
{"cmd":"emu_set_keys","keys":0x0801}       (GBA bitmask: A=0,B=1,Select=2,Start=3,Dir=4..7,R=8,L=9)
{"cmd":"emu_vblank_count"}                 → {"ok":true,"vblanks":N}
{"cmd":"read_emu_vram","addr":"0x06000000","len":1024}
{"cmd":"emu_reset"} / {"cmd":"emu_write","addr":"...","data":"..","width":16}
```
Screenshots in **RGB888** (their conversion from the native mGBA
0x00BBGGRR layout → byte-for-byte comparable with any other RGB888 source).
One client at a time.

Test probe: `/tmp/opencode/oracle_probe.py` (steps + PNG screenshots).

### What we do NOT reuse from their harness
`diff_frame.py` and company are coupled to the gbarecomp runtime (on the
"native" side over TCP). Our port does not expose that server → Phase B = our
own harness **drawing on their methodology** (VBlank sync,
phase alignment), possibly with a mini TCP server on the debug port side.

---

## 4. What the gbarecomp model CONFIRMS for our plan

1. **A5 atlas**: "never a seam" rule (P-h) + fail closed (P-g).
2. **A6 sprites without patch**: their `obj_attr_y_provider` validates the
   s16 reconstruction from the game's structures (P-i).
3. **A7 HUD**: they reposition the UI via 2 C callbacks — consistent with
   our separate HUD rendering + 3 modes.
4. **Phase B**: adopt P-a (phase alignment) + P-b (VBlank sync) →
   our 9 frames of difference out of 83 should drop to 83/83.
5. **Invariant** (P-f): band ≡ GBA window = acceptance criterion
   A3/A4 to confirm.
