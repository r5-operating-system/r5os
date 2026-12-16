/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the score at the top right, in large numbers, with the best
 * score small under it behind a gold crown (docs/design/DOUBLES.md,
 * "Look"). It draws straight on the window's glass.
 */
#ifndef DOUBLES_SCORE_VIEW_H
#define DOUBLES_SCORE_VIEW_H


#include <View.h>


class ScoreView : public BView {
public:
								ScoreView();

			void				SetScores(int64 score, int64 best);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_Fonts(BFont& score, BFont& best) const;
			void				_UpdateLabel();

			int64				fScore;
			int64				fBest;
};


#endif	// DOUBLES_SCORE_VIEW_H
