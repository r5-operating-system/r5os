/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The best times of a timed game, shared by Patience and Memory: the
 * pixel list (BGameKit::BHighScoreView) as the second card of the window's
 * BCardLayout, after the board. Show() lets the board fade out first (the
 * window fades its own board and sends nothing); after the fade the window
 * passes the `faded` message on to Faded(), and the list stands on the
 * window's glass in the board's place.
 */
#ifndef BEST_TIMES_CARD_H
#define BEST_TIMES_CARD_H


#include <Messenger.h>
#include <OS.h>


class BCardLayout;
class BMessageRunner;

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
}


class BestTimesCard {
public:
								// `cards` shows the board as item 0 and
								// `view` as item 1.
								BestTimesCard(BCardLayout* cards,
									BGameKit::BHighScoreView* view,
									BMessenger target, uint32 faded);
								~BestTimesCard();

			bool				IsShown() const { return fShown; }

			// Shows `list` under `title`, after the board's fade.
			void				Show(BGameKit::BHighScoreList* list,
									const char* title);
			// The fade is over: the list in the board's place, with the
			// keyboard focus.
			void				Faded();
			// Back to the board; a name being typed is kept. False when
			// the list was not shown.
			bool				Close();

			// A won game on `list`, with the name of the last entry in
			// `name`: its place, or -1 when it does not make the list.
			// Not saved yet.
	static	int32				ListWin(BGameKit::BHighScoreList* list,
									int64 time, int64 moves, char* name,
									size_t size);

private:
								BestTimesCard(const BestTimesCard&);
			BestTimesCard&		operator=(const BestTimesCard&);

			BCardLayout*		fCards;
			BGameKit::BHighScoreView* fView;
			BMessenger			fTarget;
			uint32				fFaded;
			BMessageRunner*		fFadeRunner;
			bool				fShown;
};


#endif	// BEST_TIMES_CARD_H
