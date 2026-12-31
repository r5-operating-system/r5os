/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test for GitHub #6576: windows that close during Stack and Tile. The
 * program opens windows and asks scripts/qemu-tracker-cleanup.py for the mouse
 * and the keys, with lines on the serial port:
 *
 *   snap      a window is dragged to the tab of another one and stacks. This
 *             shows that the keys and the mouse work.
 *   place     the window that the dragged one would stack with closes
 *   edge      the same for a window that it would sit next to
 *   dragged   the window that is being dragged closes
 *   active    the active window of a group closes, and Option and Page Down
 *             go to that group
 *   moved     a window goes from one stack to another and closes; the first
 *             stack must not have it any more
 *   saved     a group is restored from a message that names a window twice
 *
 * After each step app_server has to answer. Every result is a line
 * "trtest: 6576 PASS|FAIL <what>".
 *
 * How to run it: scripts/stack-tile-close-guest.sh
 */


#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include <Application.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <OS.h>
#include <Window.h>

#include <DesktopLink.h>
#include <ServerProtocol.h>
#include <StackAndTilePrivate.h>
#include <WindowStack.h>


static FILE* sSerial;
static const char* sStep = "start";
static volatile bool sDone;


static void
say(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	fprintf(sSerial, "trtest: ");
	vfprintf(sSerial, format, args);
	fprintf(sSerial, "\n");
	fflush(sSerial);
	va_end(args);
	snooze(700000);
}


/*!	app_server does not answer any more: every call would wait for ever. */
static status_t
watch_thread(void*)
{
	for (int32 i = 0; i < 240 && !sDone; i++)
		snooze(1000000);
	if (!sDone) {
		say("6576 FAIL no answer in step %s", sStep);
		say("done");
		_exit(1);
	}
	return B_OK;
}


static BWindow*
open_window(const char* title, float x, float y)
{
	BWindow* window = new BWindow(BRect(x, y, x + 260, y + 160), title,
		B_TITLED_WINDOW, B_NOT_ZOOMABLE);
	window->Show();
	window->Lock();
	window->Sync();
	window->Unlock();
	snooze(500000);
	return window;
}


static void
close_window(BWindow* window)
{
	window->Lock();
	window->Quit();
	snooze(500000);
}


static BRect
decorated(BWindow* window)
{
	window->Lock();
	BRect frame = window->DecoratorFrame();
	window->Unlock();
	return frame;
}


static BPoint
tab_point(BWindow* window)
{
	BRect frame = decorated(window);
	return BPoint(frame.left + 60, frame.top + 10);
}


static void
start_drag(BPoint from, BPoint to)
{
	say("hold meta_l down");
	say("down %.0f %.0f", from.x, from.y);
	say("move %.0f %.0f", (from.x + to.x) / 2, (from.y + to.y) / 2);
	say("move %.0f %.0f", to.x - 3, to.y);
	say("move %.0f %.0f", to.x, to.y);
	snooze(1000000);
}


static void
end_drag(BPoint at)
{
	say("up %.0f %.0f", at.x, at.y);
	say("hold meta_l up");
	snooze(1000000);
}


static void
check_answer(const char* step)
{
	BWindow* window = open_window("Answer", 700, 500);
	window->Lock();
	const bool ok = !window->IsHidden() && window->Frame().left == 700;
	window->Unlock();
	close_window(window);
	say("6576 %s %s", ok ? "PASS" : "FAIL", step);
}


/*!	Asks app_server for the groups on the screen. There is one. */
static status_t
save_group(BMessage& group)
{
	BPrivate::DesktopLink link;
	link.StartMessage(AS_TALK_TO_DESKTOP_LISTENER);
	link.Attach<port_id>(link.ReceiverPort());
	link.Attach<int32>(BPrivate::kMagicSATIdentifier);
	link.Attach<int32>(BPrivate::kSaveAllGroups);

	int32 code;
	int32 size;
	if (link.FlushWithReply(code) != B_OK || code != B_OK
		|| link.Read<int32>(&size) != B_OK || size <= 0 || size > 65536)
		return B_ERROR;

	char* buffer = (char*)malloc(size);
	if (buffer == NULL)
		return B_NO_MEMORY;
	BMessage groups;
	status_t status = link.Read(buffer, size);
	if (status == B_OK)
		status = groups.Unflatten(buffer, size);
	free(buffer);
	return status == B_OK ? groups.FindMessage("group", &group) : status;
}


static status_t
restore_group(const BMessage& group)
{
	const ssize_t size = group.FlattenedSize();
	char* buffer = (char*)malloc(size);
	if (buffer == NULL)
		return B_NO_MEMORY;
	status_t status = group.Flatten(buffer, size);
	int32 code = B_ERROR;
	if (status == B_OK) {
		BPrivate::DesktopLink link;
		link.StartMessage(AS_TALK_TO_DESKTOP_LISTENER);
		link.Attach<port_id>(link.ReceiverPort());
		link.Attach<int32>(BPrivate::kMagicSATIdentifier);
		link.Attach<int32>(BPrivate::kRestoreGroup);
		link.Attach<int32>(size);
		link.Attach(buffer, size);
		status = link.FlushWithReply(code);
	}
	free(buffer);
	return status == B_OK ? code : status;
}


