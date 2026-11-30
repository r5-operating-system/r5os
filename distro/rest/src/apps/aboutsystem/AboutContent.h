/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Shared What's new, Credits and License info builders for About R5
 * (standalone AboutSystem and Settings add-ons).
 */
#ifndef R5_ABOUT_CONTENT_H
#define R5_ABOUT_CONTENT_H


#include <GraphicsDefs.h>


class BTextView;
class HyperTextView;


namespace R5About {


struct TextColors {
	rgb_color	text;
	rgb_color	link;
	rgb_color	orange;
	rgb_color	green;
	rgb_color	yellow;
	rgb_color	red;
	rgb_color	blue;
};


TextColors	DefaultColors();
void		UpdateTextViewColors(BTextView* view, const TextColors& oldColors,
				const TextColors& newColors);

void		FillWhatsNew(HyperTextView* view, const TextColors& colors);
void		FillCredits(HyperTextView* view, const TextColors& colors,
				bool settingsIntro, bool includeCopyrights);
void		FillLicenses(HyperTextView* view, const TextColors& colors);


}	// namespace R5About


#endif
