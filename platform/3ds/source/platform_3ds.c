/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 3DS implementation of the platform interface.
 *
 * See platform/common/port/platform.h for the contract.
 */

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "port/platform.h"
#include "port/frame_sync.h"
#include "port/gba_mem.h"
#include "port/interrupt_stub.h"
#include "port/frame_pacer.h"
#include "view/view_policy.h"
#include "virtuappu.h"
#include "cpu/mode1.h"

extern void Platform3DS_Presenter_Exit(void); /* presenter_3ds.c */
extern int PortSramFlush(const char *reason); /* main_3ds.c */
#include "audio_port.h"
#include "cpu/mode1.h"

/* --- Clock ------------------------------------------------------------ */
volatile uint32_t gPortFrameCounter = 0;

/* Flag "the game has already waited for VBlank during this frame".
 *
 * Used by the contract of ONE VBlank block per frame:
 *   - port_WaitForNextFrame() (the game's VBlankIntrWait) sets the flag;
 *   - Platform_PumpServices() waits only while the flag is low.
 * Without this guard, the two waits pile up → cadence / 2
 * (29,97 Hz, the 24-30 FPS symptom observed on Azahar). */
static int sGameWaitedThisFrame = 0;

/*
 * Frame wait.
 *
 * VBlankIntrWait() (the game's synchronization point) must block
 * about 16,7 ms: that is the simulation clock, and the billiard
 * physics depend on it.
 *
 * We use gspWaitForVBlank(), which waits for the real GPU VBlank of
 * the 3DS (59,94 Hz). It is the closest equivalent of the GBA
 * VBlank: same role, same cadence, no dependence on the system timer
 * frequency (which differs between old 3DS and new 3DS).
 *
 * This is NOT a rendezvous with the presentation: the presentation
 * happens in Port_FrameHook(), that is after the game has written
 * its display registers. See platform/common/port/frame_sync.h.
 */

/* --- Game loop -------------------------------------------------------- */
/* The game's suspension point (patch on AgbMain) is Port_FrameHook.
 * It hands back control via longjmp to Platform_RunGameFrame. */
extern void AgbMain(void);

/* --- Inputs ----------------------------------------------------------- */
/* The game reads REG_KEYINPUT, ACTIVE-LOW convention (0x03FF = nothing
 * pressed).
 *
 * We can either write into gIoMem at the KEYINPUT offset, or feed the
 * register directly. Since the overlay redirects REG_KEYINPUT to
 * gIoMem, we write the mirrored value.
 *
 * The game's 5 logical inputs (include/constants/pinball_inputs.h):
 *   0 = left flipper, 1 = right flipper,
 *   2 = left tilt, 3 = right tilt, 4 = top tilt.
 * We derive them from the physical keys as on the GBA:
 *   A -> left flipper, B -> right flipper,
 *   SELECT + direction -> tilt, as in the original game. */

#define KEYINPUT_REG_OFFSET 0x130

/* Re-read of the KEYINPUT register: it must be re-read every frame
 * because the PPU and the game both access it. */
