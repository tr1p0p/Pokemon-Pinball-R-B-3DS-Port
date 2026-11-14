#!/usr/bin/env bash
#
# Pokémon Pinball RS — port 3DS/DS
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Script de build unifié.
#
# Il enchaîne :
#   1. la préparation des ASSETS (règles graphics/audio) ;
#   2. la copie du décompilation avec application des CORRECTIFS ;
#   3. la compilation de la CHAÎNE PORT (GCC moderne + surcouche) ;
#   4. l'assemblage des données (`data/*.s`, `sound/**.s`) ;
#   5. le LINKAGE de l'ELF du port ;
#   6. la construction du `.3dsx` + `.smdh` (cible 3DS).
#
# La chaîne de référence agbcc (Refs/pokepinballrs) reste INTACTE et
# sert d'oracle : ce script ne la modifie jamais, il travaille sur une
# copie dans build/.
#
# Usage :
#   ./platform/tools/build.sh            # build complet
#   ./platform/tools/build.sh assets     # seulement les assets
#   ./platform/tools/build.sh compile    # seulement la compilation port
#   ./platform/tools/build.sh 3dsx       # seulement l'empaquetage 3DS
#   ./platform/tools/build.sh cia        # .cia (makerom, installable FBI)
#   ./platform/tools/build.sh clean
#
# Variables d'environnement :
#   DEVKITPRO   (défaut /opt/devkitpro)
#   DEVKITARM   (défaut $DEVKITPRO/devkitARM)
#   JOBS        (défaut nproc)
#   MOD         variante de mod, ex. MOD=plus_v1_1_6 (dex etendu 205 -> 249,
#               pack d'extraits + pile de correctifs patches_mod_plus.json ;
#               le build sans MOD reste bit-exact vanilla)
#   DEBUG       (défaut 0) DEBUG=1 = build debug/lane D : -DPORT_DEBUG
#               (trainer.c actif : warp training via sdmc:/3ds/pinball_debug.cfg
#               + combo SELECT+↑+R du menu debug natif) + pile
#               patches_debug.json (skip boot screens, motifs eu+us).
#               Incompatible avec MOD= (garde dure).
#   BASE        (défaut eu) base de décompilation : eu | us — EU = défaut
#               du port (multilingue natif) ; US = variante MOD (obligatoire
#               avec MOD=) et banc de non-régression

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$REPO_ROOT"

# BASE de décompilation (us|eu) : EU = DÉFAUT (S3, 2026-11-09) — base
# native multilingue (arch/07 §0) ; US = mur de patchs + variante MOD
# (BASE=us obligatoire avec MOD) + référence de non-régression.
# Overlay ET objets PAR BASE : jamais de mélange de .o entre bases.
BASE="${BASE:-eu}"
case "$BASE" in
    us) DECOMP="$REPO_ROOT/Refs/pokepinballrs" ;;
    eu) DECOMP="$REPO_ROOT/Refs/pokepinballrsEU" ;;
    *)  echo "[x] BASE inconnue : $BASE (attendu : us|eu)" >&2; exit 1 ;;
esac
BUILD="$REPO_ROOT/build"
OVERLAY="$BUILD/overlay-$BASE"
OBJ="$BUILD/obj-$BASE"

# Base EU : macro de compilation (asserts de layout gba_ram.c) + fragment
# d'alias spritegroups dédié (offset 0x2FC — SaveData EU +4 = u8 language).
BASE_MACRO=""
SG_LD="$REPO_ROOT/platform/tools/spritegroup_aliases.ld"
if [ "$BASE" = "eu" ]; then
    BASE_MACRO="-DPORT_BASE_EU"
    SG_LD="$REPO_ROOT/platform/tools/spritegroup_aliases_eu.ld"
    if [ ! -f "$SG_LD" ]; then
        echo "[x] $SG_LD absent — générer : python3 platform/tools/gen_spritegroup_aliases.py --base eu" >&2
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

