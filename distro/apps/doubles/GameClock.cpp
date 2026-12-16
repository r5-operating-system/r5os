/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The clock of a timed game (Patience, Memory).
 */


#include "GameClock.h"

#include <Message.h>
#include <MessageRunner.h>
#include <String.h>

#include <GameTime.h>
#include <HighScoreList.h>

#include <string.h>

#include "ScoreView.h"


static const bigtime_t kTickInterval = 250000;


GameClock::GameClock()
	:
	fTick(0),
	fElapsed(0),
	fRunningSince(0),
	fRunner(NULL)
{
}


GameClock::~GameClock()
{
	delete fRunner;
}


void
GameClock::SetTarget(BMessenger target, uint32 tick)
{
	fTarget = target;
	fTick = tick;
}


void
GameClock::Run(bool run)
{
	if (run && fRunningSince == 0) {
		fRunningSince = system_time();
		delete fRunner;
		BMessage tick(fTick);
		fRunner = new BMessageRunner(fTarget, &tick, kTickInterval);
	} else if (!run && fRunningSince != 0) {
		fElapsed += system_time() - fRunningSince;
		fRunningSince = 0;
		delete fRunner;
		fRunner = NULL;
	}
}


bigtime_t
GameClock::Elapsed() const
{
	if (fRunningSince == 0)
		return fElapsed;
	return fElapsed + system_time() - fRunningSince;
}


void
GameClock::Reset(bigtime_t elapsed)
{
	delete fRunner;
	fRunner = NULL;
	fRunningSince = 0;
	fElapsed = elapsed > 0 ? elapsed : 0;
}


void
show_game_clock(ScoreView* view, bigtime_t elapsed,
	const BGameKit::BHighScoreList* list, int64 moves, const char* label)
{
	char time[32];
	BGameKit::format_game_time(elapsed / 1000000, time, sizeof(time));
	char best[32];
	strlcpy(best, "-", sizeof(best));
	BGameKit::high_score_entry entry;
	if (list != NULL && list->GetEntry(0, &entry) == B_OK)
		BGameKit::format_game_time(entry.score, best, sizeof(best));
	BString count;
	count << moves;

	BString text(label);
	text.ReplaceFirst("%time%", time);
	text.ReplaceFirst("%best%", best);
	text.ReplaceFirst("%moves%", count.String());
	view->SetTexts(time, best, text.String());
	view->SetExtra(count.String());
}
