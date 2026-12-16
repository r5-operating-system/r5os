/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the score at the top right, in large numbers, with the best
 * score small under it behind a gold crown (docs/design/DOUBLES.md,
 * "Look"). It draws straight on the window's glass. Sudoku shows its
 * clock and best time in it (docs/design/SUDOKU.md, "Time and best
 * times").
 */
#ifndef DOUBLES_SCORE_VIEW_H
#define DOUBLES_SCORE_VIEW_H


#include <String.h>
#include <View.h>


class ScoreView : public BView {
public:
								ScoreView();

			void				SetScores(int64 score, int64 best);
			// Any text in the place of the numbers, such as a time
			// ("4:12"), and what a screen reader says.
			void				SetTexts(const char* value, const char* best,
									const char* label);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_Fonts(BFont& score, BFont& best) const;
			BString				fValue;
			BString				fBestText;
			BString				fLabel;
};


#endif	// DOUBLES_SCORE_VIEW_H
