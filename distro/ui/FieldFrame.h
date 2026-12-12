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


// The frame of a text field: the control look's DrawTextControlBorder(), the
// same ring, line, radius and colours as every BTextControl. BTextField and
// BPasswordControl both use it. \a flags are BControlLook flags
// (B_FOCUSED, B_DISABLED, B_INVALID).
void draw_field_frame(BView* view, BRect bounds, uint32 flags);

// How far inside the bounds draw_field_frame() puts the rect it gives the
// control look, on every side (BTextField::GetFrameInsets()).
float field_frame_inset();


}	// namespace BAppearanceKit


#endif	// _R5_FIELD_FRAME_H
