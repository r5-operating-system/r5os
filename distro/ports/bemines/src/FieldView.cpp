/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of BeMines.
 */


#include "FieldView.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Window.h>

#include <GlassTiles.h>
#include <R5Icons.h>
#include <Themes.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <new>

#include "MineGame.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FieldView"


namespace {


const uint32 kMsgFrame = 'bmfr';

const bigtime_t kFrame = 25000;
const bigtime_t kRippleLength = 350000;
const bigtime_t kFadeLength = 190000;
	// as BestTimesCard, which shows its list after it
const float kMaxSide = 96;
const float kPart = 1.0f / 64;
	// more on the size of a scaled frame, so that app_server rounds it to
	// the pixels it has (as Patience's table)


float
font_unit()
{
	return be_plain_font->Size() / 12;
}


// `over` on `under`, both straight B_RGBA32.
uint32
blend_over(uint32 under, uint32 over)
{
	const uint32 overAlpha = over >> 24;
	const uint32 underAlpha = under >> 24;
	if (overAlpha == 255 || underAlpha == 0)
		return over;
	if (overAlpha == 0)
		return under;
	const uint32 rest = underAlpha * (255 - overAlpha);
	const uint32 sum = overAlpha * 255 + rest;
	uint32 result = ((sum + 127) / 255) << 24;
	for (int32 shift = 0; shift < 24; shift += 8) {
		const uint32 value = ((over >> shift) & 0xff) * overAlpha * 255
			+ ((under >> shift) & 0xff) * rest;
		result |= ((value + sum / 2) / sum) << shift;
	}
	return result;
}


}	// namespace


FieldView::FieldView(FieldListener* listener, TileSet& tiles)
	:
	BView("field", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE),
	fListener(listener),
	fTiles(tiles),
	fGame(NULL),
	fColumns(0),
	fRows(0),
	fScale(1),
	fSide(1),
	fLeft(0),
	fTop(0),
	fBuffer(NULL),
	fButtons(0),
	fModifiers(0),
	fHeldX(0),
	fHeldY(0),
	fHeldReach(-1),
	fPaused(false),
	fMarking(false),
	fShowMines(false),
	fCursorShown(false),
	fCursorX(0),
	fCursorY(0),
	fRippleStart(0),
	fFade(1),
	fFadeFrom(1),
	fFadeTo(1),
	fFadeStart(0),
	fFrames(NULL)
{
}


FieldView::~FieldView()
{
	delete fFrames;
	delete fBuffer;
}


void
FieldView::SetGame(const MineGame* game)
{
	fGame = game;
	fRippleStart = 0;
	fButtons = 0;
	fHeldReach = -1;
	fCursorX = std::min(fCursorX, game->Width() - 1);
	fCursorY = std::min(fCursorY, game->Height() - 1);
	if (game->Width() != fColumns || game->Height() != fRows) {
		fColumns = game->Width();
		fRows = game->Height();
		_Layout();
	} else
		Sync(false);
}


void
FieldView::Sync(bool ripple)
{
	if (fGame == NULL || fShown.empty())
		return;
	if (ripple && fGame->IsLost()) {
		fRippleStart = system_time();
		_ShowTiles(0);
		_StartFrames();
		return;
	}
	fRippleStart = 0;
	_ShowTiles(-1);
}


void
FieldView::TilesChanged()
{
	_Layout();
}


void
FieldView::SetPaused(bool paused)
{
	if (paused == fPaused)
		return;
	fPaused = paused;
	if (paused) {
		fButtons = 0;
		fHeldReach = -1;
	}
	Sync(false);
	Invalidate();
}


void
FieldView::SetMarking(bool marking)
{
	fMarking = marking;
}


void
FieldView::SetShowMines(bool show)
{
	fShowMines = show;
	Sync(false);
}


void
FieldView::Fade(bool out)
{
	fFadeFrom = fFade;
	fFadeTo = out ? 0 : 1;
	fFadeStart = system_time();
	_StartFrames();
}


void
FieldView::MoveCursor(int32 dx, int32 dy)
{
	if (fGame == NULL || fPaused)
		return;
	Invalidate(_TileFrame(fCursorX, fCursorY).InsetByCopy(-4, -4));
	if (fCursorShown) {
		fCursorX = std::max((int32)0, std::min(fCursorX + dx, fColumns - 1));
		fCursorY = std::max((int32)0, std::min(fCursorY + dy, fRows - 1));
	}
	fCursorShown = true;
	Invalidate(_TileFrame(fCursorX, fCursorY).InsetByCopy(-4, -4));
}


