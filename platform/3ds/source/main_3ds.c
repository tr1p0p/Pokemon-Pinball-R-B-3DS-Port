/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 3DS entry point.
 *
 * Role: initialize the platform, then start the game. The game's main
 * loop (AgbMain) is infinite: each iteration goes through
 * Port_FrameHook(), which does all the platform work — presentation,
 * clock, inputs, simulated GBA interrupts (see game_loop.c).
 *
 * WHY A SINGLE CALL
 * -----------------
 * AgbMain() (decompiled code) has an infinite loop bounded by
 * Port_FrameHook(), inserted at the end of each iteration (patch in
 * platform/common/port/patches.json). This point is reached AFTER the
 * game has written its display registers: so it is the right moment to
 * present the frame — and Port_FrameHook() does it, under the game's
 * stack. main() only regains control on an exit request (HOME menu),
 * by longjmp from Port_FrameHook().
 *
 * VBlankIntrWait() is a TIMED WAIT (gspWaitForVBlank on the 3DS side),
 * not a rendezvous with presentation. See
 * platform/common/port/frame_sync.h for the reasoning.
 *
 * ORDER OF A FRAME (all in Port_FrameHook, end of game frame)
 *   1. Platform_PresentFrame()     — PPU rasterization + display
 *   2. Platform_IncrementFrameCounter() — advances the game clock
 *   3. Platform_PumpServices()     — 3DS VBlank + keys + APT
 *   4. Port_IntrMain_*             — GBA interrupts of the next frame
 *                                    (BeginFrame/VBlank/VCount)
 */

#include <3ds.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "main.h" /* struct SaveData (.sav validation offsets) */

#include "port/platform.h"
#include "port/frame_sync.h"
#include "port/lang_data.h"
#include "lang_select.h"
#include "config_3ds.h"
#if PORT_PLAYER
#include "rom_loader_3ds.h"
#endif

/*
 * L2c (optimisation FPS, session 2026-12-07) : dimensionnement du tas linéaire.
 *
 * Citro3D vide TOUT le tas linéaire à chaque C3D_FrameEnd(0) (via
 * GSPGPU_FlushDataCache — voir cache_flush_3ds.c). Le défaut libctru est 32 Mio ;
 * or nos allocations réelles (atlas 1024×1024 ≈ 2 Mio + bg_cook ≈ 1,5 Mio +
 * géométrie citro2d C2D_Init(12288) ≈ 1,1 Mio + buffers de bandes + tampons LCD)
 * tiennent bien en dessous. Un tas plus petit = un flush de moins. La taille est
 * figée après mesure du pic via linearSpaceFree() (log PERF) ; 16 Mio est un
 * choix sûr de départ (marge > allocations connues), à resserrer ensuite.
 *
 * __system_allocateHeaps : reprise de la version libctru AVEC le tas applicatif
 * clampé à la zone heap (OS_HEAP_AREA). Sans ce clamp, avec un petit tas linéaire,
 * libctru donnerait au tas app « tout le reste » (~100 Mio sur un New 3DS), ce
 * dépasse les 96 Mio de OS_HEAP_AREA et svcControlMemory échoue avant main.
 * Recette transcritée d'upstream/emerald-3ds/3ds_port/src/main_3ds.c:10-54.
 */
u32 __ctru_linear_heap_size = 16 * 1024 * 1024; /* provisoire : ajusté après mesure */

extern char *fake_heap_start, *fake_heap_end;
extern u32 __ctru_heap, __ctru_heap_size, __ctru_linear_heap;

