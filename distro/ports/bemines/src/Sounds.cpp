/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BeMines' sounds.
 */


#include "Sounds.h"

#include <Application.h>
#include <Entry.h>
#include <FileGameSound.h>
#include <Path.h>
#include <Roster.h>
#include <String.h>


// They are in the folder of BeMines' own picture set, for every set.
static const char* const kFolder = "themes/Default";
static const char* const kFiles[kSoundCount] = { "click.ogg", "win.ogg",
	"lose.ogg" };


Sounds::Sounds()
	:
	fEnabled(true),
	fLoaded(false)
{
	for (int32 i = 0; i < kSoundCount; i++)
		fPlayers[i] = NULL;
}


Sounds::~Sounds()
{
	for (int32 i = 0; i < kSoundCount; i++)
		delete fPlayers[i];
}


void
Sounds::SetEnabled(bool enabled)
{
	fEnabled = enabled;
}


void
Sounds::Play(GameSound which)
{
	if (!fEnabled)
		return;
	if (!fLoaded) {
		// At the first sound, so that a game without them needs no
		// audio device.
		fLoaded = true;
		app_info info;
		if (be_app->GetAppInfo(&info) != B_OK)
			return;
		BPath folder(&info.ref);
		folder.GetParent(&folder);
		folder.Append(kFolder);
		for (int32 i = 0; i < kSoundCount; i++) {
			BPath path(folder.Path(), kFiles[i]);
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
	BFileGameSound* player = fPlayers[which];
	if (player == NULL)
		return;
	if (player->IsPlaying())
		player->StopPlaying();
	player->StartPlaying();
}
