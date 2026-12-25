/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The sounds of a game that a person installs.
 */


#include "GameSounds.h"

#include <Application.h>
#include <Entry.h>
#include <FileGameSound.h>
#include <Path.h>
#include <Roster.h>

#include <algorithm>


GameSounds::GameSounds(const char* folder, const char* const* files,
	int32 count)
	:
	fFolder(folder),
	fFiles(files),
	fCount(std::min(count, (int32)kMaxSounds)),
	fEnabled(true),
	fLoaded(false)
{
	for (int32 i = 0; i < kMaxSounds; i++)
		fPlayers[i] = NULL;
}


GameSounds::~GameSounds()
{
	for (int32 i = 0; i < kMaxSounds; i++)
		delete fPlayers[i];
}


void
GameSounds::SetEnabled(bool enabled)
{
	fEnabled = enabled;
}


void
GameSounds::Play(int32 which)
{
	if (!fEnabled || which < 0 || which >= fCount)
		return;
	if (!fLoaded) {
		// At the first sound, so that a game without them needs no
		// audio device.
		fLoaded = true;
		_Load();
	}
	BFileGameSound* player = fPlayers[which];
	if (player == NULL)
		return;
	if (player->IsPlaying())
		player->StopPlaying();
	player->StartPlaying();
}


void
GameSounds::_Load()
{
	// Beside the program, wherever it was started from.
	app_info info;
	if (be_app->GetAppInfo(&info) != B_OK)
		return;
	BPath folder(&info.ref);
	folder.GetParent(&folder);
	folder.Append(fFolder);
	for (int32 i = 0; i < fCount; i++) {
		BPath path(folder.Path(), fFiles[i]);
		entry_ref ref;
		if (get_ref_for_path(path.Path(), &ref) != B_OK
			|| !BEntry(&ref).Exists())
			continue;
		BFileGameSound* player = new BFileGameSound(&ref, false);
		if (player->InitCheck() != B_OK || player->Preload() != B_OK) {
			delete player;
			continue;
		}
		fPlayers[i] = player;
	}
}
