/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "NowPlayingView.h"

#include <Bitmap.h>
#include <R5Icons.h>
#include <Themes.h>

#include <algorithm>
#include <math.h>

#include "TransportButton.h"


// At font size 12 (docs/design/mediaplayer-mockup)
static const float kSide = 12;
static const float kBottom = 4;
static const float kPicture = 84;
static const float kIcon = 64;
static const float kGap = 14;
static const float kTitleLine = 21;
static const float kLine = 18;


/*!	Makes the corners of the picture in the middle of the bitmap round: how
	much of a pixel is outside the arc goes from its alpha.
*/
static void
round_corners(BBitmap* bitmap, float width, float height, float radius)
{
	if (radius <= 0)
		return;
	const int32 side = bitmap->Bounds().IntegerWidth() + 1;
	const float left = (side - width) / 2;
	const float top = (side - height) / 2;
	for (int32 y = 0; y < side; y++) {
		uint8* pixel = (uint8*)bitmap->Bits() + y * bitmap->BytesPerRow();
		for (int32 x = 0; x < side; x++, pixel += 4) {
			const float middleX = x + 0.5f - left;
			const float middleY = y + 0.5f - top;
			const float dx = radius - std::min(middleX, width - middleX);
			const float dy = radius - std::min(middleY, height - middleY);
			if (dx <= 0 || dy <= 0)
				continue;
			const float inside = radius + 0.5f - sqrtf(dx * dx + dy * dy);
			pixel[3] = (uint8)(pixel[3]
				* std::max(0.0f, std::min(1.0f, inside)));
		}
	}
}


BBitmap*
make_cover_picture(const BBitmap* cover, float side)
{
	BBitmap* picture = r5_bitmap_icon_scaled(cover, side);
	if (picture == NULL)
		return NULL;
	const float radius = BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CARD);
	// The cover came from r5_bitmap_icon_scaled() too: a square, clear
	// beside a picture that is not.
	const float scale = r5_sharp_scale();
	const float sharpSide = floorf(side * scale);
	BBitmap* sharp = scale > 1 ? r5_bitmap_icon_scaled(cover, sharpSide)
		: NULL;
	float width = 1;
	float height = 1;
	const int32 last = cover->Bounds().IntegerWidth();
	const uint8* bits = (const uint8*)cover->Bits();
	const int32 middle = (last + 1) / 2;
	int32 clear = 0;
	while (clear < middle
		&& bits[middle * cover->BytesPerRow() + clear * 4 + 3] < 128) {
		clear++;
	}
	width = 1 - 2.0f * clear / (last + 1);
	clear = 0;
	while (clear < middle
		&& bits[clear * cover->BytesPerRow() + middle * 4 + 3] < 128) {
		clear++;
	}
	height = 1 - 2.0f * clear / (last + 1);
	round_corners(picture, width * side, height * side, radius);
	if (sharp != NULL) {
		round_corners(sharp, width * sharpSide, height * sharpSide,
			radius * scale);
	}
	r5_bitmap_set_sharp(picture, sharp);
	return picture;
}


NowPlayingView::NowPlayingView()
	:
	BView("now playing", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fCover(NULL),
	fPicture(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


NowPlayingView::~NowPlayingView()
{
	delete fCover;
	delete fPicture;
}


void
NowPlayingView::Draw(BRect updateRect)
{
	(void)updateRect;
	const float side = player_pixels(kSide);
	const float place = player_pixels(kPicture);
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	float x = side;
	if (fPicture != NULL) {
		const float size = fPicture->Bounds().Width() + 1;
		const float inset = floorf((place - size) / 2);
		DrawBitmap(fPicture, BPoint(side + inset, side + inset));
		x += place + player_pixels(kGap);
	}

	const BString& second = fNote.IsEmpty() ? fLine : fNote;
	const float titleLine = player_pixels(kTitleLine);
	const float line = player_pixels(kLine);
	const float room = Bounds().Width() + 1 - side - x;
	const rgb_color ink = player_ink(this);
	float y = side + roundf((place - titleLine
		- (second.IsEmpty() ? 0 : line)) / 2);

	BFont font(be_bold_font);
	font.SetSize(be_plain_font->Size() * 1.25f);
	BString text(fTitle);
	font.TruncateString(&text, B_TRUNCATE_END, room);
	font_height metrics;
	font.GetHeight(&metrics);
	SetFont(&font);
	SetHighColor(ink);
	DrawString(text, BPoint(x, y + roundf((titleLine + metrics.ascent
		- metrics.descent) / 2)));
	y += titleLine;

	if (!second.IsEmpty()) {
		text = second;
		be_plain_font->TruncateString(&text, B_TRUNCATE_END, room);
		be_plain_font->GetHeight(&metrics);
		SetFont(be_plain_font);
		SetHighColor(ink.red, ink.green, ink.blue, 190);
		DrawString(text, BPoint(x, y + roundf((line + metrics.ascent
			- metrics.descent) / 2)));
	}
	PopState();
}


void
NowPlayingView::MessageReceived(BMessage* message)
{
	// The corners of the cover follow the theme.
	if (message->what == B_COLORS_UPDATED)
		_MakePicture();
	BView::MessageReceived(message);
}


void
NowPlayingView::SetTo(const char* title, const char* line, const char* path)
{
	fTitle = title;
	fLine = line;
	fPath = path;
	delete fCover;
	fCover = NULL;
	_MakePicture();
}


void
NowPlayingView::SetCover(BBitmap* cover)
{
	delete fCover;
	fCover = cover;
	_MakePicture();
}


void
NowPlayingView::SetNote(const char* note)
{
	fNote = note;
	Invalidate();
}


void
NowPlayingView::SetMessage(const char* message)
{
	SetTo(message, "", NULL);
}


float
NowPlayingView::Height()
{
	return player_pixels(kSide) + player_pixels(kPicture)
		+ player_pixels(kBottom);
}


void
NowPlayingView::_MakePicture()
{
	delete fPicture;
	fPicture = NULL;
	if (fCover != NULL)
		fPicture = make_cover_picture(fCover, player_pixels(kPicture));
	if (fPicture == NULL && !fPath.IsEmpty())
		fPicture = r5_file_icon_bitmap(fPath, player_pixels(kIcon));
	if (fPicture == NULL)
		fPicture = r5_mime_icon_bitmap("audio", player_pixels(kIcon));
	Invalidate();
}
