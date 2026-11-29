/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Boundary between the game loop and the platform.
 *
 * PROBLEM
 * -------
 * The decompiled game has an infinite loop (src/main.c, AgbMain):
 *
 *     while (1) {
 *         ReadKeys();
 *         gMainFuncs[gMain.mainState]();
 *         MainLoopIter();
 *         Port_FrameHook();     // <- added by the port (patch)
 *     }
 *
 * We do not want to rewrite this loop: it is reference code,
 * and any divergence would show in the behavior. But at the end
 * of each frame we must:
 *   - present the image (the game has just written its registers);
 *   - advance the game clock and read the inputs;
 *   - simulate the GBA interrupts (VBlank / VCount) of the next frame
 *     (the 3DS hardware does not trigger them).
 *
 * SOLUTION: all platform work INSIDE the hook
 * -------------------------------------------
 * Port_FrameHook() runs this work INLINE, then returns
 * NORMALLY into the game loop. No stack suspension: the game
 * context is always alive, nothing to save or restore.
 * cf. frame_sync.h — "Presentation happens in
 * Port_FrameHook()".
 *
 *   GAME — AgbMain loop
 *       ...
 *       Port_FrameHook()
 *         -> Platform_PresentFrame()            (frame image)
 *         -> Platform_IncrementFrameCounter()   (game clock)
 *         -> Platform_PumpServices()            (3DS VBlank + inputs
 *                                                + APT; 0 = exit)
 *         -> Port_IntrMain_BeginFrame()
 *         -> Port_IntrMain_CallVBlank()
 *         -> Port_IntrMain_CallVCount()
 *       (normal return; the next frame's ReadKeys() sees the
 *        keys updated)
 *       ...
 *
 * EXIT FROM THE INFINITE LOOP (HOME MENU)
 * ---------------------------------------
 * The only remaining use of setjmp/longjmp. Platform_RunGameFrame() sets
 * sPlatformContext then enters AgbMain(). If PumpServices()
 * reports an exit request, Port_FrameHook() does
 * longjmp(sPlatformContext): Platform_RunGameFrame() returns to
 * main(), which does the cleanup. At that moment the platform stack is
 * intact — no platform code has run between
 * the setjmp and the longjmp.
 *
 * WHY THE SETJMP/LONGJMP ROUND-TRIP RELAY WAS ABANDONED
 * ------------------------------------------------------
 * The previous version suspended the game on every frame
 * (longjmp to Platform_RunGameFrame), let main() present,
 * then restarted the game (longjmp to Port_FrameHook). THIS MECHANISM
 * CRASHES: "Undefined Instruction" crash PC=0 on the second frame
 * (Azahar dump of 2026-10-27, LR=0x00158730 R0=2 R4=0 SP=0x08007FE0,
 * return address [0x08007FDC]=0). Explanation:
 *
 *   - the game stack lives BELOW main()'s stack;
 *   - the suspended context (the return into the AgbMain loop, at
 *     SP=0x08007FD8) falls INSIDE the area that main()'s calls
 *     (Platform_PresentFrame, gspWaitForVBlank, hidScanInput...)
 *     overwrite between two frames;
 *   - on restart, the game does pop {r4, pc} onto a return address
 *     set to zero -> jump to address 0.
 *
 * In other words: as long as the game is suspended in ITS stack, the
 * platform cannot run "above" it without destroying it.
 * Running the platform work INSIDE the hook, under the game
 * stack, only touches free space (game frames have already
 * unwound at that level): it is safe by construction.
 */

#include <setjmp.h>
#include <stdint.h>

#include "port/platform.h"
#include "port/game_loop.h"
#include "port/interrupt_stub.h"
#include "audio_port.h"

/* Platform-side resume point: used ONLY to exit the
 * infinite AgbMain loop (HOME menu). Set once, in
 * Platform_RunGameFrame(). */
static jmp_buf sPlatformContext;

/* Has the game already started? */
static int sGameStarted = 0;

/* Entry point of the decompiled game (src/main.c). */
extern void AgbMain(void);

/* R3a title menu EXIT (title_layout_3ds.c); declared in the 3DS header
 * (not on this file's include path) the same way the other externs are. */
extern int Port_TitleExitRequested(void);

/* R7-P1: persist the persistent SRAM window periodically (main_3ds.c). */
extern int PortSramFlush(const char *reason);

/* ---------------------------------------------------------------------
 * Port_FrameHook — called by the game loop, at the end of each
 * frame, after the game has written its display registers.
 *
 * Does the platform work for the frame, then returns
 * normally: the game continues its loop without interruption.
 * --------------------------------------------------------------------- */
volatile unsigned int gPortTickCounter; /* sim ticks (presented OR skipped) — GDB probe */

