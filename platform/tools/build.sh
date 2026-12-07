#!/usr/bin/env bash
#
# Pokémon Pinball RS — 3DS/DS port
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Unified build script.
#
# It chains together:
#   1. ASSETS preparation (graphics/audio rules);
#   2. copy of the decompilation with PATCHES applied;
#   3. compilation of the PORT TOOLCHAIN (modern GCC + overlay layer);
#   4. assembly of the data (`data/*.s`, `sound/**.s`);
#   5. LINKING of the port's ELF;
#   6. building the `.3dsx` + `.smdh` (3DS target).
#
# The reference agbcc toolchain (upstream/pokepinballrs) stays INTACT and
# serves as an oracle: this script never modifies it, it works on a
# copy in build/.
#
# Usage :
#   ./platform/tools/build.sh            # full build
#   ./platform/tools/build.sh assets     # assets only
#   ./platform/tools/build.sh compile    # port compilation only
#   ./platform/tools/build.sh 3dsx       # 3DS packaging only
#   ./platform/tools/build.sh 3ds        # .3ds CCI (makerom, game-card image)
#   ./platform/tools/build.sh cia        # .cia (makerom, installable via FBI)
#   ./platform/tools/build.sh clean
#
# Environment variables:
#   DEVKITPRO   (default /opt/devkitpro)
#   DEVKITARM   (default $DEVKITPRO/devkitARM)
#   JOBS        (default nproc)
#   MOD         mod variant, e.g. MOD=plus_v1_1_6 (extended dex 205 -> 249,
#               extra pack + patches_mod_<name>.json patch stack;
#               a build without MOD stays vanilla bit-exact; both bases)
#   DEBUG       (default 0) DEBUG=1 = debug build / lane D: -DPORT_DEBUG
#               (trainer.c active: warp training via sdmc:/3ds/pinball_debug.cfg
#               + SELECT+↑+R combo from the native debug menu) + patch stack
#               patches_debug.json (skip boot screens, eu+us patterns).
#               Incompatible with MOD= (hard guard).
#   BASE        (default eu) decompilation base: eu | us — EU = the port's
#               default (natively multilingual); US = non-regression baseline.
#               MOD= works on both bases (R5 item 3)

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$REPO_ROOT"

# Decompilation BASE (us|eu): EU = DEFAULT (S3, 2026-11-09) — native
# multilingual base (arch/07 §0); US = patch wall + non-regression
# reference. MOD= works on both bases (R5 item 3).
# Overlays AND objects PER BASE: never mix .o files between bases.
BASE="${BASE:-eu}"
case "$BASE" in
    us) DECOMP="$REPO_ROOT/upstream/pokepinballrs" ;;
    eu) DECOMP="$REPO_ROOT/upstream/pokepinballrsEU" ;;
    *)  echo "[x] Unknown BASE: $BASE (expected: us|eu)" >&2; exit 1 ;;
esac
# gen_rom_fixups.py and the emitted table use "usa" (not "us") for the US base.
FIX_BASE="$BASE"
if [ "$BASE" = "us" ]; then FIX_BASE="usa"; fi
BUILD="$REPO_ROOT/build"
OVERLAY="$BUILD/overlay-$BASE"
OBJ="$BUILD/obj-$BASE"

# EU base: compilation macro (layout asserts in gba_ram.c) + dedicated
# spritegroups alias fragment (offset 0x2FC — SaveData EU +4 = u8 language).
BASE_MACRO=""
SG_LD="$REPO_ROOT/platform/tools/spritegroup_aliases.ld"
if [ "$BASE" = "eu" ]; then
    BASE_MACRO="-DPORT_BASE_EU"
    SG_LD="$REPO_ROOT/platform/tools/spritegroup_aliases_eu.ld"
    if [ ! -f "$SG_LD" ]; then
        echo "[x] $SG_LD missing — generate: python3 platform/tools/gen_spritegroup_aliases.py --base eu" >&2
        exit 1
    fi
fi
PORT_INC="$REPO_ROOT/platform/common/port/include"
COMMON_INC="$REPO_ROOT/platform/common"

DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
DEVKITARM="${DEVKITARM:-$DEVKITPRO/devkitARM}"
export DEVKITPRO DEVKITARM
export PATH="$DEVKITARM/bin:$DEVKITPRO/tools/bin:$PATH"

JOBS="${JOBS:-$(nproc)}"

