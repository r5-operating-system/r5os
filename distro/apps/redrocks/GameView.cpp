/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the picture of the game and the keys that are held.
 */


#include "GameView.h"

#include <Bitmap.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Region.h>
#include <Window.h>

#include <R5UI.h>

#include <math.h>
#include <string.h>
#include <algorithm>

#include "Game.h"
#include "MessageCard.h"


using namespace RedRocks;


namespace {


// The sixteen EGA colours, opaque.
const uint32 kColors[16] = {
	0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA,
	0xFFAA0000, 0xFFAA00AA, 0xFFAA5500, 0xFFAAAAAA,
	0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF,
	0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF
};

const rgb_color kAround = { 0, 0, 0, 255 };


// The keys by their place on the keyboard, as the Be Book numbers them, so
// that Z and X lie side by side on every keyboard; the letters work too.
uint32
input_for(int32 key, char byte)
{
	switch (key) {
		case 0x61:
			return kInputLeft;
		case 0x63:
			return kInputRight;
		case 0x57:
			return kInputUp;
		case 0x62:
			return kInputDown;
		case 0x4C:
			return kInputJump;
		case 0x4D:
			return kInputPogo;
		case 0x5E:
			return kInputFire;
	}
	switch (byte) {
		case 'z':
		case 'Z':
			return kInputJump;
		case 'x':
		case 'X':
			return kInputPogo;
	}
	return 0;
}


uint32
input_of(const BMessage* message, const char* bytes, int32 numBytes)
{
	int32 key = message != NULL ? message->GetInt32("key", 0) : 0;
	return input_for(key, numBytes > 0 ? bytes[0] : 0);
}


}	// namespace


GameView::GameView(const Game& game)
	:
	BView("game", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE | B_FRAME_EVENTS
		| B_NAVIGABLE | B_SUBPIXEL_PRECISE),
	fGame(game),
	fBitmap(NULL),
	fEnlarge(0),
	fCardShown(false),
	fCardLow(false),
	fHeld(0),
	fPressed(0)
{
	SetViewColor(B_TRANSPARENT_COLOR);
		// Draw() fills everything, so nothing flickers
	fCard = new MessageCard();
	AddChild(fCard);
	fCard->Hide();
}


GameView::~GameView()
{
	delete fBitmap;
}


void
GameView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_PlacePicture();
	ShowFrame();
}


void
GameView::ShowFrame()
{
	fGame.Draw(fCanvas);
	_FillBitmap();
	Invalidate(fPicture.InsetByCopy(-1, -1));
}


// #pragma mark - the card


void
GameView::ShowCard(bool low)
{
	fCardLow = low;
	fCard->PlaceIn(Bounds(), low);
	if (!fCardShown) {
		fCardShown = true;
		fCard->Show();
	}
	ForgetKeys();
	Invalidate();
}


void
GameView::HideCard()
{
	if (!fCardShown)
		return;
	fCardShown = false;
	fCard->Hide();
	ForgetKeys();
	Invalidate();
}


// #pragma mark - the picture


float
GameView::ScreenScale() const
{
	float scale = 1;
	if (Window() == NULL || r5_window_scale(Window(), &scale) != B_OK
		|| scale < 1)
		scale = 1;
	return scale;
}


BSize
GameView::SizeFor(int32 times) const
{
	// Rounded up, so the picture always fits. Where the units and the
	// pixels do not meet, as at 175 %, part of a pixel is left over.
	const float scale = ScreenScale();
	return BSize(ceilf(Canvas::kWidth * times / scale) - 1,
		ceilf(Canvas::kHeight * times / scale) - 1);
}


void
GameView::_PlacePicture()
{
	const float scale = ScreenScale();

	// Everything in pixels of the screen, counted from the window's corner.
	const BPoint origin = Window() != NULL
		? Window()->ConvertFromScreen(ConvertToScreen(B_ORIGIN)) : B_ORIGIN;
	const float width = (Bounds().Width() + 1) * scale;
	const float height = (Bounds().Height() + 1) * scale;
	const int32 times = std::max((int32)1, (int32)std::min(
		width / Canvas::kWidth, height / Canvas::kHeight));
	const float pictureWidth = Canvas::kWidth * times;
	const float pictureHeight = Canvas::kHeight * times;
	const float left = roundf(origin.x * scale + (width - pictureWidth) / 2)
		/ scale - origin.x;
	const float top = roundf(origin.y * scale + (height - pictureHeight) / 2)
		/ scale - origin.y;
	// The 64th keeps rounding from losing the last row and column.
	fPicture.Set(left, top, left + (pictureWidth + 1.0f / 64) / scale - 1,
		top + (pictureHeight + 1.0f / 64) / scale - 1);

	// app_server repeats the pixels itself at a whole Scale. At another one
	// it would smooth them, so the bitmap is made in the pixels of the
	// screen (docs/design/SCALING.md, V7).
	const int32 enlarge = scale == floorf(scale) ? 1 : times;
	if (fBitmap != NULL && enlarge == fEnlarge)
		return;
	delete fBitmap;
	fEnlarge = enlarge;
	fBitmap = new BBitmap(BRect(0, 0, Canvas::kWidth * enlarge - 1,
		Canvas::kHeight * enlarge - 1), B_RGB32);
	_FillBitmap();
}


