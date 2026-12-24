/*
 * Copyright 2005-2013, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


#include "VirtualScreen.h"

#include "HWInterface.h"
#include "Desktop.h"

#include <new>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Autolock.h>
#include <Region.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>
#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
#	include "R5OutputHWInterface.h"
#	include <r5_monitor_key.h>
#endif


// Round 10 (docs/DISPLAY-CORE.md): a further screen whose monitor is
// unplugged is not on the desktop.
static bool
r5_screen_connected(Screen* screen)
{
	return screen->HWInterface() == NULL
		|| screen->HWInterface()->R5IsConnected();
}


// The key a monitor is remembered by (r5_monitor_key.h): an output's own,
// or the one of the monitor info for the first screen.
static void
r5_screen_key(Screen* screen, char* key, size_t size)
{
	key[0] = '\0';
#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
	if (screen->HWInterface() != NULL)
		screen->HWInterface()->R5MonitorKey(key, size);
	if (key[0] == '\0') {
		monitor_info info;
		if (screen->GetMonitorInfo(info) == B_OK)
			r5_monitor_key(&info, key, size);
	}
#endif
}


static bool
r5_fits(const BRect& frame, const BRegion& placed)
{
	return !placed.Intersects(frame)
		&& placed.Intersects(frame.InsetByCopy(-1, -1));
}


static int32
r5_clamp(int32 value, int32 low, int32 high)
{
	return value < low ? low : (value > high ? high : value);
}


/*!	The place nearest to wanted where a screen of that size overlaps no
	placed screen and shares an edge with one: beside, above or below each
	placed screen, slid along that edge as little as possible. Stick, 1 Dec
	2026: the Display page stored HDMI 152 pixels over the panel, and
	app_server then put it back on the right. An invalid frame when there
	is no such place.
*/
static BRect
r5_nearest_fit(const BRect& wanted, const BRegion& placed)
{
	if (r5_fits(wanted, placed))
		return wanted;
	int32 width = wanted.IntegerWidth() + 1;
	int32 height = wanted.IntegerHeight() + 1;
	int32 wx = (int32)wanted.left;
	int32 wy = (int32)wanted.top;
	BRect best;
	int64 bestDistance = -1;
	for (int32 i = 0; i < placed.CountRects(); i++) {
		clipping_rect r = placed.RectAtInt(i);
		// Sharing at least one pixel of the edge.
		int32 y = r5_clamp(wy, r.top - height + 1, r.bottom);
		int32 x = r5_clamp(wx, r.left - width + 1, r.right);
		int32 candidates[4][2] = {
			{ r.left - width, y },	// left of it
			{ r.right + 1, y },		// right of it
			{ x, r.top - height },	// above it
			{ x, r.bottom + 1 }		// below it
		};
		for (int32 c = 0; c < 4; c++) {
			BRect frame(candidates[c][0], candidates[c][1],
				candidates[c][0] + width - 1, candidates[c][1] + height - 1);
			if (!r5_fits(frame, placed))
				continue;
			int64 dx = candidates[c][0] - wx;
			int64 dy = candidates[c][1] - wy;
			int64 distance = dx * dx + dy * dy;
			if (bestDistance < 0 || distance < bestDistance) {
				bestDistance = distance;
				best = frame;
			}
		}
	}
	return best;
}


// Where a screen goes, relative to the main screen at (0, 0): the place
// stored for its monitor (multi_screen_place in the radeon_hd settings,
// written by the Display page; on any side, so negative too), moved to
// the nearest place where it overlaps no screen placed before and touches
// one of them (r5_nearest_fit()); right of the screens placed so far, top
// aligned, without a stored place.
static BRect
r5_place_screen(Screen* screen, const BRegion& placed, const BRect& desktop,
	int32 width, int32 height, float scale)
{
#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
	char key[64];
	r5_screen_key(screen, key, sizeof(key));
	int32 x;
	int32 y;
	if (key[0] != '\0' && r5_multi_screen_place(key, &x, &y)) {
		// the stored place is in pixels
		if (scale != 1.0f) {
			x = (int32)floorf(x / scale + 0.5f);
			y = (int32)floorf(y / scale + 0.5f);
		}
		BRect frame = r5_nearest_fit(
			BRect(x, y, x + width - 1, y + height - 1), placed);
		if (frame.IsValid())
			return frame;
	}
#endif
	return BRect(desktop.right + 1, 0, desktop.right + width, height - 1);
}
// SPDX-SnippetEnd


