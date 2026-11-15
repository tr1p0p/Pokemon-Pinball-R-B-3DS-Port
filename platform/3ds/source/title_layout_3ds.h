/*
 * title_layout_3ds.h — lane R3a deliverable 1: EXIT row of the title menu,
 * + the whole title screen as ONE layout table.
 *
 * The game (patches.json → src/titlescreen.c, gate PORT_R3_TITLE_EXIT)
 * calls two hooks:
 *   - Port_TitleExitInput(): A/START pressed on the EXIT row;
 *   - Port_TitleExitDraw()  : while the menu box is open.
 *
 * These hooks run during the game logic, OUTSIDE the C3D frame:
 * they therefore never touch C2D/citro2d, they only set the state
 * {visible, y} that presenter_3ds.c consumes (Port_TitleExitTake).
 * The y is a CANVAS LINE (256×448): it is the line where the table places
 * the EXIT row (layouts.c TitleExitLayout), plus TITLE_EXIT_Y 176 — the
 * presenter picks the top/bottom screen based on that y.
 *
 * TitleLayout_Draw: the table that replaces the vanilla title scene
 * (modeled on FieldSelectLayout_Draw). false = OOM → the presenter keeps
 * its canvas continuation branch.
 */
#ifndef TITLE_LAYOUT_3DS_H
#define TITLE_LAYOUT_3DS_H

#include <citro3d.h>
#include <stdbool.h>

/* A/START on the EXIT row (key already consumed by the game). */
void Port_TitleExitInput(void);

/* Sets the draw state {visible, y} — called by RenderTitleMenu*. */
void Port_TitleExitDraw(void);

/* Presenter: read + acknowledge. Returns 1 and writes *y if the word
 * EXIT must be drawn this frame (*y = canvas line). */
int Port_TitleExitTake(int *y);

/* Lane R7: 1 if a clean exit was requested (no SRAM write here). */
int Port_TitleExitRequested(void);

/*
 * Composes the title screen (table layouts.c sTitleLayout/TitleExitLayout)
 * on both targets, in place of the vanilla scene — as in
 * PortRenderBegin (ppu.c L1113) a layout replaces the whole scene.
 * false = OOM → the presenter falls back to its canvas branch.
 */
bool TitleLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

#endif /* TITLE_LAYOUT_3DS_H */
