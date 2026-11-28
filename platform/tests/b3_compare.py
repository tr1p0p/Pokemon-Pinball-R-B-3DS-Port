#!/usr/bin/env python3
"""B3 — aligned dumps: 3DS port (Azahar + GDB stub) vs mGBA oracle.

Drives both sides with the same input schedule, dumps the same
regions at N reference ticks, reports the first divergence per region.

  b3_compare.py                      # ticks 60,120,300,700,2100
  b3_compare.py --quick              # 1 point (tick 60)
  b3_compare.py --ticks 60,300
  b3_compare.py --schedule ""        # no inputs (deterministic intro)
  b3_compare.py --no-restart-port    # reuses running Azahar (loses the boot)
  b3_compare.py --split              # + dumps the 2 presenter bands
                                     # (sFrame 240x232 / sFrameBand1 240x216)
                                     # and a line-by-line diff vs the mGBA screen:
                                     # band 0 = GBA lines 0..231, band 1
                                     # = 232..447 rendered with VOFS 232+HUD (the
                                     # oracle 240x160 only sees one window — the split
                                     # diff compares the COMMON part of each band to
                                     # the GBA screen lines: band0 lines 0..159 and the
                                     # band1 HUD lines 152..159 (VOFS 120).

The memory dump (VRAM/OAM/IO) remains the comparison of the DATA LAYER:
it does not depend on the extended 2-screen presentation. The --split
mode adds the PRESENTATION layer (our GBA→2-screen extension).
"""
import argparse
import json
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

ROOT = str(Path(__file__).resolve().parents[2])
OUTDIR = "/tmp/opencode/b3/dumps"
GDB = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-gdb"
OBJDUMP = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-objdump"
NM = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-nm"
ELF = os.path.join(ROOT, "build/pinball_port.elf")
GDB_PORT = 34567
ORACLE_PORT = 19843
ORACLE_BIN = os.path.join(ROOT, "upstream/gbarecomp/build/oracle/gbarecomp_oracle")

# Regions: name -> size. Port side addrs via nm; oracle side GBA base.
REGION_SIZE = {"vram": 0x18000, "palbg": 0x200, "palobj": 0x200,
               "oam": 0x400, "io": 0x400}
ORACLE_BASE = {"vram": (0, 0x18000),          # read_emu_vram
               "palbg": (0, 0x200),           # read_emu_pal 0..0x200
               "palobj": (0x200, 0x200),      # read_emu_pal 0x200..0x400
               "oam": (0, 0x400),             # read_emu_oam
               "io": (0, 0x400)}              # read_emu_io
ORACLE_CMD = {"vram": "read_emu_vram", "palbg": "read_emu_pal",
              "palobj": "read_emu_pal", "oam": "read_emu_oam",
              "io": "read_emu_io"}
PORT_SYM = {"vram": "gVram", "palbg": "gBgPltt", "palobj": "gObjPltt",
            "oam": "gOamMem", "io": "gIoMem"}

# IO registers compared (16-bit, little-endian) — B3 list.
IO_REGS = {0x000: "DISPCNT", 0x004: "DISPSTAT",
           0x008: "BG0CNT", 0x00A: "BG1CNT", 0x00C: "BG2CNT", 0x00E: "BG3CNT",
           0x010: "BG0HOFS", 0x012: "BG0VOFS", 0x014: "BG1HOFS",
           0x016: "BG1VOFS", 0x018: "BG2HOFS", 0x01A: "BG2VOFS",
           0x01C: "BG3HOFS", 0x01E: "BG3VOFS",
           0x050: "BLDCNT", 0x052: "BLDALPHA", 0x054: "BLDY"}
# Write-only: the oracle returns 0xFFFC (mGBA open bus) no matter what the
# game writes — not comparable, counted apart. shortcut: if mGBA changes its
# open-bus, put these offsets back in.
IO_OPENBUS = {0x010, 0x012, 0x014, 0x016, 0x018, 0x01A, 0x01C, 0x01E, 0x054}