void
GameView::_FillBitmap()
{
	if (fBitmap == NULL || fBitmap->InitCheck() != B_OK)
		return;
	const int32 rowSize = fBitmap->BytesPerRow();
	uint8* bits = (uint8*)fBitmap->Bits();
	for (int32 y = 0; y < Canvas::kHeight; y++) {
		const uint8* source = fCanvas.Row(y);
		uint32* target = (uint32*)bits;
		for (int32 x = 0; x < Canvas::kWidth; x++) {
			const uint32 color = kColors[source[x] & 15];
			for (int32 i = 0; i < fEnlarge; i++)
				*target++ = color;
		}
		for (int32 i = 1; i < fEnlarge; i++)
			memcpy(bits + i * rowSize, bits, rowSize);
		bits += fEnlarge * rowSize;
	}
}


void
GameView::Draw(BRect updateRect)
{
	SetDrawingMode(B_OP_COPY);
	const bool ready = fBitmap != NULL && fBitmap->InitCheck() == B_OK;
	if (!ready || !fPicture.Contains(updateRect)) {
		BRegion around(updateRect);
		if (ready)
			around.Exclude(fPicture.InsetByCopy(1, 1));
				// a region has whole coordinates only
		SetHighColor(kAround);
		FillRegion(&around);
	}
	if (ready)
		DrawBitmap(fBitmap, fBitmap->Bounds(), fPicture);
}


void
GameView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_PlaceAll();
}


void
GameView::_PlaceAll()
{
	_PlacePicture();
	if (fCardShown)
		fCard->PlaceIn(Bounds(), fCardLow);
	Invalidate();
}


BSize
GameView::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(Canvas::kWidth - 1, Canvas::kHeight - 1));
}


BSize
GameView::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
}


BSize
GameView::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(Canvas::kWidth * 2 - 1, Canvas::kHeight * 2 - 1));
}


// #pragma mark - keys


uint32
GameView::TakePressedKeys()
{
	uint32 pressed = fPressed;
	fPressed = 0;
	return pressed;
}


void
GameView::ForgetKeys()
{
	fHeld = 0;
	fPressed = 0;
}


void
GameView::_SetKey(uint32 input, bool down)
{
	if (down) {
		fPressed |= input & ~fHeld;
		fHeld |= input;
	} else
		fHeld &= ~input;
}


void
GameView::KeyDown(const char* bytes, int32 numBytes)
{
	const BMessage* message = Window()->CurrentMessage();
	if (message != NULL && message->GetInt32("be:key_repeat", 0) > 0)
		return;
	const uint32 input = input_of(message, bytes, numBytes);
	const char byte = numBytes > 0 ? bytes[0] : 0;
	if (fCardShown) {
		if (byte == B_ENTER || byte == B_ESCAPE || byte == 'p' || byte == 'P'
			|| (input & (kInputJump | kInputFire)) != 0) {
			BMessage key(kMsgCardKey);
			key.AddBool("escape", byte == B_ESCAPE);
			Window()->PostMessage(&key);
		}
		return;
	}
	if (input != 0)
		_SetKey(input, true);
	else if (byte == B_ESCAPE || byte == 'p' || byte == 'P')
		Window()->PostMessage(kMsgPause);
	else
		BView::KeyDown(bytes, numBytes);
}


void
GameView::KeyUp(const char* bytes, int32 numBytes)
{
	_SetKey(input_of(Window()->CurrentMessage(), bytes, numBytes), false);
	BView::KeyUp(bytes, numBytes);
}


void
GameView::MouseDown(BPoint where)
{
	MakeFocus(true);
	BView::MouseDown(where);
}


void
GameView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_MODIFIERS_CHANGED:
			// Ctrl jumps as well. Another modifier leaves Z alone.
			if (!fCardShown && ((message->GetInt32("modifiers", 0)
					^ message->GetInt32("be:old_modifiers", 0))
						& B_CONTROL_KEY) != 0) {
				_SetKey(kInputJump, (message->GetInt32("modifiers", 0)
					& B_CONTROL_KEY) != 0);
			}
			break;
		case B_SCREEN_CHANGED:
			// Another Scale, or a screen with another one.
			_PlaceAll();
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}
