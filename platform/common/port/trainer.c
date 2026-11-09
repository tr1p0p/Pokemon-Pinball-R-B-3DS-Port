/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * LANE D — build debug (DEBUG=1) : warp direct vers un board + modes de
 * training. Port du « Training » de la réf. PC
 * (Refs/pokepinballrsEU/pc/hooks.c : SetTrainingHeader L212,
 * StartTrainingMode L229, conditon de démarrage PcHook_LoopTop L485).
 *
 * Tout le corps est inert sans -DPORT_DEBUG : un build standard compile
 * un fichier vide et ne change pas d'un octet.
 *
 * CONFIG — sdmc:/3ds/pinball_debug.cfg, lignes `cle=valeur` :
 *
 *     field=ruby|sapphire|dusclops|kecleon|kyogre|groudon|rayquaza|spheal
 *     mode=none|catch|hatch|evo|travel|jirachi|bonus_hole|boss_hole
 *     lang=en|fr|de|it|es        (base EU seulement)
 *     seed=12345                 (gMain.rngValue initial, optionnel)
 *
 * `field` accepte aussi 0-7. Fichier absent/illisible/`field` invalide =
 * retour 0 → boot normal, strictement identique au build standard ; le
 * combo SELECT+↑+R reste disponible en jeu.
 *
 * Permanence : rien n'est sauvegardé en training — gPortSramGuard (gba_ram.c)
 * est posé dès le warp et le flush R7 devra le respecter (arch/11 R7).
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
#include "port/gba_mem.h" /* port_Reg16 : KEYINPUT pour le lancement auto */

/* Garde d'écriture save (gba_ram.c) : != 0 → le flush R7 n'écrit PAS
 * sdmc:/3ds/pinball.sav (« rien n'est sauvegardé en mode training »). */
extern int gPortSramGuard;

/* Modes du menu training de la réf. PC (hooks.c L226) ; 0 = board seul. */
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

static int sTrainingArmed;   /* warp debug effectué (garde SRAM posée) */
static int sTrainingMode;    /* TRAIN_* */
static int sTrainingStarted; /* transition de mode déjà demandée */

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

    /* Même pose que ApplyRunHeader (hooks.c L156) : nouveau jeu sur le
     * champ choisi, pas de reprise de sauvegarde. */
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

    Trace("[debug] warp field=%s(%d) bonus=%d mode=%s seed=%d — SRAM en garde\n",
          sFieldNames[field], field, gMain.isBonusField, sModeNames[mode], seed);

    SetMainGameState(STATE_GAME_MAIN);
    return 1;
}

/* ---------------------------------------------------------------------
 * Port_DebugPoll — appelé en FIN de Port_FrameHook (game_loop.c), donc
 * APRÈS Platform_PumpServices : la pression virtuelle ci-dessous reste
 * lisible par ReadKeys() de la frame suivante.
 *
 * 1. Combo SELECT+↑+R : arme/désarme le menu debug NATIF du jeu
 *    (MODE_CHANGE_DEBUG, bit x4 de gMain.modeChangeFlags — jamais levé
 *    par le code retail, cf. all_board_mode_change_and_debug_menu.c L69).
 *    Sur les 2 premières frames, heldKeys=0 face à KEYINPUT=0x03FF :
 *    toutes les touches paraissent « nouvellement pressées » (le retail
 *    a le même edge, il n'a aucune commande dessus) → on les ignore.
 * 2. Démarrage du mode de training dès que le board est prêt — même
 *    condition que PcHook_LoopTop (hooks.c L485) : les modes de training
 *    sont des états du board principal, donc champs 0-1 uniquement.
 * 3. Lancement automatique : l'intro du board attend une pression de
 *    lancement (RIGHT FLIPPER = A par défaut, gButtonInfoTable[0]) avant
 *    de rejoindre MAIN_BOARD_STATE_DEFAULT — sans elle le mode demandé
 *    n'part jamais. Une seule pression de 24 frames, on ne fait que
 *    positionner le bit A dans le KEYINPUT fraîchement écrit par la
 *    plateforme : les vraies touches continuent de passer.
 * --------------------------------------------------------------------- */
void Port_DebugPoll(void)
{
    static int sAge;             /* frames de garde anti-edge fantôme */
    static int sComboDown;       /* combo tenu à la frame précédente */
    static int sAutoLaunchSeen;  /* fenêtre WAIT_FOR_LAUNCH déjà servie */
    static int sAutoLaunchPress; /* frames restantes avec A pressé */
    int comboDown;
    u16 keyReg;

    comboDown = JOY_HELD(SELECT_BUTTON) && JOY_HELD(DPAD_UP)
                && JOY_HELD(R_BUTTON);
    if (sAge >= 2 && comboDown && !sComboDown)
        gMain.modeChangeFlags ^= MODE_CHANGE_DEBUG;
    sComboDown = comboDown;
    if (sAge < 2)
        sAge++;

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
    if (sAutoLaunchPress > 0)
    {
        keyReg = *port_Reg16(0x130); /* KEYINPUT = état réel de la frame */
        *port_Reg16(0x130) = keyReg & (u16)~A_BUTTON;
        sAutoLaunchPress--;
    }
}

#endif /* PORT_DEBUG */