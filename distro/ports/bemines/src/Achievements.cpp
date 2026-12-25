/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BeMines' achievements.
 */


#include "Achievements.h"

#include <Catalog.h>

#include <algorithm>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Achievements"


static const char* const kFields[Achievements::kGroupCount]
		[Achievements::kPerGroup] = {
	{ "beg0", "beg1" }, { "int0", "int1" }, { "exp0", "exp1" },
	{ "gen0", "gen1" }
};
static const char* const kWonField = "gameswon";


Achievements::Achievements()
{
	Reset();
}


void
Achievements::AddWin(int32 level, int64 seconds, BStringList& unlocked)
{
	fGamesWon++;
	_Unlock(kAnyLevel, 0, unlocked);
	if (fGamesWon >= 5)
		_Unlock(kAnyLevel, 1, unlocked);
	if (level < kLevelBeginner || level > kLevelExpert)
		return;
	if (seconds < 100)
		_Unlock(level, 0, unlocked);
	if (seconds < 50)
		_Unlock(level, 1, unlocked);
}


void
Achievements::Reset()
{
	fGamesWon = 0;
	for (int32 group = 0; group < kGroupCount; group++) {
		for (int32 i = 0; i < kPerGroup; i++)
			fUnlocked[group][i] = false;
	}
}


bool
Achievements::IsUnlocked(int32 group, int32 index) const
{
	return fUnlocked[group][index];
}


/*static*/ BString
Achievements::GroupTitle(int32 group)
{
	switch (group) {
		case kLevelBeginner:
			return B_TRANSLATE("Difficulty: Beginner");
		case kLevelIntermediate:
			return B_TRANSLATE("Difficulty: Intermediate");
		case kLevelExpert:
			return B_TRANSLATE("Difficulty: Expert");
		default:
			return B_TRANSLATE("General");
	}
}


/*static*/ void
Achievements::GetText(int32 group, int32 index, BString& name,
	BString& task)
{
	const char* const kTexts[kGroupCount][kPerGroup] = {
		{ B_TRANSLATE("Recruit - Win within 100 seconds"),
			B_TRANSLATE("Bomb Buster - Win within 50 seconds") },
		{ B_TRANSLATE("Officer - Win within 100 seconds"),
			B_TRANSLATE("Master Defuser - Win within 50 seconds") },
		{ B_TRANSLATE("Commando - Win within 100 seconds"),
			B_TRANSLATE("Mine Zone Veteran - Win within 50 seconds") },
		{ B_TRANSLATE("Basic Training - Win a game"),
			B_TRANSLATE("Active Duty - Win 5 games") }
	};
	const BString text(kTexts[group][index]);
	const int32 split = text.FindFirst(" - ");
	if (split < 0) {
		// a translation that writes it another way
		name = text;
		task = "";
		return;
	}
	text.CopyInto(name, 0, split);
	text.CopyInto(task, split + 3, text.Length() - split - 3);
}


void
Achievements::Load(const BMessage& settings)
{
	for (int32 group = 0; group < kGroupCount; group++) {
		for (int32 i = 0; i < kPerGroup; i++)
			fUnlocked[group][i] = settings.GetBool(kFields[group][i], false);
	}
	fGamesWon = std::max((int32)0, settings.GetInt32(kWonField, 0));
}


void
Achievements::Save(BMessage& settings) const
{
	for (int32 group = 0; group < kGroupCount; group++) {
		for (int32 i = 0; i < kPerGroup; i++)
			settings.AddBool(kFields[group][i], fUnlocked[group][i]);
	}
	settings.AddInt32(kWonField, fGamesWon);
}


bool
Achievements::_Unlock(int32 group, int32 index, BStringList& unlocked)
{
	if (fUnlocked[group][index])
		return false;
	fUnlocked[group][index] = true;
	BString name;
	BString task;
	GetText(group, index, name, task);
	unlocked.Add(name);
	return true;
}