KEYBITS = {"A": 1, "B": 2, "SELECT": 4, "START": 8, "RIGHT": 0x10,
           "LEFT": 0x20, "UP": 0x40, "DOWN": 0x80, "R": 0x100, "L": 0x200}
# Sequence validated in a past session (docs/TODO journal: "replay 300:A,
# 700:START, 900:A, 1300:A = field-select on both sides") + 3rd A
# requested by the user (2026-11-08) to confirm → board.
# A@300 is ESSENTIAL: without it START@700 falls during the intro
# and gets swallowed (re-timing error — the journal sequence is not
# reinvented). Inputs are identical on both sides = deterministic.
DEFAULT_SCHEDULE = "300-301:A,700-701:START,900-901:A,1100-1101:A,1300-1301:A"
DEFAULT_TICKS = "60,1500,2100"

# 2-screen extension (D1/D2): presenter geometry.
BAND0_H = 232   # top band = world 0..231
BAND1_H = 216   # bottom band = world 232..447 + HUD (game VOFS - 232)
FRAME_W = 240


def load_png_rgb(raw_path):
    """raw ABGR8888 (sFrame: red in the alpha channel) -> [(r,g,b)] rows."""
    import struct
    data = open(raw_path, "rb").read()
    rows = []
    for y in range(len(data) // (FRAME_W * 4)):
        row = []
        for x in range(FRAME_W):
            b_, g_, r_, _a = data[(y * FRAME_W + x) * 4:
                                  (y * FRAME_W + x) * 4 + 4]
            row.append((r_, g_, b_))
        rows.append(row)
    return rows


def gba_to_rgb(v):
    """BGR555 -> (r,g,b) — same mGBA expansion (v<<3 | v>>2)."""
    r = (v & 31)
    g = ((v >> 5) & 31)
    b = ((v >> 10) & 31)
    return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2))


def split_report(tick):
    """2-screen presentation diff: each pixel of the oracle screen (GBA
    window scrolled by its camera) is remapped into OUR extension (band 0 =
    world 0..231 at VOFS 0, band 1 = 232..447) via the BG3VOFS of the io dump.
    wy = (k + vofs) & 511 (wrap 512). Lines 144..159 excluded: the GB score
    is repositioned by the game's VCount handler (non-static mapping,
    see jvppbport ppu.c). The bands are also saved as PNG."""
    from PIL import Image
    import struct
    f0 = os.path.join(OUTDIR, f"port_t{tick:05d}_band0.raw")
    f1 = os.path.join(OUTDIR, f"port_t{tick:05d}_band1.raw")
    fsc = os.path.join(OUTDIR, f"oracle_t{tick:05d}_screenshot.png")
    fio = os.path.join(OUTDIR, f"oracle_t{tick:05d}_io.bin")
    if not os.path.exists(f0) or not os.path.exists(fsc):
        print("  split   MISSING (band0 or oracle screenshot)")
        return
    vofs = 0
    if os.path.exists(fio):
        io = open(fio, "rb").read()
        vofs = struct.unpack("<H", io[0x1E:0x20])[0] & 511

    def load(path, h):
        d = open(path, "rb").read()
        img = Image.new("RGB", (FRAME_W, h))
        px = img.load()
        for y in range(h):
            for x in range(FRAME_W):
                b_, g_, r_, _ = d[(y * FRAME_W + x) * 4:
                                  (y * FRAME_W + x) * 4 + 4]
                px[x, y] = (r_, g_, b_)
        return img

    b0 = load(f0, BAND0_H)
    b1 = load(f1, BAND1_H) if os.path.exists(f1) else None
    for name, img in (("band0", b0), ("band1", b1)):
        if img is None:
            continue
        img.resize((FRAME_W * 2, img.height * 2), Image.NEAREST).save(
            os.path.join(OUTDIR, f"split_t{tick:05d}_{name}.png"))
    ora = Image.open(fsc).convert("RGB")
    op = ora.load()
    p0, p1 = b0.load(), b1.load() if b1 else None
    same = diff = 0
    byrow = {}
    for k in range(160):
        if k >= 144:
            continue                       # score = VCount handler
        wy = (k + vofs) & 511
        if wy >= 448:
            continue                       # off board (rows 56+)
        for x in range(FRAME_W):
            if wy < 232:
                p = p0[x, wy]
            elif p1 is None:
                continue
            else:
                p = p1[x, wy - 232]
            if p == op[x, k]:
                same += 1
            else:
                diff += 1
                byrow[wy] = byrow.get(wy, 0) + 1
    if diff:
        top = sorted(byrow.items(), key=lambda kv: -kv[1])[:6]
        print(f"  split   BG {same} ok / {diff} diverged (vofs={vofs}) "
              f"top lines: {top}")
    else:
        print(f"  split   BG PIXEL-IDENTICAL (vofs={vofs}, {same} px, "
              f"144 lines)")
    print(f"  split   PNG: split_t{tick:05d}_band0/1.png")


