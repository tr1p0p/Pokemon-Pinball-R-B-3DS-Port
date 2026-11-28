# 02 — Game: overlay & source patches

*Extract from `docs/ARCHITECTURE.md` §3.1 — updated in session 2026-10-30.*

## 1. Principle

The decomp (`upstream/pokepinballrs`) is **never modified**. The build copies its
77 `.c` files into `build/overlay/` then fixes them by **exact substitutions**:

- `platform/tools/apply_port_patches.py` — copies decomp → overlay, applies the patches;
- `platform/common/port/patches.json` — **94 patches** (session count 2026-10-29 (2));
  **loud failure** if a pattern is missing (never silent application).

This is our equivalent of the `patches/pokeemerald/*.patch` stack (56 `git apply`
diffs) of emerald-3ds: same roles (pinning + port fixes), simpler mechanism
(exact substitution vs tree diff) suited to point fixes.

## 2. Patch categories (examples)

| Category | Example |
|---|---|
| Compiler ABI bug | padding `OamDataSimple` `__attribute__((aligned(4)))` (GCC15 vs agbcc — root of the "sprite mix") |
| GBA buffer sizes | `gOamBuffer[512]` |
| Absolute world (A4) | neutralized camera (`cameraYOffset = 0`), ball/trail in world Y, `ballInLowerHalf 232` |
| GBA "hidden" conventions | parks `baseY = 200 → 600` (and `180 → 600`, see parks_audit) |
| Address routing | `BG_ADDR_FOR_BOARD_WRAP` → shadow key (RouteVram) |
| No-op out of scope | `UpdateScrollingBackgroundTiles` |
| Restored semantics | removal of `force-TRUE` (ghosts), culling gates systematically opened |

## 3. Layout invariants

Guaranteed by `_Static_assert` in `platform/common/port/gba_ram.c`:

```
sizeof(OamDataSimple) == 8
sizeof(SpriteGroup)   == 0xB8
oam          @ 0x08
spriteGroups @ 0x2F8
```

Any patch touching a structure in this batch must re-verify these asserts (build =
test).

## 4. Evolvability rules (emerald-3ds discipline adopted)

1. **Append-only**: patches are not reordered; a change is added
   or edited in place (one substitution = one reviewable object).
2. **Loud failure** mandatory (already in place).
3. **No patch is added to compensate for a rendering bug without a confirmed
   root cause** (lessons L1/disguised culling, force-TRUE ghosts — sessions 2026-10-29).
4. One more source patch = one line in `patches.json`; nothing else to regenerate.

## 5. Boundary with the other layers

- The **GBA machine** (memory, split): `03-memoire-split-board.md`.
- **Non-decompiled code / mods** (IPS): `05-rom-identite-mods-ips.md` — an IPS
  only becomes a source patch here if it is explicitly hand-ported
  (layer 3, `mods/<hack>/` skeleton).