# --- Mod variant (F3): patch stack + macro + prerequisites -----------------
# Defined BEFORE CFLAGS_COMMON (the macro hooks into it) and before any target
# (except clean). The pack is (re)extracted before the first step that needs
# it: SHA-1 gates on base/patch/output + region boundaries.
MOD="${MOD:-}"
MOD_PATCHES=""
MOD_MACRO=""
if [ -n "$MOD" ]; then
    # Multi-mod convention (platform/tools/README_mod.md): a MOD=<name> needs
    # platform/common/port/patches_mod_<name>.json + platform/tools/regions_<name>.toml;
    # macro -DPORT_MOD_<first token, upper> (the C hooks live in the patch stack).
    MOD_PATCHES="$REPO_ROOT/platform/common/port/patches_mod_${MOD}.json"
    MOD_MACRO="-DPORT_MOD_${MOD%%_*}"
    MOD_MACRO="${MOD_MACRO^^}"
    if [ ! -f "$MOD_PATCHES" ] || [ ! -f "$REPO_ROOT/platform/tools/regions_${MOD}.toml" ]; then
        echo "[x] MOD=$MOD: need patches_mod_${MOD}.json AND regions_${MOD}.toml (see platform/tools/README_mod.md)" >&2
        exit 1
    fi
    # Gate: the mod must be a classified mod.* profile (rom_profiles verdict).
    python3 "$REPO_ROOT/platform/tools/classify_ips.py" --gate "$MOD" || exit 1
    # MOD works on both bases (R5 item 3): the variant patch stack carries no
    # "eu" field (its patterns match both trees verbatim), the EU dex entries
    # are synthesized by gen_mod_dex_eu.py, portrait anchors are identical.
fi

# --- Debug mode (lane D, docs/SESSION-D-KICKOFF.md) -------------------------
# DEBUG=1: -DPORT_DEBUG macro (trainer.c compiles its real body) + patch stack
# patches_debug.json (main.c anchors, eu+us patterns). Without the macro,
# trainer.c is empty and the build matches the standard one. Mod and debug
# both use only the 3rd argument of apply_port_patches.py: hard
# guard, they do not combine.
DEBUG="${DEBUG:-0}"
DEBUG_MACRO=""
DEBUG_PATCHES=""
case "$DEBUG" in
    0) ;;
    1)
        if [ -n "$MOD" ]; then
            echo "[x] DEBUG=1 incompatible with MOD=$MOD" >&2
            exit 1
        fi
        DEBUG_MACRO="-DPORT_DEBUG"
        DEBUG_PATCHES="$REPO_ROOT/platform/common/port/patches_debug.json"
        ;;
    *)
        echo "[x] Unknown DEBUG: $DEBUG (expected: 0|1)" >&2
        exit 1
        ;;
esac
# Variant stack: mod OR debug (never both — see above).
EXTRA_PATCHES="${MOD_PATCHES:-$DEBUG_PATCHES}"

# --- PLAYER lane (zero-filled GBA-ROM stubs + generated fixup tables) -------
# PLAYER=1: the embedded GBA data objects (rom_1/rom_2/sound_data*/rom_tail)
# are replaced by same-label zero-filled .bss stubs plus a generated fixup
# table the runtime refills from the player's own GBA ROM (gen_rom_fixups.py).
# Everything else is unchanged; the embedded lane stays 100% untouched when
# PLAYER is unset. PLAYER and DEBUG are mutually exclusive (hard guard below).
PLAYER="${PLAYER:-0}"
if [ -n "$PLAYER" ]; then
    case "$PLAYER" in
        0|1) ;;
        *) echo "[x] Unknown PLAYER: $PLAYER (expected: 0|1)" >&2
            exit 1 ;;
    esac
    if [ "$DEBUG" != "0" ]; then
        echo "[x] PLAYER=1 incompatible with DEBUG=$DEBUG" >&2
        exit 1
    fi
fi
PLAYER_MACRO=""
if [ "$PLAYER" = "1" ]; then
    PLAYER_MACRO="-DPORT_PLAYER=1"
fi

PREFIX="arm-none-eabi-"
CC="${PREFIX}gcc"
CPP="${PREFIX}cpp"
AS="${PREFIX}as"
LD="${PREFIX}ld"
OBJCOPY="${PREFIX}objcopy"

# R10 (docs/PRATIQUES.md): the devkitPro baseline for the 3DS target.
#   -march=armv6k    : the 3DS is an ARM11 (ARMv6K).
#   -mtune=mpcore    : MPCore optimization.
#   -mfloat-abi=hard : hardware VFP ABI.
#   -mtp=soft        : TLS pointer access (__aeabi_read_tp).
#
# The GAME is compiled with these same flags. It is safe: the decomp uses
# NO floating point (verified by grep), so the hard-float ABI introduces
# no fidelity divergence. However, the game and the runtime must share the
# same ABI, otherwise linking fails.
ARCH="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft"

# The GNU assembler only accepts -march (it has no notion of a
# floating-point calling convention or TLS). So we keep a reduced
# version for assembly.
ARCH_AS="-march=armv6k"

# Common compilation flags for the port.
#
# -mword-relocations : required by devkitPro's 3dsx.specs specs
# (used with -mword-relocations in the 3DS templates). Without this,
# 3dsxtool refuses the ELF with « Unaligned relocation! », because the code
# generated by GCC without this option uses 32-bit relocations
# on 16-bit data.
# -O3 : parity with the TMC (their CMakeLists builds everything with -O3 ; the
# game logic = 2nd measured cost hotspot ~20 ms/frame at -O2).
# No -ffast-math / -Ofast (R10) — -O3 does not change semantics.
# ${MOD_MACRO} : empty without MOD, -DPORT_MOD_PLUS in the mod variant (F3).
# ${DEBUG_MACRO} : empty without DEBUG, -DPORT_DEBUG with DEBUG=1 (lane D —
# trainer.c and the patches_debug.json main.c inserts).
# ${BASE_MACRO} : empty on us base, -DPORT_BASE_EU on eu base (struct Main
# layout +4 → spriteGroups assert at 0x2FC, gba_ram.c).
# -g1 : line tables only, so addr2line / gdb / LOTUS resolve file:line for OUR
# objects. libctru.a ships its own DWARF, so without it only prebuilt library
# frames resolve and every port frame prints ??:? (measured 2026-11-19).
CFLAGS_COMMON="-std=gnu11 -O3 -g1 -ffunction-sections -fdata-sections \
-fno-strict-aliasing -fno-strict-overflow -mword-relocations -w ${MOD_MACRO} ${DEBUG_MACRO} ${BASE_MACRO} ${PLAYER_MACRO}"

