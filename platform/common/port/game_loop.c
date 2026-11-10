/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Frontière entre la boucle de jeu et la plateforme.
 *
 * PROBLÈME
 * --------
 * Le jeu décompilé a une boucle infinie (src/main.c, AgbMain) :
 *
 *     while (1) {
 *         ReadKeys();
 *         gMainFuncs[gMain.mainState]();
 *         MainLoopIter();
 *         Port_FrameHook();     // <- ajouté par le port (patch)
 *     }
 *
 * On ne veut pas réécrire cette boucle : c'est du code de référence,
 * et toute divergence se verrait dans le comportement. Mais il faut,
 * à la fin de chaque frame :
 *   - présenter l'image (le jeu vient d'écrire ses registres) ;
 *   - faire avancer l'horloge du jeu et lire les entrées ;
 *   - simuler les interruptions GBA (VBlank / VCount) de la frame
 *     suivante (le hardware 3DS n'en déclenche pas).
 *
 * SOLUTION : tout le travail de plateforme DANS le hook
 * -----------------------------------------------------
 * Port_FrameHook() exécute ce travail INLINE, puis retourne
 * NORMALEMENT dans la boucle du jeu. Aucune suspension de pile : le
 * contexte du jeu est toujours vivant, rien à sauvegarder ni à
 * restaurer. cf. frame_sync.h — "La présentation se fait dans
 * Port_FrameHook()".
 *
 *   JEU — boucle d'AgbMain
 *       ...
 *       Port_FrameHook()
 *         -> Platform_PresentFrame()            (image de la frame)
 *         -> Platform_IncrementFrameCounter()   (horloge du jeu)
 *         -> Platform_PumpServices()            (VBlank 3DS + entrées
 *                                                + APT ; 0 = sortie)
 *         -> Port_IntrMain_BeginFrame()
 *         -> Port_IntrMain_CallVBlank()
 *         -> Port_IntrMain_CallVCount()
 *       (retour normal ; ReadKeys() de la frame suivante voit les
 *        touches mises à jour)
 *       ...
 *
 * SORTIE DE LA BOUCLE INFINIE (menu HOME)
 * ---------------------------------------
 * Seul usage restant de setjmp/longjmp. Platform_RunGameFrame() pose
 * sPlatformContext puis entre dans AgbMain(). Si PumpServices()
 * signale une demande de sortie, Port_FrameHook() fait
 * longjmp(sPlatformContext) : Platform_RunGameFrame() retourne à
 * main(), qui fait le nettoyage. À ce moment la pile de la
 * plateforme est intacte — aucun code de plateforme n'a tourné entre
 * le setjmp et le longjmp.
 *
 * POURQUOI LE RELAIS SETJMP/LONGjmp ALLER-RETOUR A ÉTÉ ABANDONNÉ
 * ----------------------------------------------------------------
 * La version précédente suspendait le jeu à chaque frame
 * (longjmp vers Platform_RunGameFrame), laissait main() présenter,
 * puis relançait le jeu (longjmp vers Port_FrameHook). CE MÉCANISME
 * PLANTE : crash "Undefined Instruction" PC=0 dès la deuxième frame
 * (dump Azahar du 2026-10-27, LR=0x00158730 R0=2 R4=0 SP=0x08007FE0,
 * adresse de retour [0x08007FDC]=0). Explication :
 *
 *   - la pile du jeu vit EN DESSOUS de la pile de main() ;
 *   - le contexte suspendu (le retour dans la boucle d'AgbMain, à
 *     SP=0x08007FD8) tombe DANS la zone que les appels de main()
 *     (Platform_PresentFrame, gspWaitForVBlank, hidScanInput...)
 *     écrasent entre deux frames ;
 *   - au relancement, le jeu fait pop {r4, pc} sur une adresse de
 *     retour mise à zéro → saut à l'adresse 0.
 *
 * Autrement dit : tant que le jeu est suspendu dans SA pile, la
 * plateforme ne peut pas s'exécuter "au-dessus" sans la détruire.
 * Exécuter le travail de plateforme DANS le hook, sous la pile du
 * jeu, ne touche que de l'espace libre (les frames de jeu sont déjà
 * déroulées à ce niveau) : c'est sûr par construction.
 */

#include <setjmp.h>
#include <stdint.h>

#include "port/platform.h"
#include "port/game_loop.h"
#include "port/interrupt_stub.h"
#include "audio_port.h"

/* Point de reprise côté plateforme : sert UNIQUEMENT à sortir de la
 * boucle infinie d'AgbMain (menu HOME). Posé une fois, dans
 * Platform_RunGameFrame(). */
static jmp_buf sPlatformContext;

/* Le jeu a-t-il déjà démarré ? */
static int sGameStarted = 0;

