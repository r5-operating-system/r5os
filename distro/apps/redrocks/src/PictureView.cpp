/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The picture of the game, and the keys and fingers on it.
 */


#include "PictureView.h"

#include <Bitmap.h>
#include <Input.h>
#include <InterfaceDefs.h>
#include <Window.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <new>

#include <GlassTiles.h>
#include <R5Icons.h>

#include "GameCard.h"


namespace {


// What a key does, as bits.
enum {
	kGoLeft = 0x01,
	kGoRight = 0x02,
	kGoUp = 0x04,
	kGoDown = 0x08,
	kDoJump = 0x10,
	kDoPogo = 0x20,
	kDoShoot = 0x40
};

const float kFingerButton = 64;
	// units, at 12 points


void
add_actions(uint32 actions, Input& input)
{
	input.left |= (actions & kGoLeft) != 0;
	input.right |= (actions & kGoRight) != 0;
	input.up |= (actions & kGoUp) != 0;
	input.down |= (actions & kGoDown) != 0;
	input.jump |= (actions & kDoJump) != 0;
	input.pogo |= (actions & kDoPogo) != 0;
	input.shoot |= (actions & kDoShoot) != 0;
}


uint32
pixel_of(uint8_t colour)
{
	return 0xff000000 | kColours[colour % kColourCount];
}


}	// namespace


PictureView::PictureView()
	:
	BView("picture", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE),
	fScale(1),
	fZoom(1),
	fLeft(0),
	fTop(0),
	fBorder(kColourBlack),
	fBorderDrawn(false),
	fPlaying(false),
	fTapped(0),
	fKey(false),
	fPadShown(false),
	fCard(NULL)
{
	SetViewColor(B_TRANSPARENT_COLOR);
	SetExplicitMinSize(BSize(kViewWidth - 1, kViewHeight - 1));
}


PictureView::~PictureView()
{
}


/*static*/ BSize
PictureView::SizeFor(int32 zoom, float scale)
{
	return BSize(ceilf(kViewWidth * zoom / scale) - 1,
		ceilf(kViewHeight * zoom / scale) - 1);
}


void
PictureView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_Layout();
}


void
PictureView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_Layout();
	if (fCard != NULL)
		fCard->Place();
}


// #pragma mark - the picture


void
PictureView::_Layout()
{
	fScale = r5_sharp_scale();
	const int32 width = std::max((int32)1,
		(int32)ceilf((Bounds().Width() + 1) * fScale));
	const int32 height = std::max((int32)1,
		(int32)ceilf((Bounds().Height() + 1) * fScale));
	fZoom = std::max((int32)1,
		std::min(width / kViewWidth, height / kViewHeight));
	fLeft = std::max((int32)0, (width - kViewWidth * fZoom) / 2);
	fTop = std::max((int32)0, (height - kViewHeight * fZoom) / 2);

	const BRect frame(0, 0, width - 1, height - 1);
	if (!fBitmap || fBitmap->Bounds() != frame) {
		fBitmap.reset(new(std::nothrow) BBitmap(frame, 0, B_RGBA32));
		if (fBitmap && fBitmap->InitCheck() != B_OK)
			fBitmap.reset();
	}
	fBorderDrawn = false;
	fTouchPad.AllUp();
	fTouchPad.SetSize(Bounds().Width() + 1, Bounds().Height() + 1,
		kFingerButton * be_plain_font->Size() / 12);
	_Compose(fBorder);
	Invalidate();
}


void
PictureView::Show(uint8_t border)
{
	_Compose(border);
	Invalidate();
}


void
PictureView::_Compose(uint8_t border)
{
	if (!fBitmap)
		return;
	uint8* const bits = (uint8*)fBitmap->Bits();
	const int32 bytesPerRow = fBitmap->BytesPerRow();
	const int32 width = fBitmap->Bounds().IntegerWidth() + 1;
	const int32 height = fBitmap->Bounds().IntegerHeight() + 1;
	if (!fBorderDrawn || border != fBorder) {
		const uint32 colour = pixel_of(border);
		for (int32 y = 0; y < height; y++) {
			uint32* row = (uint32*)(bits + y * bytesPerRow);
			std::fill(row, row + width, colour);
		}
		fBorder = border;
		fBorderDrawn = true;
	}

	uint32 colours[kColourCount];
	for (int32 i = 0; i < kColourCount; i++)
		colours[i] = pixel_of(i);
	const std::vector<uint8_t>& pixels = fCanvas.Pixels();
	// A view smaller than the picture shows its left top part.
	const int32 columns = std::min(width - fLeft, kViewWidth * fZoom);
	const int32 rows = std::min(height - fTop, kViewHeight * fZoom);
	for (int32 y = 0; y < rows; y++) {
		uint32* row = (uint32*)(bits + (fTop + y) * bytesPerRow) + fLeft;
		if (y % fZoom != 0) {
			memcpy(row, (uint8*)row - bytesPerRow, columns * sizeof(uint32));
			continue;
		}
		const uint8_t* from = &pixels[y / fZoom * kViewWidth];
		for (int32 x = 0; x < columns; x++)
			row[x] = colours[from[x / fZoom] % kColourCount];
	}
}


