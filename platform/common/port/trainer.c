/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * LANE D — build debug (DEBUG=1) : warp direct vers un board + modes de
 * training, décrits dans le README de la réf. EU (« Training: straight to
 * any bonus stage, or to a table in Catch, Hatch, Evolution, Travel or… »).
 * Port du Training de Refs/pokepinballrsEU/pc/hooks.c (SetTrainingHeader
 * L212, StartTrainingMode L229, condition de démarrage PcHook_LoopTop L485)
 * et du menu associé pc/ui.c BuildTraining/BuildTrainingModes.
 *
 * Tout le corps est inert sans -DPORT_DEBUG : un build standard compile
 * un fichier vide et ne change pas d'un octet.
 *
 * Deux entrées :
 *  - au boot : sdmc:/3ds/pinball_debug.cfg, lignes `cle=valeur` :
 *        field=ruby|sapphire|dusclops|kecleon|kyogre|groudon|rayquaza|spheal
 *        mode=none|catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole
 *        lang=en|fr|de|it|es   (base EU)      seed=12345  (optionnel)
 *    `field` accepte aussi 0-7. Fichier absent/illisible/`field` invalide =
 *    retour 0 → boot normal, strictement identique au build standard.
 *  - en jeu (sur board) : combo SELECT+↓+R → menu Training à l'écran
 *    (liste des 8 boards → liste des 8 entrées de mode, comme
 *    BuildTraining/BuildTrainingModes). A = OK, B = retour/fermer.
 *    SELECT+↑+R arme le menu debug NATIF (MODE_CHANGE_DEBUG).
 *
 * Permanence : rien n'est sauvegardé en training — gPortSramGuard (gba_ram.c)
 * est posé dès le warp et le flush R7 devra le respecter (arch/11 R7).
 *
 * Raccourcis assumés : le menu n'arrête pas la simulation (la bille joue
 * pendant la navigation — le port n'a pas de pause hôte) ; le menu n'est
 * dessiné que sur STATE_GAME_MAIN (le tilemap BG0 des autres écrans n'est
 * pas celui des boards).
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
#include "port/gba_mem.h" /* port_Reg16 : KEYINPUT réel (post-PumpServices) */

/* Garde d'écriture save (gba_ram.c) : != 0 → le flush R7 n'écrit PAS
 * sdmc:/3ds/pinball.sav (« rien n'est sauvegardé en mode training »). */
extern int gPortSramGuard;

/* Modes du menu training de la réf. PC (hooks.c L226) ; 0 = board seul.
 * L'index du menu page 2 vaut directement le mode. */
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

/* Libellés affichés (fonte = tuiles ASCII « caractère - 32 », majuscules
 * comme les chaînes natives gDebugTextStrings). */
static const char *const sBoardMenu[8] = {
    "RUBY", "SAPPHIRE", "DUSCLOPS", "KECLEON",
    "KYOGRE", "GROUDON", "RAYQUAZA", "SPHEAL"
};

static const char *const sModeMenu[8] = {
    "NORMAL TABLE", "CATCH", "HATCH", "EVOLUTION",
    "TRAVEL", "JIRACHI", "BONUS HOLE", "BOSS HOLE"
};

static int sTrainingArmed;    /* warp debug effectué (garde SRAM posée) */
static int sTrainingMode;     /* TRAIN_* */
static int sTrainingStarted;  /* transition de mode déjà demandée */
static int sAutoLaunchSeen;   /* fenêtre WAIT_FOR_LAUNCH déjà servie */
static int sAutoLaunchPress;  /* frames restantes avec A pressé */

/* --- Menu Training in-game ------------------------------------------- */
#define MENU_ROW0 2
#define MENU_ROWN 13
#define MENU_ITEM_ROW 4

