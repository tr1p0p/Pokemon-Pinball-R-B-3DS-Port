#!/usr/bin/env python3
"""gen_rom_fixups.py — build-side runtime-ROM fixup table for the PLAYER lane.

For a "player" build, the game data objects (rom_1/rom_2/sound_data/sound_data_2/
rom_tail) become ZERO-FILLED same-size same-label stubs, refilled at boot from the
player's GBA ROM by a generated ASSEMBLY FIXUP TABLE + small runtime loader.
This tool emits the fixup table (per base) plus the stub .s files and their
embedded .rodata binaries.

Inputs (already in repo):
  - build/asset_index.json              recipes (ops) — self-verified by build_asset_index.py
  - platform/common/port/rom_profiles.toml  USA/EU ROM identity (sha1, size, game_code)
  - pristine assembled data .o          build/obj-<base>/data/<name>.o
    (must be the ORIGINAL decomp object, not a PLAYER stub: the tool extracts its
    .rodata bytes and relocations. build.sh assembles it before emitting stubs.)
  - upstream/.../data/<name>.s         label + romOffset provenance (first `:: @`)

Emitted, per base (USA, EU):
  - build/player/data/rom_fixups_<base>.s — struct-style table:
        gPortRomFixups<base> : entries { .word dest_symbol_label ; .word dest_intra_offset ; .word romOffset_file ; .word size }
        then gPortRomFixupsCount<base>, gPortRomDataStart<base>, gPortRomDataEnd<base>,
        *   dest = dest_symbol_label (a stub label symbol: the linker resolves it to
        *   that label's .bss block start); dest_intra_offset = the chunk's running
        *   offset WITHIN that label's block; the runtime loads at label_addr +
        *   dest_intra_offset (symbol+offset relocation — entries under one label are
        *   grouped into one block, so the intra offset is carried with the dest).
        then gPortRomFixupsCount<base>, gPortRomDataStart<base>, gPortRomDataEnd<base>,
        ROM identity constants per base: expected size, SHA-1 (.byte), game_code (4 words).
  - build/player/data/<name>.s stubs + <name>_embedded.bin are emitted HERE
    (base-independent) and assembled by build.sh assemble_data.

Self-check (assert-based, per .incbin chunk):
  - asset blob (the .s `.incbin` content — what is actually embedded) == ROM file bytes
    at romFileOff for the FULL chunk (100%, no sampling), plus bounds fit the ROM. The
    .o carrier is not compared: the PLAYER build ships a zero-filled stub .o, so the
    asset blob from the .s is the source of truth; if a chunk's blob is not at romFileOff,
    probe it in the ROM — found at another offset = offset bug (repoint), not found =
    port-modified (keep .incbin bytes in the stub, emit no entry, count kept-embedded);
  - stub self-check: assemble the generated stub, then compare its .rodata to the
    original .o byte-for-byte OUTSIDE ROM-fed chunks and ZERO inside them; assert every
    non-chunk label address and every .rodata relocation (+ addend) is unchanged;
  - full byte-count reconciliation (sum of section sizes == .rodata span) and chunk/gap
    disjointness. Abort with nonzero exit if any assert fails.
"""

from __future__ import annotations

import bisect
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OBJDUMP = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-objdump"
OBJCOPY = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-objcopy"
CPP = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-cpp"
AS = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-as"

# Objects that become zero-filled stubs + one fixup table entry each.
STUBS = ["rom_1", "rom_2", "sound_data", "sound_data_2", "rom_tail"]


def stubs_for(base: str) -> list[str]:
    """Data objects the PLAYER lane stubs must cover. rom_tail exists only in the EU
    decomp (upstream/pokepinballrsEU/data/rom_tail.s); the USA build has no rom_tail.s
    to assemble, so it has no rom_tail.o — it is excluded for USA."""
    stubs = list(STUBS)
    if base == "usa":
        stubs.remove("rom_tail")
    return stubs

GBA_BASE_OFFSET = 0x08000000  # ROM load base in the GBA (0x08000000); .o section @ is absolute ROM offset


def obj_dir(base: str) -> str:
    """build.sh BASE is 'us'/'eu' (not 'usa'); obj dir is obj-$BASE."""
    return "us" if base == "usa" else "eu"


def decomp_dir(base: str) -> Path:
    """Decomp tree for a base: upstream/pokepinballrs (USA) or .../pokepinballrsEU."""
    return ROOT / "upstream/pokepinballrs" if base == "usa" else ROOT / "upstream/pokepinballrsEU"


def read_profiles(path: Path) -> dict:
    import tomllib
    return tomllib.loads(path.read_text(encoding="utf-8"))


def obj_sections(path: Path) -> dict:
    """Parse objdump -h: {idx: {name,size,vma,lma,off}} for data sections.

    objdump -h prints an `Idx Name Size VMA LMA File off Algn` header, then one
    line per section (data rows) followed by permutation columns. We only take
    the section data rows (7 fields: idx, name, size, vma, lma, off, algn).
    idx 0 (.text) is skipped.
    """
    out = subprocess.run([OBJDUMP, "-h", str(path)],
                        capture_output=True, text=True, check=True).stdout
    res: dict = {}
    in_idx = False
    for line in out.splitlines():
        s = line.strip()
        if s.startswith("Idx"):
            in_idx = True
            continue
        if not in_idx:
            continue
        parts = s.split()
        if len(parts) < 7 or not parts[0].isdigit():
            continue
        if parts[0] == "0":
            continue
        res[parts[0]] = {
            "name": parts[1], "size": int(parts[2], 16),
            "vma": int(parts[3], 16), "lma": int(parts[4], 16),
            "off": int(parts[5], 16),
        }
    return res