bool
FieldView::GetCursor(int32& x, int32& y)
{
	if (!fCursorShown) {
		MoveCursor(0, 0);
		return false;
	}
	x = fCursorX;
	y = fCursorY;
	return true;
}


BSize
FieldView::SizeFor(float side) const
{
	const float padding = 2 * _Padding();
	return BSize(ceilf(fColumns * side + padding) - 1,
		ceilf(fRows * side + padding) - 1);
}


float
FieldView::Side() const
{
	return fSide / fScale;
}


void
FieldView::AttachedToWindow()
{
	BView::AttachedToWindow();
	// A real view colour, so app_server erases the field (at alpha 0 on
	// glass) before it draws; the window makes the view glass.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	_Layout();
}


void
FieldView::Draw(BRect updateRect)
{
	// After a resize this can come before FrameResized().
	const float scale = r5_sharp_scale();
	if (fScale != scale || (fBuffer != NULL && fBuffer->Bounds().Size()
			!= BSize(floorf((Bounds().Width() + 1) * scale) - 1,
				floorf((Bounds().Height() + 1) * scale) - 1)))
		_Layout();
	if (fBuffer == NULL)
		return;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	if (fScale == 1)
		DrawBitmap(fBuffer, updateRect, updateRect);
	else {
		const BRect bounds = fBuffer->Bounds();
		const uint32 flags = Flags();
		SetFlags(flags | B_SUBPIXEL_PRECISE);
		DrawBitmap(fBuffer, bounds, BRect(0, 0,
			(bounds.Width() + 1 + kPart) / fScale - 1,
			(bounds.Height() + 1 + kPart) / fScale - 1));
		SetFlags(flags);
	}
	if (fFade < 1)
		return;
	if (fPaused)
		_DrawPause();
	else if (fCursorShown && IsFocus())
		_DrawCursor();
}


void
FieldView::FrameResized(float width, float height)
{
	_Layout();
	BView::FrameResized(width, height);
}


void
FieldView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFrame:
			_NextFrame();
			break;
		case B_COLORS_UPDATED:
		case B_FONTS_UPDATED:
			_Layout();
			BView::MessageReceived(message);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}


void
FieldView::MouseDown(BPoint where)
{
	if (fGame == NULL || fFadeTo < 1)
		return;
	MakeFocus(true);
	if (fPaused) {
		fListener->FieldResume();
		return;
	}
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	int32 keys = 0;
	BMessage* message = Window()->CurrentMessage();
	if (message != NULL) {
		message->FindInt32("buttons", &buttons);
		message->FindInt32("modifiers", &keys);
	}
	int32 x;
	int32 y;
	if (fGame->IsOver() || (fButtons == 0 && !_TileAt(where, x, y)))
		return;

	if (fCursorShown) {
		fCursorShown = false;
		Invalidate(_TileFrame(fCursorX, fCursorY).InsetByCopy(-4, -4));
	}
	if (fButtons == 0) {
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
		fModifiers = keys;
		fListener->FieldHeld(true);
	}
	// A second button joins the first.
	fButtons |= buttons;
	MouseMoved(where, B_INSIDE_VIEW, NULL);
}


void
FieldView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	(void)transit;
	(void)dragMessage;
	if (fButtons == 0)
		return;
	const uint32 kBoth = B_PRIMARY_MOUSE_BUTTON | B_SECONDARY_MOUSE_BUTTON;
	const bool around = (fButtons & kBoth) == kBoth
		|| (fButtons & B_TERTIARY_MOUSE_BUTTON) != 0
		|| ((fButtons & B_PRIMARY_MOUSE_BUTTON) != 0
			&& (fModifiers & (B_SHIFT_KEY | B_COMMAND_KEY)) != 0);
	int32 x;
	int32 y;
	if (_TileAt(where, x, y))
		_SetHeld(x, y, around ? 1 : 0);
	else
		_SetHeld(0, 0, -1);
}


void
FieldView::MouseUp(BPoint where)
{
	if (fButtons == 0)
		return;
	const uint32 buttons = fButtons;
	fButtons = 0;
	_SetHeld(0, 0, -1);
	fListener->FieldHeld(false);

	int32 x;
	int32 y;
	if (!_TileAt(where, x, y))
		return;
	if ((buttons & B_PRIMARY_MOUSE_BUTTON) != 0) {
		if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0
			|| (fModifiers & B_SHIFT_KEY) != 0)
			fListener->FieldOpenAround(x, y);
		else if ((fModifiers & B_COMMAND_KEY) != 0)
			fListener->FieldSonar(x, y);
		else if (fMarking)
			fListener->FieldMark(x, y);
		else
			fListener->FieldOpen(x, y);
	} else if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0)
		fListener->FieldMark(x, y);
	else if ((buttons & B_TERTIARY_MOUSE_BUTTON) != 0)
		fListener->FieldSonar(x, y);
}


