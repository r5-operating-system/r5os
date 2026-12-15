/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SDL_DisableScreenSaver() on R5 (docs/design/KEEP-SCREEN-ON.md): while
 * SDL keeps the screen saver off, which it does by default for every
 * program that opens the video subsystem, the program holds the screen on
 * through R5's Power Kit (r5_power_hold() in libr5power.so).
 *
 * libr5power.so is loaded at run time, so this SDL still runs where the
 * library or the power service is missing: the screen saver is then not
 * held, as before.
 */

#include "SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_HAIKU

#include "SDL_bscreensaver.h"

#include <image.h>
#include <SupportDefs.h>

// From <PowerHold.h>; the values do not change.
#define R5_HOLD_DISPLAY_ON 0x01

typedef status_t (*r5_power_hold_func)(uint32 flags, const char* reason,
	int32* token);
typedef status_t (*r5_power_release_func)(int32 token);

static SDL_SharedObject* power_library = NULL;
static r5_power_hold_func power_hold = NULL;
static r5_power_release_func power_release = NULL;
static bool power_tried = false;
static int32 power_token = -1;
static char power_reason[B_FILE_NAME_LENGTH];


static bool
HAIKU_LoadPowerKit(void)
{
	if (power_tried)
		return power_hold != NULL && power_release != NULL;
	power_tried = true;
	power_library = SDL_LoadObject("libr5power.so");
	if (power_library == NULL) {
		SDL_ClearError();
		return false;
	}
	power_hold = (r5_power_hold_func)SDL_LoadFunction(power_library,
		"r5_power_hold");
	power_release = (r5_power_release_func)SDL_LoadFunction(power_library,
		"r5_power_release");
	if (power_hold == NULL || power_release == NULL) {
		SDL_ClearError();
		power_hold = NULL;
		power_release = NULL;
		SDL_UnloadObject(power_library);
		power_library = NULL;
		return false;
	}
	return true;
}


/*!	The line the Power page shows: the name the program gave SDL, else the
	file name of the program.
*/
static const char*
HAIKU_HoldReason(void)
{
	const char* name = SDL_GetAppMetadataProperty(
		SDL_PROP_APP_METADATA_NAME_STRING);
	if (name != NULL && name[0] != '\0'
		&& SDL_strcmp(name, "SDL Application") != 0)
		return name;

	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		if (info.type != B_APP_IMAGE)
			continue;
		const char* leaf = SDL_strrchr(info.name, '/');
		SDL_strlcpy(power_reason, leaf != NULL ? leaf + 1 : info.name,
			sizeof(power_reason));
		return power_reason;
	}
	return "SDL";
}


bool
HAIKU_SuspendScreenSaver(SDL_VideoDevice* _this)
{
	if (!HAIKU_LoadPowerKit())
		return true;

	if (_this->suspend_screensaver) {
		if (power_token >= 0)
			return true;
		int32 token = -1;
		if (power_hold(R5_HOLD_DISPLAY_ON, HAIKU_HoldReason(), &token)
				== B_OK) {
			power_token = token;
		}
	} else if (power_token >= 0) {
		power_release(power_token);
		power_token = -1;
	}
	return true;
}


void
HAIKU_QuitScreenSaver(void)
{
	if (power_token >= 0 && power_release != NULL)
		power_release(power_token);
	power_token = -1;
	if (power_library != NULL)
		SDL_UnloadObject(power_library);
	power_library = NULL;
	power_hold = NULL;
	power_release = NULL;
	power_tried = false;
}


#endif // SDL_VIDEO_DRIVER_HAIKU
