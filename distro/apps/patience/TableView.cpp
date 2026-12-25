/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the table on the window's glass.
 */


#include "TableView.h"

#include <AffineTransform.h>
#include <LayoutUtils.h>
#include <Bitmap.h>
#include <InterfaceDefs.h>
#include <MessageRunner.h>
#include <R5Icons.h>
#include <Shape.h>
#include <String.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>


using namespace Klondike;


namespace {

enum {
	kMsgTableFrame = 'ptfr',
	kMsgWaveDone = 'ptwd',
	kMsgMakeArt = 'ptar'
};

const bigtime_t kFrame = 16000;
	// about 60 frames a second while something moves
const bigtime_t kMoveLength = 170000;
const bigtime_t kFlipLength = 180000;
const bigtime_t kSwellLength = 240000;
const bigtime_t kShakeLength = 260000;
const bigtime_t kHintLength = 1200000;
const bigtime_t kFadeLength = 190000;
const bigtime_t kPebbleFade = 160000;
	// the pebble of a back that comes to rest after a turn or a swell
const bigtime_t kArtDelay = 120000;
	// the card pictures follow a resize after it rests that long
const float kDragDistance = 4;

// The fan of a column, as a share of the card width (the sketch: .16 for
// a card face down, .38 for one face up, so its corner index shows).
const float kFanDown = 0.16f;
const float kFanUp = 0.36f;
const float kWasteFan = 0.22f;
	// draw three: the three top cards of the waste side by side
const float kFanUpLeast = 0.12f;
	// a face-up card of a squeezed column still shows its corner index
const float kHeightShare = 1.5f + 1.5f + 12 * kFanUpLeast + 0.2f;
	// the top row, a column card, and twelve squeezed face-up cards on
	// it, in card widths: the least height for a card width
const float kFanSpare = 12;
	// six squeezed face-down cards of 2 pixels


float
distance(BPoint a, BPoint b)
{
	return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
}


// The cubic ease of the sketch's cubic-bezier(.2, .8, .3, 1), close
// enough: fast away, gentle into place.
float
glide(float t)
{
	return GlassTiles::ease_out(t);
}


Pile
top_row_pile(int32 slot)
{
	// The top row has six places on seven columns: the stock, the waste,
	// (a gap) and the four foundations.
	if (slot <= 0)
		return Pile(kPileStock);
	if (slot <= 2)
		return Pile(kPileWaste);
	return Pile(kPileFoundation, std::min(3, slot - 3));
}


int32
top_row_slot(Pile pile)
{
	switch (pile.kind) {
		case kPileStock:
			return 0;
		case kPileWaste:
			return 1;
		case kPileFoundation:
			return 3 + pile.index;
		default:
			return pile.index;
	}
}


}	// namespace


TableView::TableView(TableListener* listener)
	:
	BView("table", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE
		| B_TOUCH_DRAGS),
	fListener(listener),
	fGame(NULL),
	fDark(false),
	fMouseDown(false),
	fDragging(false),
	fDragIndex(0),
	fLastTapMove(0),
	fShowCursor(false),
	fCursor(kPileColumn, 0),
	fCursorIndex(0),
	fPicked(false),
	fPickIndex(0),
	fHintIndex(0),
	fHintStart(0),
	fWaving(false),
	fWaveStart(0),
	fWaveEnd(0),
	fWaveCount(0),
	fFade(1),
	fFadeFrom(1),
	fFadeTo(1),
	fFadeStart(0),
	fFrameRunner(NULL),
	fArtRunner(NULL),
	fBuffer(NULL)
{
	fGeometry = Geometry();
	for (int32 i = 0; i < kCardCount; i++) {
		fSprites[i] = Sprite();
		fSprites[i].placed = false;
		fSprites[i].moveStart = 0;
		fSprites[i].flipping = false;
		fSprites[i].flipStart = 0;
		fSprites[i].swellStart = 0;
		fSprites[i].shakeStart = 0;
		fSprites[i].pebbleSince = 0;
		fSprites[i].faceUp = false;
		fSprites[i].z = 0;
	}
	fArt.Load();
}


TableView::~TableView()
{
	delete fFrameRunner;
	delete fArtRunner;
	delete fBuffer;
}


void
TableView::SetGame(const Game* game)
{
	fGame = game;
	Sync(false);
}


void
TableView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_UpdateColors();
	_Layout();
	Sync(false);
}


void
TableView::_UpdateColors()
{
	// A real view colour, so app_server erases the table (at alpha 0 on
	// glass) before each frame; the window makes the view glass.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fDark = ui_color(B_PANEL_BACKGROUND_COLOR).IsDark();
	Invalidate();
}


void
TableView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	delete fBuffer;
	fBuffer = NULL;
	_Relayout(true);
}


void
TableView::_Relayout(bool soon)
{
	// The cards jump to their new places; a wave in flight keeps going in
	// the new area, and the cards it has not lifted yet lie on the new
	// foundations.
	_Layout(soon);
	if (fWaving)
		fWave.SetArea(Bounds());
	Sync(false);
}


BSize
TableView::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		SizeForCard(MinCardWidth()));
}


BSize
TableView::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		SizeForCard(PreferredCardWidth()));
}


/*static*/ float
TableView::PreferredCardWidth()
{
	// Wide (owner, 15 Dec 2026): cards 104 pixels wide at 12 points.
	return roundf(104 * be_plain_font->Size() / 12);
}


/*static*/ float
TableView::MinCardWidth()
{
	return roundf(52 * be_plain_font->Size() / 12);
}


/*static*/ BSize
TableView::SizeForCard(float cardWidth)
{
	// The inverse of _Layout(): there the gap follows the width, so the
	// width is found in two steps. One pixel more each way, so _Layout()
	// does not round the card a pixel smaller.
	float unit = be_plain_font->Size() / 12;
	float card = CardArt::WidthFor(cardWidth);
	float gap = 6 * unit;
	float width = 7 * card + 8 * gap;
	for (int32 step = 0; step < 2; step++) {
		gap = std::max(6 * unit, roundf(width * 0.018f));
		width = 7 * card + 8 * gap;
	}
	float height = card * kHeightShare + 2.2f * gap + kFanSpare;
	return BSize(ceilf(width) + 1, ceilf(height) + 1);
}


// #pragma mark - layout


