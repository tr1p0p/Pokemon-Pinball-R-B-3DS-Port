#!/usr/bin/env python3
"""B3 — dumps alignés : port 3DS (Azahar + GDB stub) vs oracle mGBA.

Pilote les deux côtés avec le même planning d'entrées, dump les mêmes
zones à N ticks de référence, rapporte la 1re divergence par région.

  b3_compare.py                      # ticks 60,120,300,700,2100
  b3_compare.py --quick              # 1 point (tick 60)
  b3_compare.py --ticks 60,300
  b3_compare.py --schedule ""        # sans entrée (intro déterministe)
  b3_compare.py --no-restart-port    # réutilise Azahar en cours (perte du boot)
  b3_compare.py --split              # + dump des 2 bandes du présentateur
                                     # (sFrame 240x232 / sFrameBand1 240x216)
                                     # et diff ligne à ligne vs l'écran mGBA :
                                     # la bande 0 = lignes GBA 0..231, la bande 1
                                     # = 232..447 rendues avec VOFS 232+HUD (l'oracle
                                     # 240x160 ne voit qu'une fenêtre — le diff split
                                     # compare la PARTIE commune de chaque bande aux
                                     # lignes écran GBA : band0 lignes 0..159 et le
                                     # HUD de band1 lignes 152..159 (VOFS 120).

Le dump mémoire (VRAM/OAM/IO) reste la comparaison de la COUCHE DONNÉES :
il ne dépend pas de la présentation étendue 2 écrans. Le mode --split
ajoute la couche PRÉSENTATION (notre extension GBA→2 écrans).
"""
import argparse
import json
import os
import re
import socket
import subprocess
import sys
import time

ROOT = "/home/tripop/Dev/Pokemon-pinball-ds"
OUTDIR = "/tmp/opencode/b3/dumps"
GDB = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-gdb"
OBJDUMP = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-objdump"
NM = "/opt/devkitpro/devkitARM/bin/arm-none-eabi-nm"
ELF = os.path.join(ROOT, "build/pinball_port.elf")
GDB_PORT = 34567
ORACLE_PORT = 19843
ORACLE_BIN = os.path.join(ROOT, "Refs/gbarecomp/build/oracle/gbarecomp_oracle")

# Régions : nom -> taille. Côté port addrs via nm ; côté oracle base GBA.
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

# Registres IO comparés (16 bits, little-endian) — liste B3.
IO_REGS = {0x000: "DISPCNT", 0x004: "DISPSTAT",
           0x008: "BG0CNT", 0x00A: "BG1CNT", 0x00C: "BG2CNT", 0x00E: "BG3CNT",
           0x010: "BG0HOFS", 0x012: "BG0VOFS", 0x014: "BG1HOFS",
           0x016: "BG1VOFS", 0x018: "BG2HOFS", 0x01A: "BG2VOFS",
           0x01C: "BG3HOFS", 0x01E: "BG3VOFS",
           0x050: "BLDCNT", 0x052: "BLDALPHA", 0x054: "BLDY"}
# Écrit-seulement : l'oracle renvoie 0xFFFC (open bus mGBA) quel que soit le
# jeu écrit — non comparable, compté à part. shortcut: si mGBA change son
# open-bus, réintégrer ces offsets.
IO_OPENBUS = {0x010, 0x012, 0x014, 0x016, 0x018, 0x01A, 0x01C, 0x01E, 0x054}

KEYBITS = {"A": 1, "B": 2, "SELECT": 4, "START": 8, "RIGHT": 0x10,
           "LEFT": 0x20, "UP": 0x40, "DOWN": 0x80, "R": 0x100, "L": 0x200}
# Séquence validée en session passée (docs/TODO journal : "replay 300:A,
# 700:START, 900:A, 1300:A = field-select des deux côtés") + 3e A
# demandé par l'utilisateur (2026-11-08) pour confirmer → board.
# L'A@300 est INDISPENSABLE : sans lui le START@700 tombe pendant l'intro
# et est avalé (erreur de re-timing — la séquence du journal ne se réinvente
# pas). Les inputs sont identiques des deux côtés = déterministe.
DEFAULT_SCHEDULE = "300-301:A,700-701:START,900-901:A,1100-1101:A,1300-1301:A"
DEFAULT_TICKS = "60,1500,2100"

# Extension 2 écrans (D1/D2) : géométrie du présentateur.
BAND0_H = 232   # bande haute = monde 0..231
BAND1_H = 216   # bande basse = monde 232..447 + HUD (VOFS jeu - 232)
FRAME_W = 240


