/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The best times of a timed game (Patience, Memory).
 */


#include "BestTimesCard.h"

#include <CardLayout.h>
#include <Message.h>
#include <MessageRunner.h>

#include <HighScoreList.h>
#include <HighScoreView.h>


using BGameKit::BHighScoreList;


static const bigtime_t kFadeLength = 190000;
	// as Doubles' board fade


BestTimesCard::BestTimesCard(BCardLayout* cards,
	BGameKit::BHighScoreView* view, BMessenger target, uint32 faded)
	:
	fCards(cards),
	fView(view),
	fTarget(target),
	fFaded(faded),
	fFadeRunner(NULL),
	fShown(false)
{
}


BestTimesCard::~BestTimesCard()
{
	delete fFadeRunner;
}


void
BestTimesCard::Show(BHighScoreList* list, const char* title)
{
	if (fShown || list == NULL)
		return;
	fShown = true;
	list->Load();
	fView->SetList(list);
	fView->SetTitle(title);

	delete fFadeRunner;
	BMessage faded(fFaded);
	fFadeRunner = new BMessageRunner(fTarget, &faded, kFadeLength, 1);
}


void
BestTimesCard::Faded()
{
	delete fFadeRunner;
	fFadeRunner = NULL;
	if (!fShown)
		return;
	fCards->SetVisibleItem((int32)1);
	fView->MakeFocus(true);
}


bool
BestTimesCard::Close()
{
	if (!fShown)
		return false;
	delete fFadeRunner;
	fFadeRunner = NULL;
	if (fView->IsEnteringName())
		fView->FinishNameEntry();
	fShown = false;
	fCards->SetVisibleItem((int32)0);
	return true;
}


/*static*/ int32
BestTimesCard::ListWin(BHighScoreList* list, int64 time, int64 moves,
	char* name, size_t size)
{
	if (list == NULL)
		return -1;
	list->Load();
	BHighScoreList::GetDefaultName(name, size);
	return list->Add(name, time, moves);
}
