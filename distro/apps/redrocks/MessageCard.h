/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the card over the picture while the game stands still: the
 * start, a pause, what a statue says, the end. It has one or two buttons.
 */
#ifndef MESSAGE_CARD_H
#define MESSAGE_CARD_H


#include <String.h>

#include <Card.h>


class BButton;
class BStringView;
class BTextView;


class MessageCard : public BAppearanceKit::BCard {
public:
								MessageCard();

			// The first button is the main one. A second label of NULL
			// leaves that button out.
			void				SetTo(const char* title, const char* text,
									const char* first, uint32 firstWhat,
									const char* second = NULL,
									uint32 secondWhat = 0);
			uint32				FirstMessage() const { return fFirstWhat; }

			// In the middle of `room`, or low in it.
			void				PlaceIn(BRect room, bool low);

	virtual	void				AllAttached();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_SetTextColors();

			BStringView*		fTitle;
			BTextView*			fText;
			BButton*			fFirst;
			BButton*			fSecond;
			uint32				fFirstWhat;
};


#endif	// MESSAGE_CARD_H