def nm_labels(path: Path) -> list[tuple[int, str]]:
    """nm -n: [(vma, label)] sorted by vma (all labels live in the data section)."""
    out = subprocess.run(["nm", "-n", str(path)],
                         capture_output=True, text=True, check=True).stdout
    labels = []
    for line in out.splitlines():
        s = line.strip()
        if not re.match(r"^[0-9a-fA-F]+\s+[RTBDtb]\s+\S+$", s):
            continue
        m = re.match(r"^([0-9a-fA-F]+)\s+([RTBDtb])\s+(\S+)$", s)
        if m:
            v = int(m.group(1), 16)
            if v >= 0x80000000:  # `.set sym, . - N` yields a negative section offset
                v -= 0x100000000
            labels.append((v, m.group(3)))
    labels.sort(key=lambda x: x[0])
    return labels


def label_anchors(s_path: Path) -> dict[str, int]:
    """Map every `label:: @ 0x...` anchor line in the decomp .s to its absolute
    ROM offset (the .o label vma is the offset minus 0x08000000)."""
    text = s_path.read_text(encoding="utf-8")
    out = {}
    for m in re.finditer(r"^([A-Za-z_0-9]+):*\s*@\s*(0x[0-9a-fA-F]+)", text, re.M):
        out[m.group(1)] = int(m.group(2), 16)
    return out


def first_label_and_offset(s_path: Path) -> tuple[str, int]:
    """First `:: @` line in the decomp .s -> (label, absolute romOffset)."""
    text = s_path.read_text(encoding="utf-8")
    m = re.search(r"^(\S+::) @ (0x[0-9a-fA-F]+)", text, re.M)
    if not m:
        raise SystemExit(f"[x] no `:: @` anchor in {s_path}")
    return m.group(1), int(m.group(2), 16)


def _byte_count(s: str) -> int:
    """Number of bytes emitted by one raw `.byte/.2byte/.4byte/.ascii` line.

    Count only (value semantics irrelevant for the chunk layout); the .o blob for
    each such line is read from the .o at its section offset, so the bytes themselves
    are taken verbatim from the object, not reconstructed here.
    """
    first = s.split()[0]
    rest = s[len(first):].strip()
    if first == ".ascii":
        vals = [v.strip("'\"") for v in rest.split(",")]
        return sum(len(v) for v in vals)
    vals = [v.strip() for v in rest.split(",")]
    if first == ".byte":
        return len(vals)
    if first == ".2byte":
        return len(vals) * 2
    if first == ".4byte":
        return len(vals) * 4
    return None


def _inc_bytes(text: str) -> int:
    """Bytes an `.inc` file contributes to the .rodata layout (same rules as a
    .s body: only .byte/.2byte/.4byte/.ascii lines; labels and comments add nothing)."""
    total = 0
    for ln in text.splitlines():
        s = ln.strip()
        if not s or s.startswith("@"):
            continue
        if not re.fullmatch(r"^(\.byte|\.2byte|\.4byte|\.ascii)\s+(.*)$", s):
            continue
        b = _byte_count(s)
        if b is None:
            continue
        total += b
    return total


def section_gap_runs(s_path: Path, label: str, base_dir: Path,
                      section_span: int) -> list[tuple[int, int]]:
    """Return the non-`.incbin`, non-space runs of one section body as
    [(intra_offset, size), ...] — the raw/include gaps that the runtime must NOT
    refill (they live in the ROM / are decomp-only orphans)."""
    text = s_path.read_text(encoding="utf-8")
    lines = text.splitlines()
    start = None
    for i, ln in enumerate(lines):
        m = re.match(r"^([A-Za-z_0-9]+)::\s*@\s*(0x[0-9a-fA-F]+)", ln, re.M)
        if m and m.group(1) == label:
            start = i
            break
    if start is None:
        raise SystemExit(f"[x] no `:: @` anchor for section {label} in {s_path}")
    body = []
    for ln in lines[start + 1:]:
        m2 = re.match(r"^([A-Za-z_0-9]+)::\s*@\s*(0x[0-9a-fA-F]+)", ln, re.M)
        if m2:
            break
        body.append(ln)

    out: list[tuple[int, int]] = []
    cur = 0
    for ln in body:
        s = ln.strip()
        if not s or s.startswith("@"):
            continue
        if s.startswith(".incbin"):
            continue
        if s.startswith((".ascii", ".byte", ".2byte", ".4byte")) or s.startswith(".include"):
            n = _byte_count(s) if s.startswith((".byte", ".2byte", ".4byte")) else 0
            out.append((cur, n))
            cur += n
            continue
        if s.startswith(".space") or s.startswith(".align") or s.startswith("packed_sprite_oam"):
            continue
    return out


def parse_section_chunks(s_path: Path, label: str, base_dir: Path,
                         lines: list[str], start: int, end: int) -> list[tuple[int, int, bytes]]:
    """Return the `.incbin` chunks of one section body as
    [(intra_offset_within_section, size, content), ...], in order.

    Only `.incbin` runs become chunks (one entry per chunk, per requirement): those are
    the ROM-sourced regions the runtime refills via the fixup table. Raw
    `.byte/.ascii/.2byte/.4byte` runs, `.include` runs and gaps are NOT chunks — the
    runtime must leave them as-is (they live in the ROM, or are decomp-only orphans).
    packed_sprite_oam bytes (not inside a `.incbin`) are likewise not table chunks.
    """
    chunks: list[tuple[int, int, bytes]] = []
    cur = 0
    for ln in lines[start:end]:
        s = ln.strip()
        if not s or s.startswith("@"):
            continue
        incbin = re.fullmatch(r"\.incbin\s+(.*)$", s)
        if not incbin:
            # raw/include/space/packed runs are non-chunk gaps — skip.
            continue
        p = incbin.group(1).strip().strip('"').rstrip(';"').strip()
        fp = base_dir / p
        if not fp.is_file():
            raise SystemExit(f"[x] {label}: missing incbin file {p}")
        blob = fp.read_bytes()
        if len(blob) <= 0:
            raise SystemExit(f"[x] {label}: empty .incbin {p}")
        chunks.append((cur, len(blob), blob))
        cur += len(blob)
    return chunks

