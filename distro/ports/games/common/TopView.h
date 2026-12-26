/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The top of the window: a number or word at the left and at
 * the right, each with a note under it.
 */
#ifndef TOP_VIEW_H
#define TOP_VIEW_H


#include <Font.h>
#include <String.h>
#include <View.h>


class TopView : public BView {
public:
								TopView();

			void				SetTexts(const char* left,
									const char* leftNote,
									const char* right,
									const char* rightNote);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_Fonts(BFont& large, BFont& small) const;

			BString				fTexts[4];
				// left and its note, right and its note
};


#endif	// TOP_VIEW_H
