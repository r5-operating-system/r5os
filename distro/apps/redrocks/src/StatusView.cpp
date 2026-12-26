/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The row over the picture.
 */


#include "StatusView.h"

#include <Bitmap.h>
#include <Catalog.h>

#include <math.h>
#include <string.h>

#include <algorithm>

#include <GlassTiles.h>
#include <R5Icons.h>

#include "Canvas.h"
#include "WindowPicture.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StatusView"


namespace {


const float kPictureSide = 28;
	// at most this large, in units at 12 points
const float kGap = 8;


float
font_unit()
{
	return be_plain_font->Size() / 12;
}


BFont
status_font(float size)
{
	BFont font(be_bold_font);
	font.SetSize(roundf(size * font_unit()));
	return font;
}


float
row_height()
{
	return ceilf(kPictureSide * font_unit());
}


uint32
rgb_of(rgb_color colour)
{
	return (uint32)colour.red << 16 | (uint32)colour.green << 8 | colour.blue;
}


}	// namespace


StatusView::StatusView(const GameData& data)
	:
	BView("status", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fData(data),
	fKeys(),
	fPlaying(false)
{
}


void
StatusView::AttachedToWindow()
{
	BView::AttachedToWindow();
	// A real view colour, so app_server erases the row (at alpha 0 on
	// glass) before it draws again; the window makes the view glass.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
StatusView::SetGame(const Progress& game, const bool* keys, bool playing)
{
	bool held[kKeyCount] = {};
	if (keys != NULL)
		std::copy(keys, keys + kKeyCount, held);
	if (playing == fPlaying && game.score == fGame.score
		&& game.keens == fGame.keens && game.shots == fGame.shots
		&& game.pogo == fGame.pogo
		&& std::equal(held, held + kKeyCount, fKeys)
		&& std::equal(game.parts, game.parts + kPartCount, fGame.parts))
		return;
	fGame = game;
	fPlaying = playing;
	std::copy(held, held + kKeyCount, fKeys);
	_MakeItems();
	if (playing) {
		// What a screen reader says; the row shows pictures.
		BString tip(B_TRANSLATE("Score %score%, lives %lives%, "
			"shots %shots%"));
		tip.ReplaceFirst("%score%", BString() << fGame.score);
		tip.ReplaceFirst("%lives%", BString() << fGame.keens);
		tip.ReplaceFirst("%shots%", BString() << fGame.shots);
		SetToolTip(tip.String());
	} else
		SetToolTip((const char*)NULL);
	Invalidate();
}


void
StatusView::_MakeItems()
{
	fItems.clear();
	if (!fPlaying)
		return;
	fItems.push_back({ &fData.sprites[kSpriteWalkRight].picture,
		BString() << fGame.keens, false });
	fItems.push_back({ &fData.tiles[kTileRaygun], BString() << fGame.shots,
		false });
	if (fGame.pogo)
		fItems.push_back({ &fData.tiles[kTilePogo], "", false });
	for (int32 i = 0; i < kPartCount; i++) {
		fItems.push_back({ &fData.tiles[
			(fGame.parts[i] ? kTilePartFound : kTilePartMissing) + i], "",
			!fGame.parts[i] });
	}
	for (int32 i = 0; i < kKeyCount; i++) {
		if (fKeys[i])
			fItems.push_back({ &fData.tiles[kTileKey + i], "", false });
	}
}


float
StatusView::_Width(int32 zoom, const BFont& font) const
{
	const float side = kTilePixels * zoom / r5_sharp_scale();
	float width = 0;
	for (const Item& item : fItems) {
		width += side + kGap * font_unit();
		if (!item.text.IsEmpty())
			width += font.StringWidth(item.text) + kGap * font_unit() / 2;
	}
	return width;
}


int32
StatusView::_Zoom() const
{
	// As large as the row, a whole number of times; smaller when the
	// window is narrow.
	int32 zoom = std::max((int32)1, (int32)floorf(row_height()
		* r5_sharp_scale() / kTilePixels));
	const BFont font = status_font(14);
	const BFont scoreFont = status_font(20);
	const float room = Bounds().Width()
		- scoreFont.StringWidth(BString() << fGame.score)
		- kGap * font_unit();
	while (zoom > 1 && _Width(zoom, font) > room)
		zoom--;
	return zoom;
}


void
StatusView::Draw(BRect updateRect)
{
	if (!fPlaying)
		return;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	SetHighColor(ink);

	const auto text = [&](const BString& string, const BFont& font, float x) {
		font_height height;
		font.GetHeight(&height);
		SetFont(&font);
		DrawString(string, BPoint(x, roundf((Bounds().Height() + 1
			+ height.ascent - height.descent) / 2)));
	};
	text(BString() << fGame.score, status_font(20), 0);

	// The pictures at the right, in the pixels of the screen.
	const float scale = r5_sharp_scale();
	const int32 zoom = _Zoom();
	const int32 side = kTilePixels * zoom;
	const int32 width = (int32)ceilf((Bounds().Width() + 1) * scale);
	const int32 height = (int32)ceilf((Bounds().Height() + 1) * scale);
	BBitmap row(BRect(0, 0, width - 1, height - 1), 0, B_RGBA32);
	if (row.InitCheck() != B_OK)
		return;
	memset(row.Bits(), 0, row.BitsLength());
	const BFont font = status_font(14);
	const int32 gap = (int32)roundf(kGap * font_unit() * scale);
	const int32 top = std::max((int32)0, (height - side) / 2);
	const PanelColours colours = { rgb_of(ui_color(B_PANEL_BACKGROUND_COLOR)),
		rgb_of(ink) };
	int32 x = width - (int32)ceilf(_Width(zoom, font) * scale);
	for (const Item& item : fItems) {
		x += gap;
		const Picture& picture = *item.picture;
		const std::vector<uint32_t> pixels = window_pixels(picture, colours,
			item.faint);
		for (int32 j = 0; j < side && top + j < height; j++) {
			uint32* to = (uint32*)((uint8*)row.Bits()
				+ (top + j) * row.BytesPerRow());
			const int32 line = j / zoom;
			for (int32 i = 0; i < side && line < picture.height; i++) {
				if (x + i < 0 || x + i >= width || i / zoom >= picture.width)
					continue;
				to[x + i] = pixels[line * picture.width + i / zoom];
			}
		}
		x += side;
		if (!item.text.IsEmpty()) {
			x += gap / 2;
			text(item.text, font, x / scale);
			x += (int32)ceilf(font.StringWidth(item.text) * scale);
		}
	}
	GlassTiles::draw_frame(this, &row, scale);
}


void
StatusView::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED
		|| message->what == B_SCREEN_CHANGED)
		Invalidate();
	BView::MessageReceived(message);
}


BSize
StatusView::MinSize()
{
	return BSize(0, row_height());
}


BSize
StatusView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, row_height());
}


BSize
StatusView::PreferredSize()
{
	return BSize(kViewWidth, row_height());
}
