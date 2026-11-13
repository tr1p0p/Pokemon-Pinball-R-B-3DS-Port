/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Implémentation 3DS de l'interface plateforme.
 *
 * Voir platform/common/port/platform.h pour le contrat.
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
#include "audio_port.h"
#include "cpu/mode1.h"

/* --- Horloge --------------------------------------------------------- */
volatile uint32_t gPortFrameCounter = 0;

/* Drapeau "le jeu a deja attendu le VBlank pendant cette frame".
 *
 * Employe par le contrat d'un SEUL blocage VBlank par frame :
 *   - port_WaitForNextFrame() (VBlankIntrWait du jeu) pose le drapeau ;
 *   - Platform_PumpServices() attend seulement si le drapeau est bas.
 * Sans ce garde-fou, les deux attentes se cumulent → cadence / 2
 * (29,97 Hz, symptome 24-30 FPS observe sur Azahar). */
static int sGameWaitedThisFrame = 0;

/*
 * Attente de frame.
 *
 * VBlankIntrWait() (le point de synchronisation du jeu) doit bloquer
 * environ 16,7 ms : c'est l'horloge de la simulation, et la physique du
 * billard en depend.
 *
 * On utilise gspWaitForVBlank(), qui attend le VBlank GPU reel de la
 * 3DS (59,94 Hz). C'est l'equivalent le plus proche du VBlank GBA :
 * meme role, meme cadence, aucune dependance a la frequence du timer
 * systeme (qui differe entre old 3DS et new 3DS).
 *
 * Ce n'est PAS un rendez-vous avec la presentation : la presentation a
 * lieu dans Port_FrameHook(), c'est-a-dire apres que le jeu a ecrit ses
 * registres d'affichage. Voir platform/common/port/frame_sync.h.
 */

/* --- Boucle de jeu ---------------------------------------------------- */
/* Le point de suspension du jeu (patch sur AgbMain) est Port_FrameHook.
 * Il rend la main via longjmp vers Platform_RunGameFrame. */
extern void AgbMain(void);

/* --- Entrees ---------------------------------------------------------- */
/* Le jeu lit REG_KEYINPUT, convention ACTIVE-LOW (0x03FF = rien presse).
 *
 * On peut soit ecrire dans gIoMem a l'offset de KEYINPUT, soit
 * alimenter directement le registre. Comme la surcouche redirige
 * REG_KEYINPUT vers gIoMem, on ecrit la valeur dupliquee.
 *
 * Les 5 entrees logiques du jeu (include/constants/pinball_inputs.h) :
 *   0 = flipper gauche, 1 = flipper droit,
 *   2 = tilt gauche, 3 = tilt droit, 4 = tilt haut.
 * On les derive des touches physiques comme sur GBA :
 *   A -> flipper gauche, B -> flipper droit,
 *   SELECT + direction -> tilt, comme dans le jeu original. */

#define KEYINPUT_REG_OFFSET 0x130

/* Relecture du registre KEYINPUT : il faut relire l'etat a chaque frame
 * car le PPU et le jeu y accedent. */
