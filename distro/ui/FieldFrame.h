/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Internal to libr5ui. Not installed and not a public call.
 */
#ifndef _R5_FIELD_FRAME_H
#define _R5_FIELD_FRAME_H


#include <GraphicsDefs.h>
#include <Rect.h>


class BView;


namespace BAppearanceKit {


// The halo, the fill and the stroke of a text field. BTextField and
// BPasswordControl both use it. The caller chooses the stroke colour
// and whether the focus halo is drawn.
void draw_field_frame(BView* view, BRect bounds, bool enabled, bool showHalo,
	rgb_color border);


}	// namespace BAppearanceKit


#endif	// _R5_FIELD_FRAME_H
