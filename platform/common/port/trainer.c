/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * LANE D — debug build (DEBUG=1): direct warp to a board + training
 * modes, described in the EU ref README (« Training: straight to
 * any bonus stage, or to a table in Catch, Hatch, Evolution, Travel or… »).
 * Port of the Training from upstream/pokepinballrsEU/pc/hooks.c (SetTrainingHeader
 * L212, StartTrainingMode L229, start condition PcHook_LoopTop L485)
 * and of its menu pc/ui.c BuildTraining/BuildTrainingModes.
 *
 * The whole body is inert without -DPORT_DEBUG: a standard build compiles
 * an empty file and does not change by a single byte.
 *
 * Two entry points:
 *  - at boot: sdmc:/3ds/pinball_debug.cfg, lines `key=value`:
 *        field=ruby|sapphire|dusclops|kecleon|kyogre|groudon|rayquaza|spheal
 *        mode=none|catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole
 *        lang=en|fr|de|it|es   (EU base)      seed=12345  (optional)
 *    `field` also accepts 0-7. Missing/unreadable file / invalid `field` =
 *    return 0 -> normal boot, strictly identical to the standard build.
 *  - in game (on a board): SELECT+down+R combo -> Training menu on
 *    screen (list of the 8 boards -> list of the 8 mode entries, as in
 *    BuildTraining/BuildTrainingModes). A = OK, B = back/close.
 *    SELECT+up+R arms the NATIVE debug menu (MODE_CHANGE_DEBUG).
 *
 * Permanence: nothing is saved while in training — gPortSramGuard (gba_ram.c)
 * is set as soon as the warp happens and the R7 flush will have to respect it (arch/11 R7).
 *
 * Assumed shortcuts: the menu does not stop the simulation (the ball keeps
 * playing during navigation — the port has no host pause) ; the menu is
 * only drawn on STATE_GAME_MAIN (the BG0 tilemap of the other screens is
 * not the boards' one).
 */

#ifdef PORT_DEBUG

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "global.h"
#include "main.h"
#include "constants/fields.h"
#include "constants/board/main_board.h"
#include "constants/species.h"
#include "port/gba_mem.h" /* port_Reg16: real KEYINPUT (post-PumpServices) */

/* Save write guard (gba_ram.c): != 0 -> the R7 flush does NOT write
 * sdmc:/3ds/pinball.sav ("nothing is saved in training mode"). */
extern int gPortSramGuard;

/* Modes of the PC ref training menu (hooks.c L226) ; 0 = board only.
 * The page 2 menu index is directly the mode. */
enum {
    TRAIN_NONE,
    TRAIN_CATCH,
    TRAIN_HATCH,
    TRAIN_EVOLUTION,
    TRAIN_TRAVEL,
    TRAIN_JIRACHI,
    TRAIN_BONUS_HOLE,
    TRAIN_BOSS_HOLE
};

static const char *const sFieldNames[] = {
    "ruby", "sapphire", "dusclops", "kecleon",
    "kyogre", "groudon", "rayquaza", "spheal"
};

static const char *const sModeNames[] = {
    "none", "catch", "hatch", "evo", "travel", "jirachi",
    "bonus_hole", "boss_hole"
};

/* Displayed labels (font = ASCII tiles "character - 32", uppercase
 * like the native gDebugTextStrings strings). */
static const char *const sBoardMenu[8] = {
    "RUBY", "SAPPHIRE", "DUSCLOPS", "KECLEON",
    "KYOGRE", "GROUDON", "RAYQUAZA", "SPHEAL"
};

static const char *const sModeMenu[8] = {
    "NORMAL TABLE", "CATCH", "HATCH", "EVOLUTION",
    "TRAVEL", "JIRACHI", "BONUS HOLE", "BOSS HOLE"
};

static int sTrainingArmed;    /* debug warp done (SRAM guard set) */
static int sTrainingMode;     /* TRAIN_* */
static int sTrainingStarted;  /* mode transition already requested */
static int sAutoLaunchSeen;   /* WAIT_FOR_LAUNCH window already served */
static int sAutoLaunchPress;  /* frames remaining with A pressed */

/* --- In-game Training Menu ------------------------------------------- */
#define MENU_ROW0 2
#define MENU_ROWN 13
#define MENU_ITEM_ROW 4

static int sMenuOpen;
static int sMenuPage;   /* 0 = boards, 1 = modes (fields 0-1) */
static int sMenuCursor;
static int sMenuField;  /* field chosen for the modes page */
static u16 sMenuSnapshot[(MENU_ROWN - MENU_ROW0 + 1) * 32];
static int sMenuSnapValid;
static u16 sMenuPrevKeys;     /* edge on the real keys */
static int sDbgComboDown;     /* debug combo edge (SELECT+up+R) */
static int sTrnComboDown;     /* menu combo edge  (SELECT+down+R) */

/* Readable trace: console (printf — not routed by Azahar, known repo
 * limitation) + sdmc:/3ds/pinball_debug.log, readable from the host as a console. */
static void Trace(const char *fmt, ...)
{
    char line[192];
    va_list ap;
    int n;
    FILE *f;

    va_start(ap, fmt);
    n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    printf("%s", line);
    f = fopen("sdmc:/3ds/pinball_debug.log", "a");
    if (f != NULL)
    {
        fputs(line, f);
        fclose(f);
    }
}

/* ---------------------------------------------------------------------
 * Reading the .cfg
 * --------------------------------------------------------------------- */

/* Looks for `key=value` at the start of a line ; returns 1 if found. */
static int CfgLookup(const char *buf, const char *key, char *out, size_t outSize)
{
    size_t klen = strlen(key);

    while (*buf)
    {
        const char *eol = strchr(buf, '\n');
        size_t len = eol ? (size_t)(eol - buf) : strlen(buf);

        if (len > klen && strncmp(buf, key, klen) == 0 && buf[klen] == '=')
        {
            len -= klen + 1;
            if (len >= outSize)
                len = outSize - 1;
            memcpy(out, buf + klen + 1, len);
            while (len && (out[len - 1] == '\r' || out[len - 1] == ' '
                           || out[len - 1] == '\t'))
                len--;
            out[len] = '\0';
            return 1;
        }
        if (!eol)
            break;
        buf = eol + 1;
    }
    return 0;
}

/* Board name (sFieldNames table) or index 0-7 ; -1 if unknown. */
static int ParseField(const char *value)
{
    int i;

    for (i = 0; i < (int)(sizeof(sFieldNames) / sizeof(sFieldNames[0])); i++)
        if (strcmp(value, sFieldNames[i]) == 0)
            return i;
    if (value[0] >= '0' && value[0] <= '7' && value[1] == '\0')
        return value[0] - '0';
    return -1;
}

/* TRAIN_* (0 = none) ; -1 if unknown. */
static int ParseMode(const char *value)
{
    int i;

    for (i = 0; i < (int)(sizeof(sModeNames) / sizeof(sModeNames[0])); i++)
        if (strcmp(value, sModeNames[i]) == 0)
            return i;
    return -1;
}

#ifdef PORT_BASE_EU
/* lang en|fr|de|it|es -> LANGUAGE_* (constants/global.h) ; -1 if unknown. */
static int ParseLang(const char *value)
{
    if (strcmp(value, "en") == 0) return LANGUAGE_ENGLISH;
    if (strcmp(value, "fr") == 0) return LANGUAGE_FRENCH;
    if (strcmp(value, "de") == 0) return LANGUAGE_GERMAN;
    if (strcmp(value, "it") == 0) return LANGUAGE_ITALIAN;
    if (strcmp(value, "es") == 0) return LANGUAGE_SPANISH;
    return -1;
}
#endif

/* ---------------------------------------------------------------------
 * StartTrainingMode — exact port of hooks.c L229: the board is ready
 * (STATE_GAME_MAIN, subState 1, MAIN_BOARD_STATE_DEFAULT), we ask it for
 * the mode state. Evolution injects a party (Ralts, family present
 * on both boards).
 * --------------------------------------------------------------------- */
static void StartTrainingMode(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    switch (sTrainingMode)
    {
    case TRAIN_CATCH:
        RequestBoardStateTransition(MAIN_BOARD_STATE_CATCH_EM_MODE);
        break;
    case TRAIN_HATCH:
        RequestBoardStateTransition(MAIN_BOARD_STATE_EGG_HATCH_MODE);
        break;
    case TRAIN_EVOLUTION:
        g->evolvablePartySpecies[0] = SPECIES_RALTS;
        g->evolvablePartySize = 1;
        g->evolvingPartyIndex = 0;
        g->currentSpecies = SPECIES_RALTS;
        g->evoTargetSpecies = gSpeciesInfo[SPECIES_RALTS].evolutionTarget;
        RequestBoardStateTransition(MAIN_BOARD_STATE_EVO_MODE);
        break;
    case TRAIN_TRAVEL:
        RequestBoardStateTransition(MAIN_BOARD_STATE_TRAVEL_MODE);
        break;
    case TRAIN_JIRACHI:
        RequestBoardStateTransition(MAIN_BOARD_STATE_JIRACHI_CATCH_MODE);
        break;
    case TRAIN_BONUS_HOLE:
        RequestBoardStateTransition(MAIN_BOARD_STATE_BONUS_HOLE_ACTIVE);
        break;
    case TRAIN_BOSS_HOLE:
        RequestBoardStateTransition(MAIN_BOARD_STATE_BOSS_HOLE_ACTIVE);
        break;
    }

    Trace("[debug] mode %s -> next board state %d\n", sModeNames[sTrainingMode],
          gCurrentPinballGame->nextBoardState);
}

/* ---------------------------------------------------------------------
 * ApplyWarp — sets the training state and restarts in STATE_GAME_MAIN.
 * Same setup as ApplyRunHeader (hooks.c L156): new game on the chosen
 * field, no save resume. Used by the boot (.cfg) and by
 * the Training menu.
 * --------------------------------------------------------------------- */
static void ApplyWarp(int field, int mode, int seed)
{
    gMain.selectedField = field;
    gMain.tempField = field;
    gMain.isBonusField = field >= FIELD_BONUS_START;
    gMain.continueFromSave = FALSE;
    if (seed != 0)
        gMain.rngValue = seed;

    gPortSramGuard = 1;
    sTrainingArmed = 1;
    sTrainingMode = mode;
    sTrainingStarted = 0;
    sAutoLaunchSeen = 0;
    sAutoLaunchPress = 0;

    Trace("[debug] warp field=%s(%d) bonus=%d mode=%s seed=%d — SRAM guard set\n",
          sFieldNames[field], field, gMain.isBonusField, sModeNames[mode], seed);

    SetMainGameState(STATE_GAME_MAIN);
}

/* ---------------------------------------------------------------------
 * Port_DebugBoot — called by the main.c insert (patches_debug.json) right
 * AFTER InitGame(), before InitGameBoyPlayer().
 *
 * 1 = the warp took over (skip boot screens + STATE_GAME_MAIN),
 * 0 = no usable .cfg -> the caller does the normal boot.
 * --------------------------------------------------------------------- */
int Port_DebugBoot(void)
{
    char buf[512];
    char val[32];
    FILE *f;
    size_t n;
    int field = -1;
    int mode = TRAIN_NONE;
    int seed = 0;
#ifdef PORT_BASE_EU
    int lang = -1;
#endif

    f = fopen("sdmc:/3ds/pinball_debug.cfg", "rb");
    if (f == NULL)
        return 0;
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    /* R2: presentation testable without GDB — `view=` key (1/2/3, presenter
     * probe gPortView) honored on normal boot AND training, outside the scope of
     * field. shortcut: provisional debug knob, step 2 moves it into
     * pinball.cfg (config_3ds.c) for all builds. */
    if (CfgLookup(buf, "view", val, sizeof(val)))
    {
        extern volatile int gPortView; /* presenter_3ds.c */
        gPortView = (int)strtol(val, NULL, 0);
        if (gPortView < 1) gPortView = 1;
        if (gPortView > 3) gPortView = 3;
    }

    /* Knob R2: `options=1` = boot straight onto the Options screen — serves the
     * visual validation of the panel (Azahar) since keyboard
     * navigation is not instrumented. Inert without the key. */
    if (CfgLookup(buf, "options", val, sizeof(val))
        && strtol(val, NULL, 0) != 0)
    {
#ifdef PORT_BASE_EU
        /* Options_LoadGraphics switches on gMain_saveData.language:
         * UNSET would load no graphics. */
        if (gMain_saveData.language == LANGUAGE_UNSET)
            gMain_saveData.language = LANGUAGE_ENGLISH;
#endif
        Trace("[debug] warp options -> STATE_OPTIONS\n");
        SetMainGameState(STATE_OPTIONS);
        return 1;
    }

    if (CfgLookup(buf, "field", val, sizeof(val)))
        field = ParseField(val);
    if (field < 0)
    {
        Trace("[debug] pinball_debug.cfg without valid field — normal boot\n");
        return 0;
    }
    if (CfgLookup(buf, "mode", val, sizeof(val)))
    {
        mode = ParseMode(val);
        if (mode < 0)
        {
            Trace("[debug] unknown mode %s — field only\n", val);
            mode = TRAIN_NONE;
        }
    }
    if (CfgLookup(buf, "seed", val, sizeof(val)))
        seed = (int)strtol(val, NULL, 0);
#ifdef PORT_BASE_EU
    if (CfgLookup(buf, "lang", val, sizeof(val)))
        lang = ParseLang(val);
    /* The game cannot run without a language: no language screen in
     * training (hooks.c SetTrainingHeader — same guard). */
    if (lang >= 0)
        gMain_saveData.language = lang;
    else if (gMain_saveData.language == LANGUAGE_UNSET)
        gMain_saveData.language = LANGUAGE_ENGLISH;
#endif

    ApplyWarp(field, mode, seed);
    return 1;
}

/* ---------------------------------------------------------------------
 * Training menu: open/close with a snapshot of the BG0 tilemap
 * (the game does not redraw its static lines on close — same
 * limitation as the native debug menu, cf. ClearDebugTextDisplay).
 * --------------------------------------------------------------------- */
static void MenuSetOpen(int on)
{
    int i;

    if (on == sMenuOpen)
        return;
    if (on)
    {
        if (gMain.mainState != STATE_GAME_MAIN)
            return;
        for (i = 0; i < (int)(sizeof(sMenuSnapshot) / sizeof(sMenuSnapshot[0])); i++)
            sMenuSnapshot[i] = gBG0TilemapBuffer[MENU_ROW0 * 32 + i];
        sMenuSnapValid = 1;
        sMenuOpen = 1;
        sMenuPage = 0;
        sMenuCursor = 0;
        Trace("[debug] training menu opened\n");
    }
    else
    {
        sMenuOpen = 0;
        if (sMenuSnapValid && gMain.mainState == STATE_GAME_MAIN)
        {
            for (i = 0; i < (int)(sizeof(sMenuSnapshot) / sizeof(sMenuSnapshot[0])); i++)
                gBG0TilemapBuffer[MENU_ROW0 * 32 + i] = sMenuSnapshot[i];
            DmaCopy16(3, gBG0TilemapBuffer, BG_VRAM_ADDR_ALL_BOARDS_LAYER_0_TILEMAP,
                      MEM_SIZE_OF_TILEMAP_256_BY_256);
        }
        sMenuSnapValid = 0;
        Trace("[debug] training menu closed\n");
    }
}

/* ---------------------------------------------------------------------
 * Port_DebugMenuDraw — called at the START of Port_FrameHook, BEFORE
 * Platform_PresentFrame: the game has finished writing its tilemap, so the menu is
 * visible on the presented frame. Same technique as the native debug
 * menu: rows zeroed, raw text (character - 32), then +0xC100
 * (tile +256 = font, palette 12) on the block, DMA of the first screen.
 * --------------------------------------------------------------------- */
void Port_DebugMenuDraw(void)
{
    char line[20];
    const char *name;
    int row, col, i;

    if (!sMenuOpen || gMain.mainState != STATE_GAME_MAIN)
        return;

    for (row = MENU_ROW0; row <= MENU_ROWN; row++)
        for (col = 0; col < 32; col++)
            gBG0TilemapBuffer[row * 32 + col] = 0;

    if (sMenuPage == 0)
    {
        DrawTextToTilemap((const u8 *)"TRAINING", MENU_ROW0, 4);
        for (i = 0; i < 8; i++)
        {
            name = sBoardMenu[i];
            line[0] = (i == sMenuCursor) ? '*' : ' ';
            line[1] = ' ';
            memcpy(&line[2], name, strlen(name));
            line[2 + strlen(name)] = '\0';
            DrawTextToTilemap((const u8 *)line, MENU_ITEM_ROW + i, 3);
        }
    }
    else
    {
        DrawTextToTilemap((const u8 *)"TRAINING MODES", MENU_ROW0, 2);
        DrawTextToTilemap((const u8 *)sBoardMenu[sMenuField], MENU_ROW0, 17);
        for (i = 0; i < 8; i++)
        {
            name = sModeMenu[i];
            line[0] = (i == sMenuCursor) ? '*' : ' ';
            line[1] = ' ';
            memcpy(&line[2], name, strlen(name));
            line[2 + strlen(name)] = '\0';
            DrawTextToTilemap((const u8 *)line, MENU_ITEM_ROW + i, 3);
        }
    }
    DrawTextToTilemap((const u8 *)"A:OK B:BACK", MENU_ROWN, 3);

    for (row = MENU_ROW0; row <= MENU_ROWN; row++)
        for (col = 0; col < 32; col++)
            gBG0TilemapBuffer[row * 32 + col] += 0xC100;

    DmaCopy16(3, gBG0TilemapBuffer, BG_VRAM_ADDR_ALL_BOARDS_LAYER_0_TILEMAP,
              MEM_SIZE_OF_TILEMAP_256_BY_256);
}

/* ---------------------------------------------------------------------
 * Port_DebugPoll — called at the END of Port_FrameHook (game_loop.c), therefore
 * AFTER Platform_PumpServices: KEYINPUT holds the real key state of the
 * frame, and what we write into it stays readable by the next frame's
 * ReadKeys().
 *
 * 1. SELECT+up+R: NATIVE debug menu (MODE_CHANGE_DEBUG, bit x4 — never
 *    set by retail). SELECT+down+R: Training menu (above). The
 *    combos read the real KEYINPUT (not gMain.heldKeys: frame 1 has
 *    heldKeys=0 against 0x03FF = ghost edge).
 * 2. Mode start — same condition as PcHook_LoopTop (L485):
 *    fields 0-1 only (the modes are states of the main board).
 * 3. Auto-launch: the board intro waits for a press
 *    (RIGHT FLIPPER = A by default, gButtonInfoTable[0]) before
 *    MAIN_BOARD_STATE_DEFAULT — without it the mode never starts.
 * 4. Menu open: we write 0x03FF back into KEYINPUT -> the game receives
 *    nothing (the combos/flippers do not get through) ; navigation
 *    reads the real state above.
 * --------------------------------------------------------------------- */
void Port_DebugPoll(void)
{
    u16 reg = *port_Reg16(0x130);
    u16 keys = (~reg) & KEYS_MASK;   /* keys pressed, real state */
    u16 edge = (u16)(keys & ~sMenuPrevKeys);
    int dbgCombo = (keys & (SELECT_BUTTON | DPAD_UP | R_BUTTON))
                   == (SELECT_BUTTON | DPAD_UP | R_BUTTON);
    int trnCombo = (keys & (SELECT_BUTTON | DPAD_DOWN | R_BUTTON))
                   == (SELECT_BUTTON | DPAD_DOWN | R_BUTTON);

    if (dbgCombo && !sDbgComboDown)
        gMain.modeChangeFlags ^= MODE_CHANGE_DEBUG;
    sDbgComboDown = dbgCombo;

    if (trnCombo && !sTrnComboDown)
        MenuSetOpen(!sMenuOpen);
    sTrnComboDown = trnCombo;

    if (sTrainingArmed && !sTrainingStarted && gCurrentPinballGame
        && gMain.mainState == STATE_GAME_MAIN && gMain.subState == 1
        && gCurrentPinballGame->boardState == MAIN_BOARD_STATE_DEFAULT
        && gMain.selectedField < MAIN_FIELD_COUNT)
    {
        sTrainingStarted = TRUE;
        if (sTrainingMode != TRAIN_NONE)
            StartTrainingMode();
    }

    if (sTrainingArmed && sTrainingMode != TRAIN_NONE && !sAutoLaunchSeen
        && gCurrentPinballGame && gMain.mainState == STATE_GAME_MAIN
        && gCurrentPinballGame->boardState == MAIN_BOARD_STATE_BOARD_INTRO
        && gCurrentPinballGame->boardSubState == BOARD_INTRO_SUBSTATE_WAIT_FOR_LAUNCH)
    {
        sAutoLaunchSeen = TRUE;
        sAutoLaunchPress = 24;
        Trace("[debug] auto-launching board (mode %s)\n",
              sModeNames[sTrainingMode]);
    }

    /* Menu navigation (page 0: fields ; page 1: modes = TRAIN_*). */
    if (sMenuOpen)
    {
        if (gMain.mainState != STATE_GAME_MAIN)
            MenuSetOpen(0);
        else
        {
            if (edge & DPAD_UP)
                sMenuCursor = (sMenuCursor + 7) & 7;
            if (edge & DPAD_DOWN)
                sMenuCursor = (sMenuCursor + 1) & 7;
            if (edge & B_BUTTON)
            {
                if (sMenuPage)
                {
                    sMenuPage = 0;
                    sMenuCursor = sMenuField;
                }
                else
                    MenuSetOpen(0);
            }
            if (edge & A_BUTTON)
            {
                if (sMenuPage == 0)
                {
                    if (sMenuCursor < MAIN_FIELD_COUNT)
                    {
                        sMenuField = sMenuCursor;
                        sMenuPage = 1;
                        sMenuCursor = 0;
                    }
                    else
                        ApplyWarp(sMenuCursor, TRAIN_NONE, 0);
                }
                else
                    ApplyWarp(sMenuField, sMenuCursor, 0);
            }
        }
    }

    /* Auto-launch first (it must get through), otherwise we swallow the
     * keys while the menu is open. */
    if (sAutoLaunchPress > 0)
    {
        *port_Reg16(0x130) = reg & (u16)~A_BUTTON;
        sAutoLaunchPress--;
    }
    else if (sMenuOpen)
        *port_Reg16(0x130) = 0x03FF;

    sMenuPrevKeys = keys;
}

#endif /* PORT_DEBUG */