void
PictureView::Draw(BRect updateRect)
{
	// After a change of the screen this can come before B_SCREEN_CHANGED.
	if (fScale != r5_sharp_scale())
		_Layout();
	if (!fBitmap) {
		SetHighColor(0, 0, 0);
		FillRect(updateRect);
		return;
	}
	SetDrawingMode(B_OP_COPY);
	GlassTiles::draw_frame(this, fBitmap.get(), fScale);
	if (fPadShown && fPlaying)
		_DrawTouchPad();
}


void
PictureView::_DrawTouchPad()
{
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
	SetPenSize(2);
	for (int32 i = 0; i < kTouchPartCount; i++) {
		const TouchPad::Circle& part = fTouchPad.PartAt(i);
		const BPoint center(part.x, part.y);
		const float r = part.radius;
		SetHighColor(255, 255, 255, fTouchPad.IsPressed(i) ? 140 : 60);
		FillEllipse(center, r, r);
		SetHighColor(0, 0, 0, 150);
		StrokeEllipse(center, r, r);
		SetHighColor(0, 0, 0, 190);
		const auto arrow = [&](float dx, float dy, float from, float size) {
			// A triangle that points along (dx, dy).
			const BPoint base = center + BPoint(dx * from, dy * from);
			FillTriangle(base + BPoint(dx * size, dy * size),
				base + BPoint(dy * size, -dx * size),
				base + BPoint(-dy * size, dx * size));
		};
		switch (i) {
			case kTouchDirections:
				arrow(-1, 0, r * 0.55f, r * 0.18f);
				arrow(1, 0, r * 0.55f, r * 0.18f);
				arrow(0, -1, r * 0.55f, r * 0.18f);
				arrow(0, 1, r * 0.55f, r * 0.18f);
				break;
			case kTouchJump:
				arrow(0, -1, -r * 0.15f, r * 0.5f);
				break;
			case kTouchPogo:
				// A stick with its handle and its foot.
				FillRect(BRect(center.x - r * 0.07f, center.y - r * 0.5f,
					center.x + r * 0.07f, center.y + r * 0.5f));
				FillRect(BRect(center.x - r * 0.35f, center.y - r * 0.5f,
					center.x + r * 0.35f, center.y - r * 0.36f));
				FillRect(BRect(center.x - r * 0.25f, center.y + r * 0.2f,
					center.x + r * 0.25f, center.y + r * 0.34f));
				break;
			case kTouchShoot:
				FillEllipse(center + BPoint(r * 0.3f, 0), r * 0.18f,
					r * 0.18f);
				FillRect(BRect(center.x - r * 0.5f, center.y - r * 0.06f,
					center.x, center.y + r * 0.06f));
				break;
		}
	}
	SetPenSize(1);
	SetDrawingMode(B_OP_COPY);
}


// #pragma mark - the card


void
PictureView::SetPlaying(bool playing)
{
	if (playing == fPlaying)
		return;
	fPlaying = playing;
	ForgetInput();
	// A finger on a card is a mouse, for its buttons.
	SetEventMask(playing ? B_TOUCH_EVENTS : 0, 0);
	Invalidate();
}


void
PictureView::SetCard(const CardText* text)
{
	if (fCard != NULL) {
		fCard->RemoveSelf();
		delete fCard;
		fCard = NULL;
	}
	if (text != NULL) {
		fCard = new GameCard(*text);
		AddChild(fCard);
		fCard->Place();
	}
}


// #pragma mark - keys


