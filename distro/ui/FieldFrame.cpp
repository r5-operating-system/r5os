/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "FieldFrame.h"

#include <ControlLook.h>
#include <InterfaceDefs.h>
#include <View.h>

#include <math.h>


namespace BAppearanceKit {


void
draw_field_frame(BView* view, BRect bounds, bool enabled, bool showHalo,
	rgb_color border)
{
	float u = be_plain_font->Size() / 12.0f;
	float radius = 4.0f * u;
	float ring = floorf(2.0f * u + 0.5f);
	BRect field = bounds.InsetByCopy(ring, ring);

	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
	if (showHalo) {
		rgb_color halo = ui_color(B_STATUS_BAR_COLOR);
		halo.alpha = 56;
		view->SetHighColor(halo);
		view->SetPenSize(ring);
		BRect haloRect = bounds.InsetByCopy(ring / 2, ring / 2);
		view->StrokeRoundRect(haloRect, radius + ring / 2, radius + ring / 2);
		view->SetPenSize(1.0f);
	}

	// An alpha fill left the rounded rect translucent, so only the text
	// view's own white showed. The field is an opaque document colour.
	rgb_color bg = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color fill = enabled ? bg : mix_color(bg,
		ui_color(B_PANEL_BACKGROUND_COLOR), 128);
	fill.alpha = 255;
	view->SetDrawingMode(B_OP_COPY);
	view->SetHighColor(fill);
	view->FillRoundRect(field, radius, radius);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);

	view->SetHighColor(0, 0, 0, 20);
	view->StrokeLine(BPoint(field.left + radius, field.top + 1),
		BPoint(field.right - radius, field.top + 1));

	view->SetHighColor(border);
	view->StrokeRoundRect(field, radius, radius);
	view->SetDrawingMode(B_OP_COPY);
}


}	// namespace BAppearanceKit