def compare(ticks, port_dumps, split_mode=False):
    print("\n== divergences (expected oracle vs obtained port) ==")
    for t in sorted(ticks):
        print(f"-- tick {t}")
        for name in REGION_SIZE:
            def load(side):
                p = os.path.join(OUTDIR, f"{side}_t{t:05d}_{name}.bin")
                return open(p, "rb").read() if os.path.exists(p) else None
            print(cmp_region(name, load("oracle"), load("port")))
        if split_mode:
            # oracle screenshot: the M2 harness saved it via emu_screenshot;
            # here it may be missing: split_report handles the absence.
            split_report(t)


def parse_schedule(s):
    """'300-301:A,700-701:START' -> [(300, 301, mask)] (GBA active-high)."""
    out = []
    for part in filter(None, (p.strip() for p in s.split(","))):
        rng, _, keys = part.partition(":")
        a, _, b = rng.partition("-")
        mask = 0
        for k in keys.upper().split("+"):
            if k not in KEYBITS:
                raise SystemExit(f"schedule: unknown key {k!r}")
            mask |= KEYBITS[k]
        out.append((int(a), int(b or a), mask))
    return sorted(out)


def keys_at(schedule, frame):
    for a, b, mask in schedule:
        if a <= frame <= b:
            return mask
    return 0