static int sMenuOpen;
static int sMenuPage;   /* 0 = boards, 1 = modes (champs 0-1) */
static int sMenuCursor;
static int sMenuField;  /* champ choisi pour la page modes */
static u16 sMenuSnapshot[(MENU_ROWN - MENU_ROW0 + 1) * 32];
static int sMenuSnapValid;
static u16 sMenuPrevKeys;     /* edge sur les touches réelles */
static int sDbgComboDown;     /* edge combo debug (SELECT+↑+R) */
static int sTrnComboDown;     /* edge combo menu  (SELECT+↓+R) */

/* Trace lisible : console (printf — non routé par Azahar, limite connue du
 * repo) + sdmc:/3ds/pinball_debug.log, lisible côté hôte comme console. */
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
 * Lecture du .cfg
 * --------------------------------------------------------------------- */

/* Cherche `key=valeur` en début de ligne ; renvoie 1 si trouvé. */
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

/* Nom de board (table sFieldNames) ou index 0-7 ; -1 si inconnu. */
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

/* TRAIN_* (0 = none) ; -1 si inconnu. */
static int ParseMode(const char *value)
{
    int i;

    for (i = 0; i < (int)(sizeof(sModeNames) / sizeof(sModeNames[0])); i++)
        if (strcmp(value, sModeNames[i]) == 0)
            return i;
    return -1;
}

#ifdef PORT_BASE_EU
/* lang en|fr|de|it|es → LANGUAGE_* (constants/global.h) ; -1 si inconnu. */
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
 * StartTrainingMode — port exact de hooks.c L229 : le board est prêt
 * (STATE_GAME_MAIN, subState 1, MAIN_BOARD_STATE_DEFAULT), on lui demande
 * l'état du mode. L'évolution injecte un party (Ralts, famille présente
 * sur les deux boards).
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

    Trace("[debug] mode %s -> prochain board state %d\n", sModeNames[sTrainingMode],
          gCurrentPinballGame->nextBoardState);
}

/* ---------------------------------------------------------------------
 * ApplyWarp — pose l'état de training et redémarre en STATE_GAME_MAIN.
 * Même pose que ApplyRunHeader (hooks.c L156) : nouveau jeu sur le champ
 * choisi, pas de reprise de sauvegarde. Utilisé par le boot (.cfg) et par
 * le menu Training.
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

    Trace("[debug] warp field=%s(%d) bonus=%d mode=%s seed=%d — SRAM en garde\n",
          sFieldNames[field], field, gMain.isBonusField, sModeNames[mode], seed);

    SetMainGameState(STATE_GAME_MAIN);
}

/* ---------------------------------------------------------------------
 * Port_DebugBoot — appelé par l'insert main.c (patches_debug.json) juste
 * APRÈS InitGame(), avant InitGameBoyPlayer().
 *
 * 1 = le warp a pris le relais (skip boot screens + STATE_GAME_MAIN),
 * 0 = pas de .cfg exploitable → l'appelant fait le boot normal.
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

    /* R2 : présentation testable sans GDB — clé `view=` (0/1/2, presenter
     * probe gPortView) honorée sur boot normal ET training, hors porte
     * field. shortcut: knob debug provisoire, step 2 la déplace dans
     * pinball.cfg (config_3ds.c) pour tous les builds. */
    if (CfgLookup(buf, "view", val, sizeof(val)))
    {
        extern volatile int gPortView; /* presenter_3ds.c */
        gPortView = (int)strtol(val, NULL, 0);
        if (gPortView < 0) gPortView = 0;
        if (gPortView > 3) gPortView = 3;
    }

    /* Knob R2 : `options=1` = boot direct sur l'écran Options — sert la
     * validation visuelle du panneau (Azahar) puisque la navigation au
     * clavier n'est pas outillée. Inerte sans la clé. */
    if (CfgLookup(buf, "options", val, sizeof(val))
        && strtol(val, NULL, 0) != 0)
    {
#ifdef PORT_BASE_EU
        /* Options_LoadGraphics commute sur gMain_saveData.language :
         * UNSET ne chargerait aucun graphisme. */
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
        Trace("[debug] pinball_debug.cfg sans field valide — boot normal\n");
        return 0;
    }
    if (CfgLookup(buf, "mode", val, sizeof(val)))
    {
        mode = ParseMode(val);
        if (mode < 0)
        {
            Trace("[debug] mode inconnu %s — champ seul\n", val);
            mode = TRAIN_NONE;
        }
    }
    if (CfgLookup(buf, "seed", val, sizeof(val)))
        seed = (int)strtol(val, NULL, 0);