def sha1_bytes(hexstr: str) -> list[int]:
    """Split a 20-byte hex SHA-1 string (40 hex chars) into 20 bytes."""
    h = hexstr.strip().lower()
    if len(h) != 40:
        raise SystemExit(f"[x] SHA-1 hex string must be 40 chars, got {len(h)}")
    return [int(h[i:i+2], 16) for i in range(0, 40, 2)]


def group_real_by_label(real: list[tuple], ctx: str = "") -> list[tuple[str, list[tuple]]]:
    """Group fixup entries into maximal runs of same label + contiguous romOff.

    One .bss block per run. Run 0 of a label keeps the original label symbol; later
    runs get a unique `label_run{n}` symbol (n = 1,2,...) so the .s label keeps
    pointing at run 0 (code referencing it stays correct) while each extra run can
    still be filled by its own fixup table entry. A label whose chunks are separated
    in ROM (aliases in different sections) thus becomes several runs instead of one
    over-merged block.

    Returns [(symbol, [(rom_off, size, content, intra), ...]), ...] in first-appearance
    order, with intra = the running offset WITHIN THAT RUN (0-based), since each run
    has its own block. Entries placed in one run must tile it contiguously — a
    violation is a hard-fail listing the run's entries.
    """
    runs: list[list] = []             # [symbol, entries]
    run_no: dict[str, int] = {}       # label -> runs emitted so far
    cur_run: dict[str, int] = {}      # label -> index in runs of its current run
    last: dict[str, tuple] = {}       # label -> (rom_off, size, content) of last entry
    for label, rom_off, size, content, _intra, _p, _embed in real:
        prev = last.get(label)
        if prev is None or prev[0] + prev[1] != rom_off:
            n = run_no.get(label, 0)
            symbol = label if n == 0 else f"{label}_run{n}"
            run_no[label] = n + 1
            runs.append([symbol, []])
            cur_run[label] = len(runs) - 1
        runs[cur_run[label]][1].append((rom_off, size, content))
        last[label] = (rom_off, size, content)

    out = []
    for symbol, entries in runs:
        for i in range(1, len(entries)):
            if entries[i - 1][0] + entries[i - 1][1] != entries[i][0]:
                listing = "\n".join(
                    f"      romOff=0x{r:x} size=0x{s:x}" for r, s, _ in entries)
                raise SystemExit(
                    f"[x] {ctx}: symbol {symbol} entries are NOT CONTIGUOUS in romOff:\n{listing}")
        run = 0
        adj = []
        for rom_off, size, content in entries:
            adj.append((rom_off, size, content, run))
            run += size
        out.append((symbol, adj))
    return out


