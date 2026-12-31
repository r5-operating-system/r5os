/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Screen list and mode helpers for the Display page.
 * Every screen app_server has (BScreen::SetToNext()); the first is the
 * main screen. More than one with multi_screen true (DISPLAY-DCN step 4).
 */


#include "DisplayScreens.h"

#include <AdminLock.h>

#include <Catalog.h>
#include <File.h>
#include <FindDirectory.h>
#include <InterfaceDefs.h>
#include <OS.h>
#include <Path.h>

#include <AppServerLink.h>
#include <R5ServerProtocol.h>
#include <r5_monitor_key.h>

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Display screens"


int32
display_bits_per_pixel(color_space space)
{
	switch (space) {
		case B_RGB30:
			return 30;
		case B_RGB32:
		case B_RGB24:
			return 24;
		case B_RGB16:
			return 16;
		case B_RGB15:
			return 15;
		case B_CMAP8:
			return 8;
		default:
			return 0;
	}
}


float
display_refresh_rate(const display_mode& mode)
{
	if (mode.timing.h_total == 0 || mode.timing.v_total == 0)
		return 0.0f;
	return rint(10 * float(mode.timing.pixel_clock * 1000)
		/ float(mode.timing.h_total * mode.timing.v_total)) / 10.0f;
}


void
display_format_refresh(float rate, BString& name)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%.*g", rate >= 100.0f ? 4 : 3, rate);
	name.SetTo(buffer);
	name.Append(" Hz");
}


static int
compare_mode(const void* left, const void* right)
{
	const display_mode* a = static_cast<const display_mode*>(left);
	const display_mode* b = static_cast<const display_mode*>(right);
	if (a->virtual_width != b->virtual_width)
		return (int)a->virtual_width - (int)b->virtual_width;
	if (a->virtual_height != b->virtual_height)
		return (int)a->virtual_height - (int)b->virtual_height;
	float difference = display_refresh_rate(*a) - display_refresh_rate(*b);
	if (difference < 0)
		return -1;
	if (difference > 0)
		return 1;
	return 0;
}


static BString
screen_name(const DisplayScreen& screen)
{
	if (screen.hasMonitorInfo) {
		BString name;
		if (screen.monitor.vendor[0] != '\0') {
			name = screen.monitor.vendor;
			name.RemoveSet(" ");
		}
		BString model(screen.monitor.name);
		model.Trim();
		if (model.Length() > 0) {
			if (name.Length() > 0)
				name << " ";
			name << model;
		}
		if (name.Length() > 0)
			return name;
	}
	return BString(B_TRANSLATE("Screen"));
}


status_t
display_screen_hdr(int32 screenId, DisplayHDR& hdr)
{
	memset(&hdr, 0, sizeof(hdr));
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GET_SCREEN_HDR);
	link.Attach<int32>(screenId);
	int32 code;
	status_t status = link.FlushWithReply(code);
	if (status != B_OK || code != B_OK)
		return status != B_OK ? status : code;
	DisplayHDR read;
	link.Read<bool>(&read.supported);
	link.Read<bool>(&read.canSwitch);
	link.Read<bool>(&read.on);
	link.Read<int32>(&read.white);
	link.Read<int32>(&read.chosenWhite);
	status = link.Read<int32>(&read.mostWhite);
	if (status == B_OK)
		hdr = read;
	return status;
}


status_t
display_screen_set_hdr(int32 screenId, bool on)
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_SCREEN_HDR);
	link.Attach<int32>(screenId);
	link.Attach<bool>(on);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status != B_OK ? status : code;
}


status_t
display_screen_set_white(int32 screenId, int32 white, bool store)
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_SCREEN_WHITE);
	link.Attach<int32>(screenId);
	link.Attach<int32>(white);
	link.Attach<bool>(store);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status != B_OK ? status : code;
}