void
TableView::_Layout(bool soon)
{
	BRect bounds = Bounds();
	float width = bounds.Width() + 1;
	float height = bounds.Height() + 1;
	float unit = be_plain_font->Size() / 12;

	// The card width comes from the window's width, as in the sketch:
	// seven columns and eight gaps across, up to a card 150 wide at 12
	// points. The height only limits it so the top row and the longest
	// column still fit, squeezed (kHeightShare).
	float gap = std::max(6 * unit, roundf(width * 0.018f));
	float byWidth = (width - 8 * gap) / 7;
	float byHeight = (height - 2.2f * gap - kFanSpare) / kHeightShare;
	float card = floorf(std::min(std::min(byWidth, byHeight), 150 * unit));
	card = CardArt::WidthFor(std::max(24.0f, card));

	if (card != fArt.Width()) {
		delete fArtRunner;
		fArtRunner = NULL;
		if (soon && fArt.Width() > 0) {
			// During a resize the old pictures are drawn scaled; the new
			// ones are made once the size rests.
			BMessage make(kMsgMakeArt);
			fArtRunner = new BMessageRunner(BMessenger(this), &make,
				kArtDelay, 1);
			if (fArtRunner->InitCheck() != B_OK) {
				delete fArtRunner;
				fArtRunner = NULL;
				fArt.SetWidth(card, r5_sharp_scale());
			}
		} else
			fArt.SetWidth(card, r5_sharp_scale());
	}

	fGeometry.cardWidth = card;
	fGeometry.cardHeight = CardArt::HeightFor(card);
	fGeometry.gap = gap;
	fGeometry.left = floorf((width - 7 * fGeometry.cardWidth - 6 * gap) / 2);
	fGeometry.top = roundf(gap * 0.5f);
	fGeometry.columnTop = roundf(fGeometry.top + fGeometry.cardHeight
		+ gap * 1.2f);
	fGeometry.radius = CardArt::RadiusFor(card);
}


BPoint
TableView::_PileOrigin(Pile pile) const
{
	float step = fGeometry.cardWidth + fGeometry.gap;
	switch (pile.kind) {
		case kPileStock:
			return BPoint(fGeometry.left, fGeometry.top);
		case kPileWaste:
			return BPoint(fGeometry.left + step, fGeometry.top);
		case kPileFoundation:
			return BPoint(fGeometry.left + (3 + pile.index) * step,
				fGeometry.top);
		default:
			return BPoint(fGeometry.left + pile.index * step,
				fGeometry.columnTop);
	}
}


BRect
TableView::_PileFrame(Pile pile) const
{
	BPoint origin = _PileOrigin(pile);
	return BRect(origin.x, origin.y, origin.x + fGeometry.cardWidth - 1,
		origin.y + fGeometry.cardHeight - 1);
}


void
TableView::_ColumnOffsets(int32 column, float& down, float& up) const
{
	down = roundf(fGeometry.cardWidth * kFanDown);
	up = roundf(fGeometry.cardWidth * kFanUp);
	if (fGame == NULL)
		return;
	const std::vector<Slot>& cards = fGame->PileCards(Pile(kPileColumn,
		column));
	int32 faceDown = 0;
	int32 faceUp = 0;
	for (size_t i = 0; i + 1 < cards.size(); i++) {
		if (cards[i].faceUp)
			faceUp++;
		else
			faceDown++;
	}
	float total = faceDown * down + faceUp * up;
	float room = Bounds().Height() - fGeometry.columnTop
		- fGeometry.cardHeight - fGeometry.gap * 0.5f;
	if (total > room && total > 0) {
		// Squeeze the fan so the whole column fits.
		float share = std::max(0.0f, room) / total;
		down = std::max(2.0f, floorf(down * share));
		up = std::max(roundf(fGeometry.cardWidth * kFanUpLeast),
			floorf(up * share));
	}
}


void
TableView::_Targets(BPoint targets[kCardCount], int32 z[kCardCount],
	Pile piles[kCardCount]) const
{
	for (int32 i = 0; i < kCardCount; i++) {
		targets[i] = BPoint(0, 0);
		z[i] = 0;
		piles[i] = Pile(kPileStock);
	}
	if (fGame == NULL)
		return;

	const std::vector<Slot>& stock = fGame->PileCards(Pile(kPileStock));
	BPoint origin = _PileOrigin(Pile(kPileStock));
	for (size_t i = 0; i < stock.size(); i++) {
		targets[stock[i].card] = origin;
		z[stock[i].card] = (int32)i;
		piles[stock[i].card] = Pile(kPileStock);
	}

	const std::vector<Slot>& waste = fGame->PileCards(Pile(kPileWaste));
	origin = _PileOrigin(Pile(kPileWaste));
	int32 count = (int32)waste.size();
	for (int32 i = 0; i < count; i++) {
		BPoint where = origin;
		if (fGame->DrawCount() == 3) {
			int32 fan = std::max(0, i - (count - 3));
			where.x += roundf(fan * fGeometry.cardWidth * kWasteFan);
		}
		targets[waste[i].card] = where;
		z[waste[i].card] = 100 + i;
		piles[waste[i].card] = Pile(kPileWaste);
	}

	for (int32 f = 0; f < kFoundationCount; f++) {
		Pile pile(kPileFoundation, f);
		const std::vector<Slot>& cards = fGame->PileCards(pile);
		origin = _PileOrigin(pile);
		for (size_t i = 0; i < cards.size(); i++) {
			targets[cards[i].card] = origin;
			z[cards[i].card] = 200 + f * 20 + (int32)i;
			piles[cards[i].card] = pile;
		}
	}

	for (int32 c = 0; c < kColumnCount; c++) {
		Pile pile(kPileColumn, c);
		const std::vector<Slot>& cards = fGame->PileCards(pile);
		float down;
		float up;
		_ColumnOffsets(c, down, up);
		BPoint where = _PileOrigin(pile);
		for (size_t i = 0; i < cards.size(); i++) {
			targets[cards[i].card] = where;
			z[cards[i].card] = 400 + c * 30 + (int32)i;
			piles[cards[i].card] = pile;
			where.y += cards[i].faceUp ? up : down;
		}
	}
}


BRect
TableView::_CardFrame(int32 card) const
{
	BPoint where = fSprites[card].to;
	return BRect(where.x, where.y, where.x + fGeometry.cardWidth - 1,
		where.y + fGeometry.cardHeight - 1);
}


BRect
TableView::_ShownFrame(int32 card, bigtime_t now) const
{
	BPoint where = _Shown(fSprites[card], now);
	return BRect(where.x, where.y, where.x + fGeometry.cardWidth - 1,
		where.y + fGeometry.cardHeight - 1);
}


void
TableView::Sync(bool animate)
{
	if (fGame == NULL)
		return;
	BPoint targets[kCardCount];
	int32 z[kCardCount];
	Pile piles[kCardCount];
	_Targets(targets, z, piles);

	// Which cards face up now.
	bool faceUp[kCardCount] = {};
	const State& state = fGame->GetState();
	const std::vector<Slot>* all[] = { &state.stock, &state.waste,
		&state.foundations[0], &state.foundations[1], &state.foundations[2],
		&state.foundations[3], &state.columns[0], &state.columns[1],
		&state.columns[2], &state.columns[3], &state.columns[4],
		&state.columns[5], &state.columns[6] };
	for (size_t p = 0; p < sizeof(all) / sizeof(all[0]); p++) {
		for (size_t i = 0; i < all[p]->size(); i++)
			faceUp[(*all[p])[i].card] = (*all[p])[i].faceUp;
	}

	bigtime_t now = system_time();
	for (int32 i = 0; i < kCardCount; i++) {
		Sprite& sprite = fSprites[i];
		bool arrives = piles[i].kind == kPileFoundation
			&& sprite.pile != piles[i];
		if (!animate || !sprite.placed) {
			sprite.position = sprite.from = sprite.to = targets[i];
			sprite.moveStart = 0;
			sprite.flipping = false;
			sprite.swellStart = 0;
			sprite.shakeStart = 0;
			sprite.pebbleSince = 0;
			sprite.placed = true;
		} else {
			if (sprite.to != targets[i]) {
				sprite.from = _Shown(sprite, now);
				sprite.to = targets[i];
				sprite.moveStart = now;
			}
			if (sprite.faceUp != faceUp[i]) {
				sprite.flipping = true;
				sprite.flipStart = now;
			}
			if (arrives) {
				// The swell of a Doubles merge, as the card lands.
				sprite.swellStart = now + kMoveLength * 2 / 3;
			}
		}
		sprite.faceUp = faceUp[i];
		sprite.z = z[i];
		sprite.pile = piles[i];
	}
	_ClampCursor();
	Invalidate();
}