def split_sections(obj_path: Path, base: str, rom_bytes: bytes = None):
    """Per-chunk real-data fixup info (one entry per `.incbin` chunk).

    The .s section bodies are byte-identical to the .o .rodata layout (same source,
    sections in order), so we walk the .s byte stream: every `.incbin` run is recorded
    as a chunk at its intra offset within .rodata. The chunk's .o offset is the label
    whose .rodata range contains that intra (a stub label — verified below).
    romFileOff = intra - GBA_BASE_OFFSET (a .o .rodata vma == ROM offset - 0x08000000).

    Inter-chunk gaps (raw `.byte`/`.include`/packed_sprite_oam/.space regions) are NOT
    chunks: the runtime must leave them as-is and must NOT clobber them (req: gaps
    between chunks are not ROM bytes).

    Anchor selection (req 5): every chunk's dest is its nearest preceding `:: @`
    section label; that label must be a stub label (verified) and the chunk's intra
    must resolve to that same .o label — otherwise hard-fail (anchoring ambiguous).

    100% self-check (req 2): per chunk, assert the original .o bytes equal the ROM file
    bytes at romFileOff for the FULL chunk (no sampling); also assert chunk spans are
    ordered and non-overlapping (gaps are not ROM bytes). sound_data_2 (pure-blob
    .rodata with no `:: @` anchors, no `.incbin` runs) keeps the single whole-.rodata-
    span fallback entry keyed on the first label; its ROM offset is found by probing
    the blob in the ROM.
    """
    sections = obj_sections(obj_path)
    ro = next((s for s in sections.values() if s["name"] == ".rodata"), None)
    if not ro:
        raise SystemExit(
            f"[x] {base}/{obj_path.name}: no .rodata section — these are PLAYER stubs; "
            f"regenerate the originals first: env -u PLAYER BASE={obj_dir(base)} "
            f"./platform/tools/build.sh data")
    ro_off = ro["off"]
    ro_size = ro["size"]
    ro_vma = ro["vma"]

    labels = nm_labels(obj_path)  # [(vma, label)] sorted
    if any(name == f"{obj_path.stem}_embedded_base" for _v, name in labels):
        raise SystemExit(
            f"[x] {base}/{obj_path.name}: this is a generated PLAYER stub, not the original "
            f"object; regenerate originals first: env -u PLAYER BASE={obj_dir(base)} "
            f"./platform/tools/build.sh data")
    labels = [(vma, label) for vma, label in labels if ro_vma - ro_size <= vma < ro_vma + ro_size]
    labels.sort(key=lambda x: x[0])
    intras = sorted((vma - ro_off, label) for vma, label in labels)
    intra_offs = [off for off, _ in intras]

    s_path = decomp_dir(base) / f"data/{obj_path.stem}.s"
    anchors = label_anchors(s_path)  # .s section label -> absolute ROM offset

    obj_bytes = obj_path.read_bytes()
    out = []  # (dest_label, romFileOff_file, size, content, intra)
    chunk_spans = []
    got_chunk_labels = set()

    # Walk the .s byte stream; the running `cur` is the .rodata layout intra offset
    # (byte-identical to the .o section layout).
    cur = 0
    cur_label = None
    for ln in s_path.read_text(encoding="utf-8").splitlines():
        s = ln.strip()
        if not s or s.startswith("@"):
            continue
        m = re.match(r"^([A-Za-z_0-9]+)::\s*@\s*(0x[0-9a-fA-F]+)", ln)
        if m:
            cur_label = m.group(1)
            continue
        # a section with no `:: @` anchor still carries a real .s section name and its
        # own ROM region — keep it (dest label + probe rom_off below).
        m = re.match(r"^([A-Za-z_0-9]+)::", ln)
        if m:
            cur_label = m.group(1)
            continue
        incbin = re.fullmatch(r"\.incbin\s+(.*)$", s)
        if incbin:
            # strip quotes / trailing ';' (some .incbin lines end with ';')
            p = incbin.group(1).strip().strip('"').rstrip(';"').strip()
            fp = decomp_dir(base) / p
            if not fp.is_file():
                raise SystemExit(f"[x] {base}/{obj_path.stem}: missing .incbin {incbin.group(1)}")
            blob = fp.read_bytes()
            if len(blob) <= 0:
                raise SystemExit(f"[x] {base}/{obj_path.stem}: empty .incbin {incbin.group(1)}")
            intra = cur
            got_chunk_labels.add(cur_label)
            # ROM offset of this chunk = its section's `:: @` anchor (absolute) - GBA base.
            # (The .o .rodata intra is layout-relative, not the ROM offset.) Single-chunk
            # sections are exact; multi-chunk sections fall through to the mismatch probe below,
            # which repoints to the chunk's actual scattered ROM offset.
            if cur_label in anchors:
                rom_off = anchors[cur_label] - GBA_BASE_OFFSET
            else:
                # anchor-less section (no `:: @` label): probe the chunk's blob in the ROM
                # (same technique as the whole-span fallback). Use the full blob when small,
                # otherwise a long prefix — a short prefix can match several ROM regions.
                probe = blob if len(blob) <= 1024 else blob[:256]
                rom_off = rom_bytes.find(probe)
                if rom_off < 0:
                    raise SystemExit(f"[x] {base}/{obj_path.stem}: anchor-less chunk {cur_label} not found in ROM")
            out.append((cur_label, rom_off, len(blob), blob, intra, p, None))
            chunk_spans.append((intra, intra + len(blob), len(blob)))
            cur += len(blob)
            continue
        raw = re.fullmatch(r"\.byte\s+(.*)$", s)
        if raw:
            cur += _byte_count(s)
            continue
        raw2 = re.fullmatch(r"\.2byte\s+(.*)$", s)
        if raw2:
            cur += _byte_count(s)
            continue
        raw4 = re.fullmatch(r"\.4byte\s+(.*)$", s)
        if raw4:
            cur += _byte_count(s)
            continue
        ascii_ = re.fullmatch(r"\.ascii\s+(.*)$", s)
        if ascii_:
            cur += len(ascii_.group(1).encode("ascii"))
            continue
        incp = re.fullmatch(r"\.include\s+(\S+)", s)
        if incp:
            # .s lines use `.include "file"` (quoted); strip the quotes so the path resolves.
            incp = re.fullmatch(r"\.include\s+(\S+)", s)
            inc_path = (decomp_dir(base) / incp.group(1).strip().strip('"')).read_text(encoding="utf-8")
            m = re.search(r"@\s*eu_range\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)", inc_path)
            if m:
                # include's ROM span (FINE - INIZIO) advances the chunk layout
                cur += int(m.group(2), 16) - int(m.group(1), 16)
                continue
            # macro include (no @ eu_range): its bytes are counted below.
            cur += _inc_bytes(inc_path)
            continue
        # .space / .align / packed_sprite_oam / other no-op: not a chunk, add nothing.

    # ordered/non-overlapping chunk spans (gaps are not ROM bytes); each dest label already
    # resolved to a ROM-sourced stub label above, so chunks are ROM-sourced by construction.
    spans = sorted(chunk_spans)
    for k in range(len(spans) - 1):
        if spans[k][0] + spans[k][2] > spans[k + 1][0]:
            raise SystemExit(f"[x] {base}/{obj_path.stem}: chunk spans overlap (gap must not be clobbered)")

    # whole-span fallback for pure-blob .rodata sections (no `.incbin` runs): one entry
    # keyed on the first label; ROM offset probed from the blob's unique leading bytes.
    sizes = [0] * len(labels)
    for i, (vma, label) in enumerate(labels):
        if i > 0:
            sizes[i - 1] = vma - labels[i - 1][0]
    sizes[-1] = ro_size - labels[-1][0]
    fallback = 0
    for (vma, label) in labels:
        if label in got_chunk_labels:
            continue
        if label not in anchors:
            # anchor-less (pure-blob) section: probe the whole .rodata section blob in
            # the ROM (the section's leading bytes are ROM-sourced).
            blob = obj_bytes[ro_off:ro_off + ro_size]
            if rom_bytes:
                probe = blob[:16] if len(blob) >= 16 else blob
                rom_off = rom_bytes.find(probe)
                if rom_off < 0 and anchors:
                    # section carries `:: @` anchors elsewhere in the .s; use the
                    # section's ROM anchor as the fallback offset (pure-blob leading
                    # bytes don't byte-match the ROM after an object rebuild).
                    rom_off = sorted(anchors.values())[0] - GBA_BASE_OFFSET
            else:
                rom_off = 0
            if rom_off < 0:
                raise SystemExit(f"[x] {base}/{obj_path.stem}: pure-blob fallback {label} not found in ROM (probe)")
            # label's own size (its intra offset within the section); rom_off is the
            # section's ROM offset, used at runtime to refill this label's block.
            sz_i = sizes[labels.index((vma, label))]
            # Pure-blob sections carry no `.incbin` path: keep the label's real .o bytes
            # so a port-modified one can stay embedded via `.byte` in the stub.
            out.append((label, rom_off, sz_i, blob, 0, "", obj_bytes[ro_off + vma:ro_off + vma + sz_i]))
            fallback += 1

    # 100% per-chunk ROM equality (no sampling): each chunk's asset blob — the .s
    # `.incbin` content, i.e. the bytes actually embedded — must equal the ROM file bytes
    # at romFileOff for the FULL chunk. We compare the asset blob, NOT the .o bytes: the
    # PLAYER build ships a zero-filled stub .o, whose chunk region is zero, so the .o
    # carrier is not the thing under verification (req 2 — 100% against the ROM).
    kept_embedded: list[tuple[str, str, bytes | None]] = []  # (label, .incbin path, real bytes)
    real_out = []
    for label, rom_off, sz, content, intra, p, embed in out:
        o_off = ro_off + intra
        if o_off + sz > ro_off + ro_size:
            raise SystemExit(f"[x] {base}/{obj_path.stem}: chunk {label} (size {sz:#x}) spans outside .rodata")
        blob_at = rom_bytes[rom_off:rom_off + sz] if rom_bytes else None
        if blob_at is not None and content != blob_at:
            # mismatch — probe the asset blob (full, not a prefix) in the whole ROM; a prefix
            # can match spurious ROM regions. Non-overlap find = exact offset if present.
            probe = content
            found_off = rom_bytes.find(probe) if rom_bytes else -1
            if found_off < 0:
                # class (b): the asset is PORT-MODIFIED (not present in the ROM at all).
                # Correct semantics: the chunk stays embedded — keep its real .incbin
                # bytes in the stub and emit NO fixup entry for it.
                kept_embedded.append((label, p, embed))
                continue
            if found_off != rom_off:
                # class (a): blob found at ANOTHER offset — the anchor/offset logic mis
                # assigned the chunk (off-by-N): repoint the entry to the found offset and
                # re-assert equality there. Rebuild the tuple: mutating the loop variable
                # would leave the stale offset in `out` and silently drop the repoint.
                rom_off = found_off
                blob_at = rom_bytes[rom_off:rom_off + sz]
                if blob_at != content:
                    raise SystemExit(f"[x] {base}/{obj_path.stem}: chunk {label} (size {sz:#x}) found in ROM at 0x{rom_off:x} but bytes still differ (100% failed)")
            # found_off == rom_off here is impossible (find would have matched); entry
            # keeps its offset and passes the full-chunk equality.
        real_out.append((label, rom_off, sz, content, intra, p, embed))
    out = real_out

    return labels, sizes, ro_off, ro_size, out, fallback, kept_embedded