void __system_allocateHeaps(void)
{
    Handle limit = 0;
    ResourceLimitType type = RESLIMIT_COMMIT;
    s64 max = 0, used = 0;
    u32 remaining;

    if (R_SUCCEEDED(svcGetResourceLimit(&limit, CUR_PROCESS_HANDLE))) {
        svcGetResourceLimitLimitValues(&max, limit, &type, 1);
        svcGetResourceLimitCurrentValues(&used, limit, &type, 1);
        svcCloseHandle(limit);
    }
    remaining = (u32)(max - used) & ~0xFFFu;
    if (__ctru_linear_heap_size == 0)
        __ctru_linear_heap_size = (remaining / 2) & ~0xFFFu;
    if (__ctru_linear_heap_size >= remaining)
        svcBreak(USERBREAK_PANIC);
    __ctru_heap_size = remaining - __ctru_linear_heap_size;
    if (__ctru_heap_size > OS_HEAP_AREA_END - OS_HEAP_AREA_BEGIN)
        __ctru_heap_size = OS_HEAP_AREA_END - OS_HEAP_AREA_BEGIN;

    if (R_FAILED(svcControlMemory(&__ctru_heap, OS_HEAP_AREA_BEGIN, 0, __ctru_heap_size,
                                  MEMOP_ALLOC, MEMPERM_READ | MEMPERM_WRITE)))
        svcBreak(USERBREAK_PANIC);
    if (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0, 0, __ctru_linear_heap_size,
                                  MEMOP_ALLOC_LINEAR, MEMPERM_READ | MEMPERM_WRITE)))
        svcBreak(USERBREAK_PANIC);
    mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END);
    fake_heap_start = (char *)__ctru_heap;
    fake_heap_end = fake_heap_start + __ctru_heap_size;
}

/* Emulated SRAM (platform/common/port/gba_ram.c) ; the game reaches it
 * through the SRAM -> gPortSram patch. Explicit size = same as gba_ram.c. */
extern u8 gPortSram[0x10000];

/* Save-write guard (platform/common/port/gba_ram.c) — the only writer is
 * the training guard (lane D); it keeps this symbol alive in non-DEBUG
 * builds (see PortSramFlush). */
extern int gPortSramGuard;

/* Game save signature ("POKEPINAGB", data/rom_2.s). */
extern const u8 gSaveFileSignature[10];

/* Is a save copy valid? Exact mirror of
 * LoadSaveDataFromSram (save.c): signature + 16-bit checksum (sum of the
 * struct's u16s, checksum included) that wraps to 0xFFFF. */
static bool16 savCopyIsValid(const u8 *copy) {
    if (memcmp(copy + offsetof(struct SaveData, signature),
               gSaveFileSignature, sizeof(gSaveFileSignature)) != 0)
        return FALSE;
    u32 checksum = 0;
    for (size_t off = 0; off < sizeof(struct SaveData); off += 2) {
        u16 word;
        memcpy(&word, copy + off, sizeof(word)); /* safe unaligned read */
        checksum += word;
    }
    checksum = (checksum & 0xFFFF) + (checksum >> 16);
    return checksum == 0xFFFF;
}

/* Load a user save into the emulated SRAM BEFORE AgbMain.
 * Validate BEFORE injection (handoff §3: never a silent injection).
 * The validation is LAYOUT-AGNOSTIC: offsetof(struct SaveData,
 * signature) and sizeof(struct SaveData) are computed by the compiler
 * per base — a us build accepts the US format (@0x268), a eu build
 * accepts the EU format (@0x26C, same stride 0x2A0, save.c EU =
 * save.c US + `language = LANGUAGE_UNSET`). The other format (or a
 * corrupt file) = log + normal boot, SRAM zeroed. The game then
 * re-validates itself (save.c) and rejects whatever remains.
 * Location: sdmc:/3ds/pinball.sav (emulator side:
 * ~/.local/share/azahar-emu/sdmc/3ds/pinball.sav).
 * shortcut: cold copy on every boot, the skip-if-unchanged fingerprint
 * (u32 FNV-1a hash) avoids rewriting a byte-identical window; upgrade =
 * compare the bytes (SaveGameToSram does not bump saveChangeCounter, so a
 * counter bump alone is not a fingerprint). */
static void loadUserSav(void) {
    archiveMountSdmc(); /* mounts sdmc: (ignored if already mounted) */
    FILE *f = fopen("sdmc:/3ds/pinball.sav", "rb");
    if (f == NULL)
        return;
    size_t n = fread(gPortSram, 1, sizeof(gPortSram), f);
    fclose(f);

    /* The game accepts EITHER of the 2 copies (save.c, stride 0x2A0) :
     * same rule here. */
    int validCopy = -1;
    for (int copyNum = 0; copyNum < 2; copyNum++) {
        if (savCopyIsValid(gPortSram + 0x4 + copyNum * 0x2A0)) {
            validCopy = copyNum;
            break;
        }
    }
    if (validCopy < 0) {
        /* Clean refusal: SRAM at zero = normal boot (menu "no save").
         * Format diagnostics at BOTH offsets (US @0x268 / EU @0x26C). */
        int isUs = memcmp(gPortSram + 0x268, gSaveFileSignature,
                          sizeof(gSaveFileSignature)) == 0;
        int isEu = memcmp(gPortSram + 0x26C, gSaveFileSignature,
                          sizeof(gSaveFileSignature)) == 0;
        printf("sav: %u bytes REJECTED (%s) — boot without injection\n",
               (unsigned)n, isEu ? "format EU" : isUs ? "format US" : "signature or checksum");
        memset(gPortSram, 0, sizeof(gPortSram));
        return;
    }
    printf("sav: %u bytes loaded (valid US format, copy %d)\n",
           (unsigned)n, validCopy + 1);
}