status_t
display_screens_get(BObjectList<DisplayScreen, true>& screens)
{
	screens.MakeEmpty();
	BScreen screen(B_MAIN_SCREEN_ID);
	if (!screen.IsValid())
		return B_ERROR;

	// Every screen in app_server's order; the first is the main screen. The
	// limit only stops a list that would not end.
	for (int32 count = 0; count < 8; count++) {
		DisplayScreen* item = new DisplayScreen();
		item->id = count == 0 ? B_MAIN_SCREEN_ID.id : screen.ID().id;
		item->frame = screen.Frame();
		item->main = count == 0;
		memset(&item->monitor, 0, sizeof(item->monitor));
		item->hasMonitorInfo = screen.GetMonitorInfo(&item->monitor) == B_OK
			&& item->monitor.name[0] != '\0';
		item->name = screen_name(*item);
		if (item->hasMonitorInfo || screen.GetMonitorInfo(&item->monitor)
				== B_OK) {
			char key[64];
			r5_monitor_key(&item->monitor, key, sizeof(key));
			item->key = key;
		}
		screens.AddItem(item);
		if (screen.SetToNext() != B_OK)
			break;
	}
	return B_OK;
}


status_t
display_screen_modes(int32 screenId, display_mode** modes, uint32* count)
{
	if (modes == NULL || count == NULL)
		return B_BAD_VALUE;
	*modes = NULL;
	*count = 0;
	screen_id id = { screenId };
	BScreen screen(id);
	display_mode* list = NULL;
	uint32 found = 0;
	status_t status = screen.GetModeList(&list, &found);
	if (status != B_OK || list == NULL)
		return status;
	qsort(list, found, sizeof(display_mode), compare_mode);
	*modes = list;
	*count = found;
	return B_OK;
}


bool
display_screen_recommended(int32 screenId, display_mode* mode)
{
	if (mode == NULL)
		return false;
	display_mode* modes = NULL;
	uint32 count = 0;
	if (display_screen_modes(screenId, &modes, &count) != B_OK
		|| modes == NULL || count == 0) {
		free(modes);
		return false;
	}
	const display_mode* best = &modes[0];
	for (uint32 index = 1; index < count; index++) {
		uint32 area = modes[index].virtual_width * modes[index].virtual_height;
		uint32 bestArea = best->virtual_width * best->virtual_height;
		if (area > bestArea)
			best = &modes[index];
		else if (area == bestArea
			&& display_refresh_rate(modes[index])
				> display_refresh_rate(*best))
			best = &modes[index];
	}
	*mode = *best;
	free(modes);
	return true;
}


void
display_screens_identify()
{
	// One screen: there is nothing to flash. A later screen list
	// calls this to light each panel.
}


bool
display_screen_match(const display_mode* modes, uint32 count, int32 width,
	int32 height, color_space space, float refresh, display_mode* mode)
{
	int32 best = -1;
	float bestDiff = 999.0f;
	for (uint32 i = 0; i < count; i++) {
		if (modes[i].virtual_width != width
			|| modes[i].virtual_height != height
			|| (color_space)modes[i].space != space)
			continue;
		float diff = fabs(display_refresh_rate(modes[i]) - refresh);
		if (diff < bestDiff) {
			bestDiff = diff;
			best = (int32)i;
		}
	}
	if (best < 0)
		return false;
	*mode = modes[best];
	mode->h_display_start = 0;
	mode->v_display_start = 0;
	return true;
}


status_t
display_screen_set_mode(int32 screenId, const display_mode& mode, bool all,
	bool makeDefault)
{
	screen_id id = { screenId };
	BScreen screen(id);
	if (!screen.IsValid())
		return B_BAD_VALUE;
	int32 workspace = current_workspace();
	display_mode copy = mode;
	status_t status = screen.SetMode(workspace, &copy, makeDefault);
	if (status != B_OK || !all)
		return status;
	int32 count = count_workspaces();
	for (int32 i = 0; i < count; i++) {
		if (i == workspace)
			continue;
		copy = mode;
		screen.SetMode(i, &copy, makeDefault);
	}
	return B_OK;
}


static bool
display_key_valid(const char* key)
{
	if (key == NULL || key[0] == '\0')
		return false;
	for (const char* c = key; *c != '\0'; c++) {
		if (*c == ' ' || *c == '\t' || *c == '\n')
			return false;
	}
	return true;
}


