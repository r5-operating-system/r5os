/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BHighScoreList: a game's top 10 for one variant (a board size,
 * a level), kept in the person's own settings (docs/LIBR5.md, "Game Kit";
 * R5Book game-kit.html). libr5game.so. A higher score is better, unless
 * the list is set to B_HIGH_SCORE_LOWER_FIRST (a time: the fastest first).
 * First user: Doubles; Haiku's Sudoku keeps its best times in it.
 */
#ifndef _GAME_HIGH_SCORE_LIST_H
#define _GAME_HIGH_SCORE_LIST_H


#include <SupportDefs.h>


namespace BGameKit {


enum {
	B_HIGH_SCORE_COUNT			= 10,
		// places in one list
	B_HIGH_SCORE_NAME_LENGTH	= 10
		// characters of a name
};


// Which score comes first (SetOrder()). Added 15 Dec 2026 for Sudoku.
enum high_score_order {
	B_HIGH_SCORE_HIGHER_FIRST	= 0,
		// points: the highest first (the default)
	B_HIGH_SCORE_LOWER_FIRST	= 1,
		// a time in seconds: the fastest first
	B_HIGH_SCORE_FASTEST_FEWEST	= 2
		// added 16 Dec 2026 for Memory: a time in seconds, the fastest
		// first; with the same time, the lower detail (fewer moves) first
};


struct high_score_entry {
	char				name[B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
							// UTF-8, as it was typed
	int64				score;
	int64				detail;
							// what the game shows beside the score: the
							// highest tile, a time in seconds, ...
	bigtime_t			when;
							// real_time_clock_usecs() when it was added
	uint32				_reserved[4];
};


class BHighScoreList {
public:
								// The list `variant` ("4x4") in the file
								// `settingsName` of B_USER_SETTINGS_DIRECTORY,
								// a flattened BMessage that may hold the
								// game's own settings too: only the field
								// "high scores <variant>" is read and
								// written. Reads the file.
								BHighScoreList(const char* settingsName,
									const char* variant);
	virtual						~BHighScoreList();

			status_t			InitCheck() const;
			const char*			Variant() const;

			status_t			Load();
			status_t			Save();

			int32				CountEntries() const;
			status_t			GetEntry(int32 index,
									high_score_entry* entry) const;

			// The place (0 is the top) the score would get, or -1 when
			// it does not make the list. A score of 0 never does.
			int32				PlaceFor(int64 score) const;
			// Puts the score in its place and drops the last one when
			// the list is full. Returns the place, or -1. Not saved yet.
			int32				Add(const char* name, int64 score,
									int64 detail);
			status_t			SetName(int32 index, const char* name);
			void				MakeEmpty();

			// The name a new row starts with: the account's full name
			// (getpwuid()), else its login name, cleaned and cut to
			// B_HIGH_SCORE_NAME_LENGTH characters.
	static	status_t			GetDefaultName(char* name, size_t size);
			// Letters and digits of any script, the space and . - _ are
			// allowed.
	static	bool				IsNameCharacter(uint32 character);
			// Drops what is not allowed and cuts to the length.
	static	void				CleanName(const char* name, char* clean,
									size_t size);

			// Added 15 Dec 2026. The order of the list; the rows are
			// sorted again. A list made by the constructor is
			// B_HIGH_SCORE_HIGHER_FIRST; a time list sets
			// B_HIGH_SCORE_LOWER_FIRST before it is shown or added to.
			void				SetOrder(high_score_order order);
			high_score_order	Order() const;

			// Added 16 Dec 2026 for Memory. The place for a score with its
			// detail: with B_HIGH_SCORE_FASTEST_FEWEST an equal time with
			// fewer moves goes above. In the other orders the same as
			// PlaceFor(score). Add() places a row this way.
			int32				PlaceFor(int64 score, int64 detail) const;

private:
			struct Data;

			int32				_PlaceFor(int64 score, int64 detail,
									bool useDetail) const;

								BHighScoreList(const BHighScoreList&);
			BHighScoreList&		operator=(const BHighScoreList&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BGameKit


#endif	// _GAME_HIGH_SCORE_LIST_H