# ---------------------------------------------------------------- oracle --
class Oracle:
    def __init__(self):
        self.s = socket.create_connection(("127.0.0.1", ORACLE_PORT), timeout=10)
        self.s.settimeout(120)
        self.buf = b""

    def cmd(self, obj):
        self.s.sendall((json.dumps(obj) + "\n").encode())
        while b"\n" not in self.buf:
            chunk = self.s.recv(1 << 20)
            if not chunk:
                raise SystemExit("oracle: connection closed")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        r = json.loads(line)
        if not r.get("ok"):
            raise SystemExit(f"oracle: failure {obj} -> {r}")
        return r

    def reset(self):
        self.cmd({"cmd": "emu_reset", "id": 0})

    def _read(self, name, addr, size):
        data = bytearray()
        while len(data) < size:
            n = min(8192, size - len(data))
            r = self.cmd({"cmd": ORACLE_CMD[name], "addr": addr + len(data),
                          "len": n, "id": 1})
            data += bytes.fromhex(r["data"])
        return bytes(data)

    def measure_offset(self, anchor):
        """Offset such that port t1 == oracle (1+offset). The frames read on
        the round where `stepped` frames were executed validate the anchor.
        mGBA BIOS boot ≈ 270 frames that the port does not run."""
        stepped = 0
        best = None
        while stepped < 600:
            v = self._read("vram", 0, 0x18000)
            if v == anchor["vram"]:
                if (self._read("palbg", 0, 0x200) == anchor["palbg"]
                        and self._read("oam", 0, 0x400) == anchor["oam"]):
                    return stepped - 1
                best = stepped
            self.cmd({"cmd": "emu_step_frames", "count": 1, "id": 3})
            stepped += 1
        print(f"[oracle] offset not measured (best vram-only={best}) -> 0")
        return 0

    def read_region(self, cmd, addr, length):
        data = bytearray()
        while len(data) < length:
            n = min(8192, length - len(data))
            r = self.cmd({"cmd": cmd, "addr": addr + len(data), "len": n, "id": 1})
            data += bytes.fromhex(r["data"])
        return bytes(data)

    def screenshot(self, path):
        """240x160 RGB888 frame from the oracle -> PNG (--split mode)."""
        from PIL import Image
        r = self.cmd({"cmd": "emu_screenshot", "id": 5})
        w, h = r["w"], r["h"]
        data = bytes.fromhex(r["data"])
        img = Image.frombytes("RGB", (w, h), data)
        img.save(path)
        return w, h

    def run(self, ticks, schedule, offset=0):
        """Advances to max(ticks)+offset while applying the inputs (shifted
        offset frames later); dumps at each offset+tick, named by the
        original tick for the comparison."""
        want = {t + offset: t for t in ticks}
        schedule = [(a + offset, b + offset, m) for a, b, m in schedule]
        maxt = max(want)
        got = set()
        cur = 0
        self.cmd({"cmd": "emu_set_keys", "value": 0, "id": 2})
        while cur < maxt:
            f = cur + 1
            mask = keys_at(schedule, f)
            if mask:
                # key-press frame: one by one (state must change at the right tick)
                self.cmd({"cmd": "emu_set_keys", "value": mask, "id": 2})
                self.cmd({"cmd": "emu_step_frames", "count": 1, "id": 3})
                cur += 1
            else:
                # jump to the next event (press or dump)
                nxt = maxt
                for a, _b, _m in schedule:
                    if a > f:
                        nxt = min(nxt, a - 1)
                for t in want:
                    if t > cur:
                        nxt = min(nxt, t)
                nxt = min(nxt, maxt)
                if nxt > cur:
                    self.cmd({"cmd": "emu_set_keys", "value": 0, "id": 2})
                    self.cmd({"cmd": "emu_step_frames", "count": nxt - cur, "id": 3})
                    cur = nxt
            if cur in want and cur not in got:
                for name, (addr, size) in ORACLE_BASE.items():
                    blob = self.read_region(ORACLE_CMD[name], addr, size)
                    path = os.path.join(OUTDIR, f"oracle_t{want[cur]:05d}_{name}.bin")
                    with open(path, "wb") as fh:
                        fh.write(blob)
                # Screenshot AT THE TIME of the dump (the oracle state at that
                # instant — taking the screenshot at the end of the run gave the
                # same state for all ticks = split garbage).
                try:
                    self.screenshot(os.path.join(
                        OUTDIR, f"oracle_t{want[cur]:05d}_screenshot.png"))
                except Exception as e:
                    print(f"[oracle] screenshot t={want[cur]} KO: {e}")
                got.add(want[cur])
        vb = self.cmd({"cmd": "emu_vblank_count", "id": 4})
        print(f"[oracle] vblanks={vb['vblanks']} offset={offset} "
              f"dumps={sorted(got)}")
        return got


# ------------------------------------------------------------------ port --
def nm_syms():
    out = subprocess.run([NM, ELF], capture_output=True, text=True, check=True).stdout
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            syms[parts[2]] = int(parts[0], 16)
    return syms


def loop_head_addr(syms):
    """Address of the AgbMain loop head (inlined KEYINPUT read,
    just before ReadKeys): the last unconditional backward branch of
    AgbMain to itself."""
    out = subprocess.run(
        [OBJDUMP, "-d", f"--disassemble=AgbMain", ELF],
        capture_output=True, text=True, check=True).stdout
    cands = []
    for m in re.finditer(r"^\s+([0-9a-f]+):\s+[0-9a-f]+\s+b\s+([0-9a-f]+)\s+<AgbMain",
                         out, re.M):
        cur, tgt = int(m.group(1), 16), int(m.group(2), 16)
        if tgt < cur:
            cands.append(tgt)
    if not cands:
        raise SystemExit("AgbMain loop not found (rerun after build?)")
    return min(cands)