/* PortSramFlush (lane R7-P1): persist the persistent 32 KB window of the
 * emulated SRAM (gPortSram, first 0x8000 bytes; the 64 KB stays in RAM)
 * to sdmc:/3ds/pinball.sav atomically — the Config3DS_Save model
 * (tmp + fopen "wb" + fwrite + fclose + rename), each failure diagnosed
 * (PRATIQUES P5). The window is fingerprinted with an FNV-1a u32 hash;
 * if it matches the last SUCCESSFUL flush, the disk is not touched.
 *
 * Refused while training (gPortSramGuard != 0) — trainer.c sets the guard
 * in ApplyWarp() (lane D). The guard is ALSO the keeper of this symbol
 * in non-DEBUG builds: its only writer today is the training guard, so a
 * non-DEBUG ELF keeps it. */
static u32 sLastFlushHash = 0;
/* Garde de réentrabilité pour PortSramFlush : le hook APT (OnAptEvent,
 * thread APT) flush au suspend pendant que le thread de jeu peut être en
 * plein flush (periodic/shutdown). Un seul écriveur à la fois — sinon deux
 * fwrite entrelacés dans le même tmp corrompent le .sav promu. */
static int sSramFlushBusy = 0;

int PortSramFlush(const char *reason) {
    if (gPortSramGuard != 0) {
        printf("sav: flush refused (training guard)\n");
        return 1;
    }

    /* FNV-1a over the persistent window (32 KB = 8192 u32 words). */
    u32 h = 2166136261u; /* FNV-1a offset basis (32-bit; prime stays 16777619u) */
    for (size_t off = 0; off < 0x8000; off += 4) {
        u32 word;
        memcpy(&word, gPortSram + off, 4); /* safe unaligned read */
        h ^= word;
        h *= 16777619u;
    }
    if (h == sLastFlushHash)
        return 0; /* skipped: byte-identical to the last successful flush */

    /* Perdant de l'échange : un flush est déjà en cours, il persiste cette
     * fenêtre. Le gagnant pose le drapeau puis fait les écritures FS. */
    if (__atomic_exchange_n(&sSramFlushBusy, 1, __ATOMIC_ACQ_REL))
        return 0;

    /* Atomic write (Config3DS_Save model): tmp + fopen "wb" + fwrite +
     * fclose + rename. Each failure prints a diagnostic (P5). */
    archiveMountSdmc(); /* mounts sdmc: (ignored if already mounted) */
    const char *tmpPath = "sdmc:/3ds/pinball.sav.tmp";
    const char *path = "sdmc:/3ds/pinball.sav";
    FILE *f = fopen(tmpPath, "wb");
    if (f == NULL) {
        printf("sav: flush failed: cannot open %s\n", tmpPath);
        sSramFlushBusy = 0;
        return 1;
    }
    size_t w = fwrite(gPortSram, 1, 0x8000, f);
    if (w != 0x8000) {
        printf("sav: flush failed: %u of 32768 bytes written\n", (unsigned)w);
        fclose(f);
        sSramFlushBusy = 0;
        return 1;
    }
    if (fclose(f) != 0) {
        printf("sav: flush failed: close %s\n", tmpPath);
        sSramFlushBusy = 0;
        return 1;
    }
    if (rename(tmpPath, path) != 0) {
        /* Le FS 3DS refuse un rename par-dessus une cible existante (le
         * .sav final de la session précédente) et le delete+retry de
         * libctru ne récupère pas ici. On efface la cible puis on réessaie :
         * la promotion n'a plus de cible, comme lors du premier flush qui
         * l'a créé (seul cas où le rename réussit tout seul). */
        remove(path);
        if (rename(tmpPath, path) != 0) {
            printf("sav: flush failed: rename %s -> %s\n", tmpPath, path);
            sSramFlushBusy = 0;
            return 1;
        }
    }

    sLastFlushHash = h;
    sSramFlushBusy = 0;
    printf("sav: flushed 32768 bytes (%s)\n", reason);
    return 0;
}

