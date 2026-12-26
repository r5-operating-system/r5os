/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card that lies over the picture while the game stands still: a title,
 * a text and one or two buttons.
 */
#ifndef REDROCKS_GAME_CARD_H
#define REDROCKS_GAME_CARD_H


#include <Card.h>


class BButton;


struct CardText {
	const char*		title = NULL;
	const char*		text = NULL;
		// NULL for none; lines end with \n
	const char*		mainLabel = NULL;
	uint32			mainMessage = 0;
	const char*		otherLabel = NULL;
		// NULL for one button
	uint32			otherMessage = 0;
	bool			low = false;
		// at the foot of the picture, so that the title is seen
};


class GameCard : public BAppearanceKit::BCard {
public:
								GameCard(const CardText& text);

	virtual	void				AttachedToWindow();

			// In the middle of the parent. The letters become smaller when
			// it does not fit.
			void				Place();

			BButton*			MainButton() const { return fMain; }
			BButton*			OtherButton() const { return fOther; }

private:
			void				_SetSize(float size);

			BView*				fTitle;
			BView*				fText;
			BButton*			fMain;
			BButton*			fOther;
			const bool			fLow;
};


#endif	// REDROCKS_GAME_CARD_H