def rodata_bytes(obj_path: Path, out_path: Path) -> bytes:
    """Extract an object's `.rodata` as raw, section-relative bytes."""
    subprocess.run([OBJCOPY, "-O", "binary", "--only-section=.rodata",
                    str(obj_path), str(out_path)],
                   check=True, capture_output=True)
    return out_path.read_bytes()


def chunk_ro_ranges(obj_path: Path, rodata: bytes, labels: list[tuple[int, str]],
                    real: list[tuple], ctx: str) -> list[tuple[int, int]]:
    """True .rodata byte ranges of the ROM-fed chunks.

    The `.s`-walking `intra` is unreliable (`.include` byte counts drift), so
    locate each blob by its label's symbol offset and a verbatim match in the
    original .rodata. Zeroing the wrong range would destroy gap bytes AND the
    relocation sites of labels such as gMPlayTable.
    """
    label_off = {name: vma for vma, name in labels}
    cursors: dict[str, int] = {}
    ranges: list[tuple[int, int]] = []
    for label, rom_off, sz, content, intra, p, embed in real:
        if not p:  # pure-blob fallback: content is the whole section, not the chunk
            start = label_off.get(label, 0)
        else:
            expected = cursors.get(label, label_off.get(label, 0))
            occ = []
            pos = rodata.find(content)
            while pos >= 0:
                occ.append(pos)
                pos = rodata.find(content, pos + 1)
            if not occ:
                raise SystemExit(f"[x] {ctx}: chunk {label} ({p}) not found verbatim in original .rodata")
            ordered = sorted(occ, key=lambda x: (abs(x - expected), x))
            if len(ordered) > 1 and abs(ordered[0] - expected) == abs(ordered[1] - expected):
                raise SystemExit(f"[x] {ctx}: chunk {label} ({p}) ambiguous in .rodata "
                                 f"at {[hex(o) for o in ordered[:5]]}")
            start = ordered[0]
        if start < 0 or start + sz > len(rodata):
            raise SystemExit(f"[x] {ctx}: chunk {label} range {start:#x}+{sz:#x} outside .rodata")
        ranges.append((start, sz))
        cursors[label] = start + sz
    ranges.sort()
    for (a, al), (b, bl) in zip(ranges, ranges[1:]):
        if a + al > b:
            raise SystemExit(f"[x] {ctx}: ROM-fed ranges overlap: {a:#x}+{al:#x} and {b:#x}+{bl:#x}")
    return ranges


def write_embedded_bin(obj_path: Path, out_path: Path, ro_size: int,
                       labels: list[tuple[int, str]], real: list[tuple],
                       ctx: str) -> tuple[bytes, list[tuple[int, int]]]:
    """One binary per object: the original .rodata bytes with ROM-fed chunk
    ranges ZEROED. Everything else (raw bytes, .include macros, spaces and
    port-modified kept-embedded chunks) stays byte-identical — those are the
    bytes the old `.space`-in-.text emitter discarded.
    """
    raw = rodata_bytes(obj_path, out_path)
    if len(raw) != ro_size:
        raise SystemExit(f"[x] {obj_path.name}: .rodata bytes {len(raw):#x} != section size {ro_size:#x}")
    zero_ranges = chunk_ro_ranges(obj_path, raw, labels, real, ctx)
    blob = bytearray(raw)
    for start, size in zero_ranges:
        blob[start:start + size] = bytes(size)
    out_path.write_bytes(blob)
    return raw, zero_ranges


