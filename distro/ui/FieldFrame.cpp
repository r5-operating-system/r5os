/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "FieldFrame.h"

#include <ControlLook.h>
#include <InterfaceDefs.h>
#include <View.h>

#include <math.h>

#include "R5ModernStyle.h"


namespace BAppearanceKit {


float
field_frame_inset()
{
	// The focus ring is 2 mockup pixels; the control look draws its outer
	// pixel inside the rect it is given.
	float u = be_plain_font->Size() / 12.0f;
	return floorf(2.0f * u + 0.5f) - 1;
}


void
draw_field_frame(BView* view, BRect bounds, uint32 flags)
{
	// The field is 2 mockup pixels inside the bounds. The control look draws
	// the frame of every text field, BTextControl's too: the ring on the
	// outer pixel of the rect it is given, the line and the face inside it
	// (w39: our own strokes left paler corners and a gap in the halo).
	float inset = field_frame_inset();
	float ring = inset + 1;
	BRect frame = bounds.InsetByCopy(inset, inset);

	view->PushState();
	if (be_control_look == NULL || !r5ui_modern_controls()) {
		// Haiku's look and R5's square look draw only the frame: the inside
		// is the document colour, as in a BTextControl.
		rgb_color fill = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		if ((flags & BControlLook::B_DISABLED) != 0) {
			fill = mix_color(fill, ui_color(B_PANEL_BACKGROUND_COLOR), 128);
		}
		fill.alpha = 255;
		view->SetDrawingMode(B_OP_COPY);
		view->SetHighColor(fill);
		view->FillRect(bounds.InsetByCopy(ring, ring));
	}
	if (be_control_look != NULL) {
		be_control_look->DrawTextControlBorder(view, frame, bounds,
			ui_color(B_PANEL_BACKGROUND_COLOR), flags);
	}
	view->PopState();
}


}	// namespace BAppearanceKit
