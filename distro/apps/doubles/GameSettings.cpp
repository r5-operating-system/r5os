/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The settings file and the window place of a game (Patience, Memory, Doubles).
 */


#include "GameSettings.h"

#include <DataIO.h>
#include <File.h>
#include <FindDirectory.h>
#include <Layout.h>
#include <Message.h>
#include <Path.h>
#include <Screen.h>
#include <View.h>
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
	BScreen screen(window);
	BRect usable = screen.Frame();
	r5_screen_work_area(screen.ID(), &usable);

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
place_new_game_window(BWindow* window, BLayoutItem* cards, BView* board)
{
	window->Layout(false);
	BSize size = window->GetLayout()->PreferredSize();
	size.height += std::max(0.0f,
		board->PreferredSize().height - cards->MinSize().height);

	BSize maxSize;
	BRect room = game_window_room(window, maxSize);
	window->ResizeTo(std::min(size.width, maxSize.width),
		std::min(size.height, maxSize.height));
	window->CenterIn(room);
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
