/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the table. The cards and the empty places lie straight on the
 * window's glass (docs/design/PATIENCE.md, choice 6), so the table is a
 * BView, not the Vulkan surface, which is opaque only. Each frame is drawn
 * into a bitmap with alpha first and then onto the glass with
 * B_ALPHA_COMPOSITE, so a moving card never flickers. Cards glide to their
 * places, turn over, swell on a foundation and leave in the card wave
 * when the game is won. Input: drag, tap (the best place), the keyboard
 * cursor and the game controller through the window.
 */
#ifndef PATIENCE_TABLE_VIEW_H
#define PATIENCE_TABLE_VIEW_H


#include <View.h>

#include <PartyEffect.h>
#include <WaveEffect.h>

#include <vector>

#include "CardArt.h"
#include "GlassTiles.h"
#include "Klondike.h"


class BBitmap;
class BMessageRunner;


// What the table asks of its window: the window changes the game, then
// calls TableView::Sync().
class TableListener {
public:
	virtual						~TableListener() {}

	virtual	void				TableTurnStock() = 0;
	virtual	void				TableMove(Klondike::Pile from, int32 index,
									Klondike::Pile to) = 0;
	// A tap or a drop that goes nowhere.
	virtual	void				TableRefused() = 0;
	// The key H.
	virtual	void				TableHint() = 0;
	virtual	void				TableWaveDone() = 0;
};


class TableView : public BView {
public:
								TableView(TableListener* listener);
	virtual						~TableView();

			// The game the table shows; not owned.
			void				SetGame(const Klondike::Game* game);
			// The game changed: every card glides to its new place.
			// Without `animate` they are there at once (a new deal, a
			// restored game).
			void				Sync(bool animate);

			// The hint ring on the cards from `index` in `from` (on the
			// stock when `from` is the stock), for a moment.
			void				ShowHint(Klondike::Pile from, int32 index);
			// A card that would not go anywhere shakes.
			void				Nudge(Klondike::Pile from, int32 index);

			// The card wave, then the firework; TableWaveDone() after. A
			// new size keeps it going; StopWave() ends it (a new deal).
			void				StartWave();
			void				StopWave();
			bool				IsWaving() const;
			// The cards fade before the best times stand in their place.
			void				FadeTable(bool out);

			// The keyboard and controller cursor.
			enum Direction {
				kLeft = 0,
				kRight,
				kUp,
				kDown
			};
			void				MoveCursor(Direction direction);
			// Enter or A: turns the stock, lifts the cards under the
			// cursor, or puts lifted cards down where the cursor is.
			void				Choose();
			// Escape or B: puts lifted cards back. False when none were.
			bool				CancelPick();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);

	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

			// The size of a table whose cards are `cardWidth` wide, by the
			// same geometry as the layout: seven columns and eight gaps
			// across; the top row, a gap and a column of six squeezed
			// face-down and twelve squeezed face-up cards down.
	static	BSize				SizeForCard(float cardWidth);
			// The card width at 12 points the window opens with, and the
			// least one.
	static	float				PreferredCardWidth();
	static	float				MinCardWidth();
			float				CardWidth() const
									{ return fGeometry.cardWidth; }

private:
			struct Sprite {
				BPoint			position;
					// where it shows now, top left
				BPoint			from;
				BPoint			to;
				bigtime_t		moveStart;
				int32			z;
				Klondike::Pile	pile;
				bool			faceUp;
				bool			flipping;
				bigtime_t		flipStart;
				bigtime_t		swellStart;
				bigtime_t		shakeStart;
				bigtime_t		pebbleSince;
					// the back lay still from then: its pebble fades in
				bool			placed;
			};

			struct Geometry {
				float			cardWidth;
				float			cardHeight;
				float			gap;
				float			left;
				float			top;
				float			columnTop;
				float			radius;
			};

			// Places the piles for the view's size. With `soon`, a new card
			// width makes its pictures a moment later (a resize in
			// progress draws the old ones scaled).
			void				_Layout(bool soon = false);
			void				_Relayout(bool soon);
			BPoint				_PileOrigin(Klondike::Pile pile) const;
			BRect				_PileFrame(Klondike::Pile pile) const;
			// The fan offsets of a column, squeezed so it fits.
			void				_ColumnOffsets(int32 column, float& down,
									float& up) const;
			// Where every card lies in the game as it is.
			void				_Targets(BPoint targets[Klondike::kCardCount],
									int32 z[Klondike::kCardCount],
									Klondike::Pile piles[
										Klondike::kCardCount]) const;
			bool				_CardAt(BPoint where, Klondike::Pile& pile,
									int32& index) const;
			bool				_IsStockPlace(BPoint where) const;
			Klondike::Pile		_DropTarget(BRect cardFrame) const;
			// Where the card rests, and where it shows now.
			BRect				_CardFrame(int32 card) const;
			BRect				_ShownFrame(int32 card, bigtime_t now) const;

			void				_Tap(Klondike::Pile pile, int32 index);
			void				_EndDrag(BPoint where);
			void				_CancelDrag();

			BPoint				_Shown(const Sprite& sprite,
									bigtime_t now) const;
			bool				_IsAnimating(bigtime_t now) const;
			void				_ScheduleFrame(bigtime_t now);
			void				_DrawTable(BView* view, bigtime_t now);
			void				_DrawPlaces(BView* view);
			BRect				_OnPixels(BPoint corner, float width,
									float height) const;
			void				_DrawCard(BView* view, int32 card,
									BPoint topLeft, bool faceUp,
									float scaleX, float scale, float angle,
									float alpha, bool shadow,
									float pebbleAlpha);
			void				_DrawSuit(BView* view, int32 suit,
									BRect frame);
			void				_DrawRecycle(BView* view, BRect frame);
			void				_PaintQuads(BView* view,
									const std::vector<Quad>& quads);
			void				_UpdateColors();
			void				_ClampCursor();
			BRect				_CursorFrame() const;

			TableListener*		fListener;
			const Klondike::Game* fGame;
			CardArt				fArt;
			Geometry			fGeometry;
			Sprite				fSprites[Klondike::kCardCount];
			bool				fDark;

			// Dragging
			bool				fMouseDown;
			bool				fDragging;
			Klondike::Pile		fDragPile;
			int32				fDragIndex;
			BPoint				fDragStart;
			BPoint				fDragWhere;
			BPoint				fDragOffset;
			bigtime_t			fLastTapMove;

			// The keyboard cursor and the lifted cards.
			bool				fShowCursor;
			Klondike::Pile		fCursor;
			int32				fCursorIndex;
			bool				fPicked;
			Klondike::Pile		fPickPile;
			int32				fPickIndex;

			Klondike::Pile		fHintPile;
			int32				fHintIndex;
			bigtime_t			fHintStart;

			bool				fWaving;
			bigtime_t			fWaveStart;
			bigtime_t			fWaveEnd;
			int32				fWaveCards[Klondike::kCardCount];
			int32				fWaveCount;
			BGameKit::BWaveEffect fWave;
			BGameKit::BPartyEffect fParty;

			float				fFade;
				// 1: the table shows; 0: faded for the best times
			float				fFadeFrom;
			float				fFadeTo;
			bigtime_t			fFadeStart;

			BMessageRunner*		fFrameRunner;
			BMessageRunner*		fArtRunner;
			BBitmap*			fBuffer;
};


#endif	// PATIENCE_TABLE_VIEW_H
