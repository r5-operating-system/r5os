/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CardDrawing.h"

#include <Font.h>
#include <InterfaceDefs.h>
#include <View.h>


namespace BAppearanceKit {


rgb_color
r5ui_card_face()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (!panel.IsLight())
		return mix_color(panel, make_color(255, 255, 255), 14);
	return ui_color(B_DOCUMENT_BACKGROUND_COLOR);
}


rgb_color
r5ui_card_backdrop(const BView* card)
{
	rgb_color backdrop = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (card != NULL && card->Parent() != NULL) {
		rgb_color parentColor = card->Parent()->ViewColor();
		if (parentColor.alpha > 0)
			backdrop = parentColor;
	}
	return backdrop;
}


int32
r5ui_wrap_text(const char* text, const BFont& font, float width,
	BString* lines, int32 maxLines)
{
	if (text == NULL || text[0] == '\0' || lines == NULL || maxLines <= 0)
		return 0;
	int32 count = 0;
	BString rest(text);
	while (rest.Length() > 0 && count < maxLines) {
		BString line;
		while (rest.Length() > 0) {
			int32 cut = rest.FindFirst(' ');
			BString word(rest);
			if (cut >= 0)
				word.Truncate(cut);
			BString next(line);
			if (next.Length() > 0)
				next << ' ';
			next << word;
			if (line.Length() > 0 && font.StringWidth(next.String()) > width)
				break;
			line = next;
			if (cut < 0)
				rest = "";
			else
				rest.Remove(0, cut + 1);
		}
		if (count == maxLines - 1 && rest.Length() > 0) {
			line << ' ' << rest;
			rest = "";
		}
		if (font.StringWidth(line.String()) > width)
			font.TruncateString(&line, B_TRUNCATE_END, width);
		lines[count++] = line;
	}
	return count;
}


}	// namespace BAppearanceKit
