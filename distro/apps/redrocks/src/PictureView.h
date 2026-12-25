/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The picture of the game, a whole number of times as large in the pixels
 * of the screen, and what the person does on it: keys and fingers.
 */
#ifndef REDROCKS_PICTURE_VIEW_H
#define REDROCKS_PICTURE_VIEW_H


#include <View.h>

#include <memory>
#include <vector>

#include "Canvas.h"
#include "Stage.h"
#include "TouchPad.h"


class BBitmap;
class GameCard;
struct CardText;


class PictureView : public BView {
public:
								PictureView();
	virtual						~PictureView();

			// The size at `zoom` pixels of the screen for each of the
			// game, on a screen of `scale`.
	static	BSize				SizeFor(int32 zoom, float scale);

			Canvas&				Picture() { return fCanvas; }
			// Shows what is in Picture() now, with `border` round it.
			void				Show(uint8_t border);
			using BView::Show;

			// While a card is there, or the game stands still, fingers and
			// keys are not for the game.
			void				SetPlaying(bool playing);
			void				SetCard(const CardText* text);
			GameCard*			Card() const { return fCard; }

			// What is held, and what was pressed since the last call.
			void				TakeInput(Input& input, bool& key);
			void				ForgetInput();
			// A controller is used: no buttons for fingers.
			void				HideTouchPad();

	virtual	void				AttachedToWindow();
	virtual	void				FrameResized(float width, float height);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				KeyDown(const char* bytes, int32 count);
	virtual	void				KeyUp(const char* bytes, int32 count);
	virtual	void				MouseDown(BPoint where);

private:
	struct HeldKey {
		int32		code;
		uint32		action;
	};

	enum Arrow {
		// Quarter turns to the right.
		kArrowRight = 0,
		kArrowDown,
		kArrowLeft,
		kArrowUp,

		kArrowCount
	};

			uint32				_ActionOf(const BMessage& message) const;
			void				_Layout();
			void				_Compose(uint8_t border);
			void				_Touched(const BMessage& message);
			void				_DrawArrow(Arrow which, BPoint center,
									float side);
			void				_DrawTouchPad();

			Canvas				fCanvas;
			std::unique_ptr<BBitmap> fBitmap;
				// the whole view, in the pixels of the screen
			float				fScale;
			int32				fZoom;
			int32				fLeft;
			int32				fTop;
			uint8_t				fBorder;
			bool				fBorderDrawn;
			bool				fPlaying;
			std::vector<HeldKey> fHeld;
			uint32				fTapped;
				// pressed since the last call, also when let go already
			bool				fKey;
			TouchPad			fTouchPad;
			bool				fPadShown;
			std::unique_ptr<BBitmap> fArrows[kArrowCount];
				// made when they are drawn
			GameCard*			fCard;
};


#endif	// REDROCKS_PICTURE_VIEW_H