void
FieldView::KeyDown(const char* bytes, int32 numBytes)
{
	int32 x;
	int32 y;
	switch (bytes[0]) {
		case B_LEFT_ARROW:
			MoveCursor(-1, 0);
			break;
		case B_RIGHT_ARROW:
			MoveCursor(1, 0);
			break;
		case B_UP_ARROW:
			MoveCursor(0, -1);
			break;
		case B_DOWN_ARROW:
			MoveCursor(0, 1);
			break;
		case B_SPACE:
		case B_ENTER:
			if (fPaused)
				fListener->FieldResume();
			else if (fGame->IsOver())
				fListener->FieldNewGame();
			else if (GetCursor(x, y)) {
				if (fGame->StateAt(x, y) == kTileOpen)
					fListener->FieldOpenAround(x, y);
				else
					fListener->FieldOpen(x, y);
			}
			break;
		case 'f':
		case 'F':
			if (!fPaused && GetCursor(x, y))
				fListener->FieldMark(x, y);
			break;
		case 's':
		case 'S':
			if (!fPaused && GetCursor(x, y))
				fListener->FieldSonar(x, y);
			break;
		default:
			BView::KeyDown(bytes, numBytes);
			break;
	}
}


// #pragma mark - the pictures


float
FieldView::_Padding() const
{
	return roundf(8 * font_unit());
}


void
FieldView::_Layout()
{
	if (fGame == NULL || Window() == NULL)
		return;
	fScale = r5_sharp_scale();
	const int32 width = std::max((int32)1,
		(int32)floorf((Bounds().Width() + 1) * fScale));
	const int32 height = std::max((int32)1,
		(int32)floorf((Bounds().Height() + 1) * fScale));
	const float padding = 2 * _Padding() * fScale;
	fSide = (int32)floorf(std::min(std::min((width - padding) / fColumns,
		(height - padding) / fRows), kMaxSide * font_unit() * fScale));
	fSide = std::max((int32)1, fSide);
	fLeft = (width - fSide * fColumns) / 2;
	fTop = (height - fSide * fRows) / 2;

	fTiles.Prepare(fSide, BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CONTROL) * fScale,
		ui_color(B_PANEL_BACKGROUND_COLOR).IsDark());

	if (fBuffer == NULL
		|| fBuffer->Bounds() != BRect(0, 0, width - 1, height - 1)) {
		delete fBuffer;
		fBuffer = new(std::nothrow) BBitmap(
			BRect(0, 0, width - 1, height - 1), 0, B_RGBA32);
		if (fBuffer != NULL && fBuffer->InitCheck() != B_OK) {
			delete fBuffer;
			fBuffer = NULL;
		}
	}
	_DrawBoard();
	fShown.resize(fColumns * fRows);
	fRippleStart = 0;
	for (int32 i = 0; i < (int32)fShown.size(); i++)
		fShown[i] = _PictureFor(i % fColumns, i / fColumns);
	_ComposeAll();
	Invalidate();
}


void
FieldView::_DrawBoard()
{
	// The board of R5's games: a tint on the window's glass.
	fBoard.clear();
	if (fBuffer == NULL)
		return;
	const BRect bounds = fBuffer->Bounds();
	fBoard.assign((bounds.IntegerWidth() + 1)
		* (bounds.IntegerHeight() + 1), 0);
	BBitmap canvas(bounds, B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	if (canvas.InitCheck() != B_OK || !canvas.Lock())
		return;
	memset(canvas.Bits(), 0, canvas.BitsLength());
	BView* view = new BView(bounds, "board", B_FOLLOW_NONE,
		B_SUBPIXEL_PRECISE);
	canvas.AddChild(view);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	const float padding = floorf(_Padding() * fScale);
	const float corner = BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CARD) * fScale;
	std::vector<Quad> quads;
	GlassTiles::add_board(quads, BRect(fLeft - padding, fTop - padding,
		fLeft + fSide * fColumns + padding,
		fTop + fSide * fRows + padding),
		ui_color(B_PANEL_BACKGROUND_COLOR).IsDark(), 1, corner);
	const Quad& board = quads[0];
	view->SetHighColor(make_color((uint8)(board.color[0] * 255 + 0.5f),
		(uint8)(board.color[1] * 255 + 0.5f),
		(uint8)(board.color[2] * 255 + 0.5f),
		(uint8)(board.color[3] * 255 + 0.5f)));
	view->FillRoundRect(BRect(board.rect[0], board.rect[1],
		board.rect[0] + board.rect[2] - 1,
		board.rect[1] + board.rect[3] - 1), corner, corner);
	view->Sync();
	const int32 width = bounds.IntegerWidth() + 1;
	for (int32 y = 0; y <= bounds.IntegerHeight(); y++) {
		memcpy(&fBoard[y * width], (const uint8*)canvas.Bits()
			+ y * canvas.BytesPerRow(), width * 4);
	}
	canvas.Unlock();
}


