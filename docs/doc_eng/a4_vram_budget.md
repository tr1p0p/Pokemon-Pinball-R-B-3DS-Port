# A4 — Two-band split: VRAM forensics + evidence (2026-10-27)

State: full analysis, A4 code not started. This doc is the technical
reference for step 1 (board_split). All values below are
**verified on real data** (ROM/dumps), not deduced.

## 1. Evidence — scroll ring mapping (BG3 "plateau" layer)

- **BG3 map** = `graphics/stage/ruby/ruby_board_bg3_tilemap.bin` = 4096 B =
  32 columns × 64 rows; rows 0..55 filled → 56 × 8 = 448 px ✓.
- **Proven encoding**: on the map, `idx_tuile // 32 = (rangée_map + 10) % 22`
  (verified: row 0 → slots 10, row 11 → 21, the sequence wraps to 0).
  The game's `BG_ADDR_FOR_BOARD_WRAP(y,x)` use `(y+11)%22` because their `y`
  is in "board" coordinates = `rangée_map` + 1 (offset BOARD_ROW_OFFSET).
- **RAM source**: `gBoardBGTileBuffer` (= `ruby_board_bgtop_tiles`, 32 lines)
  for lines 0..31, `gBoardBGTileBufferAlt` (= `bgbottom`, 32 lines) for
  32..63 → **`ligne_ram(d) = d` in `rangée_map` coordinates** (verified on the
  3 streams: initial load `buffer[0xC00]`→slot13, `buffer[0x3000]`→slot0,
  table `gScrollTileUpdateTable` forward/backward). 1 line = `MEM_SIZE_OF_TILE_ROW`
  = 32 tiles × 32 B = **1024 B** (32 tiles = 256 px, board 240 px = 30 useful).
- **All 56 board rows are resident in RAM** → no ROM reads.
- GBA streaming: a 22-line ring in char blocks 2-3; camera window
  160 px = 20 lines < 22 → never serves 29 lines at once. **The %22
  ring must be dropped**: linear per-band layout (`rangée_map` → line 0..28
  / 0..26), remapping of map entries each pass.

## 2. GBA VRAM memory (96 KB, `gVram`) — exact survey

| Region | Content | Size |
|---|---|---|
| 0x0000-0x4000 (block0) | 4 tilemaps 256×512: BG3 sbase0, BG2 sbase2, BG0 sbase4, BG1 sbase6 | 16 KB **full** |
| 0x4000-0x8000 (block1, charbase BG2=1 and BG0=1) | BG2 ramps: 215 distinct tiles = 6880 B (lines 0..6); HUD `HUD_TILES_A` line10 (1 KB) + `_B` lines11-12 (2 KB); **free: lines 7-9 + 13-15 = 6 KB** | 16 KB |
| 0x8000-0x10000 (blocks2-3, charbase BG1=2 and BG3=2) | BG3 ring (lines0-21) + **BG1: 300 distinct tiles = 9600 B in lines 22-31** (BG1 map = `ruby_board_bg1_tilemap.bin`, content of map lines 8..46, flip usage: 82 vflip/11 hflip — asset already packed) | 32 KB |
| 0x10000-0x18000 | OBJ (obj_tile_base = 0x10000, mode1.c:1247) | 32 KB |

PPU fetch: `row_base = char_base + idx*32 + …` **without a 0xFFFF mask**
(mode1.c:778/923/1046) — a tilemap can index beyond 512 tiles
(the BG1 map already indexes 704..1014 = beyond the charblock, hardware reads
in the next block). Max addressable window per BG = charbase*0x4000 + 1023*32
→ from charbase 2: capped at 0x10000 (cannot go **into** OBJ).

## 3. Per-pass requirement & the tight count

Per pass, simultaneously: BG3 (29 lines = **29 KB**) + visible BG1
(9.6 KB, essential: barriers/rails lines 8-46) + BG2 (7 KB, blocking
in block1) + HUD (3 KB, lower band only).

Block2-3 = 32 KB; need = 29 + 9.6 = **38.6 KB → overshoot 6.6 KB**.
Free block1 = 6 KB → **final gap ≈ 0.6 KB ≈ 19 tiles** (or ~1 tile-line).
Goal: close ≥ 600 B. Levers (in cost order):

- **L1 — BG3 margin tile dedup**: columns 0..1 and 30..31 probably
  repeat the same art across the 29 lines (~58 tiles ≈ 1.8 KB) →
  dedup tool on bgtop/bgbottom (the 2 uncompressed `.4bpp` files
  exist) + per-pass index remap. Sufficient alone if the repetition is real.
- **L2 — BG1 mirror dedup**: 300 "distinct" outside hflip/vflip canonicalization
  (already 82 vflip in the map) — to measure.
- **L3 — HUD/BG2 pack**: micro-gains (≤ 256 B), last resort.
- **L4 (visual fallback) — BG1→BG3 merge**: disable BG1, merge its
  entries into the BG3 map (priority change: BG1 was ON TOP of BG2) —
  visual risk, testable in playtest. Zero memory cost.
- **Dead OBJ-tail**: 0x10000-0x14000 = low OBJ tiles (indices 45..490
  seen in game) → impossible.

## 4. Dynamic writes (audit)

`BG_ADDR_FOR_BOARD_WRAP` used in `src/`, `data/rom_2.s`,
`src/save_and_restore_game.c` (saves/restores the ring!).
Dynamic rows (dedup audit): 12, 20-37, 41, 42, 44-47 (board-rows).
**Real alias collisions** under the %22 ring: (12,34), (20,42), (22,44),
(23,45), (24,46), (25,47) → the raw address `0x06008xxx` is **ambiguous**
(2 rows visible at once on our 2 bands, impossible on GBA with a 160 window).
→ **Decision: go through a shadow key on the port side**: redefine the macro
(header patch `gba/defines.h` via patches.json) to
`SHADOW_BASE(=0x06020000) + band*0x10000 + ligne_bande*1024 + x*32`
(band = f(y) computable at compile/asm time, `y` always literal);
the port's DMA adapter (`gba_ResolveCopyDest`, D1) routes this spillway to
a host buffer; `board_split` merges the shadow writes into the per-pass
fill. The fill comes from the RAM buffers (static) — the dynamic
writes are NEVER overwritten because they are merged from the shadow.

## 5. Implementation sequence (unchanged, tool first)

1. **`budget_vram.py` tool** (host): exact recount of the 4 invariants
   (BG1 distinct tiles with mirror dedup, BG3 margin column dedup, BG2, HUD)
   → decides whether L1/L2 are sufficient **by the numbers**.
2. `board_split.c/.h`: per-pass fill (RAM→blocks2-3 linear + shadow
   merge) + map remapping (ready in host memory) + API `BoardSplit_Fill(band)`.
   Host test: round-trip y→ligne_ram, injectivity of shadow keys, 56-row coverage.
3. Game patches: camera→0 (5 sites), culling→band, `ballInLowerHalf` 244→232,
   wrap macro→shadow key, `UpdateScrollingBackgroundTiles`→no-op.
4. Presenter: 2 passes (frame_height 232/216, VOFS, BGxCNT overrides/band).
5. Leftovers: ball/ball-save priority, OAM/band count, 448 drain.

Architecture reference: `Refs/Pinball-NS` (bands at render time, 1 video page +
1 OAM per half, local Y per page — we keep that grammar, not its
GBC double-update which we don't need).