// #pragma mark - effects


void
TableView::ShowHint(Pile from, int32 index)
{
	fHintPile = from;
	fHintIndex = index;
	fHintStart = system_time();
	Invalidate();
}


void
TableView::Nudge(Pile from, int32 index)
{
	if (fGame == NULL)
		return;
	const std::vector<Slot>& cards = fGame->PileCards(from);
	bigtime_t now = system_time();
	for (size_t i = std::max(0, index); i < cards.size(); i++)
		fSprites[cards[i].card].shakeStart = now;
	Invalidate();
}


void
TableView::StartWave()
{
	if (fGame == NULL)
		return;
	CancelPick();
	bigtime_t now = system_time();
	fWave.MakeEmpty();
	fWave.SetArea(Bounds());
	fWaveCount = 0;
	// King first, one by one from the four foundations (docs/design/
	// PATIENCE.md, choice 4).
	for (int32 rank = 13; rank >= 1; rank--) {
		for (int32 suit = 0; suit < kFoundationCount; suit++) {
			int32 card = make_card(suit, rank);
			BRect frame = _CardFrame(card);
			BPoint center((frame.left + frame.right + 1) / 2,
				(frame.top + frame.bottom + 1) / 2);
			fWave.AddPiece(center);
			fWaveCards[fWaveCount++] = card;
		}
	}
	fWave.Start(now);

	// Doubles' firework as the last cards fly.
	BRect bounds = Bounds();
	bigtime_t fire = fWave.Duration() * 7 / 10;
	fParty.MakeEmpty();
	fParty.SetSeed((uint32)now);
	fParty.AddBurst(BPoint(bounds.Width() / 2, bounds.Height() * 0.35f), 90,
		fire, 260);
	fParty.AddBurst(BPoint(bounds.Width() * 0.25f, bounds.Height() * 0.45f),
		50, fire + 250000, 210);
	fParty.AddBurst(BPoint(bounds.Width() * 0.75f, bounds.Height() * 0.4f),
		50, fire + 420000, 210);
	fParty.Start(now);

	fWaving = true;
	fWaveStart = now;
	fWaveEnd = now + std::max(fWave.Duration(), fParty.Duration());
	Invalidate();
}


void
TableView::StopWave()
{
	fWaving = false;
	fWaveCount = 0;
	fWave.MakeEmpty();
	fParty.MakeEmpty();
	Invalidate();
}


bool
TableView::IsWaving() const
{
	return fWaving;
}


void
TableView::FadeTable(bool out)
{
	bigtime_t now = system_time();
	float t = GlassTiles::progress(now, fFadeStart, kFadeLength);
	fFadeFrom = fFadeFrom + (fFadeTo - fFadeFrom) * t;
	fFadeTo = out ? 0 : 1;
	fFadeStart = now;
	Invalidate();
}


// #pragma mark - drawing


BPoint
TableView::_Shown(const Sprite& sprite, bigtime_t now) const
{
	BPoint where = sprite.to;
	if (sprite.moveStart != 0) {
		float t = GlassTiles::progress(now, sprite.moveStart, kMoveLength);
		if (t < 1) {
			float e = glide(t);
			where = BPoint(sprite.from.x + (sprite.to.x - sprite.from.x) * e,
				sprite.from.y + (sprite.to.y - sprite.from.y) * e);
		}
	}
	if (sprite.shakeStart != 0) {
		float t = GlassTiles::progress(now, sprite.shakeStart,
			kShakeLength);
		if (t < 1)
			where.x += sinf(t * (float)M_PI * 4) * 4 * (1 - t);
	}
	return where;
}


bool
TableView::_IsAnimating(bigtime_t now) const
{
	if ((fWaving && fWaveCount > 0) || fDragging)
		return true;
	if (now < fFadeStart + kFadeLength)
		return true;
	if (fHintStart != 0 && now < fHintStart + kHintLength)
		return true;
	for (int32 i = 0; i < kCardCount; i++) {
		const Sprite& sprite = fSprites[i];
		if ((sprite.moveStart != 0 && now < sprite.moveStart + kMoveLength)
			|| (sprite.flipping && now < sprite.flipStart + kFlipLength)
			|| (sprite.swellStart != 0
				&& now < sprite.swellStart + kSwellLength)
			|| (sprite.shakeStart != 0
				&& now < sprite.shakeStart + kShakeLength)
			|| (sprite.pebbleSince != 0
				&& now < sprite.pebbleSince + kPebbleFade))
			return true;
	}
	return false;
}


void
TableView::_ScheduleFrame(bigtime_t now)
{
	if (fWaving && fWaveCount > 0 && now >= fWaveEnd) {
		fWaveCount = -fWaveCount;
			// done: the cards stay gone until the next deal
		BMessenger(this).SendMessage(kMsgWaveDone);
	}
	if (fFrameRunner != NULL || !_IsAnimating(now))
		return;
	BMessage frame(kMsgTableFrame);
	fFrameRunner = new BMessageRunner(BMessenger(this), &frame, kFrame, 1);
	if (fFrameRunner->InitCheck() != B_OK) {
		delete fFrameRunner;
		fFrameRunner = NULL;
	}
}