static uint16_t buildKeyInput(void) {
    uint32_t keys = hidKeysHeld();

    /* Circle pad : mêmes directions que le D-Pad (seuil numérique — le
     * GBA n'a que 4 directions ; le D-Pad reste actif). */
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

    /* C-stick (New3DS) : même conversion D-pad que la circle pad. Les bits
     * KEY_CSTICK_* sont déjà dans hidKeysHeld() — hidCstickRead() n'existe
     * pas dans cette libctru (R2 4.5 : « bitmask direct »). */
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

    /* ZL -> B (flipper droit), ZR -> A (flipper gauche) : les flippers
     * accessibles aux index, R2 4.5. Le GBA n'a pas de gâchettes. */
    if (keys & KEY_ZL) {
        keys |= KEY_B;
    }
    if (keys & KEY_ZR) {
        keys |= KEY_A;
    }

    /* Tactile : la version DS se joue au stylet sur l'écran bas — une
     * pression = A (R2 4.5). */
    if (keys & KEY_TOUCH) {
        keys |= KEY_A;
    }

    uint16_t reg = 0x03FF; /* active-low : tout relache */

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

/* --- Cycle de vie ----------------------------------------------------- */
/* Pacer à frameskip (Phase P3) : ancre la simulation à la cadence GBA
 * (59,7275 Hz) même quand le rendu dépasse — voir port/frame_pacer.c. */
static FramePacer sPacer;

/* --- P2 : workers du rasterizer PPU (-DTMC_3DS dans mode1.c) ----------
 * mode1.c compartimente le rendu en chunks de 8 lignes et cree jusqu'a
 * 2 workers (core 1 si quota APT, core 2 si New3DS). Ces deux
 * indicateurs sont declares en local dans mode1.c (~l.3052). */
static bool sCore1Available = false;
static bool sIsNew3DS = false;

bool Platform3DS_IsNew3DS(void) { return sIsNew3DS; }
bool Platform3DS_CanUseCore1(void) { return sCore1Available; }

void Platform_Init(void) {
    Port_FramePacer_Init(&sPacer, 268000000ull); /* svcGetSystemTick = 268 MHz */

    /* P2 : detecter la New3DS + demander un quota de core 1 pour les
     * workers PPU. Candidats {80,70,50,30} repris du TMC : premier quota
     * accepte par APT. Echec total = mode1.c reste mono-thread (valide). */
    APT_CheckNew3DS(&sIsNew3DS);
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
    /* La memoire GBA simulee est en RAM statique : rien a allouer. */
    memset(gIoMem, 0, sizeof(gIoMem));
    /* KEYINPUT (offset 0x130, actif-bas) : 0 = « toutes touches pressées ».
     * Sans cette pose, la frame 1 du jeu voit une frappe fantome
     * universelle (combo SELECT+UP+R armé au boot, écrans « appuyez sur
     * une touche » sautés). Valeur du GBA au repos : 0x03FF. */
    ((uint16_t *)gIoMem)[0x130 >> 1] = 0x03FF;
    memset(gEwram, 0, sizeof(gEwram));
    memset(gIwram, 0, sizeof(gIwram));
    memset(gVram, 0, sizeof(gVram));
    memset(gOamMem, 0, sizeof(gOamMem));
    memset(gBgPltt, 0, sizeof(gBgPltt));
    memset(gObjPltt, 0, sizeof(gObjPltt));

    Port_IntrMain_Reset();

    /* --- PPU vendorise (VirtuaPPU / mode 1) --------------------------------
     *
     * 1. virtuappu_reset() : etat par defaut (tampons de repli +
     *    registres PPUMemory).
     * 2. virtuappu_mode1_bind_gba_memory() : le PPU lit les MEMOIRES GBA
     *    SIMULEES du port (et non ses propres tampons) : c'est la
     *    difference entre un emulateur et un port. Lier une seule fois ici
     *    (modele TMC : Port_PPU_Init), avant toute frame.
     *
     * Un appel quelconque aux symboles virtuappu_* est aussi NECESSAIRE
     * pour le lien : le build utilise --gc-sections, qui ecarte tout ce
     * qui n'est pas atteignable depuis une racine — sans cela,
     * ppu_virtuappu.o et ppu_mode1.o seraient elimines entierement
     * (verifie : c'etait le cas avant cette etape A1 du plan).
     * Le rendu (virtuappu_mode1_render_frame) sera branche dans
     * Platform_PresentFrame() a l'etape A3. */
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

    /* P2 : sortie son NDSP (la chaîne m4a tourne déjà dans le jeu —
     * m4aSoundInit à l'InitGame, mixage par frame via Port_FrameHook).
     * Nul si PORT_AUDIO_ENABLED = 0. */
    PORT_AUDIO_INIT(0 /* pas de fast-forward sur ce port */);

    Platform_UpdateInput();
}

void Platform_Shutdown(void) {
    /* Sortie propre (beta N3DS 2026-11-09 : crash au HOME).
     * 1. joindre les workers PPU (repli VirtuaPPU ; inoffensif sinon) ;
     * 2. démonter le GPU en attendant les commandes en vol (emerald :
     *    « Target deletion waits for queued GPU work before buffers
     *    are freed ») — AVANT le gfxExit() de main_3ds.c. */
    virtuappu_mode1_shutdown_workers();
    Platform3DS_Presenter_Exit();
}

int Platform_PumpServices(void) {
    /* Services plateforme, appele a la fin de chaque frame par
     * Port_FrameHook (game_loop.c) :
     *   1. gspWaitForVBlank() : synchronisation avec l'ecran 3DS —
     *      MAIS seulement si le jeu n'a PAS deja attendu pendant cette
     *      frame via VBlankIntrWait() → port_WaitForNextFrame()
     *      (drapeau sGameWaitedThisFrame). Garantie : AU MOINS UN
     *      blocage VBlank par frame, JAMAIS DEUX.
     *      - jeu qui attend (cas normal : DefaultMainCallback) → ce
     *        saut est Ignore, cadence 59,94 Hz ;
     *      - jeu qui n'attend pas (état sans DISPSTAT_VBLANK_INTR) →
     *        on attend ici : pas de boucle libre a 100 % de CPU.
     *   Un double blocage (les deux) divise la cadence par deux :
     *   c'etait le bug des 24-30 FPS observe sur Azahar.
     *   2. hidScanInput() + Platform_UpdateInput() : etat des touches
     *      pour la frame suivante (le jeu les lira via REG_KEYINPUT) ;
     *   3. aptMainLoop() : evenements APT (menu HOME, mise en veille).
     *      Retourne 0 quand l'application doit se terminer. */
    if (!sGameWaitedThisFrame) {
        gspWaitForVBlank();
    }
    sGameWaitedThisFrame = 0;
    hidScanInput();
    Platform_UpdateInput();
    return aptMainLoop() ? 1 : 0;
}

void Platform_UpdateInput(void) {
    uint16_t reg = buildKeyInput();
    /* KEYINPUT est en lecture seule cote GBA, mais on ecrit la valeur
     * dans gIoMem pour que le jeu la lise. */
    ((uint16_t*)gIoMem)[KEYINPUT_REG_OFFSET >> 1] = reg;
}

void Platform_IncrementFrameCounter(void) {
    gPortFrameCounter++;
}

/* Attente de la frame suivante : appelee par VBlankIntrWait() (bios).
 *
 * Voir aussi Platform_PumpServices() ci-dessus : les deux peuvent
 * bloquer sur le VBlank, mais JAMAIS les deux dans la meme frame
 * (drapeau sGameWaitedThisFrame). Un double blocage divise la cadence
 * par deux (59,94 → 29,97 Hz : symptome observe a 24-30 FPS). */
uint32_t port_WaitForNextFrame(void) {
    /* Frontière de tick du pacer (P3) : décide présentation/saut pour
     * CE tick. Saut → pas de blocage VBlank ici (le sommeil
     * compensatoire garde la simulation au rythme GBA) ; le verdict est
     * relu par Platform_ShouldPresentFrame() dans Port_FrameHook. */
    uint64_t pacerSleepTicks = 0;
    if (!Port_FramePacer_BeginTick(&sPacer, svcGetSystemTick(),
                                   &pacerSleepTicks)) {
        /* Cadence déjà traitée : PumpServices ne doit PAS attendre
         * un second VBlank (règle « un seul blocage par frame »). */
        sGameWaitedThisFrame = 1;
        if (pacerSleepTicks != 0)
            svcSleepThread((s64)pacerSleepTicks * 1000000000ull / 268000000ull);
        return gPortFrameCounter;
    }

    /* Attend le VBlank GPU reel de la 3DS (59,94 Hz).
     *
     * C'est l'equivalent le plus proche du VBlank GBA : meme role
     * (l'horloge de la simulation), meme cadence, et aucune dependance
     * a la frequence du timer systeme qui differe entre old 3DS et
     * new 3DS.
     *
     * gspWaitForVBlank() attend l'evenement GPU de facon bloquante ;
     * le service APT reste donc joignable pendant l'attente.
     *
     * ATTENTION — cette attente doit rester REELLE : le jeu contient de
     * vraies boucles d'attente imbriquees, par exemple gbplayer.c :
     *     for (i = 0; i <= 16; i++) { ...; VBlankIntrWait(); }
     * Une attente "non bloquante" effondrerait ces animations en une
     * seule frame et pourrait faire tourner en rond les boucles qui
     * observent l'avancement des frames. C'est Platform_PumpServices()
     * qui se met en retrait quand le jeu a deja attendu. */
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
        /* TODO (Axe 6) : calibration + conversion vers
         * PINBALL_INPUT_TILT_LEFT / RIGHT / UP.
         * Voir docs/3dbrew/HID_Shared_Memory.md : accelerometre a
         * l'offset 0x108, gyroscope a 0x158. */
    }
}

int Platform_IsGyroEnabled(void) {
    return sGyroEnabled;
}