void Port_FrameHook(void) {
    ++gPortTickCounter;

#ifdef PORT_DEBUG
    /* Lane D: Training menu drawn AFTER the game has written its
     * tilemap and BEFORE the presentation (trainer.c — inert without
     * -DPORT_DEBUG). */
    {
        extern void Port_DebugMenuDraw(void);
        Port_DebugMenuDraw();
    }
#endif
    /* 1. Presentation (pacer P3): skipped tick -> no rendering, no swap, no
     *    counter — the simulation keeps running at its GBA rate. The game has
     *    finished writing DISPCNT, BGnHOFS/VOFS, OAM for the frame. */
    if (Platform_ShouldPresentFrame()) {
        Platform_PresentFrame();

        /* 2. Game clock: releases VBlankIntrWait() waits. */
        Platform_IncrementFrameCounter();
    }

    /* 3. Platform services: wait for the 3DS VBlank if the game has not
     *    already done so this frame (only one block per frame),
     *    read the next frame's keys, APT events.
     *    Returns 0 if the application must terminate (HOME menu). */
    if (!Platform_PumpServices()) {
        longjmp(sPlatformContext, 1);
    }

    /* 3b. Title EXIT (R7-P1): consume Port_TitleExitRequested() (R3a
     *    title menu EXIT). Non-zero => longjmp to the resume point so the
     *    R3a title menu EXIT becomes a clean exit that reaches
     *    Platform_Shutdown() (which flushes the SRAM window). */
    if (Port_TitleExitRequested() != 0) {
        longjmp(sPlatformContext, 1);
    }

    /* 4. Audio (P2): mixing of the GBA frame (registers freshly
     *    written by the game, reading the m4a PCM buffer) — BEFORE
     *    CallVBlank, because m4aSoundVSync (called in the game's VBlank)
     *    can restart the sound DMA, exactly as on GBA
     *    (cf. audio.c PortAudioFrame). Once per tick, even a tick
     *    skipped by the pacer: the sound cadence is independent of rendering. */
    /* 4. Audio (P2): once per tick, BEFORE CallVBlank (m4aSoundVSync
     *    can restart the PCM DMA — cf. audio.c). No-op if
     *    PORT_AUDIO_ENABLED = 0 (measurement: +17 ms/frame). */
    PORT_AUDIO_TICK();

    /* 5. Simulation of the GBA interrupts of the frame that is starting
     *    (on GBA it is the hardware that triggers them):
     *      - BeginFrame: port in VBlank (DISPSTAT, VCOUNT=160);
     *      - CallVBlank : the game's VBlankIntr() (m4aSoundVSync);
     *      - CallVCount : the game's VCountIntr() (shop panel). */
    Port_IntrMain_BeginFrame();
    Port_IntrMain_CallVBlank();
    Port_IntrMain_CallVCount();

    /* 6. Periodic SRAM flush (R7-P1): persist the SRAM window every
     *    30 s of frames (30 s at the port's ~60 fps = 1800 ticks of
     *    gPortTickCounter; the skip-if-unchanged rule inside
     *    PortSramFlush() decides).
     *    gPortTickCounter is 1 per frame (incremented once, at the top of
     *    Port_FrameHook — every game-loop iteration, presented or skipped).
     *    Fire only at 1800, 3600, ... — NOT at tick 0: the first flush
     *    would rewrite the save BEFORE the game's SaveFile_LoadGameData()
     *    has loaded its own .sav, destroying a recoverable save with
     *    32 KB of zeros.
     *    (This block has no #ifdef PORT_DEBUG guard and is reached on the
     *    normal frame path.) */
    if (gPortTickCounter >= 1800 && gPortTickCounter % 1800 == 0)
        PortSramFlush("periodic");

#ifdef PORT_DEBUG
    /* Lane D: arming of the native debug menu (SELECT+up+R combo), start of
     * training mode, auto-launch of the board (platform/common/port/
     * trainer.c — inert without -DPORT_DEBUG). LAST, therefore after
     * Platform_PumpServices: the KEYINPUT set here (A bit pressed)
     * stays in place until the next frame's ReadKeys(). */
    {
        extern void Port_DebugPoll(void);
        Port_DebugPoll();
    }
#endif
}

/* ---------------------------------------------------------------------
 * Platform_RunGameFrame — runs the game.
 *
 * A SINGLE call is enough: AgbMain() is an infinite loop bounded by
 * Port_FrameHook(), which runs the platform work on every
 * iteration. This call returns only on an exit request
 * (longjmp from Port_FrameHook), hence the setjmp here.
 * --------------------------------------------------------------------- */
void Platform_RunGameFrame(void) {
    sGameStarted = 1;

    if (setjmp(sPlatformContext) == 0) {
        /* Normal point: we enter the game loop. It never
         * returns by itself — exit by longjmp only. */
        AgbMain();
    }
    /* Resumed after an exit request (HOME menu): back to main()
     * for Platform_Shutdown() and gfxExit(). */
}

/* ---------------------------------------------------------------------
 * Has the game already started?
 * --------------------------------------------------------------------- */
int Port_GameLoop_HasStarted(void) {
    return sGameStarted;
}
