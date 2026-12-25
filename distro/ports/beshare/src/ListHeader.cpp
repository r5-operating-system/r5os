/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include <stdio.h>
#include <interface/GroupLayout.h>
#include <interface/LayoutBuilder.h>

#include "ListHeader.h"

namespace beshare {


ListHeader::ListHeader(const char* title)
	:
	BGroupView(B_HORIZONTAL, 0.0f)
{
	const float unit = be_plain_font->Size() / 12.0f;

	fTitle = new BStringView("title", title);
	fTitle->SetFont(be_bold_font);
	fCount = new BStringView("count", "0");

	BLayoutBuilder::Group<>(GroupLayout())
		.SetInsets(roundf(10.0f * unit), roundf(5.0f * unit),
			roundf(10.0f * unit), roundf(5.0f * unit))
		.Add(fTitle)
		.AddGlue()
		.Add(fCount);
}


void
ListHeader::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	UpdateColors();
}


void
ListHeader::MessageReceived(BMessage* msg)
{
	if (msg->what == B_COLORS_UPDATED)
		UpdateColors();
	BGroupView::MessageReceived(msg);
}


void
ListHeader::UpdateColors()
{
	const rgb_color back = ui_color(B_LIST_BACKGROUND_COLOR);
	const rgb_color text = ui_color(B_LIST_ITEM_TEXT_COLOR);
	BView* views[] = {this, fTitle, fCount};
	for (size_t i = 0; i < sizeof(views) / sizeof(views[0]); i++) {
		views[i]->SetViewColor(back);
		views[i]->SetLowColor(back);
		views[i]->SetHighColor((views[i] == fCount) ? mix_color(back, text, 150) : text);
		views[i]->Invalidate();
	}
}


void
ListHeader::SetCount(int32 count)
{
	char temp[32];
	snprintf(temp, sizeof(temp), "%li", (long int) count);
	fCount->SetText(temp); // does nothing when the text stays the same
}


} // namespace beshare
