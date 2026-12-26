/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What Red Rocks keeps for a person.
 */


#include "Settings.h"

#include <Message.h>

#include <GameSettings.h>


const char* const kSettingsName = "RedRocks";


namespace {


const char* const kFolder = "folder";
const char* const kFrame = "window frame";
const char* const kSound = "sound";
const char* const kGames[] = { "game", "saved game 1", "saved game 2",
	"saved game 3", "saved game 4", "saved game 5" };
const char* const kTimes[] = { "game time", "saved time 1", "saved time 2",
	"saved time 3", "saved time 4", "saved time 5" };


void
read_game(const BMessage& settings, int32 index, SavedGame& saved)
{
	saved = SavedGame();
	const void* data;
	ssize_t size;
	if (settings.FindData(kGames[index], B_RAW_TYPE, &data, &size) != B_OK
		|| size <= 0)
		return;
	saved.used = saved.game.Restore((const uint8_t*)data, (size_t)size);
	saved.time = settings.GetInt64(kTimes[index], 0);
}


void
write_game(BMessage& settings, int32 index, const SavedGame& saved)
{
	if (!saved.used)
		return;
	const Bytes data = saved.game.Save();
	settings.AddData(kGames[index], B_RAW_TYPE, data.data(),
		(ssize_t)data.size());
	settings.AddInt64(kTimes[index], saved.time);
}


}	// namespace


void
Settings::Load()
{
	BMessage settings;
	if (load_game_settings(kSettingsName, settings) != B_OK)
		return;
	folder = settings.GetString(kFolder, "");
	if (settings.FindRect(kFrame, &frame) != B_OK)
		frame = BRect();
	sound = settings.GetBool(kSound, true);
	read_game(settings, 0, current);
	for (int32 i = 0; i < kSavedGameCount; i++)
		read_game(settings, i + 1, places[i]);
}


status_t
Settings::Save() const
{
	BMessage settings;
	settings.AddString(kFolder, folder);
	if (frame.IsValid())
		settings.AddRect(kFrame, frame);
	settings.AddBool(kSound, sound);
	write_game(settings, 0, current);
	for (int32 i = 0; i < kSavedGameCount; i++)
		write_game(settings, i + 1, places[i]);

	const char* owned[3 + 2 * (kSavedGameCount + 1)] = { kFolder, kFrame,
		kSound };
	size_t count = 3;
	for (int32 i = 0; i <= kSavedGameCount; i++) {
		owned[count++] = kGames[i];
		owned[count++] = kTimes[i];
	}
	return save_game_settings(kSettingsName, settings, owned, count);
}