status_t
display_screen_store_place(const char* key, int32 x, int32 y)
{
	return display_screen_store_layout(NULL, &key, &x, &y, 1);
}


/*!	The lines of this setting in the computer's radeon_hd settings, without those
	that are for one of these monitors.
*/
static BString
display_other_lines(const char* setting, const char* const* keys, int32 count)
{
	BString text;
	BFile in("/boot/system/settings/kernel/drivers/radeon_hd", B_READ_ONLY);
	off_t size = 0;
	if (in.InitCheck() == B_OK && in.GetSize(&size) == B_OK && size > 0
		&& size < 65536) {
		char* buffer = text.LockBuffer((int32)size + 1);
		ssize_t got = buffer != NULL ? in.ReadAt(0, buffer, (size_t)size) : -1;
		text.UnlockBuffer(got > 0 ? (int32)got : 0);
	}
	BString lines;
	int32 start = 0;
	while (start < text.Length()) {
		int32 end = text.FindFirst('\n', start);
		if (end < 0)
			end = text.Length();
		BString line;
		text.CopyInto(line, start, end - start);
		start = end + 1;
		line.RemoveAll("\r");
		BString prefix(setting);
		prefix << " ";
		if (!line.StartsWith(prefix))
			continue;
		bool drop = false;
		for (int32 i = 0; i < count && !drop; i++) {
			BString own(prefix);
			own << keys[i];
			drop = line == own || line.StartsWith(own << " ");
		}
		if (!drop)
			lines << line << "\n";
	}
	return lines;
}


/*!	The computer's driver settings (home layout, 9 Dec 2026): only root writes
	/boot/system/settings/kernel/drivers, so with the lock open the page asks Login
	(r5_admin_set_driver_setting()).
*/
static status_t
display_store_lines(const char** settingKeys, int32 keyCount,
	const BString& lines)
{
	if (r5_driver_settings_writable()) {
		return r5_driver_settings_write("radeon_hd", settingKeys, keyCount,
			lines.String(), false);
	}
	BString error;
	return r5_admin_set_driver_setting("radeon_hd", settingKeys, keyCount,
		lines.String(), false, error);
}


status_t
display_screen_store_hdr(const char* key, bool on)
{
	if (!display_key_valid(key))
		return B_BAD_VALUE;
	BString lines = display_other_lines("screen_hdr", &key, 1);
	if (on)
		lines << "screen_hdr " << key << "\n";
	const char* settingKeys[] = { "screen_hdr" };
	return display_store_lines(settingKeys, 1, lines);
}


/*!	One write of the radeon_hd settings: the places of these monitors
	(any side of the main screen, owner 30 Nov 2026) and, with mainKey,
	the main screen. Every other line stays as it is. app_server sees the
	new file (its change time) and places the screens again.
*/
status_t
display_screen_store_layout(const char* mainKey, const char* const* keys,
	const int32* x, const int32* y, int32 count)
{
	if (count < 0 || (count > 0 && (keys == NULL || x == NULL || y == NULL)))
		return B_BAD_VALUE;
	if (mainKey != NULL && mainKey[0] != '\0' && !display_key_valid(mainKey))
		return B_BAD_VALUE;
	for (int32 i = 0; i < count; i++) {
		if (!display_key_valid(keys[i]))
			return B_BAD_VALUE;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Every place line is sent again, so the places of other monitors stay.
	BString lines = display_other_lines("multi_screen_place", keys, count);
	for (int32 i = 0; i < count; i++)
		lines << "multi_screen_place " << keys[i] << " " << x[i] << " " << y[i]
			<< "\n";
	if (mainKey != NULL && mainKey[0] != '\0')
		lines << "multi_screen_main " << mainKey << "\n";

	const char* settingKeys[] = { "multi_screen_place", "multi_screen_main" };
	int32 keyCount = mainKey != NULL ? 2 : 1;
	return display_store_lines(settingKeys, keyCount, lines);
	// SPDX-SnippetEnd
}
