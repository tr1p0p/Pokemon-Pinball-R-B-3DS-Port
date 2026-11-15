/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Fatal errors: the port layer has no debug display of its own, so game
 * aborts are centralized here. Each platform installs its own port via
 * port_SetFatalHandler.
 */

#ifndef PINBALL_PORT_FATAL_H
#define PINBALL_PORT_FATAL_H

#ifdef __cplusplus
extern "C" {
#endif

/* Called by the port layer on an unrecoverable error (invalid GBA memory
 * address, assertion, ...). Never supposed to return. */
void port_FatalError(const char* message);

/* The platform installs its own handler (on-screen display, logging, etc.).
 * By default the message is written to stderr and the program stops. */
typedef void (*PortFatalHandler)(const char* message);
void port_SetFatalHandler(PortFatalHandler handler);

#ifdef __cplusplus
}
#endif

#endif /* PINBALL_PORT_FATAL_H */