#ifdef PORT_BASE_EU
    if (CfgLookup(buf, "lang", val, sizeof(val)))
        lang = ParseLang(val);
    /* Le jeu ne peut pas tourner sans langue : pas d'écran de langue en
     * training (hooks.c SetTrainingHeader — même garde). */
    if (lang >= 0)
        gMain_saveData.language = lang;
    else if (gMain_saveData.language == LANGUAGE_UNSET)
        gMain_saveData.language = LANGUAGE_ENGLISH;
#endif

    ApplyWarp(field, mode, seed);
    return 1;
}

/* ---------------------------------------------------------------------
 * Menu Training : ouverture/fermeture avec snapshot du tilemap BG0
 * (le jeu ne redessine pas ses lignes statiques à la fermeture — même
 * limitation que le menu debug natif, cf. ClearDebugTextDisplay).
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
        Trace("[debug] menu training ouvert\n");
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
        Trace("[debug] menu training fermé\n");
    }
}

/* ---------------------------------------------------------------------
 * Port_DebugMenuDraw — appelé en DÉBUT de Port_FrameHook, AVANT
 * Platform_PresentFrame : le jeu a fini d'écrire son tilemap, le menu est
 * donc visible sur la frame présentée. Même technique que le menu debug
 * natif : lignes à 0, texte brut (caractère - 32), puis +0xC100
 * (tuile +256 = fonte, palette 12) sur le bloc, DMA du premier écran.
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
 * Port_DebugPoll — appelé en FIN de Port_FrameHook (game_loop.c), donc
 * APRÈS Platform_PumpServices : KEYINPUT contient l'état réel des touches
 * de la frame, et ce qu'on y écrit reste lisible par ReadKeys() de la
 * frame suivante.
 *
 * 1. SELECT+↑+R : menu debug NATIF (MODE_CHANGE_DEBUG, bit x4 — jamais
 *    levé par le retail). SELECT+↓+R : menu Training (ci-dessus). Les
 *    combos lisent le KEYINPUT réel (pas gMain.heldKeys : la frame 1 a
 *    heldKeys=0 face à 0x03FF = edge fantôme).
 * 2. Démarrage du mode — même condition que PcHook_LoopTop (L485) :
 *    champs 0-1 uniquement (les modes sont des états du board principal).
 * 3. Lancement automatique : l'intro du board attend une pression
 *    (RIGHT FLIPPER = A par défaut, gButtonInfoTable[0]) avant
 *    MAIN_BOARD_STATE_DEFAULT — sans elle le mode n'part jamais.
 * 4. Menu ouvert : on recopie 0x03FF dans KEYINPUT → le jeu ne reçoit
 *    plus rien (les combos/flippers ne le traversent pas) ; la navigation
 *    lit l'état réel ci-dessus.
 * --------------------------------------------------------------------- */
void Port_DebugPoll(void)
{
    u16 reg = *port_Reg16(0x130);
    u16 keys = (~reg) & KEYS_MASK;   /* touches pressées, état réel */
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
        Trace("[debug] lancement auto du board (mode %s)\n",
              sModeNames[sTrainingMode]);
    }

    /* Navigation du menu (page 0 : champs ; page 1 : modes = TRAIN_*). */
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

    /* Lancement auto d'abord (doit traverser), sinon on avale les
     * touches tant que le menu est ouvert. */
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