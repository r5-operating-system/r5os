/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DirectBuffer.h"

#include <new>

#include <string.h>

#include "Desktop.h"
#include "DrawingEngine.h"
#include "DrawState.h"
#include "ServerWindow.h"
#include "Window.h"


// How often the windows are looked at, and after how many rounds without a
// change a window is drawn all the same: something the window drew itself may
// have covered it.
static const bigtime_t kRound = 16667;
static const int32 kDrawAnyway = 15;


static bool
same_region(const BRegion& a, const BRegion& b)
{
	if (a.CountRects() != b.CountRects())
		return false;
	for (int32 i = 0; i < a.CountRects(); i++) {
		clipping_rect one = a.RectAtInt(i);
		clipping_rect other = b.RectAtInt(i);
		if (memcmp(&one, &other, sizeof(clipping_rect)) != 0)
			return false;
	}
	return true;
}


DirectBuffer::DirectBuffer(Desktop* desktop)
	:
	fDesktop(desktop),
	fArea(-1),
	fBits(NULL),
	fWidth(0),
	fHeight(0),
	fWake(create_sem(0, "direct buffer wake")),
	fThread(-1),
	fQuit(false),
	fWindowsChanged(true),
	fRound(0)
{
}


//!	No window lock held: the thread takes it.
DirectBuffer::~DirectBuffer()
{
	fQuit = true;
	delete_sem(fWake);
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
	}
	if (fArea >= 0)
		delete_area(fArea);
}


status_t
DirectBuffer::InitCheck() const
{
	return fBits != NULL ? B_OK : B_NO_INIT;
}


status_t
DirectBuffer::SetTo(uint32 width, uint32 height)
{
	if (fBits != NULL && width == fWidth && height == fHeight)
		return B_OK;
	if (width == 0 || height == 0)
		return B_BAD_VALUE;

	uint8* bits = NULL;
	size_t size = ((size_t)width * height * 4 + B_PAGE_SIZE - 1)
		& ~((size_t)B_PAGE_SIZE - 1);
	area_id area = create_area("direct buffer", (void**)&bits, B_ANY_ADDRESS,
		size, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA | B_CLONEABLE_AREA);
	if (area < 0)
		return area;

	if (fArea >= 0)
		delete_area(fArea);
	fArea = area;
	fBits = bits;
	fWidth = width;
	fHeight = height;
	return B_OK;
}


void
DirectBuffer::Wake()
{
	if (fThread < 0) {
		fThread = spawn_thread(&_Thread, "direct windows",
			B_DISPLAY_PRIORITY, this);
		if (fThread >= 0 && resume_thread(fThread) != B_OK) {
			kill_thread(fThread);
			fThread = -1;
		}
	}
	release_sem_etc(fWake, 1, B_DO_NOT_RESCHEDULE);
}


/*static*/ status_t
DirectBuffer::_Thread(void* self)
{
	((DirectBuffer*)self)->_Loop();
	return B_OK;
}


void
DirectBuffer::_Loop()
{
	bigtime_t next = B_INFINITE_TIMEOUT;
	while (!fQuit) {
		status_t status = acquire_sem_etc(fWake, 1, B_ABSOLUTE_TIMEOUT, next);
		if (status == B_BAD_SEM_ID || fQuit)
			return;
		if (status == B_INTERRUPTED)
			continue;
		bigtime_t start = system_time();
		next = _Update() ? start + kRound : B_INFINITE_TIMEOUT;
	}
}


/*!	False when no window writes here any more.

	Looking for new pixels only needs the windows to stay as they are, so
	that is done with the lock the drawing of the windows has too. Only when
	there is something to draw are all windows locked: a window's engine is
	used by its own thread otherwise.
*/
bool
DirectBuffer::_Update()
{
	if (!fDesktop->LockSingleWindow())
		return false;
	bool any = false;
	bool draw = _Look(any);
	fDesktop->UnlockSingleWindow();
	if (!draw)
		return any;

	if (!fDesktop->LockAllWindows())
		return false;
	any = false;
	fWindowsChanged = false;
	fRound++;
	// with every screen at 100 % the programs write to the screen
	if (fDesktop->VirtualScreen().R5IsScaled() && fBits != NULL) {
		WindowList& windows = fDesktop->AllWindows();
		for (Window* window = windows.FirstWindow(); window != NULL;
				window = window->NextWindow(kAllWindowList)) {
			if (!window->ServerWindow()->IsDirectlyAccessing())
				continue;
			any = true;
			_UpdateWindow(window);
		}
	}
	for (ShownMap::iterator i = fShown.begin(); i != fShown.end();) {
		if (i->second.round != fRound)
			fShown.erase(i++);
		else
			++i;
	}
	fDesktop->UnlockAllWindows();
	return any;
}