VirtualScreen::VirtualScreen()
	:
	fScreenList(4),
	fDrawingEngine(NULL),
	fHWInterface(NULL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fR5MainIndex(0),
	fR5MainID(0),
	fR5Origin(0),
	fR5RealOrigin(0),
	fR5Scale(1.0f),
	fR5PlacesLock("r5 screen places"),
	fR5PlaceCount(0)
// SPDX-SnippetEnd
{
}


VirtualScreen::~VirtualScreen()
{
	_Reset();
}


void
VirtualScreen::_Reset()
{
	ScreenList list;
	for (int32 i = 0; i < fScreenList.CountItems(); i++) {
		screen_item* item = fScreenList.ItemAt(i);

		list.AddItem(item->screen);
	}

	gScreenManager->ReleaseScreens(list);
	fScreenList.MakeEmpty();

	fFrame.Set(0, 0, 0, 0);
	fDrawingEngine = NULL;
	fHWInterface = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fR5MainIndex = 0;
	atomic_set(&fR5MainID, 0);
// SPDX-SnippetEnd
}


status_t
VirtualScreen::SetConfiguration(Desktop& desktop, const ScreenConfigurations& configurations,
	ScreenConfigurations& currentConfigurations, uint32* _changedScreens)
{
	// Remember previous screen modes

	typedef std::map<Screen*, display_mode> ScreenModeMap;
	ScreenModeMap previousModes;
	bool previousModesFailed = false;

	if (_changedScreens != NULL) {
		*_changedScreens = 0;

		try {
			for (int32 i = 0; i < fScreenList.CountItems(); i++) {
				Screen* screen = fScreenList.ItemAt(i)->screen;

				display_mode mode;
				screen->GetMode(mode);

				previousModes.insert(std::make_pair(screen, mode));
			}
		} catch (...) {
			previousModesFailed = true;
			*_changedScreens = ~0L;
		}
	}

	_Reset();

	ScreenList list;
	status_t status = gScreenManager->AcquireScreens(&desktop, NULL, 0,
		desktop.TargetScreen(), false, list);
	if (status != B_OK) {
		// TODO: we would try again here with force == true
		return status;
	}

	for (int32 i = 0; i < list.CountItems(); i++) {
		Screen* screen = list.ItemAt(i);

		AddScreen(screen, configurations, currentConfigurations);

		if (!previousModesFailed && _changedScreens != NULL) {
			// Figure out which screens have changed their mode
			display_mode mode;
			screen->GetMode(mode);

			ScreenModeMap::const_iterator found = previousModes.find(screen);
			if (found != previousModes.end()
				&& memcmp(&mode, &found->second, sizeof(display_mode)))
				*_changedScreens |= 1 << i;
		}
	}

	UpdateFrame();
	return B_OK;
}


status_t
VirtualScreen::AddScreen(Screen* screen, const ScreenConfigurations& configurations,
	ScreenConfigurations& currentConfigurations)
{
	screen_item* item = new(std::nothrow) screen_item;
	if (item == NULL)
		return B_NO_MEMORY;

	item->screen = screen;

	status_t status = B_ERROR;
	display_mode mode;
	if (_GetMode(screen, configurations, mode) == B_OK) {
		// we found settings for this screen, and try to apply them now
		status = screen->SetMode(mode);
	}

	if (status != B_OK) {
		// We found no configuration or it wasn't valid, try to fallback to
		// sane values
		status = screen->SetPreferredMode();
		if (status == B_OK) {
			screen->GetMode(mode);
		}
		if (status != B_OK)
			status = screen->SetBestMode(1024, 768, B_RGB32, 60.f);
		if (status != B_OK)
			status = screen->SetBestMode(800, 600, B_RGB32, 60.f, false);
		if (status != B_OK) {
			debug_printf("app_server: Failed to set mode: %s\n",
				strerror(status));

			delete item;
			return status;
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4 (docs/DISPLAY-CORE.md): the first screen owns the drawing
	// engine and the drawing buffer of the whole desktop. _R5Layout()
	// places every screen relative to the chosen main screen, on any side,
	// and moves the whole so the desktop starts at (0, 0); one whose
	// monitor is unplugged is left out. UpdateFrame() hands the others to
	// the first screen's interface.
	if (fScreenList.CountItems() == 0) {
		fDrawingEngine = screen->GetDrawingEngine();
		fHWInterface = screen->HWInterface();
	}
	screen->SetR5Scale(fR5Scale);
	item->frame = screen->Frame();
	fScreenList.AddItem(item);
	_R5Layout();

	if (item->frame.IsValid()) {
		monitor_info info;
		bool hasInfo = screen->GetMonitorInfo(info) == B_OK;
		// the stored frame stays in pixels, whatever the scale
		currentConfigurations.Set(screen->ID(), hasInfo ? &info : NULL,
			item->real, mode);
	}
// SPDX-SnippetEnd

	return B_OK;
}


status_t
VirtualScreen::RemoveScreen(Screen* screen)
{
	// not implemented yet (config changes when running)
	return B_ERROR;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// \a frame is in pixels: the size of the offscreen target.
void
VirtualScreen::SetOffscreen(::HWInterface* interface, ::DrawingEngine* engine,
	BRect frame)
{
	_Reset();
	fHWInterface = interface;
	fDrawingEngine = engine;
	fFrame = R5FromStored(frame);
	fR5RealFrame = frame;
}
// SPDX-SnippetEnd


void
VirtualScreen::UpdateFrame()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4: the desktop is the union of the screens at their places, as
	// the TODO here asked; the first screen's interface draws it and gets
	// the others, and copies its own part from where it is placed.
	_R5Layout();
	HWInterface::r5_output outputs[HWInterface::kR5MaxOutputs];
	int32 outputCount = 0;
	for (int32 i = 1; i < fScreenList.CountItems(); i++) {
		screen_item* item = fScreenList.ItemAt(i);
		if (!item->frame.IsValid() || outputCount >= HWInterface::kR5MaxOutputs
			|| item->screen->HWInterface() == NULL
			|| item->screen->HWInterface()->FrontBuffer() == NULL)
			continue;
		outputs[outputCount].front = item->screen->HWInterface()->FrontBuffer();
		outputs[outputCount].left = (int32)item->real.left;
		outputs[outputCount].top = (int32)item->real.top;
		// 6 Dec 2026 (audit 3.5): its mode, for the compose period
		outputs[outputCount].iface = item->screen->HWInterface();
		outputCount++;
	}
	if (fHWInterface != NULL && fScreenList.CountItems() > 0) {
		BRect first = fScreenList.ItemAt(0)->real;
		fHWInterface->R5SetMainOrigin((int32)first.left, (int32)first.top);
		fHWInterface->R5SetOutputs(outputs, outputCount,
			fR5RealFrame.IntegerWidth() + 1,
			fR5RealFrame.IntegerHeight() + 1);
	}
// SPDX-SnippetEnd
}


/*!	Returns the smallest frame that spans over all screens
*/
BRect
VirtualScreen::Frame() const
{
	return fFrame;
}


Screen*
VirtualScreen::ScreenAt(int32 index) const
{
	screen_item* item = fScreenList.ItemAt(index);
	if (item != NULL)
		return item->screen;

	return NULL;
}


Screen*
VirtualScreen::ScreenByID(int32 id) const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4: the exact id; B_MAIN_SCREEN_ID is the first screen. With one
	// screen this is what the loop here returned.
	return ScreenByExactID(id);
// SPDX-SnippetEnd
}


BRect
VirtualScreen::ScreenFrameAt(int32 index) const
{
	screen_item* item = fScreenList.ItemAt(index);
	if (item != NULL)
		return item->frame;

	return BRect(0, 0, 0, 0);
}


int32
VirtualScreen::CountScreens() const
{
	return fScreenList.CountItems();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
Screen*
VirtualScreen::ScreenByExactID(int32 id) const
{
	if (id == B_MAIN_SCREEN_ID.id)
		return ScreenAt(0);
	for (int32 i = 0; i < fScreenList.CountItems(); i++) {
		if (fScreenList.ItemAt(i)->screen->ID() == id)
			return fScreenList.ItemAt(i)->screen;
	}
	return NULL;
}


bool
VirtualScreen::ScreenFrameByID(int32 id, BRect& frame) const
{
	for (int32 i = 0; i < fScreenList.CountItems(); i++) {
		screen_item* item = fScreenList.ItemAt(i);
		if (item->screen->ID() == id || (i == 0 && id == B_MAIN_SCREEN_ID.id)) {
			frame = item->frame;
			return true;
		}
	}
	return false;
}


/*!	Ids as the clients see them (R5ClientScreenID()): the main screen
	first, then the others in app_server's order, only those on the desktop.
*/
bool
VirtualScreen::NextScreenID(int32 id, int32& next) const
{
	int32 count = fScreenList.CountItems();
	if (count == 0)
		return false;
	int32 order[16];
	int32 length = 0;
	order[length++] = fR5MainIndex;
	for (int32 i = 0; i < count && length < 16; i++) {
		if (i != fR5MainIndex)
			order[length++] = i;
	}
	for (int32 k = 0; k + 1 < length; k++) {
		screen_item* item = fScreenList.ItemAt(order[k]);
		if (R5ClientScreenID(item->screen->ID()) != id)
			continue;
		// Round 10: the next screen that is on the desktop.
		for (int32 j = k + 1; j < length; j++) {
			screen_item* other = fScreenList.ItemAt(order[j]);
			if (other->frame.IsValid()) {
				next = R5ClientScreenID(other->screen->ID());
				return true;
			}
		}
		return false;
	}
	return false;
}


int32
VirtualScreen::R5ClientScreenID(int32 id) const
{
	int32 main = atomic_get((int32*)&fR5MainID);
	if (main == 0)
		return id;
	if (id == B_MAIN_SCREEN_ID.id)
		return main;
	if (id == main)
		return B_MAIN_SCREEN_ID.id;
	return id;
}


/*!	Places every screen: the chosen main screen at (0, 0), every other one
	where r5_place_screen() says (left out while its monitor is unplugged),
	then all moved so the desktop starts at (0, 0) (Haiku draws the desktop
	into one buffer from there). The first screen is always on the desktop.
*/
void
VirtualScreen::_R5Layout()
{
	int32 count = fScreenList.CountItems();
	fR5MainIndex = 0;
	if (count == 0) {
		atomic_set(&fR5MainID, 0);
		return;
	}
#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
	char mainKey[64];
	if (count > 1 && r5_multi_screen_main(mainKey, sizeof(mainKey))) {
		for (int32 i = 0; i < count; i++) {
			Screen* screen = fScreenList.ItemAt(i)->screen;
			char key[64];
			r5_screen_key(screen, key, sizeof(key));
			if (key[0] != '\0' && strcmp(key, mainKey) == 0
				&& r5_screen_connected(screen)) {
				fR5MainIndex = i;
				break;
			}
		}
	}
#endif

	// The pixels first; the logical places from the same rule with the
	// logical sizes, so screens touch there too (display scaling).
	fR5RealFrame = _R5Place(false);
	if (fR5Scale == 1.0f) {
		for (int32 i = 0; i < count; i++) {
			screen_item* item = fScreenList.ItemAt(i);
			item->frame = item->real;
		}
		fFrame = fR5RealFrame;
	} else
		fFrame = _R5Place(true);
	_R5SharePlaces();
	// Client coordinates: applications see the main screen at (0, 0). The
	// main screen is always placed (a chosen one only while connected, the
	// first one always); only a mode of size 0 leaves it out. Then the
	// first screen on the desktop is (0, 0), or the desktop's corner, so
	// the origin never stays at an old layout's value.
	BRect mainFrame = fScreenList.ItemAt(fR5MainIndex)->frame;
	for (int32 i = 0; i < count && !mainFrame.IsValid(); i++)
		mainFrame = fScreenList.ItemAt(i)->frame;
	BPoint origin = mainFrame.IsValid() ? mainFrame.LeftTop() : B_ORIGIN;
	atomic_set64(&fR5Origin, (int64)((uint64)(uint32)(int32)origin.x << 32
		| (uint32)(int32)origin.y));
	BPoint realOrigin = origin;
	if (fR5Scale != 1.0f) {
		BRect real = fScreenList.ItemAt(fR5MainIndex)->real;
		for (int32 i = 0; i < count && !real.IsValid(); i++)
			real = fScreenList.ItemAt(i)->real;
		realOrigin = real.IsValid() ? real.LeftTop() : B_ORIGIN;
	}
	atomic_set64(&fR5RealOrigin, (int64)((uint64)(uint32)(int32)realOrigin.x
		<< 32 | (uint32)(int32)realOrigin.y));
	atomic_set(&fR5MainID,
		fR5MainIndex == 0 ? 0 : fScreenList.ItemAt(fR5MainIndex)->screen->ID());

#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
	// One line per layout with more than one screen, for the logs.
	if (count > 1) {
		char line[256];
		int length = snprintf(line, sizeof(line), "%dx%d, main %d",
			(int)fFrame.IntegerWidth() + 1, (int)fFrame.IntegerHeight() + 1,
			(int)fR5MainIndex);
		for (int32 i = 0; i < count && length < (int)sizeof(line); i++) {
			BRect f = fScreenList.ItemAt(i)->frame;
			length += snprintf(line + length, sizeof(line) - length,
				f.IsValid() ? ", %d at %d,%d" : ", %d off", (int)i,
				(int)f.left, (int)f.top);
		}
		syslog(LOG_INFO, "app_server: multi_screen: placed %s, client origin"
			" %d,%d\n", line, (int)origin.x, (int)origin.y);
	}
#endif
}


/*!	_R5Layout()'s passes: every screen's place in pixels, or (\a logical)
	in logical units. Returns the frame around them.
*/
BRect
VirtualScreen::_R5Place(bool logical)
{
	int32 count = fScreenList.CountItems();
	BRegion placed;
	BRect frame;
	for (int32 pass = 0; pass < 2; pass++) {
		for (int32 i = 0; i < count; i++) {
			bool isMain = i == fR5MainIndex;
			if ((pass == 0) != isMain)
				continue;
			screen_item* item = fScreenList.ItemAt(i);
			BRect& place = logical ? item->frame : item->real;
			uint16 width, height;
			uint32 colorSpace;
			float frequency;
			item->screen->GetMode(width, height, colorSpace, frequency);
			if (logical) {
				width = r5_scale_logical_size(width, fR5Scale);
				height = r5_scale_logical_size(height, fR5Scale);
			}
			if (isMain)
				place.Set(0, 0, width - 1, height - 1);
			else if (i != 0 && !r5_screen_connected(item->screen))
				place = BRect();
			else {
				place = r5_place_screen(item->screen, placed, frame,
					width, height, logical ? fR5Scale : 1.0f);
			}
			if (!place.IsValid())
				continue;
			placed.Include(place);
			frame = frame.IsValid() ? (frame | place) : place;
		}
	}

	// The desktop starts at (0, 0).
	float dx = -frame.left;
	float dy = -frame.top;
	for (int32 i = 0; i < count; i++) {
		screen_item* item = fScreenList.ItemAt(i);
		BRect& place = logical ? item->frame : item->real;
		if (place.IsValid())
			place.OffsetBy(dx, dy);
	}
	frame.OffsetBy(dx, dy);
	return frame;
}


//!	The screens of this layout for the calls from other threads.
void
VirtualScreen::_R5SharePlaces()
{
	fR5PlacesLock.Lock();
	fR5PlaceCount = 0;
	for (int32 i = 0; i < fScreenList.CountItems()
			&& fR5PlaceCount < kR5MaxPlaces; i++) {
		screen_item* item = fScreenList.ItemAt(i);
		if (!item->frame.IsValid() || !item->real.IsValid())
			continue;
		fR5Places[fR5PlaceCount].frame = item->frame;
		fR5Places[fR5PlaceCount].real = item->real;
		fR5PlaceCount++;
	}
	fR5PlacesLock.Unlock();
}


/*!	All windows and the screen locked. The caller rebuilds the clipping, as
	after a mode change.
*/
void
VirtualScreen::SetR5Scale(float scale)
{
	if (scale == fR5Scale)
		return;
	fR5PlacesLock.Lock();
	fR5Scale = scale;
	fR5PlacesLock.Unlock();
	for (int32 i = 0; i < fScreenList.CountItems(); i++)
		fScreenList.ItemAt(i)->screen->SetR5Scale(scale);
	if (fScreenList.CountItems() > 0)
		UpdateFrame();
	else {
		// Hidden: the offscreen target keeps its pixels. Places of the scale
		// before would be wrong; without any, maps count from (0, 0) until
		// the desktop is shown again.
		fR5PlacesLock.Lock();
		fR5PlaceCount = 0;
		fR5PlacesLock.Unlock();
		fFrame = R5FromStored(fR5RealFrame);
	}
}


BRect
VirtualScreen::R5RealFrame() const
{
	return fR5RealFrame;
}


//!	How far \a point is from \a frame, squared; 0 inside.
static float
r5_distance(const BRect& frame, BPoint point)
{
	float dx = point.x < frame.left ? frame.left - point.x
		: point.x > frame.right + 1 ? point.x - frame.right - 1 : 0;
	float dy = point.y < frame.top ? frame.top - point.y
		: point.y > frame.bottom + 1 ? point.y - frame.bottom - 1 : 0;
	return dx * dx + dy * dy;
}


/*!	The screen \a anchor lies on, or the nearest one: a window left of the
	first screen is on that one's grid.
*/
r5_scale_map
VirtualScreen::R5MapFor(BPoint anchor) const
{
	r5_scale_map map;
	if (fR5Scale == 1.0f)
		return map;

	BAutolock _(fR5PlacesLock);
	map.scale = fR5Scale;
	map.left = (int32)floorf(anchor.x);
	map.top = (int32)floorf(anchor.y);
	r5_scale_map screen;
	screen.scale = fR5Scale;
	float best = -1;
	for (int32 i = 0; i < fR5PlaceCount; i++) {
		// the unit's centre: a point on an edge is on one screen
		float distance = r5_distance(fR5Places[i].frame,
			BPoint(map.left + 0.5f, map.top + 0.5f));
		if (best >= 0 && distance >= best)
			continue;
		best = distance;
		screen.left = (int32)fR5Places[i].frame.left;
		screen.top = (int32)fR5Places[i].frame.top;
		screen.realLeft = (int32)fR5Places[i].real.left;
		screen.realTop = (int32)fR5Places[i].real.top;
	}
	map.realLeft = screen.EdgeX(map.left);
	map.realTop = screen.EdgeY(map.top);
	return map;
}


BPoint
VirtualScreen::R5ToReal(BPoint point) const
{
	if (fR5Scale == 1.0f)
		return point;
	r5_scale_map map = R5MapFor(point);
	return BPoint(map.EdgeX(floorf(point.x)), map.EdgeY(floorf(point.y)));
}


//!	The logical unit a pixel of the desktop belongs to.
BPoint
VirtualScreen::R5FromReal(BPoint point) const
{
	if (fR5Scale == 1.0f)
		return point;

	BAutolock _(fR5PlacesLock);
	r5_scale_map map;
	map.scale = fR5Scale;
	BRect frame;
	float best = -1;
	for (int32 i = 0; i < fR5PlaceCount; i++) {
		float distance = r5_distance(fR5Places[i].real,
			BPoint(floorf(point.x) + 0.5f, floorf(point.y) + 0.5f));
		if (best >= 0 && distance >= best)
			continue;
		best = distance;
		frame = fR5Places[i].frame;
		map.left = (int32)frame.left;
		map.top = (int32)frame.top;
		map.realLeft = (int32)fR5Places[i].real.left;
		map.realTop = (int32)fR5Places[i].real.top;
	}
	return BPoint(map.UnitX((int32)floorf(point.x)),
		map.UnitY((int32)floorf(point.y)));
}


/*!	A unit may end one pixel further on a window's own grid than on the
	screen's, so every rectangle is taken one pixel wider, unless \a exact.
*/
void
VirtualScreen::R5ToReal(BRegion& region, bool exact) const
{
	if (fR5Scale == 1.0f)
		return;

	BAutolock _(fR5PlacesLock);
	BRegion result;
	for (int32 i = 0; i < fR5PlaceCount; i++) {
		BRegion part(fR5Places[i].frame);
		part.IntersectWith(&region);
		r5_scale_map map;
		map.scale = fR5Scale;
		map.left = (int32)fR5Places[i].frame.left;
		map.top = (int32)fR5Places[i].frame.top;
		map.realLeft = (int32)fR5Places[i].real.left;
		map.realTop = (int32)fR5Places[i].real.top;
		BRegion real;
		for (int32 j = 0; j < part.CountRects(); j++) {
			clipping_rect r = map.ToReal(part.RectAtInt(j));
			if (!exact) {
				r.left--;
				r.top--;
				r.right++;
				r.bottom++;
			}
			real.Include(r);
		}
		BRegion screen(fR5Places[i].real);
		real.IntersectWith(&screen);
		result.Include(&real);
	}
	region = result;
}


void
VirtualScreen::R5GetRealRegion(BRegion& region) const
{
	region.MakeEmpty();
	for (int32 i = 0; i < fScreenList.CountItems(); i++) {
		if (fScreenList.ItemAt(i)->real.IsValid())
			region.Include(fScreenList.ItemAt(i)->real);
	}
}


BRect
VirtualScreen::R5RealFrameAt(int32 index) const
{
	screen_item* item = fScreenList.ItemAt(index);
	return item != NULL ? item->real : BRect(0, 0, 0, 0);
}


BRect
VirtualScreen::R5FromStored(BRect frame) const
{
	if (fR5Scale == 1.0f || !frame.IsValid())
		return frame;
	float left = floorf(frame.left / fR5Scale + 0.5f);
	float top = floorf(frame.top / fR5Scale + 0.5f);
	return BRect(left, top,
		left + r5_scale_logical_size(frame.IntegerWidth() + 1, fR5Scale) - 1,
		top + r5_scale_logical_size(frame.IntegerHeight() + 1, fR5Scale) - 1);
}


void
VirtualScreen::GetScreenRegion(BRegion& region) const
{
	region.MakeEmpty();
	for (int32 i = 0; i < fScreenList.CountItems(); i++) {
		if (fScreenList.ItemAt(i)->frame.IsValid())
			region.Include(fScreenList.ItemAt(i)->frame);
	}
}


Screen*
VirtualScreen::ScreenFor(BRect frame) const
{
	// The screen that holds most of the frame; the main screen otherwise
	// (the chosen one: a window that starts off-screen, as the Deskbar
	// does, belongs there).
	Screen* best = ScreenAt(fR5MainIndex);
	if (best == NULL)
		best = ScreenAt(0);
	float bestArea = 0;
	for (int32 i = 0; i < fScreenList.CountItems(); i++) {
		screen_item* item = fScreenList.ItemAt(i);
		BRect part = item->frame & frame;
		if (!part.IsValid())
			continue;
		float area = (part.Width() + 1) * (part.Height() + 1);
		if (area > bestArea) {
			bestArea = area;
			best = item->screen;
		}
	}
	return best;
}


BPoint
VirtualScreen::R5Origin() const
{
	int64 origin = atomic_get64((int64*)&fR5Origin);
	return BPoint((int32)(uint32)((uint64)origin >> 32),
		(int32)(uint32)origin);
}


BPoint
VirtualScreen::R5RealOrigin() const
{
	int64 origin = atomic_get64((int64*)&fR5RealOrigin);
	return BPoint((int32)(uint32)((uint64)origin >> 32),
		(int32)(uint32)origin);
}
// SPDX-SnippetEnd


status_t
VirtualScreen::_GetMode(Screen* screen, const ScreenConfigurations& configurations,
	display_mode& mode) const
{
	monitor_info info;
	bool hasInfo = screen->GetMonitorInfo(info) == B_OK;

	screen_configuration* configuration = configurations.BestFit(screen->ID(),
		hasInfo ? &info : NULL);
	if (configuration == NULL)
		return B_NAME_NOT_FOUND;

	mode = configuration->mode;
	return B_OK;
}