void
TableView::Draw(BRect updateRect)
{
	bigtime_t now = system_time();
	// On a scaled desktop the frame has the pixels of the screen, and is
	// drawn 1:1 (docs/design/SCALING.md).
	const float scale = r5_sharp_scale();
	if (fArt.Width() > 0 && fArt.Scale() != scale)
		fArt.SetWidth(fArt.Width(), scale);
	BRect bounds(0, 0, floorf((Bounds().Width() + 1) * scale) - 1,
		floorf((Bounds().Height() + 1) * scale) - 1);
	if (fBuffer != NULL && fBuffer->Bounds() != bounds) {
		delete fBuffer;
		fBuffer = NULL;
	}
	if (fBuffer == NULL) {
		fBuffer = new(std::nothrow) BBitmap(bounds, B_BITMAP_ACCEPTS_VIEWS,
			B_RGBA32);
		if (fBuffer != NULL && fBuffer->InitCheck() == B_OK) {
			fBuffer->AddChild(new BView(bounds, "table buffer", B_FOLLOW_NONE,
				B_SUBPIXEL_PRECISE));
		} else {
			delete fBuffer;
			fBuffer = NULL;
		}
	}

	float fadeT = GlassTiles::progress(now, fFadeStart, kFadeLength);
	fFade = fFadeFrom + (fFadeTo - fFadeFrom) * fadeT;

	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	if (fBuffer != NULL && fBuffer->Lock()) {
		// A transparent frame, drawn with alpha, then onto the glass: the
		// window's glass shows between the cards.
		memset(fBuffer->Bits(), 0, fBuffer->BitsLength());
		BView* view = fBuffer->ChildAt(0);
		view->PushState();
		if (scale != 1.0f) {
			BAffineTransform units;
			units.ScaleBy(scale);
			view->SetTransform(units);
			// a turned card sets its own transform, inside this one
			view->PushState();
		}
		_DrawTable(view, now);
		if (scale != 1.0f)
			view->PopState();
		view->PopState();
		view->Sync();
		if (fFade < 0.999f) {
			uint8* bits = (uint8*)fBuffer->Bits();
			int32 length = fBuffer->BitsLength();
			for (int32 i = 3; i < length; i += 4)
				bits[i] = (uint8)(bits[i] * fFade);
		}
		fBuffer->Unlock();
		if (fFade > 0.001f && scale == 1.0f)
			DrawBitmap(fBuffer, B_ORIGIN);
		else if (fFade > 0.001f) {
			// The small part more keeps app_server's rounding on the size
			// of the frame, as for a page in Aomi.
			static const float kPart = 1.0f / 64;
			BRect place(0, 0, (bounds.Width() + 1 + kPart) / scale - 1,
				(bounds.Height() + 1 + kPart) / scale - 1);
			const uint32 flags = Flags();
			SetFlags(flags | B_SUBPIXEL_PRECISE);
			DrawBitmap(fBuffer, bounds, place);
			SetFlags(flags);
		}
	} else if (fFade > 0.5f) {
		PushState();
		_DrawTable(this, now);
		PopState();
	}
	_ScheduleFrame(now);
}


void
TableView::_PaintQuads(BView* view, const std::vector<Quad>& quads)
{
	// The quads of Doubles' glass look (GlassTiles), drawn with BView:
	// fills, the ring with its glow, and the low shadow as two soft fills.
	for (size_t i = 0; i < quads.size(); i++) {
		const Quad& quad = quads[i];
		int32 kind = (int32)(quad.shape[1] + 0.5f);
		BRect frame(quad.rect[0], quad.rect[1],
			quad.rect[0] + quad.rect[2] - 1, quad.rect[1] + quad.rect[3] - 1);
		float alpha = std::min(1.0f, std::max(0.0f, quad.color[3]));
		if (alpha <= 0.01f)
			continue;
		rgb_color color = make_color(
			(uint8)(quad.color[0] * 255 + 0.5f),
			(uint8)(quad.color[1] * 255 + 0.5f),
			(uint8)(quad.color[2] * 255 + 0.5f),
			(uint8)(alpha * 255 + 0.5f));
		float radius = std::min(quad.shape[0],
			std::min(frame.Width(), frame.Height()) / 2);
		switch (kind) {
			case kQuadRing:
			{
				float width = std::max(1.0f, quad.shape[3]);
				// The glow outside the ring.
				for (int32 step = 3; step >= 1; step--) {
					rgb_color glow = color;
					glow.alpha = (uint8)(color.alpha * 0.16f / step);
					view->SetHighColor(glow);
					view->SetPenSize(width + step * 3);
					BRect outer = frame.InsetByCopy(-width / 2 - step,
						-width / 2 - step);
					view->StrokeRoundRect(outer, radius + step,
						radius + step);
				}
				view->SetHighColor(color);
				view->SetPenSize(width);
				BRect ring = frame.InsetByCopy(-width / 2, -width / 2);
				view->StrokeRoundRect(ring, radius + width / 2,
					radius + width / 2);
				view->SetPenSize(1);
				break;
			}
			case kQuadShadow:
			{
				rgb_color soft = color;
				soft.alpha = (uint8)(color.alpha * 0.45f);
				view->SetHighColor(soft);
				BRect wide = frame.InsetByCopy(-1, -0.5f);
				wide.OffsetBy(0, 0.5f);
				view->FillRoundRect(wide, radius + 1, radius + 1);
				view->SetHighColor(color);
				view->FillRoundRect(frame, radius, radius);
				break;
			}
			case kQuadGlow:
			case kQuadStreak:
			case kQuadImage:
				break;
			default:
				view->SetHighColor(color);
				view->FillRoundRect(frame, radius, radius);
				break;
		}
	}
}