def gen_gdb(syms, ticks, schedule, path, split_mode=False):
    tick_addr = syms["gPortTickCounter"]
    key_addr = syms["gIoMem"] + 0x130
    bp = loop_head_addr(syms)
    maxt = max(ticks)
    L = ["set pagination off", "set confirm off",
         f"target remote 127.0.0.1:{GDB_PORT}",
         f"break *0x{bp:08x}",
         "continue",
         f"set $tick = *(unsigned int*)0x{tick_addr:08x}",
         'printf "B3TICK %u\\n", $tick',
         # --split: bands = PPU rasterization (native = GPU, sFrame empty).
         # FORCE AT EVERY tick: the presenter init rewrites gPortNativeGpu
         # at the first frame, a single set at startup was overwritten.
         *(["set var *(int*)&gPortNativeGpu = 0"] if split_mode else []),
         f"while ($tick <= {maxt})"]
    for t in sorted(ticks):
        L.append(f"if ($tick == {t})")
        L.append(f'printf "B3DUMP %u\\n", $tick')
        # --split: make sure the presentation that follows (end of this
        # tick) goes through the PPU — and that the displayed buffer (frame t-1)
        # already did.
        if split_mode:
            L.append("set var *(int*)&gPortNativeGpu = 0")
        for name, size in REGION_SIZE.items():
            addr = syms[PORT_SYM[name]]
            p = os.path.join(OUTDIR, f"port_t{t:05d}_{name}.bin")
            L.append(f"dump binary memory {p} 0x{addr:08x} 0x{addr + size:08x}")
        # Pixels rendered by the PPU (ABGR8888 240x160): for the
        # pixel-identical diff vs the oracle's emu_screenshot (M2).
        # sFrame is a POINTER to the linear heap (Phase C fix): dereference
        # it in GDB, otherwise the dump reads .bss and overflows.
        sf = syms["sFrame"]
        p = os.path.join(OUTDIR, f"port_t{t:05d}_sframe.raw")
        L.append(f"set $sf = *(unsigned int*)0x{sf:08x}")
        L.append(f'if ($sf != 0)')
        L.append(f"dump binary memory {p} $sf $sf + {240 * 160 * 4}")
        L.append("end")
        # --split mode: the 2 presenter bands (GBA→2-screen extension).
        # sFrame = band 0 (240x232, world 0..231); sFrameBand1 = band 1
        # (240x216, world 232..447 + HUD VOFS 120). NOTE: on the NATIVE
        # path (gPortNativeGpu=1) sFrame is not rasterized (the quads
        # go straight to the GPU) → dump = black bands. Capturing the
        # bands requires the PPU fallback: force it before the run (see --split
        # in main: set gPortNativeGpu=0 via GDB at the first stop).
        if split_mode:
            sf1 = syms["sFrameBand1"]
            p0 = os.path.join(OUTDIR, f"port_t{t:05d}_band0.raw")
            p1 = os.path.join(OUTDIR, f"port_t{t:05d}_band1.raw")
            L.append(f"set $sf = *(unsigned int*)0x{sf:08x}")
            L.append(f'if ($sf != 0)')
            L.append(f"dump binary memory {p0} $sf $sf + {240 * BAND0_H * 4}")
            L.append("end")
            L.append(f"set $sf1 = *(unsigned int*)0x{sf1:08x}")
            L.append(f'if ($sf1 != 0)')
            L.append(f"dump binary memory {p1} $sf1 $sf1 + {240 * BAND1_H * 4}")
            L.append("end")
        L.append("end")
    L += gen_key_lines(schedule, key_addr, 0)
    L += ["continue",
          f"set $tick = *(unsigned int*)0x{tick_addr:08x}",
          'printf "B3TICK %u\\n", $tick',
          "end", "detach", "quit"]
    with open(path, "w") as fh:
        fh.write("\n".join(L) + "\n")
    return bp


def gen_key_lines(schedule, addr, i):
    if i >= len(schedule):
        return [f"set *(unsigned short*)0x{addr:08x} = 0x03FF"]
    a, b, mask = schedule[i]
    pressed = (~mask) & 0x3FF  # KEYINPUT active-low
    return [f"if ((($tick + 1) >= {a}) && (($tick + 1) <= {b}))",
            f"set *(unsigned short*)0x{addr:08x} = 0x{pressed:04X}",
            "else"] + gen_key_lines(schedule, addr, i + 1) + ["end"]