log()  { printf '\033[1;36m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[!]\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m[x]\033[0m %s\n' "$*" >&2; exit 1; }

# Optional banner for the .cia/.3ds: use a ready-made .bnr as-is (e.g. an
# animated CGFX banner), otherwise convert a PNG via bannertool; with neither,
# no -banner is passed.
BANNER_ARG=()
BANNER_PNG="$REPO_ROOT/platform/3ds/assets/banner.png"
BANNER_BNR="$REPO_ROOT/platform/3ds/assets/banner.bnr"
if [ -f "$BANNER_BNR" ]; then
    BANNER_ARG=(-banner "$BANNER_BNR")
elif [ -f "$BANNER_PNG" ]; then
    mkdir -p "$BUILD/3ds"
    BANNER_OUT="$BUILD/3ds/pinball.bnr"
    # bannertool requires a tune; feed it a short silent WAV (stdlib wave).
    BANNER_AUDIO="$BUILD/3ds/pinball_banner_silent.wav"
    python3 - "$BANNER_AUDIO" <<'PY'
import sys, wave
with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050)
    w.writeframes(b"\0\0" * 2205)
PY
    "$REPO_ROOT/platform/tools/bin/bannertool" makebanner \
        -i "$BANNER_PNG" -a "$BANNER_AUDIO" -o "$BANNER_OUT" \
        || die "bannertool failed to create $BANNER_OUT from $BANNER_PNG"
    BANNER_ARG=(-banner "$BANNER_OUT")
fi

# ---------------------------------------------------------------------------
# 1. Assets
# ---------------------------------------------------------------------------
# The assets are generated by the DECOMP TOOLS (gbagfx, wav2agb) from
# the decomp's PNG/WAV files. So we reuse the decomp's Makefile for
# this step, which guarantees assets identical to the original.
build_assets() {
    log "Preparing assets (decomp reference toolchains)"

    if [ ! -x "$DECOMP/tools/gbagfx/gbagfx" ]; then
        log "Compiling the decomp tools"
        make -C "$DECOMP" tools -j"$JOBS"
    fi

    # The .4bpp / .1bpp / .8bpp / .gbapal / .lz / .rl and the .bin files
    # (graphics + data + sound) are produced by the graphics_rules.mk /
    # audio_rules.mk rules. The sound .bin blobs are gitignored and generated
    # from their .wav sources (audio_rules.mk WAV2AGB rules); assemble_data
    # .incbins them, so a clean checkout must produce them too. Only missing
    # ones are built (make skips existing .bin files and unchanged wavs).
    make -C "$DECOMP" -j"$JOBS" \
        $(cd "$DECOMP" && find graphics -type f -name '*.json' \
            -printf '%p\n' | sed 's#^#graphics_rules: #' >/dev/null 2>&1; \
           find graphics data sound -type f \( -name '*.4bpp' -o -name '*.1bpp' \
            -o -name '*.8bpp' -o -name '*.gbapal' -o -name '*.lz' \
            -o -name '*.rl' -o -name '*.bin' \) -printf '%p\n')
}

# ---------------------------------------------------------------------------
# 2. Decomp copy + patches
# ---------------------------------------------------------------------------
prepare_overlay() {
    log "Copying the decompilation and applying the patches"
    # ${EXTRA_PATCHES:+...} : variant stack added only in MOD
    # or DEBUG mode (never both) — --base picks variant/skips eu|us.
    python3 "$REPO_ROOT/platform/tools/apply_port_patches.py" \
        "$DECOMP" "$OVERLAY" --base "$BASE" ${EXTRA_PATCHES:+"$EXTRA_PATCHES"}

    # We also copy charmap.txt (required by the preproc pipeline) and the
    # constants/ directory used by the .s files.
    cp "$DECOMP/charmap.txt" "$OVERLAY/charmap.txt"
}