void
TableView::_DrawSuit(BView* view, int32 suit, BRect frame)
{
	// The faint suit of an empty foundation, drawn as a shape.
	float w = frame.Width();
	float h = frame.Height();
	float x = frame.left;
	float y = frame.top;
	BShape shape;
	switch (suit) {
		case kHearts:
		{
			shape.MoveTo(BPoint(x + w * 0.5f, y + h * 0.95f));
			BPoint a[3] = { BPoint(x + w * 0.25f, y + h * 0.75f),
				BPoint(x, y + h * 0.55f), BPoint(x, y + h * 0.32f) };
			BPoint b[3] = { BPoint(x, y + h * 0.12f),
				BPoint(x + w * 0.15f, y + h * 0.02f),
				BPoint(x + w * 0.27f, y + h * 0.02f) };
			BPoint c[3] = { BPoint(x + w * 0.38f, y + h * 0.02f),
				BPoint(x + w * 0.47f, y + h * 0.1f),
				BPoint(x + w * 0.5f, y + h * 0.2f) };
			BPoint d[3] = { BPoint(x + w * 0.53f, y + h * 0.1f),
				BPoint(x + w * 0.62f, y + h * 0.02f),
				BPoint(x + w * 0.73f, y + h * 0.02f) };
			BPoint e[3] = { BPoint(x + w * 0.85f, y + h * 0.02f),
				BPoint(x + w, y + h * 0.12f), BPoint(x + w, y + h * 0.32f) };
			BPoint f[3] = { BPoint(x + w, y + h * 0.55f),
				BPoint(x + w * 0.75f, y + h * 0.75f),
				BPoint(x + w * 0.5f, y + h * 0.95f) };
			shape.BezierTo(a);
			shape.BezierTo(b);
			shape.BezierTo(c);
			shape.BezierTo(d);
			shape.BezierTo(e);
			shape.BezierTo(f);
			shape.Close();
			break;
		}
		case kDiamonds:
			shape.MoveTo(BPoint(x + w * 0.5f, y));
			shape.LineTo(BPoint(x + w * 0.88f, y + h * 0.5f));
			shape.LineTo(BPoint(x + w * 0.5f, y + h));
			shape.LineTo(BPoint(x + w * 0.12f, y + h * 0.5f));
			shape.Close();
			break;
		case kSpades:
		{
			shape.MoveTo(BPoint(x + w * 0.5f, y + h * 0.02f));
			BPoint a[3] = { BPoint(x + w * 0.35f, y + h * 0.2f),
				BPoint(x, y + h * 0.38f), BPoint(x, y + h * 0.58f) };
			BPoint b[3] = { BPoint(x, y + h * 0.72f),
				BPoint(x + w * 0.12f, y + h * 0.8f),
				BPoint(x + w * 0.25f, y + h * 0.8f) };
			BPoint c[3] = { BPoint(x + w * 0.37f, y + h * 0.8f),
				BPoint(x + w * 0.45f, y + h * 0.74f),
				BPoint(x + w * 0.48f, y + h * 0.68f) };
			BPoint d[3] = { BPoint(x + w * 0.55f, y + h * 0.74f),
				BPoint(x + w * 0.63f, y + h * 0.8f),
				BPoint(x + w * 0.75f, y + h * 0.8f) };
			BPoint e[3] = { BPoint(x + w * 0.88f, y + h * 0.8f),
				BPoint(x + w, y + h * 0.72f), BPoint(x + w, y + h * 0.58f) };
			BPoint f[3] = { BPoint(x + w, y + h * 0.38f),
				BPoint(x + w * 0.65f, y + h * 0.2f),
				BPoint(x + w * 0.5f, y + h * 0.02f) };
			shape.BezierTo(a);
			shape.BezierTo(b);
			shape.BezierTo(c);
			shape.LineTo(BPoint(x + w * 0.52f, y + h * 0.68f));
			shape.BezierTo(d);
			shape.BezierTo(e);
			shape.BezierTo(f);
			shape.Close();
			break;
		}
		default:
		{
			// Clubs: three leaves.
			float r = w * 0.22f;
			view->FillEllipse(BPoint(x + w * 0.5f, y + h * 0.27f), r, r);
			view->FillEllipse(BPoint(x + w * 0.26f, y + h * 0.58f), r, r);
			view->FillEllipse(BPoint(x + w * 0.74f, y + h * 0.58f), r, r);
			view->FillEllipse(BPoint(x + w * 0.5f, y + h * 0.5f), r * 0.6f,
				r * 0.6f);
			break;
		}
	}
	if (suit == kSpades || suit == kClubs) {
		// The stem.
		shape.MoveTo(BPoint(x + w * 0.46f, y + h * 0.6f));
		shape.LineTo(BPoint(x + w * 0.36f, y + h * 0.98f));
		shape.LineTo(BPoint(x + w * 0.64f, y + h * 0.98f));
		shape.LineTo(BPoint(x + w * 0.54f, y + h * 0.6f));
		shape.Close();
	}
	// A shape is drawn from the pen location, which DrawString() moved.
	view->MovePenTo(B_ORIGIN);
	view->FillShape(&shape);
}


void
TableView::_DrawRecycle(BView* view, BRect frame)
{
	// A ring with an arrow on the empty stock: the waste goes back.
	BPoint center((frame.left + frame.right) / 2,
		(frame.top + frame.bottom) / 2);
	float radius = frame.Width() * 0.2f;
	view->SetPenSize(std::max(2.0f, frame.Width() / 30));
	view->StrokeArc(center, radius, radius, 60, 280);
	float angle = 60 * (float)M_PI / 180;
	BPoint tip(center.x + radius * cosf(angle),
		center.y - radius * sinf(angle));
	float size = radius * 0.45f;
	BPoint arrow[3] = { BPoint(tip.x - size * 0.9f, tip.y - size * 0.3f),
		BPoint(tip.x + size * 0.5f, tip.y - size * 0.6f),
		BPoint(tip.x + size * 0.2f, tip.y + size * 0.8f) };
	view->FillPolygon(arrow, 3);
	view->SetPenSize(1);
}


void
TableView::_DrawPlaces(BView* view)
{
	// Doubles' empty cell for every place; the cards lie over it.
	std::vector<Quad> quads;
	float radius = fGeometry.radius;
	GlassTiles::add_empty_cell(quads, _PileFrame(Pile(kPileStock)), fDark, 1,
		radius);
	GlassTiles::add_empty_cell(quads, _PileFrame(Pile(kPileWaste)), fDark, 1,
		radius);
	for (int32 f = 0; f < kFoundationCount; f++) {
		GlassTiles::add_empty_cell(quads,
			_PileFrame(Pile(kPileFoundation, f)), fDark, 1, radius);
	}
	for (int32 c = 0; c < kColumnCount; c++) {
		GlassTiles::add_empty_cell(quads, _PileFrame(Pile(kPileColumn, c)),
			fDark, 1, radius);
	}
	_PaintQuads(view, quads);

	rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	ink.alpha = 64;
	view->SetHighColor(ink);
	for (int32 f = 0; f < kFoundationCount; f++) {
		BRect frame = _PileFrame(Pile(kPileFoundation, f));
		float side = roundf(fGeometry.cardWidth * 0.42f);
		BRect suit(0, 0, side, side * 1.1f);
		suit.OffsetTo(roundf((frame.left + frame.right - side) / 2),
			roundf((frame.top + frame.bottom - side * 1.1f) / 2));
		_DrawSuit(view, f, suit);
	}
	if (fGame != NULL && fGame->CountCards(Pile(kPileStock)) == 0
		&& fGame->CountCards(Pile(kPileWaste)) > 0)
		_DrawRecycle(view, _PileFrame(Pile(kPileStock)));
}


/*!	The place, in units, of a picture of `width` by `height` pixels near
	`corner`, so that it lies on whole pixels of the frame.
*/
BRect
TableView::_OnPixels(BPoint corner, float width, float height) const
{
	const float pixels = fArt.Scale();
	const float left = roundf(corner.x * pixels) / pixels;
	const float top = roundf(corner.y * pixels) / pixels;
	return BRect(left, top, left + width / pixels - 1,
		top + height / pixels - 1);
}


