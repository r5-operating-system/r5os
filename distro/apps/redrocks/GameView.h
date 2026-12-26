/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the picture of the game and the keys that are held. The
 * picture is drawn a whole number of times as large as it is, in the pixels
 * of the screen, so that it is sharp at every Scale.
 */
#ifndef GAME_VIEW_H
#define GAME_VIEW_H


#include <View.h>

#include "Canvas.h"


class BBitmap;
class MessageCard;

namespace RedRocks {
	class Game;
}


// To the window: a key was pressed while the card shows, or one that is
// about the game as a whole.
enum {
	kMsgCardKey	= 'tcrd',
	kMsgPause	= 'tpau'
};


class GameView : public BView {
public:
								GameView(const RedRocks::Game& game);
	virtual						~GameView();

			// Draws the game as it is now.
			void				ShowFrame();

			MessageCard*		Card() const { return fCard; }
			void				ShowCard(bool low);
			void				HideCard();
			bool				IsCardShown() const { return fCardShown; }

			// How many pixels of the screen one unit of the window is.
			float				ScreenScale() const;
			// The size this view needs to show the picture this many times
			// as large in pixels of the screen, without a border.
			BSize				SizeFor(int32 times) const;

			// The keys that are held, and those pressed since the last
			// call (RedRocks::kInput...).
			uint32				HeldKeys() const { return fHeld; }
			uint32				TakePressedKeys();
			void				ForgetKeys();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				KeyUp(const char* bytes, int32 numBytes);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_PlaceAll();
			void				_PlacePicture();
			void				_FillBitmap();
			void				_SetKey(uint32 input, bool down);

			const RedRocks::Game& fGame;
			RedRocks::Canvas	fCanvas;
			BBitmap*			fBitmap;
			int32				fEnlarge;
				// how many times the bitmap is as large as the canvas
			BRect				fPicture;
			MessageCard*		fCard;
			bool				fCardShown;
			bool				fCardLow;
			uint32				fHeld;
			uint32				fPressed;
};


#endif	// GAME_VIEW_H