static uint16_t buildKeyInput(void) {
    uint32_t keys = hidKeysHeld();

    /* Circle pad: same directions as the D-Pad (digital threshold — the
     * GBA only has 4 directions; the D-Pad stays active). */
    circlePosition pos;
    hidCircleRead(&pos);
    if (pos.dx > 20) {
        keys |= KEY_DRIGHT;
    }
    if (pos.dx < -20) {
        keys |= KEY_DLEFT;
    }
    if (pos.dy > 20) {
        keys |= KEY_DUP;
    }
    if (pos.dy < -20) {
        keys |= KEY_DDOWN;
    }

    /* C-stick (New3DS): same D-pad conversion as the circle pad. The
     * KEY_CSTICK_* bits are already in hidKeysHeld() — hidCstickRead()
     * does not exist in this libctru (R2 4.5: "direct bitmask"). */
    if (keys & KEY_CSTICK_RIGHT) {
        keys |= KEY_DRIGHT;
    }
    if (keys & KEY_CSTICK_LEFT) {
        keys |= KEY_DLEFT;
    }
    if (keys & KEY_CSTICK_UP) {
        keys |= KEY_DUP;
    }
    if (keys & KEY_CSTICK_DOWN) {
        keys |= KEY_DDOWN;
    }

    /* ZL -> B (right flipper), ZR -> A (left flipper): the flips
     * reachable with the index fingers, R2 4.5. The GBA has no
     * triggers. */
    if (keys & KEY_ZL) {
        keys |= KEY_B;
    }
    if (keys & KEY_ZR) {
        keys |= KEY_A;
    }

    /* Touch: the DS version is played with the stylus on the bottom
     * screen — one press = A (R2 4.5). */
    if (keys & KEY_TOUCH) {
        keys |= KEY_A;
    }

    uint16_t reg = 0x03FF; /* active-low: everything released */

    if (keys & KEY_A) {
        reg &= (uint16_t)~0x0001; /* bit 0 = A */
    }
    if (keys & KEY_B) {
        reg &= (uint16_t)~0x0002; /* bit 1 = B */
    }
    if (keys & KEY_SELECT) {
        reg &= (uint16_t)~0x0004; /* bit 2 = Select */
    }
    if (keys & KEY_START) {
        reg &= (uint16_t)~0x0008; /* bit 3 = Start */
    }
    if (keys & KEY_DRIGHT) {
        reg &= (uint16_t)~0x0010; /* bit 4 = Right */
    }
    if (keys & KEY_DLEFT) {
        reg &= (uint16_t)~0x0020; /* bit 5 = Left */
    }
    if (keys & KEY_DUP) {
        reg &= (uint16_t)~0x0040; /* bit 6 = Up */
    }
    if (keys & KEY_DDOWN) {
        reg &= (uint16_t)~0x0080; /* bit 7 = Down */
    }
    if (keys & KEY_R) {
        reg &= (uint16_t)~0x0100; /* bit 8 = R */
    }
    if (keys & KEY_L) {
        reg &= (uint16_t)~0x0200; /* bit 9 = L */
    }

    return reg;
}

/* --- Lifecycle -------------------------------------------------------- */
/* Frame-skipping pacer (Phase P3): anchors the simulation to the GBA
 * cadence (59,7275 Hz) even when rendering overshoots — see
 * port/frame_pacer.c. */
static FramePacer sPacer;

/* --- P2: PPU rasterizer workers (-DTMC_3DS in mode1.c) ----------
 * mode1.c splits the rendering into 8-line chunks and creates up to
 * 2 workers (core 1 if APT quota, core 2 if New3DS). These two
 * flags are declared locally in mode1.c (~l.3052). */
static bool sCore1Available = false;
static bool sIsNew3DS = false;

bool Platform3DS_IsNew3DS(void) { return sIsNew3DS; }
bool Platform3DS_CanUseCore1(void) { return sCore1Available; }

/* --- APT lifecycle hook ------------------------------------------------- */
/* libctru's crt0 owns aptInit()/aptExit(); aptHook() is how we observe
 * HOME/sleep. This callback runs on the APT thread (libctru's event
 * handler), concurrently with the game thread: no HID, no GPU, no
 * longjmp here — those stay on the game thread. The ONE exception is the
 * SRAM flush on suspend/sleep: the process is about to freeze, so the
 * game thread will not run again — the flush must happen here (it is the
 * only code that runs during the suspend transition). PortSramFlush() is
 * re-entrancy-guarded (main_3ds.c) so it cannot interleave with a flush
 * the game thread is already running. */
static aptHookCookie sAptHook;
static volatile bool sAptSuspended;
static volatile bool sAptRestored;
static volatile bool sAptAsleep;
static volatile bool sAptAwake;
static volatile bool sAptExiting;