void
TableView::_DrawCard(BView* view, int32 card, BPoint topLeft, bool faceUp,
	float scaleX, float scale, float angle, float alpha, bool shadow,
	float pebbleAlpha)
{
	float w = fGeometry.cardWidth;
	float h = fGeometry.cardHeight;
	float radius = fGeometry.radius;
	BRect frame(topLeft.x, topLeft.y, topLeft.x + w - 1, topLeft.y + h - 1);
	BPoint center(topLeft.x + w / 2, topLeft.y + h / 2);

	// A card that fades at the end of its flight gets smaller as well; a
	// picture with alpha has no opacity of its own in a BView.
	scale *= 0.5f + 0.5f * alpha;
	bool turned = fabsf(scaleX - 1) > 0.001f || fabsf(scale - 1) > 0.001f
		|| fabsf(angle) > 0.01f;
	if (turned) {
		BAffineTransform transform;
		transform.ScaleBy(center, scaleX * scale, scale);
		transform.RotateBy(center, angle * (float)M_PI / 180);
		view->SetTransform(transform);
	}
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	if (shadow) {
		std::vector<Quad> quads;
		GlassTiles::add_tile_shadow(quads, frame, alpha * (fDark ? 1.6f : 1),
			radius);
		_PaintQuads(view, quads);
	}

	// Pictures of another width (a resize in progress) are scaled.
	const bool scaled = turned || fArt.Width() != w;
	uint32 options = scaled ? B_FILTER_BITMAP_BILINEAR : 0;
	// On a scaled desktop one pixel of the picture on one of the frame.
	const float pixels = fArt.Scale();
	BRect place = frame;
	if (!scaled && pixels != 1.0f) {
		place = _OnPixels(frame.LeftTop(), fArt.PixelWidth(),
			fArt.PixelHeight());
	}
	if (!faceUp && fArt.Back() != NULL) {
		view->DrawBitmap(fArt.Back(), fArt.Back()->Bounds(), place, options);
		// The pebble only on a back that lies still, 1:1 in the middle; it
		// fades in after a turn (AGENTS.md, "The pebble").
		const BBitmap* pebble = turned ? NULL : fArt.Pebble(pebbleAlpha);
		if (pebble != NULL) {
			BRect bounds = pebble->Bounds();
			BSize size((bounds.Width() + 1) / pixels,
				(bounds.Height() + 1) / pixels);
			BPoint corner(center.x - size.width / 2,
				center.y - size.height / 2);
			if (pixels == 1.0f) {
				view->DrawBitmap(pebble, BPoint(floorf(corner.x),
					floorf(corner.y)));
			} else {
				view->DrawBitmap(pebble, bounds, _OnPixels(corner,
					bounds.Width() + 1, bounds.Height() + 1));
			}
		}
	} else if (faceUp && fArt.HasFaces())
		view->DrawBitmap(fArt.Faces(), fArt.FaceFrame(card), place, options);
	else {
		// Without the pictures: a plain card with its rank.
		view->SetHighColor(faceUp ? make_color(250, 252, 255)
			: make_color(0, 132, 255));
		view->FillRoundRect(frame, radius, radius);
		if (faceUp) {
			static const char* kRanks[] = { "A", "2", "3", "4", "5", "6",
				"7", "8", "9", "10", "J", "Q", "K" };
			BFont font(be_bold_font);
			font.SetSize(roundf(w * 0.24f));
			view->SetFont(&font);
			view->SetHighColor(card_is_red(card) ? make_color(229, 72, 77)
				: make_color(15, 23, 42));
			font_height height;
			font.GetHeight(&height);
			view->DrawString(kRanks[card_rank(card) - 1],
				BPoint(frame.left + w * 0.08f,
					frame.top + h * 0.04f + height.ascent));
			BRect suit(0, 0, w * 0.4f, w * 0.44f);
			suit.OffsetTo(frame.left + (w - suit.Width()) / 2,
				frame.top + (h - suit.Height()) / 2);
			_DrawSuit(view, card_suit(card), suit);
		}
	}

	// The thin light edge of Doubles' tiles: light on the back, a faint
	// slate line on a white face, so it shows on light glass.
	view->SetHighColor(faceUp ? make_color(15, 23, 42, 46)
		: make_color(255, 255, 255, 140));
	view->StrokeRoundRect(frame.InsetByCopy(0.5f, 0.5f), radius - 0.5f,
		radius - 0.5f);

	if (turned)
		view->SetTransform(BAffineTransform());
}


void
TableView::_DrawTable(BView* view, bigtime_t now)
{
	if (fGame == NULL)
		return;
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	_DrawPlaces(view);

	// The cards bottom up: resting, then moving, then the dragged run,
	// then those that fly away.
	const std::vector<Slot>* dragged = NULL;
	if (fDragging)
		dragged = &fGame->PileCards(fDragPile);
	bool isDragged[kCardCount] = {};
	if (dragged != NULL) {
		for (size_t i = std::max(0, fDragIndex); i < dragged->size(); i++)
			isDragged[(*dragged)[i].card] = true;
	}
	bool isPicked[kCardCount] = {};
	if (fPicked) {
		const std::vector<Slot>& picked = fGame->PileCards(fPickPile);
		for (size_t i = std::max(0, fPickIndex); i < picked.size(); i++)
			isPicked[picked[i].card] = true;
	}
	int32 waveIndex[kCardCount];
	for (int32 i = 0; i < kCardCount; i++)
		waveIndex[i] = -1;
	int32 waveCount = fWaving ? std::abs(fWaveCount) : 0;
	for (int32 i = 0; i < waveCount; i++)
		waveIndex[fWaveCards[i]] = i;

	struct Order {
		int32 card;
		int32 key;
	};
	Order order[kCardCount];
	for (int32 i = 0; i < kCardCount; i++) {
		const Sprite& sprite = fSprites[i];
		int32 key = sprite.z;
		bool moving = sprite.moveStart != 0
			&& now < sprite.moveStart + kMoveLength;
		if (moving)
			key += 1000;
		if (isDragged[i] || isPicked[i])
			key += 2000;
		if (waveIndex[i] >= 0) {
			BGameKit::wave_piece piece;
			if (fWave.GetPiece(waveIndex[i], now, &piece) == B_OK
				&& piece.flying)
				key = 3000 + waveIndex[i];
		}
		order[i].card = i;
		order[i].key = key;
	}
	std::sort(order, order + kCardCount,
		[](const Order& a, const Order& b) { return a.key < b.key; });

	BPoint dragLead;
	if (dragged != NULL && fDragIndex < (int32)dragged->size()) {
		dragLead = fSprites[(*dragged)[fDragIndex].card].to;
	}
	float lift = roundf(fGeometry.cardWidth * 0.08f);

	for (int32 n = 0; n < kCardCount; n++) {
		int32 card = order[n].card;
		Sprite& sprite = fSprites[card];
		BPoint where = _Shown(sprite, now);
		float angle = 0;
		float alpha = 1;
		if (isDragged[card]) {
			where = fDragWhere - fDragOffset + (sprite.to - dragLead);
		} else if (isPicked[card])
			where.y -= lift;
		if (waveIndex[card] >= 0) {
			BGameKit::wave_piece piece;
			if (fWave.GetPiece(waveIndex[card], now, &piece) == B_OK
				&& piece.flying) {
				if (piece.alpha <= 0.01f)
					continue;
				where = BPoint(piece.center.x - fGeometry.cardWidth / 2,
					piece.center.y - fGeometry.cardHeight / 2);
				angle = piece.angle;
				alpha = piece.alpha;
			}
		}

		// Turning over: narrow to nothing, then the other side widens.
		bool faceUp = sprite.faceUp;
		float scaleX = 1;
		if (sprite.flipping) {
			float t = GlassTiles::progress(now, sprite.flipStart,
				kFlipLength);
			if (t < 1) {
				scaleX = std::max(0.02f, fabsf(cosf(t * (float)M_PI)));
				if (t < 0.5f)
					faceUp = !faceUp;
			}
		}
		float scale = 1;
		if (sprite.swellStart != 0 && now >= sprite.swellStart) {
			float t = GlassTiles::progress(now, sprite.swellStart,
				kSwellLength);
			if (t < 1)
				scale = 1 + GlassTiles::kStretch * 1.3f * sinf(t * (float)M_PI);
		}

		// Only the cards that show cast a shadow: the top of a pile and
		// every card of a fan.
		bool shadow = true;
		if (sprite.pile.kind == kPileStock || sprite.pile.kind == kPileWaste
			|| sprite.pile.kind == kPileFoundation) {
			int32 count = fGame->CountCards(sprite.pile);
			shadow = fGame->TopCard(sprite.pile) == card || count < 2
				|| sprite.moveStart != 0;
		}
		// The pebble of a back waits while the card turns or swells, then
		// fades in.
		float pebbleAlpha = 1;
		bool still = scaleX == 1 && scale == 1 && angle == 0 && alpha >= 1;
		if (!still)
			sprite.pebbleSince = now;
		else if (sprite.pebbleSince != 0) {
			pebbleAlpha = GlassTiles::progress(now, sprite.pebbleSince,
				kPebbleFade);
			if (pebbleAlpha >= 1)
				sprite.pebbleSince = 0;
		}
		_DrawCard(view, card, BPoint(roundf(where.x), roundf(where.y)),
			faceUp, scaleX, scale, angle, alpha, shadow, pebbleAlpha);
	}

	// The hint: Doubles' yellow ring for a moment.
	if (fHintStart != 0 && now < fHintStart + kHintLength) {
		float t = GlassTiles::progress(now, fHintStart, kHintLength);
		static const float kRing[] = { 0, 0, 0.15f, 1, 0.75f, 1, 1, 0 };
		float strength = GlassTiles::keyframes(kRing, 4, t);
		BRect frame;
		if (fHintPile.kind == kPileStock)
			frame = _PileFrame(fHintPile);
		else {
			const std::vector<Slot>& cards = fGame->PileCards(fHintPile);
			if (fHintIndex >= 0 && fHintIndex < (int32)cards.size()) {
				frame = _CardFrame(cards[fHintIndex].card);
				frame = frame | _CardFrame(cards.back().card);
			}
		}
		if (frame.IsValid()) {
			std::vector<Quad> quads;
			GlassTiles::add_merge_ring(quads, frame, strength,
				fGeometry.radius);
			_PaintQuads(view, quads);
		}
	}

	// The keyboard and controller cursor: a 2 px R5 blue ring.
	if (fShowCursor && !fWaving) {
		BRect frame = _CursorFrame();
		if (frame.IsValid()) {
			rgb_color blue = GlassTiles::kR5Blue;
			view->SetHighColor(blue);
			view->SetPenSize(2);
			view->StrokeRoundRect(frame.InsetByCopy(-2, -2),
				fGeometry.radius + 2, fGeometry.radius + 2);
			view->SetPenSize(1);
		}
	}

	if (fWaving)
		fParty.Draw(view, now);
}