# --- Variante de mod (F3) : pile de correctifs + macro + prérequis ----------
# Défini AVANT CFLAGS_COMMON (la macro s'y greffe) et avant toute cible
# (sauf clean). Le pack est (ré)extrait avant la première étape qui en
# a besoin : portes SHA-1 base/patch/sortie + frontières de régions.
MOD="${MOD:-}"
MOD_PATCHES=""
MOD_MACRO=""
if [ -n "$MOD" ]; then
    case "$MOD" in
        plus_v1_1_6)
            MOD_PATCHES="$REPO_ROOT/platform/common/port/patches_mod_plus.json"
            MOD_MACRO="-DPORT_MOD_PLUS"
            ;;
        *)
            echo "[x] MOD inconnu : $MOD (attendu : plus_v1_1_6)" >&2
            exit 1
            ;;
    esac
    if [ "$BASE" != "us" ]; then
        echo "[x] MOD=$MOD : variante non portée en BASE=$BASE (utiliser BASE=us)" >&2
        exit 1
    fi
fi

# --- Mode debug (lane D, docs/SESSION-D-KICKOFF.md) -------------------------
# DEBUG=1 : macro -DPORT_DEBUG (trainer.c compile son vrai corps) + pile de
# correctifs patches_debug.json (ancres main.c, motifs eu+us). Sans la macro,
# trainer.c est vide et le build est identique au standard. Mod et debug
# n'utilisent tous deux que le 3e argument d'apply_port_patches.py : garde
# dure, ils ne se combinent pas.
DEBUG="${DEBUG:-0}"
DEBUG_MACRO=""
DEBUG_PATCHES=""
case "$DEBUG" in
    0) ;;
    1)
        if [ -n "$MOD" ]; then
            echo "[x] DEBUG=1 incompatible avec MOD=$MOD" >&2
            exit 1
        fi
        DEBUG_MACRO="-DPORT_DEBUG"
        DEBUG_PATCHES="$REPO_ROOT/platform/common/port/patches_debug.json"
        ;;
    *)
        echo "[x] DEBUG inconnu : $DEBUG (attendu : 0|1)" >&2
        exit 1
        ;;
esac
# Pile variante : mod OU debug (jamais les deux — voir ci-dessus).
EXTRA_PATCHES="${MOD_PATCHES:-$DEBUG_PATCHES}"

PREFIX="arm-none-eabi-"
CC="${PREFIX}gcc"
CPP="${PREFIX}cpp"
AS="${PREFIX}as"
LD="${PREFIX}ld"
OBJCOPY="${PREFIX}objcopy"

# R10 (docs/PRATIQUES.md) : la baseline devkitPro pour la cible 3DS.
#   -march=armv6k    : le 3DS est un ARM11 (ARMv6K).
#   -mtune=mpcore    : optimisation MPCore.
#   -mfloat-abi=hard : ABI VFP materiel.
#   -mtp=soft        : acces au pointeur TLS (__aeabi_read_tp).
#
# Le JEU est compile avec ces memes flags. C'est sur : le decomp n'utilise
# AUCUN flottant (verifie par grep), donc l'ABI hard-float n'introduit
# aucune divergence de fidelite. En revanche, il faut que le jeu et le
# runtime partagent le meme ABI, sinon le linkage echoue.
ARCH="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft"

# L'assembleur GNU n'accepte que -march (il n'a pas de notion de
# regle d'appel flottante ni de TLS). On garde donc une version reduite
# pour l'assemblage.
ARCH_AS="-march=armv6k"