static void OnAptEvent(APT_HookType type, void *parameter) {
    (void)parameter;
    switch (type) {
        case APTHOOK_ONSUSPEND:
            /* HOME pressé : le processus va geler. Persiste la save
             * maintenant — le thread de jeu ne repassera pas, et le flush
             * périodique (30 s) laisserait une fenêtre de perte. */
            sAptSuspended = true;
            PortSramFlush("suspend");
            break;
        case APTHOOK_ONRESTORE: sAptRestored  = true; break;
        case APTHOOK_ONSLEEP:
            /* Couvercle fermé : même gel, même flush (RunnableOnSleep:false
             * gèle l'app — le hook est la seule fenêtre). */
            sAptAsleep    = true;
            PortSramFlush("suspend");
            break;
        case APTHOOK_ONWAKEUP:  sAptAwake     = true; break;
        case APTHOOK_ONEXIT:    sAptExiting   = true; break;
        default: break;
    }
}

void Platform_Init(void) {
    Port_FramePacer_Init(&sPacer, 268000000ull); /* svcGetSystemTick = 268 MHz */
    aptHook(&sAptHook, OnAptEvent, NULL);
    /* Menu HOME et veille autorisés (pattern zelda-tmc-3ds) : l'app est
     * suspendable. OnAptEvent flush la save au suspend/sleep ; le pacer se
     * resynchronise au restore/wakeup (port_WaitForNextFrame). */
    aptSetHomeAllowed(true);
    aptSetSleepAllowed(true);

    /* P2: detect the New3DS + request a core 1 quota for the
     * PPU workers. Candidates {80,70,50,30} taken from the TMC: first
     * quota accepted by APT. Total failure = mode1.c stays
     * single-threaded (valid). */
    APT_CheckNew3DS(&sIsNew3DS);
    /* L2a (optim FPS, 2026-12-07) : le New 3DS execute l'ARM11 a ~2-3x (268 ->
     * 520/804 MHz) quand le speedup est active. svcGetSystemTick reste a 268 MHz
     * (horloge systeme fixe, independante du clock CPU), donc le FramePacer ci-
     * dessus (268 MHz) n'a PAS a bouger — meme motif que zelda-tmc-3ds
     * platform_3ds.c:147-152 (pace avec SYSCLOCK_ARM11 puis active le speedup).
     * No-op sur Old 3DS. */
    if (sIsNew3DS)
        osSetSpeedupEnable(true);
    {
        static const u32 kCore1Candidates[] = { 80, 70, 50, 30 };
        size_t i;
        for (i = 0; i < sizeof(kCore1Candidates) / sizeof(kCore1Candidates[0]); i++) {
            u32 actual = 0;
            if (R_FAILED(APT_SetAppCpuTimeLimit(kCore1Candidates[i])))
                continue;
            if (R_SUCCEEDED(APT_GetAppCpuTimeLimit(&actual)) && actual > 0) {
                sCore1Available = true;
                break;
            }
        }
    }
    /* The emulated GBA memory is static: nothing to allocate. */
    memset(gIoMem, 0, sizeof(gIoMem));
    /* KEYINPUT (offset 0x130, active-low): 0 = "all keys pressed".
     * Without this initialization, frame 1 of the game sees a universal
     * phantom keypress (SELECT+UP+R combo armed at boot, "press a
     * key" screens skipped). GBA idle value: 0x03FF. */
    ((uint16_t *)gIoMem)[0x130 >> 1] = 0x03FF;
    memset(gEwram, 0, sizeof(gEwram));
    memset(gIwram, 0, sizeof(gIwram));
    memset(gVram, 0, sizeof(gVram));
    memset(gOamMem, 0, sizeof(gOamMem));
    memset(gBgPltt, 0, sizeof(gBgPltt));
    memset(gObjPltt, 0, sizeof(gObjPltt));

    Port_IntrMain_Reset();

    /* --- PPU vendored (VirtuaPPU / mode 1) --------------------------------
     *
     * 1. virtuappu_reset(): default state (fallback buffers +
     *    PPUMemory registers).
     * 2. virtuappu_mode1_bind_gba_memory(): the PPU reads the port's
     *    EMULATED GBA MEMORY (not its own buffers): that is the
     *    difference between an emulator and a port. Bind it once here
     *    (TMC model: Port_PPU_Init), before any frame.
     *
     * Any call to the virtuappu_* symbols is also NECESSARY for the
     * link: the build uses --gc-sections, which discards everything
     * not reachable from a root — without it, ppu_virtuappu.o and
     * ppu_mode1.o would be eliminated entirely (verified: that was the
     * case before this step A1 of the plan).
     * The rendering (virtuappu_mode1_render_frame) will be plugged in
     * Platform_PresentFrame() at step A3. */
    {
        VirtuaPPUMode1GbaMemory memory = {
            (uint8_t*)gIoMem,
            gVram,
            gBgPltt,
            gObjPltt,
            gOamMem,
        };
        virtuappu_reset();
        virtuappu_mode1_bind_gba_memory(&memory);
    }

    /* P2: NDSP audio output (the m4a chain already runs inside the
     * game — m4aSoundInit at InitGame, per-frame mixing via
     * Port_FrameHook).
     * Null if PORT_AUDIO_ENABLED = 0. */
    PORT_AUDIO_INIT(0 /* no fast-forward on this port */);

    Platform_UpdateInput();
}