def load_png_rgb(raw_path):
    """raw ABGR8888 (sFrame : rouge dans le canal alpha) -> [(r,g,b)] rows."""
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
    """BGR555 -> (r,g,b) — même expansion mGBA (v<<3 | v>>2)."""
    r = (v & 31)
    g = ((v >> 5) & 31)
    b = ((v >> 10) & 31)
    return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2))


def split_report(tick):
    """Diff présentation 2 écrans : chaque pixel de l'écran oracle (fenêtre
    GBA scrollée par sa caméra) est remappé dans NOTRE extension (bande 0 =
    monde 0..231 à VOFS 0, bande 1 = 232..447) via le BG3VOFS du dump io.
    wy = (k + vofs) & 511 (wrap 512). Lignes 144..159 exclues : le score GB
    est repositionné par le VCount handler du jeu (mapping non statique,
    cf. jvppbport ppu.c). Les bandes sont aussi sauvegardées en PNG."""
    from PIL import Image
    import struct
    f0 = os.path.join(OUTDIR, f"port_t{tick:05d}_band0.raw")
    f1 = os.path.join(OUTDIR, f"port_t{tick:05d}_band1.raw")
    fsc = os.path.join(OUTDIR, f"oracle_t{tick:05d}_screenshot.png")
    fio = os.path.join(OUTDIR, f"oracle_t{tick:05d}_io.bin")
    if not os.path.exists(f0) or not os.path.exists(fsc):
        print("  split   MANQUANT (band0 ou screenshot oracle)")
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
            continue                       # hors board (rows 56+)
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
        print(f"  split   BG {same} ok / {diff} divergents (vofs={vofs}) "
              f"lignes top: {top}")
    else:
        print(f"  split   BG PIXEL-IDENTIQUE (vofs={vofs}, {same} px, "
              f"144 lignes)")
    print(f"  split   PNG: split_t{tick:05d}_band0/1.png")


def compare(ticks, port_dumps, split_mode=False):
    print("\n== divergences (oracle attendu vs port obtenu) ==")
    for t in sorted(ticks):
        print(f"-- tick {t}")
        for name in REGION_SIZE:
            def load(side):
                p = os.path.join(OUTDIR, f"{side}_t{t:05d}_{name}.bin")
                return open(p, "rb").read() if os.path.exists(p) else None
            print(cmp_region(name, load("oracle"), load("port")))
        if split_mode:
            # screenshot oracle : le harnais M2 le sauveait via emu_screenshot ;
            # ici il peut manquer : split_report gère l'absence.
            split_report(t)