# Flags communs de compilation du port.
#
# -mword-relocations : impose par les specs 3dsx.specs de devkitPro
# (utilisees avec -mword-relocations dans les templates 3DS). Sans cela,
# 3dsxtool refuse l'ELF avec « Unaligned relocation! », car le code
# genere par GCC sans cette option utilise des relocations de 32 bits
# sur des donnees 16 bits.
# -O3 : parity avec le TMC (leur CMakeLists passe tout en -O3 ; la
# logique du jeu = 2e poste de coût mesuré ~20 ms/frame en -O2).
# Aucun -ffast-math / -Ofast (R10) — -O3 ne change pas la sémantique.
# ${MOD_MACRO} : vide sans MOD, -DPORT_MOD_PLUS en variante mod (F3).
# ${DEBUG_MACRO} : vide sans DEBUG, -DPORT_DEBUG avec DEBUG=1 (lane D —
# trainer.c et les inserts main.c de patches_debug.json).
# ${BASE_MACRO} : vide en base us, -DPORT_BASE_EU en base eu (layout
# struct Main +4 → assert spriteGroups 0x2FC, gba_ram.c).
CFLAGS_COMMON="-std=gnu11 -O3 -ffunction-sections -fdata-sections \
-fno-strict-aliasing -fno-strict-overflow -mword-relocations -w ${MOD_MACRO} ${DEBUG_MACRO} ${BASE_MACRO}"

log()  { printf '\033[1;36m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[!]\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m[x]\033[0m %s\n' "$*" >&2; exit 1; }

# ---------------------------------------------------------------------------
# 1. Assets
# ---------------------------------------------------------------------------
# Les assets sont générés par les OUTILS DU DÉCOMP (gbagfx, wav2agb) à
# partir des PNG/WAV du décomp. On réutilise donc le Makefile du décomp
# pour cette étape, ce qui garantit des assets identiques à l'original.
build_assets() {
    log "Preparation des assets (chaines de reference du decomp)"

    if [ ! -x "$DECOMP/tools/gbagfx/gbagfx" ]; then
        log "Compilation des outils du decomp"
        make -C "$DECOMP" tools -j"$JOBS"
    fi

    # Les .4bpp / .1bpp / .8bpp / .gbapal / .lz / .rl et les .bin
    # sont produits par les regles graphics_rules.mk / audio_rules.mk.
    make -C "$DECOMP" -j"$JOBS" \
        $(cd "$DECOMP" && find graphics -type f -name '*.json' \
            -printf '%p\n' | sed 's#^#graphics_rules: #' >/dev/null 2>&1; \
           find graphics data -type f \( -name '*.4bpp' -o -name '*.1bpp' \
            -o -name '*.8bpp' -o -name '*.gbapal' -o -name '*.lz' \
            -o -name '*.rl' -o -name '*.bin' \) -printf '%p\n')
}

# ---------------------------------------------------------------------------
# 2. Copie du decomp + correctifs
# ---------------------------------------------------------------------------
prepare_overlay() {
    log "Copie du decompilation et application des correctifs"
    # ${EXTRA_PATCHES:+...} : pile variante ajoutée seulement en mode MOD
    # ou DEBUG (jamais les deux) — --base choisit variante/sauts eu|us.
    python3 "$REPO_ROOT/platform/tools/apply_port_patches.py" \
        "$DECOMP" "$OVERLAY" --base "$BASE" ${EXTRA_PATCHES:+"$EXTRA_PATCHES"}

    # On copie aussi charmap.txt ( necessaire au pipeline preproc) et le
    # repertoire constants/ utilise par les .s.
    cp "$DECOMP/charmap.txt" "$OVERLAY/charmap.txt"
}