void Platform_Shutdown(void) {
    /* Flush first (hard rule). HOME-exit route via aptMainLoop() qui
     * revient 0 → Platform_PumpServices() 0 → Port_FrameHook() longjmp →
     * main() → Platform_Shutdown(). Le sleep ne route PAS par ici : avec
     * RunnableOnSleep:false le processus gèle au suspend — OnAptEvent y
     * flush la save (hook APT), pas ici. Teardown GPU/presenter en dernier
     * (presenter_3ds.c : le teardown GPU doit être en dernier). */
    PortSramFlush("shutdown");
    aptUnhook(&sAptHook);
    /* 1. join the PPU workers (VirtuaPPU fallback; harmless otherwise);
     * 2. tear down the GPU while waiting for in-flight commands (emerald:
     *    "Target deletion waits for queued GPU work before buffers
     *    are freed") — BEFORE the gfxExit() of main_3ds.c. */
    virtuappu_mode1_shutdown_workers();
    if (PortAudioOutput_Ready())
        PortAudioOutput_Exit();
    Platform3DS_Presenter_Exit();
}

int Platform_PumpServices(void) {
    /* Platform services, called at the end of each frame by
     * Port_FrameHook (game_loop.c):
     *   1. gspWaitForVBlank(): synchronization with the 3DS screen —
     *      BUT only if the game has NOT already waited during this
     *      frame via VBlankIntrWait() -> port_WaitForNextFrame()
     *      (flag sGameWaitedThisFrame). Guarantee: AT LEAST ONE
     *      VBlank block per frame, NEVER TWO.
     *      - game that waits (normal case: DefaultMainCallback) -> this
     *        jump is Ignore, cadence 59,94 Hz;
     *      - game that does not wait (state without
     *        DISPSTAT_VBLANK_INTR) -> we wait here: no free-running
     *        loop at 100% CPU.
     *   A double block (both of them) halves the cadence:
     *   that was the 24-30 FPS bug observed on Azahar.
     *   2. hidScanInput() + Platform_UpdateInput(): key state
     *      for the next frame (the game will read it via REG_KEYINPUT);
     *   3. aptMainLoop(): APT events (HOME menu, sleep).
     *      Returns 0 when the application must terminate. */
    if (!sGameWaitedThisFrame) {
        gspWaitForVBlank();
    }
    sGameWaitedThisFrame = 0;
    hidScanInput();
    Platform_UpdateInput();
    /* aptMainLoop() revient 0 quand APT demande la termination ; sAptExiting
     * est le flag ONEXIT du hook — même décision, lu ici pour que le flag ne
     * soit pas mort. Les deux mènent au même longjmp de sortie (game_loop.c). */
    return (aptMainLoop() && !sAptExiting) ? 1 : 0;
}

