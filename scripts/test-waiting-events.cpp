/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	#6505: app_server's WaitingEvents.h with ports that are full. The messages
	are libbe's own, only the ports below are made up. Run by
	scripts/test-waiting-events.sh.
*/


#include "WaitingEvents.h"

#include <Application.h>


// The C library here is the host's; only calls that are the same in both.
extern "C" int printf(const char* format, ...);


//	#pragma mark - the kernel and libbe


static const int32 kPorts = 100;
static const int32 kCapacity = 4;

struct test_port {
	bool	gone;
	int32	count;
	int32	numbers[kCapacity];
};

static test_port sPorts[kPorts];

BApplication* be_app = NULL;
BMessenger be_app_messenger;


namespace BPrivate {


team_id
current_team()
{
	return 1;
}


}	// namespace BPrivate


extern "C" status_t
write_port_etc(port_id id, int32 code, const void* buffer, size_t size,
	uint32 flags, bigtime_t timeout)
{
	test_port& port = sPorts[id];
	if (port.gone)
		return B_BAD_PORT_ID;
	if (port.count == kCapacity)
		return B_WOULD_BLOCK;

	BMessage message;
	if (message.Unflatten(buffer, size) != B_OK)
		return B_ERROR;
	port.numbers[port.count++] = message.GetInt32("number", -1);
	return B_OK;
}


extern "C" status_t
_get_port_info(port_id id, port_info* info, size_t size)
{
	if (sPorts[id].gone)
		return B_BAD_PORT_ID;
	info->queue_count = sPorts[id].count;
	info->capacity = kCapacity;
	return B_OK;
}


//	#pragma mark -


static int32 sFailed;


static void
Check(const char* what, bool ok)
{
	printf("%s %s\n", ok ? "ok" : "FAILED", what);
	if (!ok)
		sFailed++;
}


static BMessenger
Target(port_id port)
{
	BMessenger target;
	BMessenger::Private(target).SetTo(2, port, 0);
	return target;
}


static status_t
Send(WaitingEvents& events, port_id port, uint32 what, int32 number,
	const char* phaseName = NULL, int32 phase = 0)
{
	BMessage event(what);
	event.AddInt32("number", number);
	if (phaseName != NULL)
		event.AddInt32(phaseName, phase);
	return events.Send(Target(port), &event);
}


//!	A program that does not read: its port is full, with the number -2.
static void
Fill(port_id port)
{
	sPorts[port].gone = false;
	sPorts[port].count = kCapacity;
	for (int32 i = 0; i < kCapacity; i++)
		sPorts[port].numbers[i] = -2;
}


/*!	The program reads its port until nothing comes anymore. Returns how many
	events there were, with their numbers in \a numbers.
*/
static int32
Read(WaitingEvents& events, port_id port, int32* numbers, int32 max)
{
	int32 count = 0;
	while (sPorts[port].count > 0) {
		for (int32 i = 0; i < sPorts[port].count; i++) {
			if (sPorts[port].numbers[i] != -2 && count < max)
				numbers[count++] = sPorts[port].numbers[i];
		}
		sPorts[port].count = 0;
		events.SendWaiting();
	}
	return count;
}


static bool
IsList(const int32* numbers, int32 count, int32 first, int32 last)
{
	for (int32 i = 0; i < count; i++) {
		if (numbers[i] != first + i)
			return false;
	}
	return count == last - first + 1;
}