# ---------------------------------------------------------------------------
# 3. Compilation de la chaine port
# ---------------------------------------------------------------------------
# Flags volontairement differents de l'original :
#   - pas de -fhex-asm (agbcc uniquement) ;
#   - -std=gnu11 pour les extensions du code decompile ;
#   - pas de -nostdinc : on utilise les en-tetes de devkitARM.
compile_port() {
    log "Compilation de la chaine port (GCC moderne)"

    mkdir -p "$OBJ/src"

    local ok=0 fail=0
    local failed_list=()

    for src in "$OVERLAY"/src/*.c; do
        local name
        name="$(basename "$src" .c)"
        local obj="$OBJ/src/$name.o"

        # data.c passe par le pipeline preproc (charmap).
        if [ "$name" = "data" ]; then
            if ! compile_charmap_file "$src" "$obj"; then
                fail=$((fail+1)); failed_list+=("$name"); continue
            fi
            ok=$((ok+1)); continue
        fi

        # ORDRE DES INCLUDES — c'est critique.
        #
        # Le decomp utilise des includes entre guillemets ("global.h",
        # "gba/gba.h", ...). Pour que la SURCOUCHE gagne sur l'original,
        # les headers de surcouche sont PHYSIQUEMENT COPIES dans
        # l'arbre overlay (include/gba/*.h) par la fonction
        # install_overlay_headers().
        #
        # Pourquoi une copie et pas un simple -I ?
        #   GCC cherche d'abord un include entre guillemets RELATIVEMENT
        #   au fichier qui includE (dossier de global.h), et SEULEMENT
        #   ensuite dans les -I. Comme global.h et gba/gba.h sont
        #   voisins dans l'arbre du decomp, l'ORIGINAL est toujours
        #   trouve, quel que soit l'ordre des -I.
        #   -> il faut donc remplacer les fichiers sur place.
        #
        # -DPORT_R3_TITLE_EXIT=1 (lanes R3a + R3d) : gate des inserts R3a
        # (titlescreen.c) et R3d (pokedex.c → Port_DexCapturePages,
        # implémentée par platform/3ds/source/pokedex_layout_3ds.c).
        local r3a=""
        if [ "$name" = "titlescreen" ] || [ "$name" = "pokedex" ]; then
            r3a="-DPORT_R3_TITLE_EXIT=1"
        fi
        if "$CC" $ARCH $CFLAGS_COMMON $r3a -c -o "$obj" "$src" \
               -I "$COMMON_INC" \
               -iquote "$OVERLAY/include" -I "$OVERLAY/include"; then
            ok=$((ok+1))
        else
            fail=$((fail+1)); failed_list+=("$name")
        fi
    done

    log "Fichiers C compiles : $ok reussis, $fail echecs"
    if [ "$fail" -gt 0 ]; then
        warn "En echec : ${failed_list[*]}"
        return 1
    fi
    return 0
}

# Pipeline special pour data.c : le charmap GBA proprietary doit etre
# converti en initialiseurs numeriques (comme le fait preproc dans le
# Makefile du decomp).
compile_charmap_file() {
    local src="$1" obj="$2"
    local i="$OBJ/src/$(basename "$src" .c).i"
    local c="$OBJ/src/$(basename "$src" .c).charmap.c"

    # arm-none-eabi-cpp traite les .c comme du C++ par defaut : on impose
    # le mode C (le decomp fait de meme via -nostdinc -undef).
    # -std=gnu11 est indispensable : devkitARM utilise GCC 15, dont le
    # defaut est C23. En C23, stddef.h definit `nullptr_t` via
    # `__typeof__(nullptr)`, ce qui casse le preprocesseur (nullptr n'est
    # pas encore un mot-cle a ce stade de la traduction).
    "$CPP" -x c -std=gnu11 -I "$COMMON_INC" -I "$PORT_INC" \
           -iquote "$OVERLAY/include" -I "$OVERLAY/include" \
           "$src" -o "$i" || return 1

    "$DECOMP/tools/preproc/preproc" "$i" "$OVERLAY/charmap.txt" > "$c" || return 1

    "$CC" $ARCH $CFLAGS_COMMON -c -o "$obj" "$c" \
           -I "$COMMON_INC" -I "$PORT_INC" \
           -iquote "$OVERLAY/include" -I "$OVERLAY/include"
}

# ---------------------------------------------------------------------------
# 4. Assemblage des donnees
# ---------------------------------------------------------------------------
# Les .s du decomp utilisent des .incbin dont les chemins sont relatifs a
# la RACINE du decomp : on assemble donc depuis $DECOMP, enstrompant les
# .o dans notre.arborescence build/.
#
# On SAUTE :
#   - src/crt0.s          : le point d'entree GBA, remplace par le runtime 3DS
#   - src/libagbsyscall.s : les thunks SWI, remplaces par gba_bios.c
#   - src/rom_header.s    : l'en-tete de ROM GBA, inutile
assemble_data() {
    log "Assemblage des donnees (assets + musique)"

    mkdir -p "$OBJ/data" "$OBJ/sound"

    # Variante mod : rom_1.s regénéré avec le .incbin du dex extra (F3).
    local rom1="$DECOMP/data/rom_1.s"
    if [ -n "$MOD" ]; then
        python3 "$REPO_ROOT/platform/tools/gen_mod_rom1.py" "$MOD"
        rom1="$BUILD/mod/data/rom_1.s"
    fi

    # Les .s du decomp sont preprocesses par `preproc` (charmap) puis par
    # `cpp`, exactement comme la regle du Makefile du decomp :
    #     $(PREPROC) $< charmap.txt | $(CPP) -I include | $(AS)
    # Les chemins des .incbin sont relatifs a la RACINE du decomp : on
    # assemble donc depuis $DECOMP, en stockant les .o dans build/.
    #
    # On SAUT :
    #   - src/crt0.s          : point d'entree GBA, remplace par le runtime 3DS
    #   - src/libagbsyscall.s : thunks SWI, remplaces par gba_bios.c
    #   - src/rom_header.s    : en-tete de ROM GBA, inutile

    # ATTENTION : les morceaux de musique (sound/songs/*.s) sont deja
    # inclus par data/sound_data.s (247 morceaux) et data/sound_data_2.s
    # (le dernier, se_unk_6A36D4.s). Il ne faut donc PAS les assembler
    # separement : cela produirait des definitions multiples.
    local data_count=0
    for src in "$DECOMP"/data/*.s; do
        local name
        name="$(basename "$src" .s)"
        # L'overlay d'abord : les patchs de DONNEES (patches.json -> data/*.s)
        # sont ecrits dans l'overlay ; l'assemblage lisait le DECOMP et les
        # ignorait silencieusement (sprite set was-caught 2026-11-04).
        if [ -f "$OVERLAY/data/$name.s" ]; then
            src="$OVERLAY/data/$name.s"
        fi
        # Variante mod : rom_1 = la copie regénérée (dex extra incbiné).
        if [ "$name" = "rom_1" ] && [ -n "$MOD" ]; then
            src="$rom1"
        fi
        # -I "$OVERLAY/include" : les DATA portent les macros du port (notamment
        # BG_ADDR_FOR_BOARD_WRAP -> clé-ombre 0x0602xxxx de board_split). Sans
        # cet include, cpp résolvait gba/defines.h depuis $DECOMP = macro
        # anciennes "ring" 0x06008xxx = zone jamais routée -> blink (lamps,
        # hole/trap indicators) écrit mort (2026-10-30). L'overlay d'abord,
        # l'include décomp en secours (l'overlay a déjà toute l'arborescence).
        ( cd "$DECOMP" && "$DECOMP/tools/preproc/preproc" "$src" charmap.txt \
            | "$CPP" -x assembler-with-cpp -std=gnu11 -I "$COMMON_INC" -I "$PORT_INC" \
                     -iquote "$OVERLAY/include" -I "$OVERLAY/include" \
            | "$AS" $ARCH_AS -o "$OBJ/data/$name.o" ) \
            || die "Echec assemblage $src"
        data_count=$((data_count+1))
    done

    log "Objets de donnees assembles : $data_count data"
}

# ---------------------------------------------------------------------------
# 5. Linkage
# ---------------------------------------------------------------------------
# Le lien se fait avec les SPECS devkitPro de la 3DS (3dsx.specs), qui
# fournissent :
#   - le script de liaison 3dsx.ld (sections, crt0, TLS, segments) ;
#   - le startfile 3dsx_crt0.o ;
#   - --gc-sections, --use-blx, --emit-relocs.
#
# On y AJOUTE un second script -T : platform/tools/spritegroup_aliases.ld.
# GNU ld accepte plusieurs -T et les traite dans l'ordre : le premier
# (3dsx.ld) definit les SECTIONS, le second ne contient que des
# affectations de symboles (les alias gMain_spriteGroups*), ce qui est
# permis et produit des symboles ABSOLUS.
#
# Un TROISIÈME script -T platform/tools/m4a_params.ld fournit
# gMaxLines = 0x3C et gNumMusicPlayers = 0x4 (symboles absolus, même
# mécanisme que ld_script.txt:149-150 du décomp) : m4a.c en lit la
# valeur via (u16)/(u32) du NOM. Sans eux, NUM_MUSIC_PLAYERS devenait
# (u16)&données = 0xD000 → boucle m4aSoundInit hors limites (crash).
#
# Pourquoi ne pas utiliser notre propre script (platform/tools/link_port.ld) ?
# Parce que 3dsx.ld fait deja tout le travail difficile (crt0 3DS,
# segments PT_LOAD/PT_TLS, __bss_start__, TLS via __aeabi_read_tp) et
# qu'en ecrire un second serait une source de bugs sans gain.
link_elf() {
    log "Linkage de l'ELF du port"

    mkdir -p "$OBJ/port"

    # Objets de la couche port (memoire GBA, DMA, BIOS, LZ77, fatal).
    #
    # -I "$OVERLAY/include" : la couche port a besoin de quelques entetes
    # du jeu (gba/m4a_internal.h pour struct MusicPlayerInfo, etc.). Ces
    # entetes viennent de l'overlay (la copie du decomp corrigee), pas du
    # decomp d'origine, pour rester coherent avec ce qui est compile.
    local port_objs=()
    for src in "$REPO_ROOT"/platform/common/port/*.c; do
        local name
        name="$(basename "$src" .c)"
        "$CC" $ARCH $CFLAGS_COMMON -c -o "$OBJ/port/$name.o" "$src" \
               -I "$COMMON_INC" -I "$PORT_INC" -I "$OVERLAY/include" \
               -I "$REPO_ROOT/platform/common/audio" \
            || die "Echec compilation $src"
        port_objs+=("$OBJ/port/$name.o")
    done

    # Objets du PPU vendoré.
    #
    # -DMODE1_GBA_HEIGHT=232 : hauteur MAXIMALE du rendu = la bande haute
    # (monde Y 0..231, voir board_split.h). C'est le plafond de
    # set_frame_geometry() ; la hauteur RUELLE d'une frame est un
    # paramètre runtime (virtuappu_registers.frame_height : 232 pour la
    # bande 0, 216 pour la bande 1). DOIT etre identique dans le bloc
    # cible 3DS ci-dessous : deux TU qui voient des valeurs differentes
    # d'une meme macro de dimensionnement = corruption silencieuse.
    #
    # -DTMC_3DS : active la branche multi-thread de mode1.c (chunks de
    # 8 lignes, jusqu'a 2 workers : core 1 via quota APT, core 2 si
    # New3DS — indicateurs fournis par platform_3ds.c). DOIT etre
    # identique dans le bloc 3DS (regle des macros partagees).
    #
    # -O3 -flto : parity avec le TMC (platform/3ds/CMakeLists.txt:130-150).
    # Le rasterizer mode1.c est le point chaud mesure (~80% du frame chez
    # eux, 4.5 -> 1.07 ms en multi-thread). Le -flto doit etre REPRETE au
    # lien (voir link_elf plus bas) sinon aucun effet.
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
            || die "Echec compilation PPU $src"
        ppu_objs+=("$OBJ/port/ppu_$name.o")
    done

    # Objets de la chaine audio (P2, session 2026-11-07) : le lecteur m4a
    # traduit en C + le materiel son GBA emule (origine JVPPBPort, CC0,
    # adapte ARM32 — cf. platform/common/audio/). m4a_port.c a besoin de
    # gba/m4a_internal.h depuis l'overlay ; l'implementation de sortie
    # (audio_out_3ds.c) vit dans le bloc cible 3DS ci-dessous.
    local audio_objs=()
    for src in "$REPO_ROOT"/platform/common/audio/*.c; do
        local name
        name="$(basename "$src" .c)"
        "$CC" $ARCH $CFLAGS_COMMON -c -o "$OBJ/port/audio_$name.o" "$src" \
               -I "$COMMON_INC" -I "$PORT_INC" -I "$OVERLAY/include" \
               -I "$REPO_ROOT/platform/common/audio" \
            || die "Echec compilation audio $src"
        audio_objs+=("$OBJ/port/audio_$name.o")
    done

    # Objets de la cible 3DS (runtime, point d'entree, presentateur).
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
               -DPORT_R3_TITLE_EXIT=1 \
               -I "$DEVKITPRO/libctru/include" \
               -I "$DEVKITPRO/libctru/include/3ds" \
            || die "Echec compilation 3DS $src"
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

    # Le lien se fait par le pilote GCC (et non par ld directement) parce
    # que les specs 3DS sont des fragments de commande GCC (*link:,
    # *startfile:). Les repertoires de bibliotheques devkitPro sont donnes
    # explicitement.
    #
    # On utilise platform/tools/3dsx_norel.specs (identique aux specs
    # devkitPro, mais SANS --emit-relocs) : voir le commentaire de ce
    # fichier pour pourquoi 3dsxtool refuse l'ELF avec --emit-relocs.
    # -flto ici est obligatoire : le LTO s'execute au moment du lien
    # (objets PPU compiles en bytecode dans l'etape precedente).
    # Phase C : citro2d/citro3d pour la presentation des 2 ecrans
    # (presenter_3ds.c). Ordre des dependances : citro2d -> citro3d -> ctru.
    # Les headers sont dans libctru/include (citro2d.h, citro3d.h, tex3ds.h)
    # deja passes en -I plus haut.
    "$CC" -specs="$REPO_ROOT/platform/tools/3dsx_norel.specs" \
          -T "$SG_LD" \
          -T "$REPO_ROOT/platform/tools/m4a_params.ld" \
          $ARCH $CFLAGS_COMMON -flto \
          -Wl,-Map,"$BUILD/pinball_port.map" \
          -o "$BUILD/pinball_port.elf" "${all_objs[@]}" \
          -L"$DEVKITPRO/libctru/lib" -lcitro2d -lcitro3d -lctru -lm \
        || die "Echec linkage"

    log "ELF : $(du -h "$BUILD/pinball_port.elf" | cut -f1)"
}

# ---------------------------------------------------------------------------
# 6. Empaquetage 3DS
# ---------------------------------------------------------------------------
# Le .3dsx est un conteneur : ExeFS (l'ELF) + icone (48x48 PNG) + SMDH
# (les metadonnees affichees dans le menu HOME).
#
# 3dsxtool (devkitPro) fait l'ensemble. Il faut :
#   - un PNG 48x48 pour l'icone ;
#   - un SMDH, soit produit par smdhtool a partir de l'icone + chaines
#     de caracteres, soit fourni tel quel.
#
# Le binaire .3ds (et plus tard .cia) est une autre format : il demande
# un SMDH complet et makerom. Voir docs/PLAN.md, Axe 8.
build_3dsx() {
    log "Construction du .3dsx"

    local appdir="$BUILD/3ds"
    mkdir -p "$appdir"

    local icon="$REPO_ROOT/platform/3ds/assets/icon-48.png"
    if [ ! -f "$icon" ]; then
        warn "Icone manquante ($icon) : .3dsx non genere."
        warn "Emplacement attendu : PNG 48x48 (voir docs/PLAN.md, Axe 8)."
        return 0
    fi

    # smdhtool produit le SMDH a partir de l'icone et des chaines.
    # Usage : smdhtool --create <nom> <description> <auteur> <icone.png> <sortie>
    local smdh="$appdir/pinball.smdh"
    "$DEVKITPRO/tools/bin/smdhtool" --create \
        "Pokemon Pinball RS" \
        "Port 3DS de Pokemon Pinball Ruby & Sapphire" \
        "Pinball Port Team" \
        "$icon" \
        "$smdh" \
        || die "Echec smdhtool"

    # Packs de langues (B2b) : embarqués en romfs dans le .3dsx
    # (romfs:/<lang>/..., chargeur platform/common/port/lang_data.c).
    # Génération si absents (ROM EU requise) ; sinon revérification
    # manifeste (taille + crc32). Sans packs = build anglais seul.
    # BASE eu = SANS packs : la couche lang_data est neutralisée (le jeu
    # lit ses 5 langues nativement) — embarquer les packs serait du poids.
    local romfs_args=()
    if [ "$BASE" = "us" ]; then
    if [ ! -f "$BUILD/lang_packs/en/manifest.json" ]; then
        log "Packs de langues absents : generation (ROM EU requise)"
        if python3 "$REPO_ROOT/platform/tools/extract_lang_packs.py"; then
            romfs_args=(--romfs="$BUILD/lang_packs")
        else
            warn "Packs de langues indisponibles : build SANS packs (anglais embarque)"
        fi
    else
        python3 "$REPO_ROOT/platform/tools/extract_lang_packs.py" --verify \
            || die "Packs de langues invalides (build/lang_packs vs manifest)"
        romfs_args=(--romfs="$BUILD/lang_packs")
    fi
    fi # [ "$BASE" = "us" ] — base eu : pas de packs (lang_data neutralisé)

    ( cd "$appdir" && "$DEVKITPRO/tools/bin/3dsxtool" \
        "$BUILD/pinball_port.elf" \
        "$appdir/pinball.3dsx" \
        --smdh="$smdh" "${romfs_args[@]}" ) || die "Echec 3dsxtool"

    log "3DSX : $(du -h "$appdir/pinball.3dsx" | cut -f1)"
}

# ---------------------------------------------------------------------------
# 7. Paquet .cia (installation directe sur console via FBI/Homebrew)
# ---------------------------------------------------------------------------
# makerom (non fourni par devkitPro ici : ~/.local/bin/makerom) + un ROM Spec
# minimal (platform/tools/pinball_cia.rsf, format gist jakcron 9f9f02ff via
# Refs/3dbrew). Sans makerom : warning + sortie 0 (le .3dsx reste la livraison).
build_cia() {
    log "Construction du .cia"

    local makerom_bin="$(command -v makerom || true)"
    if [ -z "$makerom_bin" ] && [ -x "$HOME/.local/bin/makerom" ]; then
        makerom_bin="$HOME/.local/bin/makerom"
    fi
    if [ -z "$makerom_bin" ]; then
        warn "makerom introuvable — .cia non généré (le .3dsx reste jouable via Homebrew Menu)"
        return 0
    fi

    local elf="$BUILD/pinball_port.elf" smdh="$BUILD/3ds/pinball.smdh"
    [ -f "$elf" ]  || die ".cia : ELF absent (lancer build.sh all d'abord)"
    [ -f "$smdh" ] || die ".cia : SMDH absent (lancer build.sh all d'abord)"

    "$makerom_bin" -f cia -o "$BUILD/3ds/pinball.cia" \
        -rsf "$REPO_ROOT/platform/tools/pinball_cia.rsf" \
        -elf "$elf" -icon "$smdh" -exefslogo \
        || die "Echec makerom"

    log "CIA : $(du -h "$BUILD/3ds/pinball.cia" | cut -f1)"
}

# ---------------------------------------------------------------------------
# Verrous amont (B0) : décomps épinglés (upstream.lock US + upstream_eu.lock EU)
# + profils SHA-1 stricts.
# Toute cible sauf clean travaille sur le décomp pinné et les dumps attendus.
# En mode MOD : extraction/validation du pack (portes + frontières de régions).
# ---------------------------------------------------------------------------
if [ "${1:-all}" != "clean" ]; then
    python3 "$REPO_ROOT/platform/tools/rom_identity.py" check
    if [ -n "$MOD" ]; then
        log "Variante de mod $MOD : extraction + validation du pack"
        python3 "$REPO_ROOT/platform/tools/extract_mod_packs.py" "$MOD"
    fi
fi

# ---------------------------------------------------------------------------
# Cible principale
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
        log "Termine."
        ;;
    clean)
        log "Nettoyage de $BUILD"
        rm -rf "$BUILD"
        ;;
    *)
        die "Cible inconnue : $1 (attendu: assets, overlay, compile, data, link, 3dsx, cia, all, clean)"
        ;;
esac