def run_port(ticks, schedule, split_mode=False):
    syms = nm_syms()
    script = "/tmp/opencode/b3/port_run.gdb"
    bp = gen_gdb(syms, ticks, schedule, script, split_mode)
    print(f"[port] bp loop=0x{bp:08x} tick@0x{syms['gPortTickCounter']:08x} "
          f"key@0x{syms['gIoMem'] + 0x130:08x} -> {script}")
    timeout = 120 + int(max(ticks) * 0.1)
    r = subprocess.run([GDB, "-q", "-nx", "-batch", "-x", script, ELF],
                       capture_output=True, text=True, timeout=timeout)
    out = r.stdout + r.stderr
    with open("/tmp/opencode/b3/port_gdb.log", "w") as fh:
        fh.write(out)
    ticks_seen = [int(m) for m in re.findall(r"B3TICK (\d+)", out)]
    dumps = [t for t in ticks
             if os.path.exists(os.path.join(OUTDIR, f"port_t{t:05d}_vram.bin"))]
    t0 = ticks_seen[0] if ticks_seen else None
    print(f"[port] attach tick={t0} last ticks={ticks_seen[-3:]} "
          f"dumps={dumps} (exit={r.returncode})")
    if t0 is None:
        print(out[-2000:])
        raise SystemExit("port: no GDB stop — dead stub or different build")
    missed = [t for t in ticks if t < t0]
    if missed:
        print(f"[port] WARNING: attach too late (tick {t0}) — missed: {missed}")
    return set(dumps), t0


def restart_port():
    r = subprocess.run([os.path.join(ROOT, "platform/tools/azahar_debug.sh"), "run"],
                       capture_output=True, text=True, timeout=90)
    print(r.stdout.strip())
    if "AZAHAR_READY" not in r.stdout:
        print(r.stderr[-1000:])
        raise SystemExit("port: Azahar not ready")
    m = re.search(r"log=(\S+)", r.stdout)
    if m:
        n = subprocess.run(["grep", "-c", "Exception Type", m.group(1)],
                           capture_output=True, text=True).stdout.strip()
        if n.isdigit() and int(n) > 20:
            subprocess.run([os.path.join(ROOT, "platform/tools/azahar_debug.sh"), "stop"])
            raise SystemExit(f"port: exception loop ({n}) in {m.group(1)}")


# -------------------------------------------------------------- compare --
def cmp_region(name, ora, por):
    if ora is None or por is None:
        return f"  {name:7s} MANQUANT (oracle={'yes' if ora else 'no'}, " \
               f"port={'yes' if por else 'no'})"
    if name == "io":
        # IO: only compare the readable registers of the B3 list (the
        # other bytes are unmodeled hardware noise on the port side).
        def regval(buf, o):
            return int.from_bytes(buf[o:o + 2], "little")
        diffs = [o for o in sorted(IO_REGS)
                 if o not in IO_OPENBUS and ora[o:o + 2] != por[o:o + 2]]
        ob = sum(1 for o in IO_OPENBUS if o + 1 < len(ora)
                 and ora[o:o + 2] != por[o:o + 2])
        note = f" (+{ob} open-bus ignored)" if ob else ""
        if not diffs:
            return f"  {name:7s} OK ({len(IO_REGS) - len(IO_OPENBUS)} regs){note}"
        o = diffs[0]
        n = IO_REGS[o]
        ov, pv = regval(ora, o), regval(por, o)
        if n == "DISPSTAT" and (ov ^ pv) == 2 and len(diffs) == 1:
            return (f"  {name:7s} DISPSTAT bit1 (dump HBlank phase, "
                    f"content {ov & ~2:#x} identical){note}")
        first = (f"REG_{n} : oracle {ov} / port {pv} (+{len(diffs)} regs: "
                 + ",".join(IO_REGS[x] for x in diffs[:6]) + ")")
        return f"  {name:7s} DIVERGE {first}{note}"
    diffs = [i for i in range(min(len(ora), len(por))) if ora[i] != por[i]]
    if not diffs:
        return f"  {name:7s} OK ({len(ora)} o)"
    i = diffs[0]
    if name == "vram" and i >= 0x10000:
        first = f"OBJ VRAM 0x{i - 0x10000:04X} (abs 0x{i:05X}) " \
                f"oracle 0x{ora[i]:02X} / port 0x{por[i]:02X}"
    elif name == "vram":
        first = f"BG VRAM 0x{i:04X} oracle 0x{ora[i]:02X} / port 0x{por[i]:02X}"
    else:
        first = f"@0x{i:04X} oracle 0x{ora[i]:02X} / port 0x{por[i]:02X}"
    return (f"  {name:7s} DIVERGE {first} (+{len(diffs)} o / {len(ora)})")