// #pragma mark - finding cards


bool
TableView::_IsStockPlace(BPoint where) const
{
	return _PileFrame(Pile(kPileStock)).Contains(where);
}


bool
TableView::_CardAt(BPoint where, Pile& pile, int32& index) const
{
	if (fGame == NULL)
		return false;
	// Where the cards show now: a card still on its way is found where it
	// is seen.
	bigtime_t now = system_time();
	// The columns, from the top card down.
	for (int32 c = 0; c < kColumnCount; c++) {
		Pile column(kPileColumn, c);
		const std::vector<Slot>& cards = fGame->PileCards(column);
		for (int32 i = (int32)cards.size() - 1; i >= 0; i--) {
			if (_ShownFrame(cards[i].card, now).Contains(where)) {
				pile = column;
				index = i;
				return true;
			}
		}
	}
	// The top card of the waste and of each foundation.
	Pile tops[1 + kFoundationCount] = { Pile(kPileWaste),
		Pile(kPileFoundation, 0), Pile(kPileFoundation, 1),
		Pile(kPileFoundation, 2), Pile(kPileFoundation, 3) };
	for (int32 i = 0; i < 1 + kFoundationCount; i++) {
		int32 count = fGame->CountCards(tops[i]);
		if (count > 0
			&& _ShownFrame(fGame->TopCard(tops[i]), now).Contains(where)) {
			pile = tops[i];
			index = count - 1;
			return true;
		}
	}
	return false;
}


Pile
TableView::_DropTarget(BRect cardFrame) const
{
	// The place the dragged card overlaps most among those that take it.
	Pile best;
	float bestArea = 0;
	for (int32 i = 0; i < kFoundationCount + kColumnCount; i++) {
		Pile pile = i < kFoundationCount ? Pile(kPileFoundation, i)
			: Pile(kPileColumn, i - kFoundationCount);
		if (!fGame->CanMove(fDragPile, fDragIndex, pile))
			continue;
		BRect zone = _PileFrame(pile);
		int32 count = fGame->CountCards(pile);
		if (pile.kind == kPileColumn && count > 0)
			zone = zone | _CardFrame(fGame->TopCard(pile));
		BRect overlap = zone & cardFrame;
		if (!overlap.IsValid())
			continue;
		float area = (overlap.Width() + 1) * (overlap.Height() + 1);
		if (area > bestArea) {
			bestArea = area;
			best = pile;
		}
	}
	return best;
}


// #pragma mark - the mouse and touch


void
TableView::MouseDown(BPoint where)
{
	MakeFocus(true);
	fShowCursor = false;
	if (fGame == NULL || fWaving || fFadeTo < 1)
		return;
	CancelPick();

	int32 clicks = 1;
	BMessage* message = Window()->CurrentMessage();
	if (message != NULL)
		message->FindInt32("clicks", &clicks);
	bigtime_t clickSpeed = 500000;
	get_click_speed(&clickSpeed);
	if (clicks >= 2 && system_time() - fLastTapMove < clickSpeed) {
		// The first click of a double click already sent the card to the
		// best place, its foundation first.
		return;
	}

	Pile pile;
	int32 index;
	if (_CardAt(where, pile, index)) {
		if (!fGame->CanLift(pile, index))
			return;
		fMouseDown = true;
		fDragging = false;
		fDragPile = pile;
		fDragIndex = index;
		fDragStart = where;
		fDragWhere = where;
		const std::vector<Slot>& cards = fGame->PileCards(pile);
		fDragOffset = where - _Shown(fSprites[cards[index].card],
			system_time());
		SetMouseEventMask(B_POINTER_EVENTS, B_NO_POINTER_HISTORY);
		return;
	}
	if (_IsStockPlace(where))
		fListener->TableTurnStock();
}


void
TableView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (!fMouseDown)
		return;
	fDragWhere = where;
	if (!fDragging && distance(where, fDragStart) > kDragDistance)
		fDragging = true;
	if (fDragging)
		Invalidate();
}


void
TableView::MouseUp(BPoint where)
{
	if (!fMouseDown)
		return;
	fMouseDown = false;
	if (fDragging)
		_EndDrag(where);
	else
		_Tap(fDragPile, fDragIndex);
}


