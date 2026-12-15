/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BHighScoreView: a BHighScoreList shown like an arcade machine
 * of the past, in BPixelFont squares straight on the window (no card, no
 * box; made glass with set_view_glass(), the window's glass shows
 * through), with the name entry of a new
 * row (docs/LIBR5.md, "Game Kit"; R5Book game-kit.html). libr5game.so.
 */
#ifndef _GAME_HIGH_SCORE_VIEW_H
#define _GAME_HIGH_SCORE_VIEW_H


#include <Messenger.h>
#include <View.h>


class BMessageRunner;


namespace BGameKit {


class BHighScoreList;


// To the target (SetTarget()). B_HIGH_SCORE_NAME_ENTERED carries "index"
// (int32) and "name" (string) after the list was saved.
enum {
	B_HIGH_SCORE_NAME_ENTERED		= 'hsne',
	B_HIGH_SCORE_CLOSE_REQUESTED	= 'hscl',
		// Escape, or a click, while no name is typed
	B_HIGH_SCORE_NEW_GAME_REQUESTED	= 'hsng'
		// Enter while no name is typed
};

// How the column beside the score shows high_score_entry::detail, and
// (SetScoreFormat()) how the score itself is shown.
enum high_score_detail {
	B_HIGH_SCORE_DETAIL_NONE	= 0,
	B_HIGH_SCORE_DETAIL_NUMBER	= 1,
		// as a number, in the accent blue (Doubles: the highest tile)
	B_HIGH_SCORE_DETAIL_TIME	= 2
		// seconds, as minutes and seconds: M.SS (Sudoku's best times)
};


class BHighScoreView : public BView {
public:
								BHighScoreView(const char* name);
	virtual						~BHighScoreView();

			// The list is not owned; it must live as long as the view
			// shows it. NULL shows an empty list.
			void				SetList(BHighScoreList* list);
			BHighScoreList*		List() const;

			// The title in large pixels, such as "HIGH SCORES 4x4", and
			// the head of the detail column, such as "TILE".
			void				SetTitle(const char* title);
			void				SetDetail(high_score_detail detail,
									const char* label);

			void				SetTarget(BMessenger target);

			// Makes the row `index` (from BHighScoreList::Add()) the new
			// row: gold, blinking, filled in with `name`. Typing adds to
			// it, Backspace erases, Enter saves what was typed, Escape
			// saves `name`. Takes the keyboard focus.
			status_t			StartNameEntry(int32 index,
									const char* name);
			bool				IsEnteringName() const;
			void				CancelNameEntry();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

			// Added 15 Dec 2026. How the score column shows
			// high_score_entry::score (B_HIGH_SCORE_DETAIL_NUMBER, the
			// default, or B_HIGH_SCORE_DETAIL_TIME), and its head, such
			// as "TIME"; NULL keeps "SCORE".
			void				SetScoreFormat(high_score_detail format,
									const char* label);

			// Added 15 Dec 2026 for Patience. Ends the name entry with
			// what was typed so far, as Enter does (the default name when
			// nothing was typed), saves the list and sends
			// B_HIGH_SCORE_NAME_ENTERED: for a window that closes while a
			// name is typed.
			void				FinishNameEntry();

private:
			struct Data;

			void				_FinishEntry(bool keepTyped);
			void				_Send(uint32 what, int32 index,
									const char* name);
			void				_UpdateBlink();

	virtual	void				_ReservedHighScoreView1();
	virtual	void				_ReservedHighScoreView2();
	virtual	void				_ReservedHighScoreView3();
	virtual	void				_ReservedHighScoreView4();

								BHighScoreView(const BHighScoreView&);
			BHighScoreView&		operator=(const BHighScoreView&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BGameKit


#endif	// _GAME_HIGH_SCORE_VIEW_H