# ---------------------------------------------------------------------------
# 3. Compilation of the port toolchain
# ---------------------------------------------------------------------------
# Flags intentionally different from the original:
#   - no -fhex-asm (agbcc only) ;
#   - -std=gnu11 for the decompiled code's extensions ;
#   - no -nostdinc : we use devkitARM's headers.
compile_port() {
    log "Compiling the port toolchain (modern GCC)"

    mkdir -p "$OBJ/src"

    local ok=0 fail=0
    local failed_list=()

    for src in "$OVERLAY"/src/*.c; do
        local name
        name="$(basename "$src" .c)"
        local obj="$OBJ/src/$name.o"

        # data.c goes through the preproc pipeline (charmap).
        if [ "$name" = "data" ]; then
            if ! compile_charmap_file "$src" "$obj"; then
                fail=$((fail+1)); failed_list+=("$name"); continue
            fi
            ok=$((ok+1)); continue
        fi

        # INCLUDE ORDER — this is critical.
        #
        # The decomp uses quoted includes ("global.h",
        # "gba/gba.h", ...). For the OVERLAY to win over the original,
        # the overlay headers are PHYSICALLY COPIED into
        # the overlay tree (include/gba/*.h) by the function
        # install_overlay_headers().
        #
        # Why a copy and not a simple -I ?
        #   GCC first looks for a quoted include RELATIVE to
        #   the including file (directory of global.h), and ONLY
        #   afterwards in the -I paths. Since global.h and gba/gba.h are
        #   neighbors in the decomp tree, the ORIGINAL is always
        #   found, whatever the order of the -I paths.
        #   -> so the files must be replaced in place.
        #
        # -DPORT_R3_TITLE_EXIT=1 (lane R3d) : gate for the pokedex.c insert
        # (Port_DexCapturePages, implemented by
        # platform/3ds/source/pokedex_layout_3ds.c).
        local r3d=""
        if [ "$name" = "pokedex" ]; then
            r3d="-DPORT_R3_TITLE_EXIT=1"
        fi
        if "$CC" $ARCH $CFLAGS_COMMON $r3d -c -o "$obj" "$src" \
               -I "$COMMON_INC" \
               -iquote "$OVERLAY/include" -I "$OVERLAY/include"; then
            ok=$((ok+1))
        else
            fail=$((fail+1)); failed_list+=("$name")
        fi
    done

    log "C files compiled: $ok succeeded, $fail failed"
    if [ "$fail" -gt 0 ]; then
        warn "Failed: ${failed_list[*]}"
        return 1
    fi
    return 0
}

# Special pipeline for data.c: the proprietary GBA charmap must be
# converted into numeric initializers (as preproc does in the
# decomp's Makefile).
compile_charmap_file() {
    local src="$1" obj="$2"
    local i="$OBJ/src/$(basename "$src" .c).i"
    local c="$OBJ/src/$(basename "$src" .c).charmap.c"

    # arm-none-eabi-cpp treats .c files as C++ by default : we force
    # C mode (the decomp does the same via -nostdinc -undef).
    # -std=gnu11 is essential : devkitARM uses GCC 15, whose
    # default is C23. In C23, stddef.h defines `nullptr_t` via
    # `__typeof__(nullptr)`, which breaks the preprocessor (nullptr is
    # not yet a keyword at this stage of the translation).
    "$CPP" -x c -std=gnu11 -I "$COMMON_INC" -I "$PORT_INC" \
           -iquote "$OVERLAY/include" -I "$OVERLAY/include" \
           "$src" -o "$i" || return 1

    "$DECOMP/tools/preproc/preproc" "$i" "$OVERLAY/charmap.txt" > "$c" || return 1

    "$CC" $ARCH $CFLAGS_COMMON -c -o "$obj" "$c" \
           -I "$COMMON_INC" -I "$PORT_INC" \
           -iquote "$OVERLAY/include" -I "$OVERLAY/include"
}

# ---------------------------------------------------------------------------
# 4. Data assembly
# ---------------------------------------------------------------------------
# The decomp's .s files use .incbin whose paths are relative to the
# decomp ROOT : so we assemble from $DECOMP, storing the
# .o files in our build/ tree.
#
# We SKIP :
#   - src/crt0.s          : the GBA entry point, replaced by the 3DS runtime
#   - src/libagbsyscall.s : the SWI thunks, replaced by gba_bios.c
#   - src/rom_header.s    : the GBA ROM header, useless
assemble_data() {
    log "Assembling data (assets + music)"

    mkdir -p "$OBJ/data" "$OBJ/sound"

    # Mod variant : rom_1.s regenerated with the extra dex entries (F3) —
    # base-aware (us = raw pack .incbin, eu = synthesized EU entries).
    local rom1="$DECOMP/data/rom_1.s"
    if [ -n "$MOD" ]; then
        python3 "$REPO_ROOT/platform/tools/gen_mod_rom1.py" "$MOD" "$BASE"
        # PLUS asset overrides (R5): packs -> build/mod/overrides + .incbin repoints.
        python3 "$REPO_ROOT/platform/tools/gen_mod_assets.py" "$MOD" "$BASE"
        rom1="$BUILD/mod/data/rom_1.s"
    fi

    # The decomp's .s files are preprocessed by `preproc` (charmap) then by
    # `cpp`, exactly like the rule in the decomp's Makefile :
    #     $(PREPROC) $< charmap.txt | $(CPP) -I include | $(AS)
    # The .incbin paths are relative to the decomp ROOT : we
    # assemble from $DECOMP, storing the .o files in build/.
    #
    # We SKIP :
    #   - src/crt0.s          : GBA entry point, replaced by the 3DS runtime
    #   - src/libagbsyscall.s : SWI thunks, replaced by gba_bios.c
    #   - src/rom_header.s    : GBA ROM header, useless

    # WARNING : the music chunks (sound/songs/*.s) are already
    # included by data/sound_data.s (247 tracks) and data/sound_data_2.s
    # (the last one, se_unk_6A36D4.s). So they must NOT be assembled
    # separately : that would produce multiple definitions.
    local data_count=0
    for src in "$DECOMP"/data/*.s; do
        local name
        name="$(basename "$src" .s)"
        # Overlay first : the DATA patches (patches.json -> data/*.s)
        # are written into the overlay ; assembly was reading the DECOMP and
        # silently ignoring them (sprite set was-caught 2026-11-04).
        if [ -f "$OVERLAY/data/$name.s" ]; then
            src="$OVERLAY/data/$name.s"
        fi
        # Mod variant : rom_1 = the regenerated copy (extra dex incbin'd).
        if [ "$name" = "rom_1" ] && [ -n "$MOD" ]; then
            src="$rom1"
        fi
        # -I "$OVERLAY/include" : the DATA files carry the port's macros (notably
        # BG_ADDR_FOR_BOARD_WRAP -> board_split's 0x0602xxxx shadow key). Without
        # this include, cpp resolved gba/defines.h from $DECOMP = old
        # "ring" macros 0x06008xxx = never-routed area -> blink (lamps,
        # hole/trap indicators) written dead (2026-10-30). Overlay first,
        # decomp include as fallback (the overlay already has the whole tree).
        ( cd "$DECOMP" && "$DECOMP/tools/preproc/preproc" "$src" charmap.txt \
            | "$CPP" -x assembler-with-cpp -std=gnu11 -I "$COMMON_INC" -I "$PORT_INC" \
                     -iquote "$OVERLAY/include" -I "$OVERLAY/include" \
            | "$AS" $ARCH_AS -o "$OBJ/data/$name.o" ) \
            || die "Assembly failed $src"
        data_count=$((data_count+1))
    done

    # PLAYER lane: replace the embedded data objects with same-label zero stubs.
    if [ "$PLAYER" = "1" ]; then
        # regenerate the (base-independent) stubs + the fixup table for the given BASE
        # (gen_rom_fixups.py self-checks the per-base chunks); assemble stubs once.
        python3 "$REPO_ROOT/platform/tools/gen_rom_fixups.py" "$FIX_BASE" || die "gen_rom_fixups.py $FIX_BASE"
        # assemble the stub objects (same labels as the original .o) into the build data tree.
        for name in rom_1 rom_2 sound_data sound_data_2; do
            if [ -f "$BUILD/player/data/$name.s" ]; then
                ( cd "$DECOMP" && "$DECOMP/tools/preproc/preproc" "$BUILD/player/data/$name.s" charmap.txt \
                    | "$CPP" -x assembler-with-cpp -std=gnu11 -I "$COMMON_INC" -I "$PORT_INC" \
                       -iquote "$OVERLAY/include" -I "$OVERLAY/include" \
                    | "$AS" $ARCH_AS -o "$OBJ/data/$name.o" ) \
                    || die "Assembly failed player stub $name"
                    data_count=$((data_count+1))
            fi
        done
        if [ -f "$BUILD/player/data/rom_tail.s" ]; then
            ( cd "$DECOMP" && "$DECOMP/tools/preproc/preproc" "$BUILD/player/data/rom_tail.s" charmap.txt \
                | "$CPP" -x assembler-with-cpp -std=gnu11 -I "$COMMON_INC" -I "$PORT_INC" \
                   -iquote "$OVERLAY/include" -I "$OVERLAY/include" \
                | "$AS" $ARCH_AS -o "$OBJ/data/rom_tail.o" ) \
                || die "Assembly failed player stub rom_tail"
                data_count=$((data_count+1))
        fi
        # assemble ONLY the per-BASE fixup table for $BASE (stubs above are base-independent).
        if [ -f "$BUILD/player/data/rom_fixups_$FIX_BASE.s" ]; then
            ( cd "$DECOMP" && "$DECOMP/tools/preproc/preproc" "$BUILD/player/data/rom_fixups_$FIX_BASE.s" charmap.txt \
                | "$CPP" -x assembler-with-cpp -std=gnu11 -I "$COMMON_INC" -I "$PORT_INC" \
                   -iquote "$OVERLAY/include" -I "$OVERLAY/include" \
                | "$AS" $ARCH_AS -o "$OBJ/data/rom_fixups_$FIX_BASE.o" ) \
                || die "Assembly failed player fixup table $FIX_BASE"
                data_count=$((data_count+1))
        fi
    fi

    log "Data objects assembled: $data_count data"
}

# ---------------------------------------------------------------------------
# 5. Linking
# ---------------------------------------------------------------------------
# The link is done with devkitPro's 3DS specs (3dsx.specs), which
# provide :
#   - the 3dsx.ld linker script (sections, crt0, TLS, segments) ;
#   - the 3dsx_crt0.o startfile ;
#   - --gc-sections, --use-blx, --emit-relocs.
#
# We ADD a second -T script : platform/tools/spritegroup_aliases.ld.
# GNU ld accepts multiple -T and processes them in order : the first
# (3dsx.ld) defines the SECTIONS, the second contains only
# symbol assignments (the gMain_spriteGroups* aliases), which is
# permitted and produces ABSOLUTE symbols.
#
# A THIRD -T script platform/tools/m4a_params.ld provides
# gMaxLines = 0x3C and gNumMusicPlayers = 0x4 (absolute symbols, same
# mechanism as the decomp's ld_script.txt:149-150) : m4a.c reads their
# value via (u16)/(u32) of the NAME. Without them, NUM_MUSIC_PLAYERS became
# (u16)&data = 0xD000 → m4aSoundInit loop out of bounds (crash).
#
# Why not use our own script (platform/tools/link_port.ld) ?
# Because 3dsx.ld already does all the hard work (3DS crt0,
# PT_LOAD/PT_TLS segments, __bss_start__, TLS via __aeabi_read_tp) and
# writing a second one would only be a source of bugs for no gain.
link_elf() {
    log "Linking the port's ELF"

    mkdir -p "$OBJ/port"

    # Port layer objects (GBA memory, DMA, BIOS, LZ77, fatal).
    #
    # -I "$OVERLAY/include" : the port layer needs a few game
    # headers (gba/m4a_internal.h for struct MusicPlayerInfo, etc.). These
    # headers come from the overlay (the patched copy of the decomp), not from
    # the original decomp, to stay consistent with what is being compiled.
    local port_objs=()
    for src in "$REPO_ROOT"/platform/common/port/*.c; do
        local name
        name="$(basename "$src" .c)"
        "$CC" $ARCH $CFLAGS_COMMON -c -o "$OBJ/port/$name.o" "$src" \
               -I "$COMMON_INC" -I "$PORT_INC" -I "$OVERLAY/include" \
               -I "$REPO_ROOT/platform/common/audio" \
            || die "Compilation failed $src"
        port_objs+=("$OBJ/port/$name.o")
    done

    # Vendored PPU objects.
    #
    # -DMODE1_GBA_HEIGHT=232 : MAXIMUM render height = the top band
    # (world Y 0..231, see board_split.h). That is the ceiling of
    # set_frame_geometry() ; the ACTUAL height of a frame is a
    # runtime parameter (virtuappu_registers.frame_height : 232 for band
    # 0, 216 for band 1). MUST be identical in the 3DS target
    # block below : two TUs seeing different values for one
    # sizing macro = silent corruption.
    #
    # -DTMC_3DS : enables mode1.c's multi-threaded branch (8-line
    # chunks, up to 2 workers : core 1 via APT quota, core 2 on
    # New3DS — flags provided by platform_3ds.c). MUST be
    # identical in the 3DS block (shared macro rule).
    #
    # -O3 -flto : parity with the TMC (platform/3ds/CMakeLists.txt:130-150).
    # The mode1.c rasterizer is the measured hot spot (~80% of the frame on
    # their side, 4.5 -> 1.07 ms with multiple threads). The -flto must be RE-STATED at
    # link time (see link_elf below) or it has no effect.
    local ppu_objs=()
    for src in "$REPO_ROOT"/platform/common/ppu/src/*.c; do
        local name
        name="$(basename "$src" .c)"
        "$CC" $ARCH $CFLAGS_COMMON -O3 -flto -c -o "$OBJ/port/ppu_$name.o" "$src" \
               -I "$REPO_ROOT/platform/common/ppu/include" \
               -I "$COMMON_INC" \
               -DMODE1_GBA_HEIGHT=232 \
               -DTMC_3DS \
               -I "$DEVKITPRO/libctru/include" \
               -I "$DEVKITPRO/libctru/include/3ds" \
            || die "PPU compilation failed $src"
        ppu_objs+=("$OBJ/port/ppu_$name.o")
    done

    # Audio toolchain objects (P2, session 2026-11-07) : the m4a
    # player translated to C + the emulated GBA sound hardware (origin JVPPBPort, CC0,
    # adapted to ARM32 — cf. platform/common/audio/). m4a_port.c needs
    # gba/m4a_internal.h from the overlay ; the output implementation
    # (audio_out_3ds.c) lives in the 3DS target block below.
    local audio_objs=()
    for src in "$REPO_ROOT"/platform/common/audio/*.c; do
        local name
        name="$(basename "$src" .c)"
        "$CC" $ARCH $CFLAGS_COMMON -c -o "$OBJ/port/audio_$name.o" "$src" \
               -I "$COMMON_INC" -I "$PORT_INC" -I "$OVERLAY/include" \
               -I "$REPO_ROOT/platform/common/audio" \
            || die "Audio compilation failed $src"
        audio_objs+=("$OBJ/port/audio_$name.o")
    done

    # 3DS target objects (runtime, entry point, presenter).
    local platform_objs=()
    for src in "$REPO_ROOT"/platform/3ds/source/*.c; do
        local name
        name="$(basename "$src" .c)"
        "$CC" $ARCH $CFLAGS_COMMON -c -o "$OBJ/port/3ds_$name.o" "$src" \
               -I "$COMMON_INC" \
               -I "$OVERLAY/include" \
               -I "$REPO_ROOT/platform/common/view" \
               -I "$REPO_ROOT/platform/common/ppu/include" \
               -I "$REPO_ROOT/platform/common/audio" \
               -DMODE1_GBA_HEIGHT=232 \
               -DTMC_3DS \
               -I "$DEVKITPRO/libctru/include" \
               -I "$DEVKITPRO/libctru/include/3ds" \
            || die "3DS compilation failed $src"
        platform_objs+=("$OBJ/port/3ds_$name.o")
    done

    local all_objs=(
        "$OBJ"/src/*.o
        "$OBJ"/data/*.o
        "${port_objs[@]}"
        "${ppu_objs[@]}"
        "${audio_objs[@]}"
        "${platform_objs[@]}"
    )

    # The link is driven by the GCC driver (not by ld directly) because
    # the 3DS specs are GCC command fragments (*link:,
    # *startfile:). The devkitPro library directories are passed
    # explicitly.
    #
    # We use platform/tools/3dsx_norel.specs (identical to the devkitPro
    # specs, but WITHOUT --emit-relocs) : see that file's comment for why
    # 3dsxtool refuses the ELF with --emit-relocs.
    # -flto here is mandatory : LTO runs at link time
    # (PPU objects compiled to bytecode in the previous step).
    # Phase C : citro2d/citro3d for presenting the 2 screens
    # (presenter_3ds.c). Dependency order : citro2d -> citro3d -> ctru.
    # The headers are in libctru/include (citro2d.h, citro3d.h, tex3ds.h)
    # already passed via -I above.
    #
    # L2b (optim FPS, 2026-12-07) : --wrap=GSPGPU_FlushDataCache route tout
    # flush de cache de données (citro3d FrameEnd, citro2d texture switches)
    # vers cache_flush_3ds.c, qui tente le SVC noyau direct au lieu du service
    # GSP. See that file for the reasoning.
    "$CC" -specs="$REPO_ROOT/platform/tools/3dsx_norel.specs" \
          -T "$SG_LD" \
          -T "$REPO_ROOT/platform/tools/m4a_params.ld" \
          $ARCH $CFLAGS_COMMON -flto \
          -Wl,-Map,"$BUILD/pinball_port.map" \
          -Wl,--wrap=GSPGPU_FlushDataCache \
          -o "$BUILD/pinball_port.elf" "${all_objs[@]}" \
          -L"$DEVKITPRO/libctru/lib" -lcitro2d -lcitro3d -lctru -lm \
        || die "Link failed"

    log "ELF : $(du -h "$BUILD/pinball_port.elf" | cut -f1)"
}

# ---------------------------------------------------------------------------
# 6. 3DS packaging
# ---------------------------------------------------------------------------
# The .3dsx is a container : ExeFS (the ELF) + icon (48x48 PNG) + SMDH
# (the metadata displayed in the HOME menu).
#
# 3dsxtool (devkitPro) does the whole thing. You need :
#   - a 48x48 PNG for the icon ;
#   - an SMDH, either produced by smdhtool from the icon + character
#     strings, or supplied as-is.
#
# The .3ds binary (and later .cia) is a different format : it requires
# a complete SMDH and makerom. See docs/PLAN.md, Axis 8.
build_3dsx() {
    log "Building the .3dsx"

    local appdir="$BUILD/3ds"
    mkdir -p "$appdir"

    local icon="$REPO_ROOT/platform/3ds/assets/icon-48.png"
    if [ ! -f "$icon" ]; then
        warn "Missing icon ($icon): .3dsx not generated."
        warn "Expected location: 48x48 PNG (see docs/PLAN.md, Axis 8)."
        return 0
    fi

    # smdhtool produces the SMDH from the icon and the strings.
    # Usage : smdhtool --create <name> <description> <author> <icon.png> <output>
    local smdh="$appdir/pinball.smdh"
    "$DEVKITPRO/tools/bin/smdhtool" --create \
        "Pokemon Pinball RS" \
        "3DS port of Pokemon Pinball Ruby & Sapphire" \
        "Pinball Port Team" \
        "$icon" \
        "$smdh" \
        || die "smdhtool failed"

    # Language packs (B2b) : embedded in romfs inside the .3dsx
    # (romfs:/<lang>/..., loader platform/common/port/lang_data.c).
    # Generated if missing (EU ROM required) ; otherwise re-verified against
    # the manifest (size + crc32). No packs = English-only build.
    # BASE eu = WITHOUT packs : the lang_data layer is neutralized (the game
    # reads its 5 languages natively) — embedding the packs would be dead weight.
    local romfs_args=()
    if [ "$BASE" = "us" ]; then
    if [ ! -f "$BUILD/lang_packs/en/manifest.json" ]; then
        log "Language packs missing : generating (EU ROM required)"
        if python3 "$REPO_ROOT/platform/tools/extract_lang_packs.py"; then
            romfs_args=(--romfs="$BUILD/lang_packs")
        else
            warn "Language packs unavailable : build WITHOUT packs (English only)"
        fi
    else
        python3 "$REPO_ROOT/platform/tools/extract_lang_packs.py" --verify \
            || die "Invalid language packs (build/lang_packs vs manifest)"
        romfs_args=(--romfs="$BUILD/lang_packs")
    fi
    fi # [ "$BASE" = "us" ] — eu base : no packs (lang_data neutralized)

    ( cd "$appdir" && "$DEVKITPRO/tools/bin/3dsxtool" \
        "$BUILD/pinball_port.elf" \
        "$appdir/pinball.3dsx" \
        --smdh="$smdh" "${romfs_args[@]}" ) || die "3dsxtool failed"

    log "3DSX : $(du -h "$appdir/pinball.3dsx" | cut -f1)"
}

# ---------------------------------------------------------------------------
# 7. .cia package (direct install on console via FBI/Homebrew)
# ---------------------------------------------------------------------------
# makerom (not supplied by devkitPro here : ~/.local/bin/makerom) + a minimal
# ROM Spec (platform/tools/pinball_cia.rsf, gist format jakcron 9f9f02ff via
# upstream/3dbrew). Without makerom : warning + exit 0 (the .3dsx remains the delivery).
build_cia() {
    log "Building the .cia"

    local makerom_bin="$(command -v makerom || true)"
    if [ -z "$makerom_bin" ] && [ -x "$HOME/.local/bin/makerom" ]; then
        makerom_bin="$HOME/.local/bin/makerom"
    fi
    if [ -z "$makerom_bin" ]; then
        warn "makerom not found — .cia not generated (the .3dsx stays playable via Homebrew Menu)"
        return 0
    fi

    local elf="$BUILD/pinball_port.elf" smdh="$BUILD/3ds/pinball.smdh"
    [ -f "$elf" ]  || die ".cia : ELF missing (run build.sh all first)"
    [ -f "$smdh" ] || die ".cia : SMDH missing (run build.sh all first)"

    # v1.2.0: title version 0x420 (major 1, minor 2, micro 0) so FBI/HOME
    # treat this build as an update over v1.0.1 (0x401).
    "$makerom_bin" -f cia -o "$BUILD/3ds/pinball.cia" \
        -major 1 -minor 2 -micro 0 \
        -rsf "$REPO_ROOT/platform/tools/pinball_cia.rsf" \
        -elf "$elf" -icon "$smdh" -exefslogo "${BANNER_ARG[@]}" \
        || die "makerom failed"

    log "CIA : $(du -h "$BUILD/3ds/pinball.cia" | cut -f1)"
}

# ---------------------------------------------------------------------------
# 8. .3ds package (CCI / game-card image) — same inputs as the .cia, but makerom
# emits -f cci instead of -f cia (3dbrew Makerom.md). Requires ELF + SMDH +
# makerom; without it: warning + exit 0.
# ---------------------------------------------------------------------------
build_3ds() {
    log "Building the .3ds (CCI)"

    local makerom_bin="$(command -v makerom || true)"
    if [ -z "$makerom_bin" ] && [ -x "$HOME/.local/bin/makerom" ]; then
        makerom_bin="$HOME/.local/bin/makerom"
    fi
    if [ -z "$makerom_bin" ]; then
        warn "makerom not found — .3ds not generated (the .3dsx stays playable via Homebrew Menu)"
        return 0
    fi

    local elf="$BUILD/pinball_port.elf" smdh="$BUILD/3ds/pinball.smdh"
    [ -f "$elf" ]  || die ".3ds : ELF missing (run build.sh all first)"
    [ -f "$smdh" ] || die ".3ds : SMDH missing (run build.sh all first)"

    "$makerom_bin" -f cci -o "$BUILD/3ds/pinball.3ds" \
        -major 1 -minor 2 -micro 0 \
        -rsf "$REPO_ROOT/platform/tools/pinball_cia.rsf" \
        -elf "$elf" -icon "$smdh" -exefslogo "${BANNER_ARG[@]}" \
        || die "makerom failed"

    log "3DS : $(du -h "$BUILD/3ds/pinball.3ds" | cut -f1)"
}

# ---------------------------------------------------------------------------
# Upstream locks (B0) : pinned decomps (upstream.lock US + upstream_eu.lock EU)
# + strict SHA-1 profiles.
# Every target except clean works on the pinned decomp and the expected dumps.
# In MOD mode : pack extraction/validation (gates + region boundaries).
# ---------------------------------------------------------------------------
if [ "${1:-all}" != "clean" ]; then
    python3 "$REPO_ROOT/platform/tools/rom_identity.py" check
    if [ -n "$MOD" ]; then
        log "Mod variant $MOD : pack extraction + validation"
        python3 "$REPO_ROOT/platform/tools/extract_mod_packs.py" "$MOD"
    fi
fi

# ---------------------------------------------------------------------------
# Main target
# ---------------------------------------------------------------------------
case "${1:-all}" in
    assets)
        build_assets
        ;;
    overlay)
        prepare_overlay
        ;;
    compile)
        prepare_overlay
        compile_port
        ;;
    data)
        assemble_data
        ;;
    link)
        link_elf
        ;;
    3dsx)
        build_3dsx
        ;;
    3ds)
        build_3dsx
        build_3ds
        ;;
    cia)
        build_3dsx
        build_cia
        ;;
    all)
        build_assets
        prepare_overlay
        compile_port
        assemble_data
        link_elf
        build_3dsx
        log "Done."
        ;;
    clean)
        log "Cleaning $BUILD"
        rm -rf "$BUILD"
        ;;
    *)
        die "Unknown target: $1 (expected: assets, overlay, compile, data, link, 3dsx, 3ds, cia, all, clean)"
        ;;
esac