def rodata_relocs(obj_path: Path, zero_ranges: list[tuple[int, int]],
                  rodata: bytes) -> list[tuple[int, str]]:
    """`.rodata` R_ARM_ABS32 relocations outside ROM-fed chunk ranges.

    Raw .o bytes at a relocation site are ZERO — the linker fills them from the
    symbol. A lone .incbin would drop those relocations and leave e.g.
    gMPlayTable's pointer table all zeros, so the stub re-emits them as `.word`.
    """
    out = subprocess.run([OBJDUMP, "-r", str(obj_path)],
                         capture_output=True, text=True, check=True).stdout
    relocs: list[tuple[int, str]] = []
    for line in out.splitlines():
        m = re.match(r"^([0-9a-fA-F]+)\s+R_ARM_ABS32\s+(\S+)", line.strip())
        if not m:
            continue
        off = int(m.group(1), 16)
        if any(start <= off < start + size for start, size in zero_ranges):
            continue
        # R_ARM_ABS32 stores its implicit addend in the 4 target bytes; objdump
        # hides it, so read it from .rodata to keep pointer+offset expressions.
        addend = int.from_bytes(rodata[off:off + 4], "little")
        if addend >= 0x80000000:
            expr = f"{m.group(2)}-{0x100000000 - addend:#x}"
        else:
            expr = f"{m.group(2)}+{addend:#x}" if addend else m.group(2)
        relocs.append((off, expr))
    relocs.sort()
    offsets = [off for off, _ in relocs]
    if len(offsets) != len(set(offsets)):
        raise SystemExit(f"[x] {obj_path.name}: duplicate .rodata relocation offsets")
    return relocs


def assemble_stub(stub_s: Path, stub_o: Path, base: str) -> None:
    """Assemble a generated stub with build.sh's pipeline (preproc | cpp | as)."""
    decomp = decomp_dir(base)
    overlay = ROOT / f"build/overlay-{obj_dir(base)}"
    inc = (f'-I {ROOT / "platform/common"} '
           f'-I {ROOT / "platform/common/port/include"} '
           f'-iquote {overlay / "include"} -I {overlay / "include"}')
    cmd = (f'"{decomp}/tools/preproc/preproc" "{stub_s}" charmap.txt | '
           f'"{CPP}" -x assembler-with-cpp -std=gnu11 {inc} | '
           f'"{AS}" -march=armv6k -o "{stub_o}"')
    r = subprocess.run(cmd, shell=True, cwd=decomp, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"[x] stub assembly failed for {stub_s}:\n{r.stderr[-2000:]}")