void
TableView::_Tap(Pile pile, int32 index)
{
	if (fGame == NULL)
		return;
	Pile to = fGame->BestTarget(pile, index);
	if (to.kind == kPileNone) {
		Nudge(pile, index);
		fListener->TableRefused();
		return;
	}
	fLastTapMove = system_time();
	fListener->TableMove(pile, index, to);
}


void
TableView::_EndDrag(BPoint where)
{
	fDragging = false;
	const std::vector<Slot>& cards = fGame->PileCards(fDragPile);
	if (fDragIndex >= (int32)cards.size()) {
		Invalidate();
		return;
	}
	// The run starts from where it was let go, to its new place or back.
	bigtime_t now = system_time();
	BPoint lead = fSprites[cards[fDragIndex].card].to;
	BPoint dropped = where - fDragOffset;
	for (size_t i = fDragIndex; i < cards.size(); i++) {
		Sprite& sprite = fSprites[cards[i].card];
		sprite.from = dropped + (sprite.to - lead);
		sprite.moveStart = now;
	}
	BRect frame(dropped.x, dropped.y, dropped.x + fGeometry.cardWidth - 1,
		dropped.y + fGeometry.cardHeight - 1);
	Pile to = _DropTarget(frame);
	if (to.kind != kPileNone)
		fListener->TableMove(fDragPile, fDragIndex, to);
	else if (distance(where, fDragStart) > fGeometry.cardWidth / 2)
		fListener->TableRefused();
	Invalidate();
}


void
TableView::_CancelDrag()
{
	if (!fMouseDown)
		return;
	fMouseDown = false;
	if (fDragging) {
		fDragging = false;
		Sync(true);
	}
}


// #pragma mark - the keyboard and the controller


void
TableView::_ClampCursor()
{
	if (fGame == NULL)
		return;
	if (fCursor.kind == kPileColumn) {
		const std::vector<Slot>& cards = fGame->PileCards(fCursor);
		int32 first = (int32)cards.size();
		while (first > 0 && cards[first - 1].faceUp)
			first--;
		int32 last = (int32)cards.size() - 1;
		if (last < 0)
			fCursorIndex = 0;
		else
			fCursorIndex = std::max(std::min(first, last),
				std::min(fCursorIndex, last));
	} else
		fCursorIndex = std::max(0, fGame->CountCards(fCursor) - 1);
	if (fPicked && fPickIndex >= fGame->CountCards(fPickPile))
		fPicked = false;
}


BRect
TableView::_CursorFrame() const
{
	if (fGame == NULL)
		return BRect();
	const std::vector<Slot>& cards = fGame->PileCards(fCursor);
	if (cards.empty() || fCursor.kind == kPileStock)
		return _PileFrame(fCursor);
	int32 index = std::min(fCursorIndex, (int32)cards.size() - 1);
	BRect frame = _CardFrame(cards[index].card);
	if (fCursor.kind == kPileColumn)
		frame = frame | _CardFrame(cards.back().card);
	return frame;
}


void
TableView::MoveCursor(Direction direction)
{
	if (fGame == NULL || fWaving)
		return;
	if (!fShowCursor) {
		// The first press only shows where the cursor is.
		fShowCursor = true;
		_ClampCursor();
		Invalidate();
		return;
	}
	bool topRow = fCursor.kind != kPileColumn;
	switch (direction) {
		case kLeft:
		case kRight:
		{
			int32 step = direction == kLeft ? -1 : 1;
			if (topRow) {
				int32 slot = top_row_slot(fCursor) + step;
				if (slot == 2)
					slot += step;
				slot = std::max(0, std::min(6, slot));
				fCursor = top_row_pile(slot);
			} else {
				fCursor = Pile(kPileColumn,
					std::max(0, std::min(kColumnCount - 1,
						fCursor.index + step)));
				fCursorIndex = 99;
			}
			break;
		}
		case kUp:
			if (topRow)
				break;
			{
				const std::vector<Slot>& cards = fGame->PileCards(fCursor);
				if (fCursorIndex > 0 && fCursorIndex - 1 < (int32)cards.size()
					&& cards[fCursorIndex - 1].faceUp)
					fCursorIndex--;
				else
					fCursor = top_row_pile(fCursor.index);
			}
			break;
		case kDown:
			if (topRow) {
				fCursor = Pile(kPileColumn, top_row_slot(fCursor));
				fCursorIndex = 99;
			} else
				fCursorIndex++;
			break;
	}
	_ClampCursor();
	Invalidate();
}


void
TableView::Choose()
{
	if (fGame == NULL || fWaving)
		return;
	if (!fShowCursor) {
		fShowCursor = true;
		_ClampCursor();
		Invalidate();
		return;
	}
	if (!fPicked) {
		if (fCursor.kind == kPileStock) {
			fListener->TableTurnStock();
			return;
		}
		int32 index = fCursorIndex;
		if (fCursor.kind != kPileColumn)
			index = fGame->CountCards(fCursor) - 1;
		if (!fGame->CanLift(fCursor, index)) {
			fListener->TableRefused();
			return;
		}
		fPicked = true;
		fPickPile = fCursor;
		fPickIndex = index;
		Invalidate();
		return;
	}

	Pile from = fPickPile;
	int32 index = fPickIndex;
	fPicked = false;
	if (fCursor == from) {
		// Enter twice: the best place, as a tap.
		_Tap(from, index);
	} else if (fGame->CanMove(from, index, fCursor))
		fListener->TableMove(from, index, fCursor);
	else {
		fPicked = true;
		Nudge(from, index);
		fListener->TableRefused();
	}
	Invalidate();
}


bool
TableView::CancelPick()
{
	_CancelDrag();
	if (!fPicked)
		return false;
	fPicked = false;
	Invalidate();
	return true;
}


void
TableView::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes != 1) {
		BView::KeyDown(bytes, numBytes);
		return;
	}
	switch (bytes[0]) {
		case B_LEFT_ARROW:
			MoveCursor(kLeft);
			break;
		case B_RIGHT_ARROW:
			MoveCursor(kRight);
			break;
		case B_UP_ARROW:
			MoveCursor(kUp);
			break;
		case B_DOWN_ARROW:
			MoveCursor(kDown);
			break;
		case B_ENTER:
		case B_SPACE:
			Choose();
			break;
		case B_ESCAPE:
			if (!CancelPick() && fShowCursor) {
				fShowCursor = false;
				Invalidate();
			}
			break;
		case 'h':
		case 'H':
			fListener->TableHint();
			break;
		default:
			BView::KeyDown(bytes, numBytes);
			break;
	}
}


void
TableView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTableFrame:
			delete fFrameRunner;
			fFrameRunner = NULL;
			Invalidate();
			break;
		case kMsgWaveDone:
			fListener->TableWaveDone();
			break;
		case kMsgMakeArt:
			delete fArtRunner;
			fArtRunner = NULL;
			fArt.SetWidth(fGeometry.cardWidth, r5_sharp_scale());
			Invalidate();
			break;
		case B_COLORS_UPDATED:
			_UpdateColors();
			BView::MessageReceived(message);
			break;
		case B_FONTS_UPDATED:
			_Relayout(false);
			BView::MessageReceived(message);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}
