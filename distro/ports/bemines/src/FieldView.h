/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of BeMines on the window's glass. It grows with the window,
 * takes the mouse, a finger and the keyboard, and asks its listener to
 * change the game.
 */
#ifndef FIELD_VIEW_H
#define FIELD_VIEW_H


#include <OS.h>
#include <View.h>

#include <vector>

#include "TileSet.h"


class BBitmap;
class BMessageRunner;
class MineGame;


class FieldListener {
public:
	virtual						~FieldListener() {}

	virtual	void				FieldOpen(int32 x, int32 y) = 0;
	virtual	void				FieldMark(int32 x, int32 y) = 0;
	virtual	void				FieldOpenAround(int32 x, int32 y) = 0;
	virtual	void				FieldSonar(int32 x, int32 y) = 0;
	virtual	void				FieldNewGame() = 0;
	virtual	void				FieldResume() = 0;
			// A tile is held down, or let go.
	virtual	void				FieldHeld(bool held) = 0;
};


class FieldView : public BView {
public:
								FieldView(FieldListener* listener,
									TileSet& tiles);
	virtual						~FieldView();

			// The game must live as long as the view.
			void				SetGame(const MineGame* game);
			// Shows the changes of the game. After a loss the mines show
			// from the hit tile outwards.
			void				Sync(bool ripple);
			// Other pictures, or the same in other colors.
			void				TilesChanged();
			// A paused field shows no numbers and no marks.
			void				SetPaused(bool paused);
			// A click puts a flag instead of opening: for one button or a
			// finger.
			void				SetMarking(bool marking);
			void				SetShowMines(bool show);
			void				Fade(bool out);

			void				MoveCursor(int32 dx, int32 dy);
			// The tile under the keyboard's or controller's cursor. False
			// when there is none yet; it then shows one.
			bool				GetCursor(int32& x, int32& y);

			// The size for tiles of `side` units.
			BSize				SizeFor(float side) const;
			float				Side() const;
				// a tile now, in units

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

private:
			void				_Layout();
			void				_DrawBoard();
			TilePicture			_PictureFor(int32 x, int32 y) const;
			bool				_IsHeld(int32 x, int32 y) const;
			void				_ShowTiles(float radius);
			void				_ComposeTile(int32 index);
			void				_ComposeAll();
			bool				_TileAt(BPoint where, int32& x,
									int32& y) const;
			BRect				_TileFrame(int32 x, int32 y) const;
			void				_SetHeld(int32 x, int32 y, int32 reach);
			void				_StartFrames();
			void				_NextFrame();
			void				_DrawPause();
			void				_DrawCursor();
			float				_Padding() const;

			FieldListener*		fListener;
			TileSet&			fTiles;
			const MineGame*		fGame;
			std::vector<uint8>	fShown;
				// the TilePicture of each tile on the screen
			int32				fColumns;
			int32				fRows;

			// In screen pixels.
			float				fScale;
			int32				fSide;
			int32				fLeft;
			int32				fTop;
			BBitmap*			fBuffer;
			std::vector<uint32>	fBoard;
				// the glass board behind the tiles

			uint32				fButtons;
				// held down since the mouse went down, 0 when none
			uint32				fModifiers;
			int32				fHeldX;
			int32				fHeldY;
			int32				fHeldReach;
				// 1 when the eight tiles around it are held too, -1 for
				// no tile

			bool				fPaused;
			bool				fMarking;
			bool				fShowMines;
			bool				fCursorShown;
			int32				fCursorX;
			int32				fCursorY;

			bigtime_t			fRippleStart;
				// 0 when there is none
			float				fFade;
			float				fFadeFrom;
			float				fFadeTo;
			bigtime_t			fFadeStart;
			BMessageRunner*		fFrames;
};


#endif	// FIELD_VIEW_H
