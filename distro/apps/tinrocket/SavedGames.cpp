/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the saved games and the settings.
 */


#include "SavedGames.h"

#include <Message.h>

#include "GameSettings.h"


using TinRocket::Progress;


const char* const kTinRocketSettings = "TinRocket";


namespace {


const char* const kFolderField[] = { "folder" };
const char* const kOwnFields[] = { "window frame", "sound", "game 0", "game 1",
	"game 2", "game 3", "game 4", "game 5" };
const char* const* kGameFields = kOwnFields + 2;


void
archive_progress(const Progress& progress, BMessage& archive)
{
	archive.AddInt32("score", progress.score);
	archive.AddInt32("next life", progress.nextLife);
	archive.AddInt32("lives", progress.lives);
	archive.AddInt32("shots", progress.shots);
	archive.AddUInt32("levels", progress.levels);
	archive.AddUInt32("parts", progress.parts);
	archive.AddBool("pogo", progress.pogo);
	archive.AddBool("on map", progress.onMap);
	archive.AddInt32("map x", progress.mapX);
	archive.AddInt32("map y", progress.mapY);
}


bool
unarchive_progress(const BMessage& archive, Progress& progress)
{
	progress.score = archive.GetInt32("score", -1);
	progress.nextLife = archive.GetInt32("next life", 0);
	progress.lives = archive.GetInt32("lives", -1);
	progress.shots = archive.GetInt32("shots", -1);
	progress.levels = archive.GetUInt32("levels", 0);
	progress.parts = archive.GetUInt32("parts", 0);
	progress.pogo = archive.GetBool("pogo", false);
	progress.onMap = archive.GetBool("on map", false);
	progress.mapX = archive.GetInt32("map x", 0);
	progress.mapY = archive.GetInt32("map y", 0);
	return progress.IsValid();
}


}	// namespace


BString
load_game_folder()
{
	BMessage settings;
	if (load_game_settings(kTinRocketSettings, settings) != B_OK)
		return BString();
	return settings.GetString(kFolderField[0], "");
}


status_t
save_game_folder(const char* folder)
{
	BMessage values;
	values.AddString(kFolderField[0], folder);
	return save_game_settings(kTinRocketSettings, values, kFolderField, 1);
}


// #pragma mark - SavedGames


SavedGames::SavedGames()
	:
	sound(true)
{
	for (int32 i = 0; i < kCount; i++)
		fUsed[i] = false;
}


void
SavedGames::Load()
{
	BMessage settings;
	if (load_game_settings(kTinRocketSettings, settings) != B_OK)
		return;
	BRect frame;
	if (settings.FindRect(kOwnFields[0], &frame) == B_OK)
		windowFrame = frame;
	sound = settings.GetBool(kOwnFields[1], true);
	for (int32 i = 0; i < kCount; i++) {
		BMessage archive;
		fUsed[i] = settings.FindMessage(kGameFields[i], &archive) == B_OK
			&& unarchive_progress(archive, fGames[i]);
	}
}


void
SavedGames::Save() const
{
	BMessage values;
	if (windowFrame.IsValid())
		values.AddRect(kOwnFields[0], windowFrame);
	values.AddBool(kOwnFields[1], sound);
	for (int32 i = 0; i < kCount; i++) {
		if (!fUsed[i])
			continue;
		BMessage archive;
		archive_progress(fGames[i], archive);
		values.AddMessage(kGameFields[i], &archive);
	}
	save_game_settings(kTinRocketSettings, values, kOwnFields,
		sizeof(kOwnFields) / sizeof(kOwnFields[0]));
}


bool
SavedGames::Has(int32 slot) const
{
	return slot >= 0 && slot < kCount && fUsed[slot];
}


const Progress&
SavedGames::At(int32 slot) const
{
	return fGames[slot >= 0 && slot < kCount ? slot : 0];
}


void
SavedGames::Put(int32 slot, const Progress& progress)
{
	if (slot < 0 || slot >= kCount)
		return;
	fGames[slot] = progress;
	fUsed[slot] = true;
}


void
SavedGames::Remove(int32 slot)
{
	if (slot >= 0 && slot < kCount)
		fUsed[slot] = false;
}
