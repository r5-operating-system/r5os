/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card over the field when a game is over: a title, a line and a button.
 */
#ifndef GAME_CARD_H
#define GAME_CARD_H


#include <Font.h>
#include <OS.h>
#include <Rect.h>
#include <String.h>

#include <vector>

#include <GlassTiles.h>


class Atlas;


// `font`, smaller when `text` would be wider than `width`.
BFont					fitting_font(BFont font, const char* text,
							float width);


class GameCard {
public:
								GameCard();

			void				SetLook(bool dark, float cardCorner,
									float buttonCorner);
			// Comes over the field from `start` on; Clear() takes it away.
			void				Set(const char* title, const char* text,
									const char* action, bigtime_t start);
			void				Clear() { fStart = 0; }
			bool				IsSet() const { return fStart != 0; }
			bool				IsShown(bigtime_t now) const
									{ return IsSet() && now >= fStart; }

			// Over the middle of `board`. False when the atlas is full.
			bool				Add(BRect board, bigtime_t now, float alpha,
									Atlas& atlas, std::vector<Quad>& quads,
									SceneState& state) const;

private:
			bool				_Add(BRect board, float alpha, Atlas& atlas,
									std::vector<Quad>& quads) const;

			BString				fTitle;
			BString				fText;
			BString				fAction;
			bigtime_t			fStart;
				// 0: no card
			bool				fDark;
			float				fCardCorner;
			float				fButtonCorner;
};


#endif	// GAME_CARD_H
