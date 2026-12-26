/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The levels of a pack as little boxes: done, the one being played, and the
 * ones that are still closed. All of them are in view at every size.
 */
#ifndef LEVELS_VIEW_H
#define LEVELS_VIEW_H


#include <View.h>


enum {
	kMsgLevelChosen = 'lolv',
		// to the window: "level", int32
	kMsgCloseLevels = 'locl'
};


class LevelsView : public BView {
public:
								LevelsView();

			// `open` levels can be chosen, the first `done` of them are
			// solved; `current` is -1 when another pack is played.
			void				SetLevels(int32 count, int32 open,
									int32 done, int32 current);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);

			void				MoveCursor(int32 dx, int32 dy);
			void				ChooseCursor();

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();

private:
			void				_Layout(int32& columns, float& side,
									float& gap) const;
			BRect				_Frame(int32 level) const;
			int32				_LevelAt(BPoint where) const;
			void				_Choose(int32 level);

			int32				fCount;
			int32				fOpen;
			int32				fDone;
			int32				fCurrent;
			int32				fCursor;
			bool				fCursorShown;
			int32				fHover;
};


#endif	// LEVELS_VIEW_H
