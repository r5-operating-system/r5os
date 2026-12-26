/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The round picture of a person, and the rows of the list.
 */


#include "PersonPicture.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <Window.h>

#include <R5UI.h>

#include <math.h>

#include "MrPeeps.h"
#include "PersonFields.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PersonPicture"


static const float kCardSide = 62;
static const float kRowSide = 24;


float
px(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


// The first letter on a round plate.
static void
draw_letter(BView* view, BRect circle, const char* name, rgb_color plate)
{
	view->SetHighColor(plate);
	r5_fill_ellipse(view, circle);
	const BString letter(initial_of(name).c_str());
	BFont font(be_bold_font);
	font.SetSize(circle.Height() * 0.42f);
	font_height height;
	font.GetHeight(&height);
	view->PushState();
	view->SetFont(&font);
	view->SetDrawingMode(B_OP_OVER);
	view->SetHighColor(r5_label_color_on(plate));
	view->DrawString(letter, BPoint(
		circle.left + (circle.Width() - font.StringWidth(letter)) / 2,
		circle.top + (circle.Height() + height.ascent - height.descent) / 2));
	view->PopState();
}


// #pragma mark - PersonItem


PersonItem::PersonItem(const char* name, int32 person)
	:
	fName(name),
	fPerson(person)
{
}


void
PersonItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);
	SetHeight(px(kRowSide + 14));
}


void
PersonItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	// The colours of BSummaryListView, which R5's other lists have.
	const rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	const rgb_color fill = IsSelected()
		? accent : ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	const rgb_color text = IsSelected()
		? r5_label_color_on(accent) : ui_color(B_DOCUMENT_TEXT_COLOR);
	owner->PushState();
	owner->SetHighColor(fill);
	owner->FillRect(frame);
	owner->SetHighColor(mix_color(fill, text, 28));
	owner->StrokeLine(frame.LeftBottom(), frame.RightBottom());

	const float side = px(kRowSide);
	const float top = frame.top + floorf((frame.Height() - side) / 2);
	const BRect circle(frame.left + px(10), top, frame.left + px(10) + side,
		top + side);
	draw_letter(owner, circle, fName,
		IsSelected() ? mix_color(accent, text, 60) : accent);

	BFont font(be_plain_font);
	font_height height;
	font.GetHeight(&height);
	const float left = circle.right + px(9);
	BString name(fName);
	font.TruncateString(&name, B_TRUNCATE_END, frame.right - px(6) - left);
	owner->SetFont(&font);
	owner->SetDrawingMode(B_OP_OVER);
	owner->SetHighColor(text);
	owner->DrawString(name, BPoint(left, roundf(frame.top
		+ (frame.Height() + height.ascent - height.descent) / 2)));
	owner->PopState();
}


// #pragma mark - PersonPicture


PersonPicture::PersonPicture(const char* name, BBitmap* picture)
	:
	BView("picture", B_WILL_DRAW | B_TRANSPARENT_BACKGROUND),
	fName(name),
	fRound(NULL)
{
	const float side = px(kCardSide);
	SetViewColor(B_TRANSPARENT_COLOR);
	if (picture != NULL)
		fRound = r5_account_picture_round(picture, side + 1);
	delete picture;
	SetExplicitSize(BSize(side, side));
	SetToolTip(B_TRANSLATE("Drop a picture here"));
}


PersonPicture::~PersonPicture()
{
	delete fRound;
}


void
PersonPicture::Draw(BRect updateRect)
{
	if (fRound == NULL) {
		draw_letter(this, Bounds(), fName, ui_color(B_STATUS_BAR_COLOR));
		return;
	}
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	DrawBitmap(fRound, B_ORIGIN);
}


void
PersonPicture::MessageReceived(BMessage* message)
{
	entry_ref ref;
	if (message->WasDropped() && message->FindRef("refs", &ref) == B_OK) {
		BMessage picture(kMsgPhotoFile);
		picture.AddRef("refs", &ref);
		Window()->PostMessage(&picture);
		return;
	}
	BView::MessageReceived(message);
}
