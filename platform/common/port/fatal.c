/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Fatal error handling for the port layer.
 */

#include "port/fatal.h"

#include <stdio.h>
#include <stdlib.h>

static void default_fatal_handler(const char* message) {
    if (message != NULL) {
        fprintf(stderr, "[pinball] FATAL ERROR: %s\n", message);
    } else {
        fprintf(stderr, "[pinball] FATAL ERROR\n");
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
    /* The default handler does not return; if a custom handler did,
     * make sure we do not continue with an inconsistent state. */
    abort();
}
