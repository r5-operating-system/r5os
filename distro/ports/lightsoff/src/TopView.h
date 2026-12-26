/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The top of the window: the moves at the left, the level at the right.
 */
#ifndef TOP_VIEW_H
#define TOP_VIEW_H


#include <Font.h>
#include <String.h>
#include <View.h>


class TopView : public BView {
public:
								TopView();

			void				SetTexts(const char* moves,
									const char* movesNote,
									const char* level,
									const char* levelNote);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_Fonts(BFont& large, BFont& small) const;

			BString				fTexts[4];
				// moves and its note, level and its note
};


#endif	// TOP_VIEW_H