TilePicture
FieldView::_PictureFor(int32 x, int32 y) const
{
	const TileState state = fGame->StateAt(x, y);
	if (fPaused && !fGame->IsOver())
		return kPictureClosed;
	const bool mine = fGame->IsMine(x, y);
	switch (state) {
		case kTileHit:
			return kPictureHit;
		case kTileOpen:
		{
			const int32 digit = fGame->DigitAt(x, y);
			return digit == 0 ? kPictureOpen
				: (TilePicture)(kPictureOne + digit - 1);
		}
		case kTileFlagged:
			return fGame->IsLost() && !mine ? kPictureWrongFlag
				: kPictureFlag;
		default:
			if (mine && (fGame->IsLost() || fShowMines))
				return kPictureMine;
			if (state == kTileQuestion)
				return kPictureQuestion;
			return _IsHeld(x, y) ? kPicturePressed : kPictureClosed;
	}
}


bool
FieldView::_IsHeld(int32 x, int32 y) const
{
	return fHeldReach >= 0 && abs(x - fHeldX) <= fHeldReach
		&& abs(y - fHeldY) <= fHeldReach;
}


void
FieldView::_ShowTiles(float radius)
{
	// The tiles whose picture changed; with a radius (0 and up) only
	// those that near to the hit tile.
	int32 hitX = 0;
	int32 hitY = 0;
	if (radius >= 0) {
		for (int32 i = 0; i < fColumns * fRows; i++) {
			if (fGame->StateAt(i % fColumns, i / fColumns) == kTileHit) {
				hitX = i % fColumns;
				hitY = i / fColumns;
			}
		}
	}
	for (int32 i = 0; i < (int32)fShown.size(); i++) {
		const int32 x = i % fColumns;
		const int32 y = i / fColumns;
		if (radius >= 0 && hypotf(x - hitX, y - hitY) > radius)
			continue;
		const TilePicture picture = _PictureFor(x, y);
		if (picture == fShown[i])
			continue;
		fShown[i] = picture;
		if (fFade >= 1)
			_ComposeTile(i);
		Invalidate(_TileFrame(x, y));
	}
	if (fFade < 1)
		_ComposeAll();
}


void
FieldView::_ComposeTile(int32 index)
{
	const uint32* tile = fTiles.Tile((TilePicture)fShown[index]);
	if (fBuffer == NULL || tile == NULL || fBoard.empty())
		return;
	const int32 width = fBuffer->Bounds().IntegerWidth() + 1;
	const int32 height = fBuffer->Bounds().IntegerHeight() + 1;
	const int32 left = fLeft + index % fColumns * fSide;
	const int32 top = fTop + index / fColumns * fSide;
	// A window smaller than the field shows what fits.
	const int32 firstX = std::max((int32)0, -left);
	const int32 firstY = std::max((int32)0, -top);
	const int32 lastX = std::min(fSide, width - left);
	const int32 lastY = std::min(fSide, height - top);
	for (int32 y = firstY; y < lastY; y++) {
		uint32* row = (uint32*)((uint8*)fBuffer->Bits()
			+ (top + y) * fBuffer->BytesPerRow()) + left;
		const uint32* board = &fBoard[(top + y) * width + left + firstX]
			- firstX;
		for (int32 x = firstX; x < lastX; x++)
			row[x] = blend_over(board[x], tile[y * fSide + x]);
	}
}


void
FieldView::_ComposeAll()
{
	if (fBuffer == NULL || fBoard.empty())
		return;
	const int32 width = fBuffer->Bounds().IntegerWidth() + 1;
	const int32 height = fBuffer->Bounds().IntegerHeight() + 1;
	uint8* bits = (uint8*)fBuffer->Bits();
	for (int32 y = 0; y < height; y++) {
		memcpy(bits + y * fBuffer->BytesPerRow(), &fBoard[y * width],
			width * 4);
	}
	for (int32 i = 0; i < (int32)fShown.size(); i++)
		_ComposeTile(i);
	if (fFade >= 1)
		return;
	const int32 length = fBuffer->BitsLength();
	for (int32 i = 3; i < length; i += 4)
		bits[i] = (uint8)(bits[i] * fFade);
}