/* Point d'entrée du jeu décompilé (src/main.c). */
extern void AgbMain(void);

/* ---------------------------------------------------------------------
 * Port_FrameHook — appelée par la boucle du jeu, à la fin de chaque
 * frame, après que le jeu a écrit ses registres d'affichage.
 *
 * Fait le travail de plateforme pour la frame, puis retourne
 * normalement : le jeu continue sa boucle sans interruption.
 * --------------------------------------------------------------------- */
volatile unsigned int gPortTickCounter; /* ticks de sim (présentés OU sautés) — probe GDB */

void Port_FrameHook(void) {
    ++gPortTickCounter;

#ifdef PORT_DEBUG
    /* Lane D : menu Training dessiné APRÈS que le jeu a écrit son
     * tilemap et AVANT la présentation (trainer.c — inert sans
     * -DPORT_DEBUG). */
    {
        extern void Port_DebugMenuDraw(void);
        Port_DebugMenuDraw();
    }
#endif
    /* 1. Présentation (pacer P3) : tick sauté → ni rendu, ni swap, ni
     *    compteur — la simulation continue à son rythme GBA. Le jeu a
     *    fini d'écrire DISPCNT, BGnHOFS/VOFS, OAM pour la frame. */
    if (Platform_ShouldPresentFrame()) {
        Platform_PresentFrame();

        /* 2. Horloge du jeu : libère les attentes VBlankIntrWait(). */
        Platform_IncrementFrameCounter();
    }

    /* 3. Services plateforme : attente du VBlank 3DS si le jeu ne l'a
     *    pas déjà fait cette frame (un seul blocage par frame),
     *    lecture des touches de la frame suivante, événements APT.
     *    Retourne 0 si l'application doit se terminer (menu HOME). */
    if (!Platform_PumpServices()) {
        longjmp(sPlatformContext, 1);
    }

    /* 4. Audio (P2) : mixage de la frame GBA (registres fraîchement
     *    écrits par le jeu, lecture du buffer PCM du m4a) — AVANT
     *    CallVBlank, parce que m4aSoundVSync (appelé dans le VBlank du
     *    jeu) peut relancer le DMA son, exactement comme sur GBA
     *    (cf. audio.c PortAudioFrame). Une fois par tick, même tick
     *    sauté par le pacer : la cadence son est indépendante du rendu. */
    /* 4. Audio (P2) : une fois par tick, AVANT CallVBlank (m4aSoundVSync
     *    peut relancer le DMA PCM — cf. audio.c). Nul si
     *    PORT_AUDIO_ENABLED = 0 (mesure : +17 ms/frame). */
    PORT_AUDIO_TICK();

    /* 5. Simulation des interruptions GBA de la frame qui commence
     *    (sur GBA c'est le hardware qui les déclenche) :
     *      - BeginFrame : port en VBlank (DISPSTAT, VCOUNT=160) ;
     *      - CallVBlank  : VBlankIntr() du jeu (m4aSoundVSync) ;
     *      - CallVCount  : VCountIntr() du jeu (panneau de magasin). */
    Port_IntrMain_BeginFrame();
    Port_IntrMain_CallVBlank();
    Port_IntrMain_CallVCount();

#ifdef PORT_DEBUG
    /* Lane D : armement du menu debug natif (combo SELECT+↑+R), démarrage
     * du mode de training, lancement auto du board (platform/common/port/
     * trainer.c — inert sans -DPORT_DEBUG). EN DERNIER, donc après
     * Platform_PumpServices : le KEYINPUT positionné ici (bit A pressé)
     * reste en place jusqu'à ReadKeys() de la frame suivante. */
    {
        extern void Port_DebugPoll(void);
        Port_DebugPoll();
    }
#endif
}

/* ---------------------------------------------------------------------
 * Platform_RunGameFrame — fait tourner le jeu.
 *
 * Un SEUL appel suffit : AgbMain() est une boucle infinie bornée par
 * Port_FrameHook(), qui exécute le travail de plateforme à chaque
 * itération. Ce appel ne retourne que sur demande de sortie
 * (longjmp depuis Port_FrameHook), d'où le setjmp ici.
 * --------------------------------------------------------------------- */
void Platform_RunGameFrame(void) {
    sGameStarted = 1;

    if (setjmp(sPlatformContext) == 0) {
        /* Point normal : on entre dans la boucle du jeu. Elle ne
         * retourne jamais d'elle-même — sortie par longjmp seul. */
        AgbMain();
    }
    /* Reprenue après demande de sortie (menu HOME) : retour à main()
     * pour Platform_Shutdown() et gfxExit(). */
}

/* ---------------------------------------------------------------------
 * Le jeu a-t-il déjà démarré ?
 * --------------------------------------------------------------------- */
int Port_GameLoop_HasStarted(void) {
    return sGameStarted;
}
