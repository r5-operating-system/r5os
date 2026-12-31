/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DISPLAY_SCREENS_H
#define DISPLAY_SCREENS_H


#include <GraphicsDefs.h>
#include <ObjectList.h>
#include <Rect.h>
#include <Screen.h>
#include <String.h>


struct DisplayScreen {
	int32			id;
	BString			name;
	BRect			frame;
	bool			main;
	monitor_info	monitor;
	bool			hasMonitorInfo;
	BString			key;		// r5_monitor_key(), "" without a monitor
};


status_t display_screens_get(BObjectList<DisplayScreen, true>& screens);
status_t display_screen_modes(int32 screenId, display_mode** modes,
	uint32* count);
// The mode to mark "(recommended)": the monitor's native mode when R5 can
// read it, else the largest. BScreen has no native mode yet, so it is the
// largest today.
bool display_screen_recommended(int32 screenId, display_mode* mode);
void display_screens_identify();

// HDR of a screen (docs/design/HDR.md). All false when the graphics driver
// cannot read it.
struct DisplayHDR {
	bool			supported;		// the screen says that it can
	bool			canSwitch;		// and this computer can send it
	bool			on;
	int32			white;			// the light of ordinary white, in cd/m2
	int32			chosenWhite;	// the person's choice for it, 0 without one
	int32			mostWhite;
};


status_t display_screen_hdr(int32 screenId, DisplayHDR& hdr);
// Until app_server ends; display_screen_store_hdr() is for the next start.
status_t display_screen_set_hdr(int32 screenId, bool on);
// 0 forgets the choice; store: also for the next time.
status_t display_screen_set_white(int32 screenId, int32 white, bool store);
status_t display_screen_store_hdr(const char* key, bool on);

int32 display_bits_per_pixel(color_space space);
float display_refresh_rate(const display_mode& mode);
void display_format_refresh(float rate, BString& name);
bool display_screen_match(const display_mode* modes, uint32 count,
	int32 width, int32 height, color_space space, float refresh,
	display_mode* mode);
status_t display_screen_set_mode(int32 screenId, const display_mode& mode,
	bool all, bool makeDefault);
// Round 10 (docs/DISPLAY-CORE.md): where a further screen goes, the line
// "multi_screen_place <key> <x> <y>" in the radeon_hd settings that
// app_server reads. x and y are in pixels
// (DisplayModule::PlacesInPixels()), relative to the main screen at (0, 0), on
// any side, so negative too (owner, 30 Nov 2026).
status_t display_screen_store_place(const char* key, int32 x, int32 y);
// The places of several monitors and, unless mainKey is NULL, the main
// screen ("multi_screen_main <key>"; "" removes that line), in one write.
status_t display_screen_store_layout(const char* mainKey,
	const char* const* keys, const int32* x, const int32* y, int32 count);


#endif
