/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * The wrench itself is the unmodified Haiku file overlay-prefs.hvif.
 */


#include "SettingsIcon.h"

#include <AppFileInfo.h>
#include <Application.h>
#include <Bitmap.h>
#include <File.h>
#include <IconUtils.h>
#include <R5Icons.h>
#include <Resources.h>
#include <Roster.h>

#include <string.h>


static const void*
overlay_data(size_t* size)
{
	static const void* data = NULL;
	static size_t length = 0;
	static bool tried = false;
	if (tried) {
		*size = length;
		return data;
	}
	tried = true;

	app_info info;
	BFile file;
	BResources resources;
	if (be_app->GetAppInfo(&info) != B_OK
		|| file.SetTo(&info.ref, B_READ_ONLY) != B_OK
		|| resources.SetTo(&file) != B_OK) {
		*size = 0;
		return NULL;
	}

	const void* bytes = resources.LoadResource(B_VECTOR_ICON_TYPE,
		"prefs-overlay", &length);
	if (bytes == NULL || length == 0) {
		length = 0;
		*size = 0;
		return NULL;
	}
	uint8* copy = new uint8[length];
	memcpy(copy, bytes, length);
	data = copy;
	*size = length;
	return data;
}


void
r5_settings_apply_prefs_overlay(BBitmap* icon)
{
	size_t size = 0;
	const void* data = overlay_data(&size);
	if (data != NULL && size > 0) {
		// The wrench is drawn for the whole icon (Haiku's Overlay_prefs).
		r5_icon_apply_overlay(icon, static_cast<const uint8*>(data), size,
			1.0f);
	}
}