int
main()
{
	int32 numbers[2000];

	{
		WaitingEvents events;
		sPorts[0].count = 0;
		const uint32 kWhat[] = { B_MODIFIERS_CHANGED, B_MOUSE_UP, B_KEY_UP };
		for (int32 i = 0; i < 30; i++)
			Send(events, 0, kWhat[i % 3], i);
		Check("a full port loses no release",
			IsList(numbers, Read(events, 0, numbers, 2000), 0, 29));
		Check("nothing waits after that", events.IsEmpty()
			&& events.Timeout() == B_INFINITE_TIMEOUT);
	}
	{
		WaitingEvents events;
		Fill(0);
		Send(events, 0, B_KEY_DOWN, 0);
		sPorts[0].count = 0;
		Send(events, 0, B_KEY_UP, 1);
		Check("a new event does not overtake a waiting one",
			sPorts[0].count == 0
				&& Read(events, 0, numbers, 2000) == 0);
		events.SendWaiting();
		Check("and they come in order",
			IsList(numbers, Read(events, 0, numbers, 2000), 0, 1));
	}
	{
		WaitingEvents events;
		Fill(0);
		for (int32 i = 0; i < 1000; i++)
			Send(events, 0, B_KEY_DOWN, i);
		bool kept = Send(events, 0, B_KEY_UP, 1000) == B_OK;
		int32 count = Read(events, 0, numbers, 2000);
		Check("the release of a key that repeats is kept",
			kept && count == 65 && numbers[64] == 1000);
	}
	{
		WaitingEvents events;
		Fill(0);
		for (int32 i = 0; i < 100000; i++)
			Send(events, 0, i % 2 == 0 ? B_MOUSE_DOWN : B_MOUSE_UP, i);
		Check("one program keeps 128 events at most",
			events.CountEvents() == 128);
		for (int32 port = 1; port < kPorts; port++) {
			Fill(port);
			for (int32 i = 0; i < 200; i++)
				Send(events, port, B_KEY_UP, i);
		}
		Check("all together 1024", events.CountEvents() == 1024);
		for (int32 port = 0; port < kPorts; port++)
			sPorts[port].gone = true;
		events.SendWaiting();
		Check("the events of programs that are gone are dropped",
			events.IsEmpty());
		Check("and the caller hears of it",
			Send(events, 0, B_KEY_UP, 0) == B_BAD_PORT_ID);
	}
	{
		WaitingEvents events;
		Fill(0);
		Send(events, 0, B_MOUSE_DOWN, 0);
		for (int32 i = 0; i < 500; i++)
			Send(events, 0, B_MOUSE_MOVED, i == 499 ? 1 : 1000);
		Send(events, 0, B_MOUSE_UP, 2);
		for (int32 i = 0; i < 500; i++)
			Send(events, 0, B_MOUSE_MOVED, i == 499 ? 3 : 1000);
		Check("a mouse that is still costs nothing",
			Send(events, 0, B_MOUSE_IDLE, 1000) == B_WOULD_BLOCK);
		Check("of the moves only the last one waits",
			IsList(numbers, Read(events, 0, numbers, 2000), 0, 3));
	}
	{
		WaitingEvents events;
		Fill(0);
		const char* wheel = "be:wheel_phase";
		const char* pinch = "be:pinch_phase";
		const char* touch = "be:touch_phase";
		Send(events, 0, B_MOUSE_WHEEL_CHANGED, 0, wheel,
			B_WHEEL_PHASE_BEGAN);
		Send(events, 0, B_MOUSE_WHEEL_CHANGED, 1000, wheel,
			B_WHEEL_PHASE_CHANGED);
		Send(events, 0, B_MOUSE_WHEEL_CHANGED, 1000);
		Send(events, 0, B_MOUSE_WHEEL_CHANGED, 1, wheel,
			B_WHEEL_PHASE_ENDED);
		Send(events, 0, B_PINCH_CHANGED, 2, pinch, B_WHEEL_PHASE_BEGAN);
		Send(events, 0, B_PINCH_CHANGED, 1000, pinch, B_WHEEL_PHASE_CHANGED);
		Send(events, 0, B_PINCH_CHANGED, 3, pinch, B_WHEEL_PHASE_CHANGED);
		Send(events, 0, B_PINCH_CHANGED, 4, pinch, B_WHEEL_PHASE_ENDED);
		Send(events, 0, B_TOUCH_CHANGED, 5, touch, B_TOUCH_PHASE_BEGAN);
		Send(events, 0, B_TOUCH_CHANGED, 1000, touch, B_TOUCH_PHASE_MOVED);
		Send(events, 0, B_TOUCH_CHANGED, 6, touch, B_TOUCH_PHASE_STATIONARY);
		Send(events, 0, B_TOUCH_CHANGED, 7, touch, B_TOUCH_PHASE_CANCELED);
		Send(events, 0, B_TOUCH_CHANGED, 8, touch, B_TOUCH_PHASE_ENDED);
		Check("fingers: the begin and the end are kept",
			IsList(numbers, Read(events, 0, numbers, 2000), 0, 8));
	}
	{
		WaitingEvents events;
		Fill(0);
		sPorts[1].gone = false;
		sPorts[1].count = 0;
		Send(events, 0, B_KEY_UP, 0);
		Send(events, 1, B_KEY_UP, 0);
		Check("a full port does not hold up another program",
			sPorts[1].count == 1 && events.CountEvents() == 1);

		Check("it tries again after 20 ms", events.Timeout() == 20000);
		for (int32 i = 0; i < 10; i++)
			events.SendWaiting();
		Check("and less often when that does not help",
			events.Timeout() == 320000);
		Send(events, 0, B_KEY_UP, 1);
		Check("until something new comes", events.Timeout() == 20000);
	}

	return sFailed != 0;
}