uint32
PictureView::_ActionOf(const BMessage& message) const
{
	// The keys with a letter by the letter, so that they are right on every
	// keyboard; the keypad by its place.
	switch (message.GetInt32("raw_char", 0)) {
		case B_LEFT_ARROW:
			return kGoLeft;
		case B_RIGHT_ARROW:
			return kGoRight;
		case B_UP_ARROW:
			return kGoUp;
		case B_DOWN_ARROW:
			return kGoDown;
		case 'z':
		case 'Z':
			return kDoJump;
		case 'x':
		case 'X':
			return kDoPogo;
		case B_SPACE:
			return kDoShoot;
	}
	switch (message.GetInt32("key", 0)) {
		case 0x37:
			return kGoLeft | kGoUp;
		case 0x38:
			return kGoUp;
		case 0x39:
			return kGoRight | kGoUp;
		case 0x48:
			return kGoLeft;
		case 0x4a:
			return kGoRight;
		case 0x58:
			return kGoLeft | kGoDown;
		case 0x59:
			return kGoDown;
		case 0x5a:
			return kGoRight | kGoDown;
	}
	return 0;
}


void
PictureView::KeyDown(const char* bytes, int32 count)
{
	const BMessage* message = Window()->CurrentMessage();
	if (message == NULL)
		return;
	if (!fPlaying) {
		BView::KeyDown(bytes, count);
		return;
	}
	const uint32 action = _ActionOf(*message);
	const int32 code = message->GetInt32("key", 0);
	const bool repeated = message->HasInt32("be:key_repeat");
	const bool held = std::any_of(fHeld.begin(), fHeld.end(),
		[code](const HeldKey& key) { return key.code == code; });
	if (!repeated && !held) {
		fKey = true;
		fTapped |= action;
		if (action != 0)
			fHeld.push_back({ code, action });
	}
	if (fPadShown) {
		fPadShown = false;
		Invalidate();
	}
	// Nothing goes on to BView: Tab would give the keys to a button.
}


void
PictureView::KeyUp(const char* bytes, int32 count)
{
	const BMessage* message = Window()->CurrentMessage();
	const int32 code = message != NULL ? message->GetInt32("key", 0) : 0;
	fHeld.erase(std::remove_if(fHeld.begin(), fHeld.end(),
		[code](const HeldKey& key) { return key.code == code; }),
		fHeld.end());
	BView::KeyUp(bytes, count);
}


void
PictureView::TakeInput(Input& input, bool& key)
{
	uint32 actions = fTapped;
	for (const HeldKey& held : fHeld)
		actions |= held.action;
	if (fPlaying && (modifiers() & B_CONTROL_KEY) != 0)
		actions |= kDoJump;
	add_actions(actions, input);
	fTouchPad.AddTo(input);
	key |= fKey;
	fTapped = 0;
	fKey = false;
}


void
PictureView::ForgetInput()
{
	fHeld.clear();
	fTapped = 0;
	fKey = false;
	fTouchPad.AllUp();
}


void
PictureView::HideTouchPad()
{
	if (!fPadShown)
		return;
	fPadShown = false;
	Invalidate();
}


// #pragma mark - fingers and the mouse


void
PictureView::MouseDown(BPoint where)
{
	// A click goes on where a key does; it does not play.
	MakeFocus(true);
	if (fPlaying)
		fKey = true;
}


void
PictureView::_Touched(const BMessage& message)
{
	int32 id;
	for (int32 i = 0; message.FindInt32("be:touch_id", i, &id) == B_OK; i++) {
		int32 phase;
		BPoint where;
		if (message.FindInt32("be:touch_phase", i, &phase) != B_OK
			|| message.FindPoint("be:touch_where", i, &where) != B_OK)
			continue;
		switch (phase) {
			case B_TOUCH_PHASE_BEGAN:
				MakeFocus(true);
				fKey = true;
				// The first touch only shows the buttons.
				if (fPadShown)
					fTouchPad.Down(id, where.x, where.y);
				fPadShown = true;
				break;
			case B_TOUCH_PHASE_MOVED:
				fTouchPad.Move(id, where.x, where.y);
				break;
			case B_TOUCH_PHASE_ENDED:
			case B_TOUCH_PHASE_CANCELED:
				fTouchPad.Up(id);
				break;
		}
	}
	Invalidate();
}


void
PictureView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_TOUCH_CHANGED:
			if (fPlaying)
				_Touched(*message);
			break;

		case B_MODIFIERS_CHANGED:
			// Ctrl jumps; a short press counts too.
			if (fPlaying && (message->GetInt32("modifiers", 0)
					& B_CONTROL_KEY) != 0
				&& (message->GetInt32("be:old_modifiers", 0)
					& B_CONTROL_KEY) == 0) {
				fTapped |= kDoJump;
				fKey = true;
			}
			BView::MessageReceived(message);
			break;

		case B_SCREEN_CHANGED:
			// Another scale, or a screen with another one.
			if (fScale != r5_sharp_scale())
				_Layout();
			BView::MessageReceived(message);
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}