def parse_schedule(s):
    """'300-301:A,700-701:START' -> [(300, 301, mask)] (actif-haut GBA)."""
    out = []
    for part in filter(None, (p.strip() for p in s.split(","))):
        rng, _, keys = part.partition(":")
        a, _, b = rng.partition("-")
        mask = 0
        for k in keys.upper().split("+"):
            if k not in KEYBITS:
                raise SystemExit(f"schedule: touche inconnue {k!r}")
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
                raise SystemExit("oracle: connexion fermée")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        r = json.loads(line)
        if not r.get("ok"):
            raise SystemExit(f"oracle: échec {obj} -> {r}")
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
        """Offset tel que port t1 == oracle (1+offset). Les frames lues au
        tour où `stepped` frames ont été exécutées valident l'ancre.
        Boot BIOS mGBA ≈ 270 frames que le port ne fait pas."""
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
        print(f"[oracle] offset non mesuré (meilleur vram-only={best}) -> 0")
        return 0

    def read_region(self, cmd, addr, length):
        data = bytearray()
        while len(data) < length:
            n = min(8192, length - len(data))
            r = self.cmd({"cmd": cmd, "addr": addr + len(data), "len": n, "id": 1})
            data += bytes.fromhex(r["data"])
        return bytes(data)

    def screenshot(self, path):
        """Frame 240x160 RGB888 de l'oracle -> PNG (mode --split)."""
        from PIL import Image
        r = self.cmd({"cmd": "emu_screenshot", "id": 5})
        w, h = r["w"], r["h"]
        data = bytes.fromhex(r["data"])
        img = Image.frombytes("RGB", (w, h), data)
        img.save(path)
        return w, h

    def run(self, ticks, schedule, offset=0):
        """Avance jusqu'à max(ticks)+offset en posant les entrées (calées
        offset frames plus tard) ; dump à chaque offset+tick, nommé par le
        tick d'origine pour la comparaison."""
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
                # frame en pression : une par une (l'état doit changer au bon tick)
                self.cmd({"cmd": "emu_set_keys", "value": mask, "id": 2})
                self.cmd({"cmd": "emu_step_frames", "count": 1, "id": 3})
                cur += 1
            else:
                # saut jusqu'au prochain événement (pression ou dump)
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
                # Screenshot AU MOMENT du dump (l'état de l'oracle à cet
                # instant — prendre le screenshot en fin de run donnait le
                # même état pour tous les ticks = split garbage).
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
    """Adresse de la tête de boucle d'AgbMain (lecture KEYINPUT inlinée,
    juste avant ReadKeys) : dernière branche inconditionnelle arrière de
    AgbMain vers elle-même."""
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
        raise SystemExit("boucle AgbMain introuvable (relancer après build ?)")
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
         # --split : bandes = rasterisation PPU (natif = GPU, sFrame vide).
         # FORCER à CHAQUE tick : l'init présentateur réécrit gPortNativeGpu
         # à la première frame, un set unique à l'arrivée était écrasé.
         *(["set var *(int*)&gPortNativeGpu = 0"] if split_mode else []),
         f"while ($tick <= {maxt})"]
    for t in sorted(ticks):
        L.append(f"if ($tick == {t})")
        L.append(f'printf "B3DUMP %u\\n", $tick')
        # --split : s'assurer que la présentation qui va suivre (fin de ce
        # tick) passe par le PPU — et que le buffer affiché (frame t-1)
        # l'était déjà.
        if split_mode:
            L.append("set var *(int*)&gPortNativeGpu = 0")
        for name, size in REGION_SIZE.items():
            addr = syms[PORT_SYM[name]]
            p = os.path.join(OUTDIR, f"port_t{t:05d}_{name}.bin")
            L.append(f"dump binary memory {p} 0x{addr:08x} 0x{addr + size:08x}")
        # Pixels rendus par le PPU (ABGR8888 240x160) : pour le diff
        # pixel-identique vs emu_screenshot de l'oracle (M2).
        # sFrame est un POINTEUR vers le linear heap (fix Phase C) : le
        # déréférencer dans GDB, sinon le dump lit le .bss et déborde.
        sf = syms["sFrame"]
        p = os.path.join(OUTDIR, f"port_t{t:05d}_sframe.raw")
        L.append(f"set $sf = *(unsigned int*)0x{sf:08x}")
        L.append(f'if ($sf != 0)')
        L.append(f"dump binary memory {p} $sf $sf + {240 * 160 * 4}")
        L.append("end")
        # Mode --split : les 2 bandes du présentateur (extension GBA→2 écrans).
        # sFrame = bande 0 (240x232, monde 0..231) ; sFrameBand1 = bande 1
        # (240x216, monde 232..447 + HUD VOFS 120). ATTENTION : en chemin
        # NATIF (gPortNativeGpu=1) sFrame n'est pas rasterisé (les quads
        # vont au GPU direct) → dump = bandes noires. La capture des
        # bandes exige le fallback PPU : forcer avant le run (voir --split
        # dans main : set gPortNativeGpu=0 via GDB au premier stop).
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
    pressed = (~mask) & 0x3FF  # KEYINPUT actif-bas
    return [f"if ((($tick + 1) >= {a}) && (($tick + 1) <= {b}))",
            f"set *(unsigned short*)0x{addr:08x} = 0x{pressed:04X}",
            "else"] + gen_key_lines(schedule, addr, i + 1) + ["end"]