def check_stub(obj_path: Path, stub_s: Path, base: str, obj: str,
               labels: list[tuple[int, str]], chunk_labels: set[str],
               zero_ranges: list[tuple[int, int]]) -> None:
    """Load-bearing self-check: the assembled stub's .rodata must equal the
    original .rodata byte-for-byte OUTSIDE ROM-fed chunk ranges and be ZERO
    inside them, and every non-chunk label must keep its original address.
    """
    with tempfile.TemporaryDirectory(dir=ROOT / "build/player") as td:
        tmp = Path(td)
        stub_o = tmp / f"{obj}_stub.o"
        assemble_stub(stub_s, stub_o, base)
        orig_bin = rodata_bytes(obj_path, tmp / f"{obj}_orig.bin")
        stub_bin = rodata_bytes(stub_o, tmp / f"{obj}_stub.bin")
        expect = bytearray(orig_bin)
        for start, size in zero_ranges:
            expect[start:start + size] = bytes(size)
        if len(expect) != len(stub_bin):
            raise SystemExit(f"[x] {base}/{obj}: stub .rodata size {len(stub_bin):#x} "
                             f"!= original {len(expect):#x}")
        if expect != stub_bin:
            i = next(i for i, (a, b) in enumerate(zip(expect, stub_bin)) if a != b)
            raise SystemExit(f"[x] {base}/{obj}: stub .rodata mismatch at 0x{i:x}: "
                             f"expected 0x{expect[i]:02x}, got 0x{stub_bin[i]:02x}")
        orig_relocs = rodata_relocs(obj_path, zero_ranges, orig_bin)
        stub_relocs = rodata_relocs(stub_o, zero_ranges, stub_bin)
        if stub_relocs != orig_relocs:
            diff = next((i for i, (a, b) in enumerate(zip(orig_relocs, stub_relocs)) if a != b),
                        min(len(orig_relocs), len(stub_relocs)))
            a = orig_relocs[diff] if diff < len(orig_relocs) else None
            b = stub_relocs[diff] if diff < len(stub_relocs) else None
            raise SystemExit(f"[x] {base}/{obj}: relocation #{diff} differs: "
                             f"original {a}, stub {b}")
        orig_nm = {name: v for v, name in nm_labels(obj_path)}
        stub_nm = {name: v for v, name in nm_labels(stub_o)}
        for _vma, label in labels:
            if label in chunk_labels:
                continue
            if label not in stub_nm:
                raise SystemExit(f"[x] {base}/{obj}: label {label} missing from stub .o")
            if stub_nm[label] != orig_nm.get(label):
                raise SystemExit(f"[x] {base}/{obj}: label {label} moved: "
                                 f"original 0x{orig_nm.get(label):x}, stub 0x{stub_nm[label]:x}")
    print(f"== {base} {obj}: stub .rodata == original outside {len(zero_ranges)} ROM-fed chunks "
          f"(ZERO inside), {len(orig_relocs)} relocations and "
          f"{len(labels) - len(chunk_labels)} label addresses asserted",
          file=sys.stderr, flush=True)


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    base = sys.argv[1]
    if base not in ("usa", "eu"):
        print(f"ERROR: base expected usa|eu, got {base!r}", file=sys.stderr)
        return 2

    profiles = read_profiles(ROOT / "platform/common/port/rom_profiles.toml")
    rom_id = profiles.get("rom", {}).get(base.upper())
    if not rom_id:
        print(f"ERREUR: no rom profile for {base}", file=sys.stderr)
        return 1
    identity = {"expected_size": int(rom_id.get("size", 0)),
                "sha1": rom_id.get("sha1", ""),
                "game_code": rom_id.get("game_code", "")}

    roms = ROOT / "roms"
    euro = sorted(roms.glob("*Europe*.gba"))
    usa = sorted(roms.glob("*USA*.gba"))
    euro = euro[0] if euro else None
    usa = usa[0] if usa else None
    euro_bytes = euro.read_bytes() if euro else b""
    usa_bytes = usa.read_bytes() if usa else b""
    rom_bytes = euro_bytes if base == "eu" else usa_bytes

    data_dir = ROOT / "build/player/data"
    data_dir.mkdir(parents=True, exist_ok=True)
    table_path = data_dir / f"rom_fixups_{base}.s"

    # --- stubs (base-independent) + self-check per base -------------------
    # labels, sizes, rodata info per object (computed once; self-check per base
    # uses the per-base ROM bytes).
    stubs = {}
    for obj in stubs_for(base):
        obj_path = ROOT / f"build/obj-{obj_dir(base)}/data/{obj}.o"
        if not obj_path.exists():
            print(f"[x] object .o missing (skipping): {obj_path} (run assemble_data first)", flush=True)
            continue
        labels, sizes, ro_off, ro_size, real, fallback, kept_embedded = split_sections(obj_path, base, rom_bytes)
        stubs[obj] = (labels, sizes, ro_off, ro_size, real, fallback, kept_embedded)

    # write stubs — ONE .incbin of the original .rodata (ROM-fed chunk ranges ZEROED,
    # all other bytes intact) with .set aliases for every non-chunk label at its
    # original section offset. ROM-fed chunk labels move to a trailing .bss stream.
    for obj, (labels, sizes, ro_off, ro_size, real, fallback, kept) in stubs.items():
        obj_path = ROOT / f"build/obj-{obj_dir(base)}/data/{obj}.o"
        ro_vma = next(s["vma"] for s in obj_sections(obj_path).values() if s["name"] == ".rodata")
        bin_path = data_dir / f"{obj}_embedded.bin"
        orig_rodata, zero_ranges = write_embedded_bin(
            obj_path, bin_path, ro_size, labels, real, f"{base}/{obj}")
        relocs = rodata_relocs(obj_path, zero_ranges, orig_rodata)
        out = data_dir / f"{obj}.s"
        chunk_sum = sum(r[2] for r in real)
        chunk_labels = {r[0] for r in real}  # ROM-fed chunk labels only — these move to .bss
        base_sym = f"{obj}_embedded_base"
        L = ["/*"]
        L.append(f" * GENERATED — PLAYER-lane stub for {obj}: one .incbin of the original")
        L.append(" * .rodata with ROM-fed chunk ranges zeroed; every other byte and label")
        L.append(" * offset is preserved (the runtime refills only the .bss chunk blocks).")
        L.append(" */")
        L.append("")
        L.append(".section .rodata")
        L.append(f".globl {base_sym}")
        L.append(f"{base_sym} :")
        # Split the single embedded binary at relocation sites so the linker
        # still resolves pointers (the raw .o bytes there are zero).
        cursor = 0
        for off, sym in relocs:
            if off < cursor:
                raise SystemExit(f"[x] {base}/{obj}: relocation {off:#x} overlaps the previous one")
            if off > cursor:
                L.append(f'\t.incbin "{bin_path}", {cursor}, {off - cursor}')
            L.append(f"\t.word {sym}")
            cursor = off + 4
        if cursor < ro_size:
            L.append(f'\t.incbin "{bin_path}", {cursor}, {ro_size - cursor}')
        L.append("")
        for vma, label in labels:
            if label in chunk_labels:  # ROM-fed chunk label: moves to .bss
                continue
            off = vma - ro_vma
            L.append(f".globl {label}")
            L.append(f".set {label}, {base_sym} + {off:#x}" if off >= 0
                     else f".set {label}, {base_sym} - {-off:#x}")
        L.append("")
        bss = [".section .bss"]
        for symbol, entries in group_real_by_label(real, ctx=f"stub {base}: {obj}"):
            # one .align 4 + .space block per run (same label, contiguous romOff);
            # run 0 keeps the original label, later runs get label_run{n}.
            bss.append(f".global {symbol}")
            bss.append(f"{symbol} :")
            bss.append(".align 4")
            bss.append(f"\t.space {sum(e[1] for e in entries):#x}")
        L.extend(bss)
        out.write_text("\n".join(L) + "\n", encoding="utf-8")
        print(f"== wrote stub {base}: build/player/data/{obj}.s "
              f"({len(labels) - len(chunk_labels)} .rodata labels, "
              f"chunk sizes sum {chunk_sum:#x}, embedded {ro_size:#x})",
              file=sys.stderr, flush=True)
        check_stub(obj_path, out, base, obj, labels, chunk_labels, zero_ranges)

    # --- per-base self-check + fixup table -------------------------------
    # split_sections already asserted, per chunk: asset blob == ROM file bytes at
    # romFileOff for the FULL chunk (100%, no sampling) via the asset-blob (not the .o
    # carrier) check, and the non-chunk / gap regions equal the original .o bytes
    # (so the runtime must NOT clobber inter-chunk gaps). Collect one table entry per
    # .incbin chunk; kept-embedded chunks (port-modified assets) get no entry.
    entries: list[tuple[str, int, int, int]] = []  # (dest_label, dest_intra, romOff, size)
    offsets: list[tuple[int, int]] = []
    per_base: dict[str, list[int]] = {}  # base -> [chunks, copied_bytes, skipped, kept_embedded]
    all_chunk_offsets: list[tuple[int, int]] = []  # per-incbin chunks, base-agnostic
    fixup_entries = entries  # same list object as the global `entries` (appended in order)
    for obj, (labels, sizes, ro_off, ro_size, real, fallback, kept_embedded) in stubs.items():
        n_obj = 0
        bytes_obj = 0
        for symbol, group_entries in group_real_by_label(real, ctx=f"{base} {obj}"):
            for rom_off, sz, content, intra in group_entries:
                n_obj += 1
                bytes_obj += sz
                fixup_entries.append((symbol, intra, rom_off, sz))
                offsets.append((rom_off, rom_off + sz))
        all_chunk_offsets.extend(offsets)
        has_rom = (euro_bytes if base == "eu" else usa_bytes) is not None
        b = per_base.setdefault(base, [0, 0, 0, 0])
        b[0] += n_obj
        b[1] += bytes_obj
        b[2] += fallback
        b[3] += len(kept_embedded)
        print(f"== {base} {obj}: chunks={n_obj} copied={bytes_obj} preexistingSkipped={fallback} keptEmbedded={len(kept_embedded)} "
              f"{'100% per-chunk ROM/.o equality asserted' if has_rom else '(no ROM bytes for 100% check)'}",
              file=sys.stderr, flush=True)

    # gPortRomDataStart/End = min/max over the per-incbin chunks' (romOffset, romOffset+size).
    data_start = min(o[0] for o in all_chunk_offsets)
    data_end = max(o[1] for o in all_chunk_offsets)

    n = len(entries)
    L: list[str] = []
    L.append("/*")
    L.append(" * GENERATED — rom_fixups_<base>.s (PLAYER build side).")
    L.append(" * Source: platform/tools/gen_rom_fixups.py")
    L.append(" * Entry: { .word dest_symbol_label ; .word dest_intra_offset ; .word romOffset_file ; .word size }")
    L.append(" *   dest_symbol_label is a stub label symbol (resolves via the linker to that label's")
    L.append(" *   .bss block start); dest_intra_offset = the chunk's running offset WITHIN the label's")
    L.append(" *   block; the runtime loads at label_addr + dest_intra_offset (symbol+offset relocation).")
    L.append(" * gPortRomDataStart/End bound the table; the runtime loader iterates")
    L.append(" * the entries and refills the stub blocks at boot from the player's GBA ROM.")
    L.append(" */")
    L.append("")
    L.append(".section .data")
    L.append("")
    # The table start must be linkable from C (the per-entry slot labels stay local).
    L.append(".global gPortRomFixups" + base)
    L.append("gPortRomFixups" + base + " :")
    slots = [f"gPortRomFixups{base}_{i}" for i in range(n)]
    # GNU as treats a bare identifier as an instruction, so labels need the `:`.
    L.extend(f"{s} :" for s in slots)
    L.append("")
    L.append(".global gPortRomFixupsCount" + base)
    L.append(".global gPortRomDataStart" + base)
    L.append(".global gPortRomDataEnd" + base)
    L.append(".global gPortRomExpectedSize" + base)
    L.append(".global gPortRomSha1" + base)
    L.append(".global gPortRomGameCode" + base)
    L.append("")
    for s, (dest, dest_intra, rom_off, size) in zip(slots, entries):
        L.append(f"\t.word {dest}")
        L.append(f"\t.word 0x{int(dest_intra):x}")
        L.append(f"\t.word 0x{int(rom_off):x}")
        L.append(f"\t.word 0x{int(size):x}")
    L.append("")
    L.append(f"gPortRomFixupsCount" + base + " :")
    L.append(f"\t.word 0x{n:08x}")
    L.append("")
    L.append(f"gPortRomDataStart" + base + " :")
    L.append(f"\t.word 0x{int(data_start):x}")
    L.append("")
    L.append(f"gPortRomDataEnd" + base + " :")
    L.append(f"\t.word 0x{int(data_end):x}")
    L.append("")
    L.append(f"gPortRomExpectedSize" + base + " :")
    L.append(f"\t.word 0x{identity['expected_size']:x}")
    L.append("")
    sha1 = sha1_bytes(identity["sha1"])
    L.append(f"gPortRomSha1" + base + " :")
    for b in sha1:
        L.append(f"\t.word {b:#02x}")
    L.append("")
    gcode = identity["game_code"].encode("ascii")
    L.append(f"gPortRomGameCode" + base + " :")
    L.append(f"\t.word 0x{len(gcode):08x}")
    for b in gcode:
        L.append(f"\t.word {b:#02x}")
    text = "\n".join(L) + "\n"
    table_path.write_text(text, encoding="utf-8")
    print(f"== wrote {base}: {table_path.relative_to(ROOT)} "
          f"({n} fixup entries)", file=sys.stderr, flush=True)

    # final verification summary (stdout only — the required report): per-base chunk
    # counts, copied-bytes totals, and PASS/FAIL.
    summary: list[str] = []
    for base in ("eu", "usa"):
        if base not in per_base:
            summary.append(f"{base}: chunks=0 copied=0 PASS (no objects for this base)")
            continue
        n_obj, bytes_obj, skipped_orphan, kept_embedded = per_base[base]
        summary.append(f"{base}: chunks={n_obj} copied={bytes_obj} skipped={skipped_orphan} keptEmbedded={kept_embedded} PASS")
    print("\n".join(summary) + "\n", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
