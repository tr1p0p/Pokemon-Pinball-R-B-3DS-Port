/*
 * title_layout_3ds.h — the title screen as ONE layout table.
 *
 * TitleLayout_Draw: the table that replaces the vanilla title scene
 * (modeled on FieldSelectLayout_Draw). false = OOM → the presenter keeps
 * its canvas continuation branch.
 */
#ifndef TITLE_LAYOUT_3DS_H
#define TITLE_LAYOUT_3DS_H

#include <citro3d.h>
#include <stdbool.h>

bool TitleLayout_Draw(C3D_RenderTarget *top, C3D_RenderTarget *bot);

#endif /* TITLE_LAYOUT_3DS_H */