def run_port(ticks, schedule, split_mode=False):
    syms = nm_syms()
    script = "/tmp/opencode/b3/port_run.gdb"
    bp = gen_gdb(syms, ticks, schedule, script, split_mode)
    print(f"[port] bp boucle=0x{bp:08x} tick@0x{syms['gPortTickCounter']:08x} "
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
    print(f"[port] attach tick={t0} derniers ticks={ticks_seen[-3:]} "
          f"dumps={dumps} (exit={r.returncode})")
    if t0 is None:
        print(out[-2000:])
        raise SystemExit("port: aucun arrêt GDB — stub mort ou build différent")
    missed = [t for t in ticks if t < t0]
    if missed:
        print(f"[port] ATTENTION : attach trop tard (tick {t0}) — manqués : {missed}")
    return set(dumps), t0


def restart_port():
    r = subprocess.run([os.path.join(ROOT, "platform/tools/azahar_debug.sh"), "run"],
                       capture_output=True, text=True, timeout=90)
    print(r.stdout.strip())
    if "AZAHAR_READY" not in r.stdout:
        print(r.stderr[-1000:])
        raise SystemExit("port: Azahar non prêt")
    m = re.search(r"log=(\S+)", r.stdout)
    if m:
        n = subprocess.run(["grep", "-c", "Exception Type", m.group(1)],
                           capture_output=True, text=True).stdout.strip()
        if n.isdigit() and int(n) > 20:
            subprocess.run([os.path.join(ROOT, "platform/tools/azahar_debug.sh"), "stop"])
            raise SystemExit(f"port: boucle d'exceptions ({n}) dans {m.group(1)}")


# -------------------------------------------------------------- compare --
def cmp_region(name, ora, por):
    if ora is None or por is None:
        return f"  {name:7s} MANQUANT (oracle={'oui' if ora else 'non'}, " \
               f"port={'oui' if por else 'non'})"
    if name == "io":
        # IO : ne comparer que les registres lisibles de la liste B3 (les
        # autres octets sont du bruit hardware non modélisé côté port).
        def regval(buf, o):
            return int.from_bytes(buf[o:o + 2], "little")
        diffs = [o for o in sorted(IO_REGS)
                 if o not in IO_OPENBUS and ora[o:o + 2] != por[o:o + 2]]
        ob = sum(1 for o in IO_OPENBUS if o + 1 < len(ora)
                 and ora[o:o + 2] != por[o:o + 2])
        note = f" (+{ob} open-bus ignorés)" if ob else ""
        if not diffs:
            return f"  {name:7s} OK ({len(IO_REGS) - len(IO_OPENBUS)} regs){note}"
        o = diffs[0]
        n = IO_REGS[o]
        ov, pv = regval(ora, o), regval(por, o)
        if n == "DISPSTAT" and (ov ^ pv) == 2 and len(diffs) == 1:
            return (f"  {name:7s} DISPSTAT bit1 (phase HBlank du dump, "
                    f"contenu {ov & ~2:#x} identique){note}")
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
    ap.add_argument("--quick", action="store_true", help="1 point de dump (tick 60)")
    ap.add_argument("--ticks", default=DEFAULT_TICKS, help="liste de ticks")
    ap.add_argument("--schedule", default=DEFAULT_SCHEDULE,
                    help="entrées ex 300-301:A,700-701:START ('' = aucune)")
    ap.add_argument("--no-restart-port", action="store_true")
    ap.add_argument("--no-reset-oracle", action="store_true")
    ap.add_argument("--oracle-only", action="store_true")
    ap.add_argument("--no-offset", action="store_true",
                    help="pas de mesure d'alignement (frames absolues)")
    ap.add_argument("--offset", type=int, default=None,
                    help="forcer l'offset (sinon mesure auto par ancre ; "
                         "l'ancre bytes est ambiguë sur les écrans statiques "
                         "de boot — +370 confirmé par systemFrameCount)")
    ap.add_argument("--split", action="store_true",
                    help="dump + diff des 2 bandes (présentation 2 écrans) : "
                         "bande 0 vs écran GBA 160 lignes ; bande 1 = PNG "
                         "d'inspection (monde 232..447 + HUD)")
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
        # ancre de boot : tick 1 toujours dumpé (mesure d'offset oracle)
        port_dumps, t0 = run_port(sorted({1} | set(ticks)), schedule, args.split)
    ora = Oracle()
    if not args.no_reset_oracle:
        ora.reset()
    offset = 0
    if args.offset is not None:
        offset = args.offset
        print(f"[align] offset FORCÉ = +{offset} frames (port t1 == oracle "
              f"f{1 + offset})")
    elif 1 in port_dumps and not args.no_offset:
        anchor = {n: open(os.path.join(OUTDIR, f"port_t00001_{n}.bin"), "rb").read()
                  for n in REGION_SIZE}
        offset = ora.measure_offset(anchor)
        print(f"[align] offset oracle = +{offset} frames (port t1 == oracle "
              f"f{1 + offset})")
        ora.reset()  # la mesure a consommé des frames
    ora_dumps = ora.run(ticks, schedule, offset)

    # Mode split : screenshots pris DANS ora.run() au moment de chaque
    # dump (état figé de l'oracle à ce tick) — plus de bloc séparé.

    compare(ticks, port_dumps or ora_dumps, args.split)
    if not args.oracle_only:
        missed = sorted(set(ticks) - port_dumps)
        if missed:
            raise SystemExit(f"harnais: dumps port manquants {missed} "
                             f"(voir /tmp/opencode/b3/port_gdb.log)")
    print("B3 OK")


if __name__ == "__main__":
    main()
