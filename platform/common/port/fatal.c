/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Gestion des erreurs fatales de la couche port.
 */

#include "port/fatal.h"

#include <stdio.h>
#include <stdlib.h>

static void default_fatal_handler(const char* message) {
    if (message != NULL) {
        fprintf(stderr, "[pinball] ERREUR FATALE: %s\n", message);
    } else {
        fprintf(stderr, "[pinball] ERREUR FATALE\n");
    }
    fflush(stderr);
    abort();
}

static PortFatalHandler gFatalHandler = default_fatal_handler;

void port_SetFatalHandler(PortFatalHandler handler) {
    gFatalHandler = (handler != NULL) ? handler : default_fatal_handler;
}

void port_FatalError(const char* message) {
    gFatalHandler(message);
    /* Le gestionnaire par défaut ne revient pas ; si un gestionnaire
     * personnalisé l'a fait, on s'assure de ne pas continuer avec un
     * état incohérent. */
    abort();
}