void Platform_UpdateInput(void) {
    uint16_t reg = buildKeyInput();
    /* KEYINPUT is read-only on the GBA side, but we write the value
     * into gIoMem so the game reads it. */
    ((uint16_t*)gIoMem)[KEYINPUT_REG_OFFSET >> 1] = reg;
}

void Platform_IncrementFrameCounter(void) {
    gPortFrameCounter++;
}

/* Wait for the next frame: called by VBlankIntrWait() (bios).
 *
 * See also Platform_PumpServices() above: both can block on the
 * VBlank, but NEVER both in the same frame (flag
 * sGameWaitedThisFrame). A double block halves the cadence
 * (59,94 → 29,97 Hz: the symptom observed at 24-30 FPS). */
uint32_t port_WaitForNextFrame(void) {
    /* Resync du pacer après restore HOME / réveil système (hook APT) :
     * pendant le suspend le processus a gelé, donc svcGetSystemTick() a sauté
     * de toute la durée du suspend. Sans cette remise le pacer voit un elapsed
     * énorme et saute jusqu'à 3 frames (hoquet visible) en rattrapage. Flags
     * posés sur le thread APT, consommés ici (thread de jeu). */
    if (sAptRestored || sAptAwake) {
        sAptRestored = false;
        sAptAwake    = false;
        sPacer.lastBoundaryTick      = svcGetSystemTick();
        sPacer.presentationDebtTicks = 0;
        sPacer.consecutiveSkips      = 0;
    }

    /* Pacer tick boundary (P3): decides presentation/skip for
     * THIS tick. Skip → no VBlank block here (the compensatory sleep
     * keeps the simulation on GBA time); the verdict is re-read by
     * Platform_ShouldPresentFrame() in Port_FrameHook. */
    uint64_t pacerSleepTicks = 0;
    if (!Port_FramePacer_BeginTick(&sPacer, svcGetSystemTick(),
                                   &pacerSleepTicks)) {
        /* Cadence already handled: PumpServices must NOT wait for a
         * second VBlank (rule "one block per frame"). */
        sGameWaitedThisFrame = 1;
        if (pacerSleepTicks != 0)
            svcSleepThread((s64)pacerSleepTicks * 1000000000ull / 268000000ull);
        return gPortFrameCounter;
    }

    /* Waits for the real GPU VBlank of the 3DS (59,94 Hz).
     *
     * It is the closest equivalent of the GBA VBlank: same role
     * (the simulation clock), same cadence, and no dependence on
     * the system timer frequency, which differs between old 3DS and
     * new 3DS.
     *
     * gspWaitForVBlank() waits on the GPU event in a blocking way;
     * the APT service therefore stays reachable during the wait.
     *
     * CAREFUL — this wait must stay REAL: the game contains real
     * nested wait loops, for example gbplayer.c:
     *     for (i = 0; i <= 16; i++) { ...; VBlankIntrWait(); }
     * A "non-blocking" wait would collapse those animations into a
     * single frame and could make loops that watch frame progress
     * spin forever. It is Platform_PumpServices() that backs off when
     * the game has already waited. */
    gspWaitForVBlank();
    sGameWaitedThisFrame = 1;
    return gPortFrameCounter;
}

void port_DelayFrame(void) {
    svcSleepThread(16);
}

int Platform_ShouldPresentFrame(void) {
    return sPacer.presentNextFrame;
}

/* --- Gyroscope -------------------------------------------------------- */
static int sGyroEnabled = 0;

void Platform_SetGyroEnabled(int enabled) {
    sGyroEnabled = enabled;
    if (enabled) {
        /* TODO (Axis 6): calibration + conversion to
         * PINBALL_INPUT_TILT_LEFT / RIGHT / UP.
         * See docs/3dbrew/HID_Shared_Memory.md: accelerometer at
         * offset 0x108, gyroscope at 0x158. */
    }
}

int Platform_IsGyroEnabled(void) {
    return sGyroEnabled;
}