// #pragma mark - places


bool
FieldView::_TileAt(BPoint where, int32& x, int32& y) const
{
	x = (int32)floorf((where.x * fScale - fLeft) / fSide);
	y = (int32)floorf((where.y * fScale - fTop) / fSide);
	return x >= 0 && y >= 0 && x < fColumns && y < fRows;
}


BRect
FieldView::_TileFrame(int32 x, int32 y) const
{
	const float left = fLeft + x * fSide;
	const float top = fTop + y * fSide;
	return BRect(floorf(left / fScale), floorf(top / fScale),
		ceilf((left + fSide) / fScale) - 1, ceilf((top + fSide) / fScale) - 1);
}


void
FieldView::_SetHeld(int32 x, int32 y, int32 reach)
{
	if (x == fHeldX && y == fHeldY && reach == fHeldReach)
		return;
	fHeldX = x;
	fHeldY = y;
	fHeldReach = reach;
	if (fRippleStart == 0)
		_ShowTiles(-1);
}


// #pragma mark - movement


void
FieldView::_StartFrames()
{
	if (fFrames != NULL)
		return;
	BMessage frame(kMsgFrame);
	fFrames = new BMessageRunner(BMessenger(this), &frame, kFrame);
	if (fFrames->InitCheck() != B_OK)
		_NextFrame();
}


void
FieldView::_NextFrame()
{
	// Without a runner everything goes to its end at once.
	const bool alone = fFrames == NULL || fFrames->InitCheck() != B_OK;
	const bigtime_t now = system_time();
	bool more = false;

	if (fRippleStart != 0) {
		const float t = (float)(now - fRippleStart) / kRippleLength;
		if (alone || t >= 1) {
			fRippleStart = 0;
			_ShowTiles(-1);
		} else {
			_ShowTiles(t * hypotf(fColumns, fRows));
			more = true;
		}
	}
	if (fFadeStart != 0) {
		const float t = alone ? 1
			: GlassTiles::progress(now, fFadeStart, kFadeLength);
		fFade = fFadeFrom + (fFadeTo - fFadeFrom) * t;
		if (t >= 1) {
			fFade = fFadeTo;
			fFadeStart = 0;
		} else
			more = true;
		_ComposeAll();
		Invalidate();
	}
	if (!more) {
		delete fFrames;
		fFrames = NULL;
	}
}


// #pragma mark - on top of the tiles


void
FieldView::_DrawPause()
{
	const float unit = font_unit();
	BFont large = GlassTiles::number_font(24 * unit);
	BFont small(be_plain_font);
	const char* title = B_TRANSLATE("PAUSED");
	const char* line = B_TRANSLATE("Click to resume");
	font_height largeHeight;
	font_height smallHeight;
	large.GetHeight(&largeHeight);
	small.GetHeight(&smallHeight);
	const float padding = 12 * unit;
	const float width = std::min(Bounds().Width(),
		ceilf(std::max(large.StringWidth(title), small.StringWidth(line))
			+ 2 * padding));
	const float height = ceilf(largeHeight.ascent + largeHeight.descent
		+ smallHeight.ascent + smallHeight.descent + 2 * padding);
	BRect frame(0, 0, width, height);
	frame.OffsetTo(roundf((Bounds().Width() - width) / 2),
		roundf((Bounds().Height() - height) / 2));
	const float corner = BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CARD);
	rgb_color plate = GlassTiles::kDarkSlate;
	plate.alpha = 225;
	SetHighColor(plate);
	FillRoundRect(frame, corner, corner);

	const float middle = (frame.left + frame.right) / 2;
	float baseline = frame.top + padding + largeHeight.ascent;
	SetFont(&large);
	SetHighColor(GlassTiles::kTabYellow);
	DrawString(title, BPoint(roundf(middle - large.StringWidth(title) / 2),
		roundf(baseline)));
	baseline += largeHeight.descent + smallHeight.ascent;
	SetFont(&small);
	SetHighColor(255, 255, 255);
	DrawString(line, BPoint(roundf(middle - small.StringWidth(line) / 2),
		roundf(baseline)));
}


void
FieldView::_DrawCursor()
{
	const float corner = std::min(BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CONTROL) * 0.7f, Side() / 5);
	SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
	SetPenSize(std::max(2.0f, roundf(2 * font_unit())));
	StrokeRoundRect(_TileFrame(fCursorX, fCursorY), corner, corner);
	SetPenSize(1);
}