def selftest():
    a = bytes(64)
    b = bytearray(64)
    b[5] = 1
    assert "DIVERGE" in cmp_region("oam", a, bytes(b))
    assert "OK" in cmp_region("oam", a, a)
    assert "MANQUANT" in cmp_region("vram", None, a)
    print("selftest OK")


# ----------------------------------------------------------------- main --
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--quick", action="store_true", help="1 dump point (tick 60)")
    ap.add_argument("--ticks", default=DEFAULT_TICKS, help="tick list")
    ap.add_argument("--schedule", default=DEFAULT_SCHEDULE,
                    help="inputs e.g. 300-301:A,700-701:START ('' = none)")
    ap.add_argument("--no-restart-port", action="store_true")
    ap.add_argument("--no-reset-oracle", action="store_true")
    ap.add_argument("--oracle-only", action="store_true")
    ap.add_argument("--no-offset", action="store_true",
                    help="no alignment measurement (absolute frames)")
    ap.add_argument("--offset", type=int, default=None,
                    help="force the offset (otherwise auto-measured by anchor; "
                         "the byte anchor is ambiguous on static boot "
                         "screens — +370 confirmed by systemFrameCount)")
    ap.add_argument("--split", action="store_true",
                    help="dump + diff of the 2 bands (2-screen presentation): "
                         "band 0 vs the 160-line GBA screen; band 1 = PNG "
                         "for inspection (world 232..447 + HUD)")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()

    if args.selftest:
        selftest()
        return

    ticks = sorted({int(x) for x in args.ticks.split(",") if x.strip()})
    if args.quick:
        ticks = [60]
    schedule = parse_schedule(args.schedule)
    os.makedirs(OUTDIR, exist_ok=True)
    print(f"ticks={ticks} schedule={schedule}")

    port_dumps, t0 = set(), None
    if not args.oracle_only:
        if not args.no_restart_port:
            restart_port()
        # boot anchor: tick 1 always dumped (oracle offset measurement)
        port_dumps, t0 = run_port(sorted({1} | set(ticks)), schedule, args.split)
    ora = Oracle()
    if not args.no_reset_oracle:
        ora.reset()
    offset = 0
    if args.offset is not None:
        offset = args.offset
        print(f"[align] offset FORCED = +{offset} frames (port t1 == oracle "
              f"f{1 + offset})")
    elif 1 in port_dumps and not args.no_offset:
        anchor = {n: open(os.path.join(OUTDIR, f"port_t00001_{n}.bin"), "rb").read()
                  for n in REGION_SIZE}
        offset = ora.measure_offset(anchor)
        print(f"[align] oracle offset = +{offset} frames (port t1 == oracle "
              f"f{1 + offset})")
        ora.reset()  # the measurement consumed frames
    ora_dumps = ora.run(ticks, schedule, offset)

    # Split mode: screenshots taken INSIDE ora.run() at the moment of each
    # dump (oracle state frozen at that tick) — no separate block anymore.

    compare(ticks, port_dumps or ora_dumps, args.split)
    if not args.oracle_only:
        missed = sorted(set(ticks) - port_dumps)
        if missed:
            raise SystemExit(f"harness: missing port dumps {missed} "
                             f"(see /tmp/opencode/b3/port_gdb.log)")
    print("B3 OK")


if __name__ == "__main__":
    main()