static int32
test_thread(void*)
{
	sStep = "snap";
	BWindow* place = open_window("Place", 100, 120);
	BWindow* dragged = open_window("Dragged", 600, 160);
	say("hold meta_l down");
	if ((modifiers() & B_OPTION_KEY) == 0)
		say("6576 FAIL the key is not Option (0x%x)", (int)modifiers());
	say("hold meta_l up");
	BPoint target = tab_point(place);
	start_drag(tab_point(dragged), target);
	end_drag(target);
	int32 count = BWindowStack(place).CountWindows();
	say("6576 %s a window stacks (%d in the stack)",
		count == 2 ? "PASS" : "FAIL", (int)count);
	close_window(dragged);
	close_window(place);

	sStep = "place";
	place = open_window("Place", 100, 120);
	dragged = open_window("Dragged", 600, 160);
	target = tab_point(place);
	start_drag(tab_point(dragged), target);
	close_window(place);
	end_drag(target);
	check_answer("the window to stack with closes");
	close_window(dragged);

	sStep = "edge";
	place = open_window("Place", 100, 120);
	dragged = open_window("Dragged", 600, 160);
	BRect placeFrame = decorated(place);
	BRect draggedFrame = decorated(dragged);
	BPoint from = tab_point(dragged);
	target = from + BPoint(placeFrame.right + 3 - draggedFrame.left,
		placeFrame.top - draggedFrame.top);
	start_drag(from, target);
	close_window(place);
	end_drag(target);
	check_answer("the window to sit next to closes");
	close_window(dragged);

	sStep = "dragged";
	place = open_window("Place", 100, 120);
	dragged = open_window("Dragged", 600, 160);
	target = tab_point(place);
	start_drag(tab_point(dragged), target);
	close_window(dragged);
	end_drag(target);
	// a new action, which looks at the last one
	dragged = open_window("Second", 600, 160);
	start_drag(tab_point(dragged), target);
	end_drag(target);
	count = BWindowStack(place).CountWindows();
	check_answer("the dragged window closes");
	say("6576 %s the next window stacks (%d in the stack)",
		count == 2 ? "PASS" : "FAIL", (int)count);
	close_window(dragged);
	close_window(place);

	sStep = "active";
	place = open_window("First", 100, 120);
	dragged = open_window("Active", 600, 160);
	target = tab_point(place);
	start_drag(tab_point(dragged), target);
	end_drag(target);
	BWindow* other = open_window("Other", 600, 400);
	dragged->Activate();
	snooze(500000);
	other->Activate();
		// the group remembers the window that was active
	snooze(500000);
	close_window(dragged);
	say("hold meta_l down");
	for (int32 i = 0; i < 4; i++) {
		say("hold pgdn down");
		say("hold pgdn up");
	}
	say("hold meta_l up");
	check_answer("the active window of a group closes");
	close_window(other);
	close_window(place);

	sStep = "moved";
	place = open_window("First", 100, 120);
	other = open_window("Second", 600, 160);
	dragged = open_window("Moved", 350, 400);
	const bool added = BWindowStack(place).AddWindow(dragged) == B_OK
		&& BWindowStack(other).AddWindow(dragged) == B_OK;
	count = BWindowStack(place).CountWindows();
	const int32 second = BWindowStack(other).CountWindows();
	say("6576 %s a window goes to another stack (%d and %d)",
		added && count == 1 && second == 2 ? "PASS" : "FAIL", (int)count,
		(int)second);
	close_window(dragged);
	place->Lock();
	place->MoveBy(20, 20);
	place->Unlock();
	place->Activate();
	other->Activate();
	snooze(500000);
	check_answer("a window that went to another stack closes");
	close_window(other);
	close_window(place);

	sStep = "saved";
	place = open_window("First", 100, 120);
	other = open_window("Second", 600, 160);
	BMessage group;
	BMessage area;
	int64 first = 0;
	int64 last = 0;
	bool saved = BWindowStack(place).AddWindow(other) == B_OK
		&& save_group(group) == B_OK
		&& group.FindMessage("area", &area) == B_OK
		&& area.FindInt64("window", 0, &first) == B_OK
		&& area.FindInt64("window", 1, &last) == B_OK;
	if (saved) {
		area.RemoveName("window");
		area.AddInt64("window", first);
		area.AddInt64("window", first);
		area.AddInt64("window", last);
		group.ReplaceMessage("area", &area);
		saved = restore_group(group) == B_OK;
	}
	count = BWindowStack(place).CountWindows();
	say("6576 %s a saved group with a window twice (%d in the stack)",
		saved && count == 2 ? "PASS" : "FAIL", (int)count);
	check_answer("after the saved group");
	close_window(other);
	close_window(place);

	sDone = true;
	say("done");
	be_app->PostMessage(B_QUIT_REQUESTED);
	return 0;
}


int
main()
{
	sSerial = fopen("/dev/dprintf", "w");
	if (sSerial == NULL) {
		fprintf(stderr, "no /dev/dprintf\n");
		return 2;
	}
	BApplication app("application/x-vnd.R5-StackTileCloseTest");
	resume_thread(spawn_thread(watch_thread, "watch", B_NORMAL_PRIORITY, NULL));
	resume_thread(spawn_thread(test_thread, "test", B_NORMAL_PRIORITY, NULL));
	app.Run();
	return 0;
}
