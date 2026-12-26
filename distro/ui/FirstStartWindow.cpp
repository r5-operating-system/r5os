/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "FirstStartWindow.h"

#include "ActionCard.h"
#include "Note.h"
#include "PageHeader.h"
#include "WindowEffects.h"

#include <Bitmap.h>
#include <Button.h>
#include <Font.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <image.h>

#include <R5Icons.h>

#include <math.h>

#include <algorithm>


namespace BAppearanceKit {


static const uint32 kMsgCancel = '_fsc';
static const float kCardWidth = 440;
static const int32 kItemsBelow = 2;
	// the note and the row with Cancel


struct BFirstStartWindow::Data {
	BGroupLayout*	layout;
	BNote*			note;
	BButton*		cancel;
};


// A size for a font size of 13, in the font in use.
static float
scaled(float size)
{
	return roundf(be_plain_font->Size() / 13 * size);
}


static BBitmap*
program_icon(float side)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		if (info.type == B_APP_IMAGE)
			return r5_file_icon_bitmap(info.name, side);
	}
	return NULL;
}


BFirstStartWindow::BFirstStartWindow(const char* windowTitle,
	const char* title, const char* subtitle, const char* cancelLabel)
	:
	BWindow(BRect(0, 0, 520, 260), windowTitle, B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_ASYNCHRONOUS_CONTROLS
			| B_AUTO_UPDATE_SIZE_LIMITS),
	fData(new Data)
{
	set_window_glass(this, true);

	BPageHeader* header = new BPageHeader("header");
	header->SetTitle(title);
	header->SetSubtitle(subtitle);
	BBitmap* icon = program_icon(scaled(48));
	if (icon != NULL)
		header->SetIcon(icon);
	delete icon;

	fData->note = new BNote("");
	fData->note->Hide();
	fData->cancel = new BButton("cancel", cancelLabel,
		new BMessage(kMsgCancel));
	fData->layout = new BGroupLayout(B_VERTICAL, B_USE_DEFAULT_SPACING);
	SetLayout(fData->layout);
	// SetLayout() alone keeps a fixed light color, also in the dark theme.
	fData->layout->Owner()->AdoptSystemColors();
	BLayoutBuilder::Group<>(fData->layout)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(header)
		.Add(fData->note)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fData->cancel)
			.End();

	FitHeight();
	CenterOnScreen();
}


BFirstStartWindow::~BFirstStartWindow()
{
	delete fData;
}


BActionCard*
BFirstStartWindow::AddCard(const char* name, const char* title,
	const char* summary, const char* iconType, BMessage* message)
{
	BActionCard* card = new BActionCard(name, message);
	card->SetTitle(title);
	card->SetSummary(summary);
	card->SetExplicitMinSize(BSize(std::max(kCardWidth, scaled(kCardWidth)),
		B_SIZE_UNSET));
	// The card keeps room for an icon at the left, of the size it draws.
	BBitmap* icon = r5_mime_icon_bitmap(iconType, scaled(44));
	if (icon != NULL)
		card->SetIcon(icon);
	delete icon;
	AddView(card);
	return card;
}


void
BFirstStartWindow::AddView(BView* view)
{
	fData->layout->AddView(fData->layout->CountItems() - kItemsBelow, view);
	FitHeight();
	if (IsHidden())
		CenterOnScreen();
}


void
BFirstStartWindow::SetNote(const char* text)
{
	const bool show = text != NULL && text[0] != '\0';
	BNote* note = fData->note;
	if (show)
		note->SetText(text);
	if (show && note->IsHidden(note))
		note->Show();
	else if (!show && !note->IsHidden(note))
		note->Hide();
	FitHeight();
}


void
BFirstStartWindow::SetCancelEnabled(bool enabled)
{
	fData->cancel->SetEnabled(enabled);
}


void
BFirstStartWindow::FitHeight()
{
	// The person cannot resize the window; it follows its layout, so that
	// Cancel stays inside when a view comes or goes.
	BLayout* layout = fData->layout;
	const float width = std::max(Bounds().Width(), layout->MinSize().width);
	float height = layout->PreferredSize().height;
	if (layout->HasHeightForWidth()) {
		float minimum;
		float maximum;
		layout->GetHeightForWidth(width, &minimum, &maximum, &height);
	}
	height = ceilf(std::max(height, layout->MinSize().height));
	if (height > 0 && (fabsf(Bounds().Height() - height) >= 1
			|| Bounds().Width() < width))
		ResizeTo(width, height);
}


void
BFirstStartWindow::MessageReceived(BMessage* message)
{
	if (message->what == kMsgCancel)
		PostMessage(B_QUIT_REQUESTED);
	else
		BWindow::MessageReceived(message);
}


void
BFirstStartWindow::_ReservedFirstStartWindow1()
{
}


void
BFirstStartWindow::_ReservedFirstStartWindow2()
{
}


void
BFirstStartWindow::_ReservedFirstStartWindow3()
{
}


void
BFirstStartWindow::_ReservedFirstStartWindow4()
{
}


}	// namespace BAppearanceKit