/* gPortFrameCounter (the game clock) is defined in platform_3ds.c,
 * which also handles the VBlankIntrWait() wait and the APT services. */

/* --- Initialization ------------------------------------------------------ */
static void initSystem(void) {
    /* gfxInitDefault() initializes both the GSP service (display) and
     * the console. Order matters: libraries must be initialized BEFORE
     * any resource allocation (see PRATIQUES.md, rule P2). */
    gfxInitDefault();

    /* APT service: libctru's crt0 (__appInit) already calls aptInit()
     * before main(), and __appExit calls aptExit() afterwards. Calling
     * aptInit() here again would leave the refcount non-zero at exit,
     * skipping the HOME-close handshake. aptMainLoop() returns false
     * when the application must terminate. */

    /* The touchscreen is NOT used (decision D9: the game is played with
     * two buttons, and the bottom screen's touch surface is reserved for
     * the 3DS's "default" behavior. So we do not initialize the
     * touch service, and we do not enable the accelerometer
     * nor the gyroscope either: the gyroscope is an option (Axis 6) that
     * the player enables explicitly. */
}

/* --- Main loop ----------------------------------------------------------- */
static void mainLoop(void) {
    /* ONE single call: AgbMain() starts the game's infinite loop.
     * Each iteration of ITS loop goes through Port_FrameHook()
     * (platform/common/port/game_loop.c) which presents the frame,
     * synchronizes the clock, reads inputs and simulates the
     * GBA interrupts — under the game's stack, so with no suspension
     * nor context restoration (the old setjmp/longjmp relay
     * overwrote the game's stack and crashed at PC=0 — see game_loop.c).
     *
     * This call only returns on an exit request (HOME menu),
     * by longjmp from Port_FrameHook. */
    Platform_RunGameFrame();
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    initSystem();

    /* romfs first: the selection screen and the loader read the packs.
     * romfsInit can fail (build without packs): the loader reports it
     * and keeps the built-in English. */
    romfsInit();

#if PORT_PLAYER
    /* The embedded GBA data objects are zero stubs in this build: refill them
     * from the player's own ROM before the game reads any asset. */
    if (Port_RomLoaderInit() != 0) {
        consoleInit(GFX_BOTTOM, NULL);
        printf("ROM loader refused:\n%s\n", Port_RomLoaderError());
        printf("Press A/B/START to exit, or HOME.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & (KEY_A | KEY_B | KEY_START | KEY_SELECT))
                break;
            gspWaitForVBlank();
        }
        /* Early failure: no Platform_Shutdown() — gPortSram is still zeros,
         * so a flush would destroy the save. libctru's crt0 always runs
         * aptExit() on return from main(); no explicit call is needed. */
        romfsExit();
        gfxExit();
        return 0;
    }
#endif

    /* Language choice (before intro/game, on every boot): initial cursor =
     * system language; EN = native US fallback (the US decompilation wins,
     * no pack read). */
    u8 sysLang = CFG_LANGUAGE_EN;
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemLanguage(&sysLang);
        cfguExit();
    }
#ifdef PORT_BASE_EU
    /* EU base (S3): no screen and no packs — the game has its own native
     * language screen (language_select.c, first boot save language=99)
     * and reads its 5-language data straight from the EU tree. */
#else
    /* Boot language screen removed (user directive 2026-11-19): the US
     * tree is EN-only, and mod builds must keep their embedded EN assets —
     * the romfs packs must never override them. LangSelect_Run stays in
     * the tree, unhooked. */
    (void)sysLang;
    Port_LangDataLoad(LANG_EN);
#endif

    /* User save (optional): sdmc:/3ds/pinball.sav —
     * full dex, high scores, etc. see loadUserSav() above. */
    loadUserSav();

    /* Persistent 3DS options (R2): sdmc:/3ds/pinball.cfg — before
     * Platform_Init (presentation settled from the 1st frame). In a
     * debug build, pinball_debug.cfg stays priority (read later). */
    Config3DS_Load();

    Platform_Init();
    mainLoop();

    Platform_Shutdown();
    romfsExit(); /* TMC parity: unmount the romfs even if absent */
    gfxExit();
    return 0;
}
