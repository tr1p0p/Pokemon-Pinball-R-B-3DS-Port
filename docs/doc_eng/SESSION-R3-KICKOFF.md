# SESSION R3 — UI screens: pokédex, bonus, field select, high scores (prompt)

> **This file IS the first prompt of the new session.** Copy the block
> below as-is into a fresh OpenCode session. **Prerequisites: R1 +
> R2 delivered** (cooking/'options'); this is the lane most **invasive on the
> game code** — dual-tree patches to write carefully.
>
> ⚠️ **State 2026-11-15 — the lane is at its endgame, do NOT start from this
> prompt as written.** Read **`SESSION-R3-PLAN.md` §0** first: the 5 UI screens
> are already on the layout engine and build green; what remains is the
> **eyes validation** (user drives Azahar via the debug `.cfg`), the **closure**
> (captures, roadmap ✅), and the **one R3 deliverable never started**: the
> bottom-screen **side panel** (score / minimap, redrawn 1 frame out of 8) —
> reference is **not** jvppbport here but `Refs/pokepinballrsEU/pc/ui.c:1237-1355`
> (`DrawPanels`); it needs a layout decision nobody has made yet (the bottom
> screen is fully occupied by band 1 of the table).

---

## The prompt to paste

You are a senior dev on the 3DS port of Pokémon Pinball R&S
(/home/tripop/Dev/Pokemon-pinball-ds, branch **eu-integration**). This
session runs the **R3 lane — UI screens** (`docs/arch/11-roadmap-beta.md`,
milestone 0.7): full-height pokédex JVPPBPort-style, presentation of the
bonus boards, field select with 2 miniatures, high scores.

### Project state (30 s)

- BASE=eu default; R1 (textures per layer×band, `gPortCooked`) and R2
  (persistent options + built-in menu) delivered; R4 sapphire parity.
- The 8 boards (ruby, sapphire, 6 bonus) are compiled into the binary;
  the game handles all the bonus content — only the **presenter** is to
  be improved.

### Mandatory reading (order)

1. `docs/arch/11-roadmap-beta.md` §2-3 (R3, sources) ;
2. **Pokédex (the major success of JVPPBPort)** —
   `Refs/jvppbport/JVPPBPort/src/pokedex.c:2575-2790` :
   `PortCaptureSecondPage` (L2588-2626: makes the **game replay** the
   following pages — position +5, re-print, BG1 capture 160×80, VRAM
   restoration), `PortDexPortrait` (L2746-2790: decodes `gMonPortraitGroupGfx`+
   palette, silhouette = pal[15], alpha 0 outside color 0, cache per mark),
   `PortCaptureDrawer`/`PortCaptureDrawerText` (L2663-2721: drawer +
   texts captured page by page = **everything shown at once**),
   `PortDexPlaceSprites` (L2727-2740: cursor/knob repositioned),
   `PortDexScrollTo`; constants `JVPPBPort/include/jvppbport.h:161-197`;
   relayout: `JVPPBPort/src/layouts.c:729-1029` (DexLayout) ;
3. **Bonus boards / field select / high scores / title** —
   `Refs/jvppbport/JVPPBPort/src/layouts.c`: bonus (L1031-1090: full GBA
   screen at (8,254) **on top of the dimmed table** brightness 77/256 +
   2 px frame; background = `KeepTable` `ppu.c:1244-1279` or cooked photo),
   field select (L254-382: 2 miniatures side by side + the game's tabs),
   high scores (L384-726: two stacked lists), title (L151-210: EXIT item
   inserted); dispatch `PortScreenLayout()` by `gMain.mainState`
   (L1100-1133); table photos cooked by hidden copies of the program
   (`gamedata.c:299-364` — **fork forbidden on 3DS, redo in-process**) ;
4. **Side panels** (optional, if time allows):
   `Refs/pokepinballrsEU/pc/ui.c` `DrawPanels` (L1237-1355, minimap 1 f/8) ;
5. Our seam: `patches.json` dual-tree (**the EU pokedex.c/
   high_scores.c/field_select.c files differ from the US — `eu` variants
   mandatory**, mechanism S3), presenter (R1: cooked layers = capture
   source), `platform/3ds/source/presenter_3ds.c`.

### R3 specification (internal delivery order)

1. **R3a — bonus + title** (simplest, validates the technique):
   bonus presentation (dimmed table + GBA screen + frame, background =
   snapshot of cooked R1 layers); EXIT item on title; dispatch by mainState;
2. **R3b — field select**: 2 miniatures; the photos = snapshots of the
   cooked layers of the last game on each table (no headless cook on
   first launch: clean "no photo" fallback, photo updated while
   playing — deliberate simplification, documented);
3. **R3c — high scores**: two stacked lists;
4. **R3d — pokédex** (the biggest piece): captured pages, portraits
   decoded per entry, all-shown drawer, long scroll bar, extended cursor
   (all rows), optional touch (R2 has the input layer);
   ⚠️ **EU base**: the EU dex has the extended glyph sheet + 5 languages —
   the captures go through the EU game code as-is;
5. Each step: user screen verdict BEFORE moving on to the next
   (project "eyes" rule), self-checked dual-tree patches (US replay +
   counts), vanilla bit-exact with default options.

### Validation / deliverables

Azahar captures of each screen (dex EN/FR, bonus ruby+sapphire, field
select, scores), no regression on existing paths (intro, game,
pause), docs (`11` R3 ✅, `04` §screens, `08`, TODO/HANDOFF), commit + ff
master. Negative scope: no 60fps (R6), no mods (R5), no
rework of the board dispatch.

---
*(Generated 2026-11-09 — `7039c95`.)*