/*!	Whether a window has something to draw: new pixels, or another clipping
	since the last time. The windows are locked for reading, so this uses the
	regions kept then and asks the windows for none, which may update them.
*/
bool
DirectBuffer::_Look(bool& _any)
{
	if (fWindowsChanged)
		return true;
	if (!fDesktop->VirtualScreen().R5IsScaled() || fBits == NULL)
		return !fShown.empty();

	bool draw = false;
	WindowList& windows = fDesktop->AllWindows();
	for (Window* window = windows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (!window->ServerWindow()->IsDirectlyAccessing())
			continue;
		_any = true;
		ShownMap::iterator found = fShown.find(window);
		if (found == fShown.end() || !found->second.bitmap.IsSet())
			continue;
		Shown& shown = found->second;
		if (_Copy(shown) || ++shown.same >= kDrawAnyway)
			shown.draw = true;
		draw |= shown.draw;
	}
	return draw;
}


/*!	Copies the part of a window from the memory. True when a pixel changed.
	A unit outside the screen, which shares a pixel with the first or last one
	on it (Desktop::_R5EdgeUnits()), has that one's colour.
*/
bool
DirectBuffer::_Copy(Shown& shown)
{
	clipping_rect frame = shown.region.FrameInt();
	int32 width = frame.right - frame.left + 1;
	int32 first = min_c(max_c(frame.left, 0), (int32)fWidth - 1);
	int32 last = min_c(max_c(frame.right, 0), (int32)fWidth - 1);
	int32 count = last - first + 1;
	// where the first column goes; with only a unit outside, that is its own
	int32 before = min_c(max_c(first - frame.left, 0), width - count);
	bool after = before + count < width;
	bool changed = false;
	size_t length = (size_t)count * 4;
	uint8* to = shown.bitmap->Bits();
	for (int32 y = frame.top; y <= frame.bottom; y++) {
		int32 row = min_c(max_c(y, 0), (int32)fHeight - 1);
		const uint8* from = fBits + (size_t)row * BytesPerRow()
			+ (size_t)first * 4;
		uint8* start = to + (size_t)before * 4;
		if (memcmp(start, from, length) != 0) {
			memcpy(start, from, length);
			changed = true;
		}
		if (before > 0)
			memcpy(to, start, 4);
		if (after)
			memcpy(start + length, start + length - 4, 4);
		to += shown.bitmap->BytesPerRow();
	}
	return changed;
}


//!	All windows locked.
void
DirectBuffer::_UpdateWindow(Window* window)
{
	BRegion region(window->VisibleContentRegion());
	// at most one unit outside
	BRegion all(BRect(-1, -1, (float)fWidth, (float)fHeight));
	region.IntersectWith(&all);
	DrawingEngine* engine = window->GetDrawingEngine();
	if (region.CountRects() == 0 || engine == NULL)
		return;

	BRect frame = region.Frame();
	int32 width = frame.IntegerWidth() + 1;
	int32 height = frame.IntegerHeight() + 1;
	Shown& shown = fShown[window];
	shown.round = fRound;
	if (!same_region(shown.region, region)) {
		shown.region = region;
		shown.draw = true;
	}
	if (!shown.bitmap.IsSet() || shown.bitmap->Width() != width
		|| shown.bitmap->Height() != height) {
		shown.bitmap.SetTo(new(std::nothrow) UtilityBitmap(
			BRect(0, 0, width - 1, height - 1), B_RGB32, 0), true);
		if (!shown.bitmap.IsSet() || !shown.bitmap->IsValid()) {
			shown.bitmap.Unset();
			return;
		}
		shown.draw = true;
	}
	if (_Copy(shown))
		shown.draw = true;
	if (!shown.draw)
		return;
	shown.draw = false;
	shown.same = 0;
	// Skia keeps the texture of a bitmap by its generation
	shown.bitmap->PixelsChanged();

	if (engine->LockParallelAccess()) {
		DrawState state;
		state.SetDrawingMode(B_OP_COPY);
		engine->SetDrawState(&state);
		engine->ConstrainClippingRegion(&region);
		engine->DrawBitmap(shown.bitmap.Get(), shown.bitmap->Bounds(), frame);
		// it keeps the pointer; the window's thread sets its own region
		// before it draws
		engine->ConstrainClippingRegion(NULL);
		window->ServerWindow()->ResyncDrawState();
		engine->UnlockParallelAccess();
	}
}
