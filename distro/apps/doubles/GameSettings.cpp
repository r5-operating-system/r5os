/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The settings file and the window place of a game (Patience, Memory).
 */


#include "GameSettings.h"

#include <DataIO.h>
#include <Deskbar.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <Screen.h>
#include <Window.h>

#include <R5UI.h>

#include <algorithm>


static status_t
settings_path(const char* name, BPath& path, bool create)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path,
		create);
	if (status != B_OK)
		return status;
	return path.Append(name);
}


status_t
load_game_settings(const char* name, BMessage& settings)
{
	BPath path;
	status_t status = settings_path(name, path, false);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	return settings.Unflatten(&file);
}


status_t
save_game_settings(const char* name, const BMessage& values,
	const char* const* owned, size_t ownedCount)
{
	BPath path;
	status_t status = settings_path(name, path, true);
	if (status != B_OK)
		return status;

	// The best times live in the same file: keep their fields.
	BMessage settings;
	{
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() == B_OK)
			settings.Unflatten(&file);
	}
	for (size_t i = 0; i < ownedCount; i++)
		settings.RemoveName(owned[i]);

	char* field;
	type_code type;
	int32 count;
	for (int32 i = 0; values.GetInfo(B_ANY_TYPE, i, &field, &type, &count)
			== B_OK; i++) {
		bool fixedSize = true;
		values.GetInfo(field, &type, &count, &fixedSize);
		settings.RemoveName(field);
		for (int32 j = 0; j < count; j++) {
			const void* data;
			ssize_t size;
			if (values.FindData(field, type, j, &data, &size) != B_OK)
				break;
			settings.AddData(field, type, data, size, fixedSize);
		}
	}

	BMallocIO data;
	status = settings.Flatten(&data);
	if (status != B_OK)
		return status;
	return r5_replace_file(path.Path(), data.Buffer(), data.BufferLength());
}


BRect
game_window_room(BWindow* window, BSize& maxSize)
{
	BRect usable = BScreen(window).Frame();
	// A Deskbar across the top or the bottom takes that strip; one in a
	// corner leaves the width to the window.
	BDeskbar deskbar;
	BRect bar = deskbar.Frame();
	if (bar.IsValid() && bar.Width() >= usable.Width() * 0.9f) {
		if (deskbar.Location() == B_DESKBAR_TOP)
			usable.top = std::max(usable.top, bar.bottom + 1);
		else if (deskbar.Location() == B_DESKBAR_BOTTOM)
			usable.bottom = std::min(usable.bottom, bar.top - 1);
	}

	// Less the tab and the border.
	BRect frame = window->Frame();
	BRect decorator = window->DecoratorFrame();
	float extraWidth = 0;
	float extraHeight = 0;
	if (decorator.IsValid() && decorator.Contains(frame)) {
		extraWidth = decorator.Width() - frame.Width();
		extraHeight = decorator.Height() - frame.Height();
	}
	maxSize.Set(usable.Width() - extraWidth, usable.Height() - extraHeight);
	return usable;
}


void
keep_game_window_on_screen(BWindow* window)
{
	BSize maxSize;
	game_window_room(window, maxSize);
	BRect frame = window->Frame();
	if (frame.Width() > maxSize.width || frame.Height() > maxSize.height) {
		window->ResizeTo(std::min(frame.Width(), maxSize.width),
			std::min(frame.Height(), maxSize.height));
	}
	window->MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
}
