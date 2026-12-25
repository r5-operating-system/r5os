/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_WAKE_POWER_H
#define R5_WAKE_POWER_H


/*!	The power resources of the firmware during a sleep (ACPI 6.5, 7.2 and
	7.3.13): those that a wake device needs are on while the computer sleeps,
	and after the wake all are as they were before.

	R5 does not count who uses a power resource, so it only changes back what
	it changed itself: one that was on before stays on, and one whose state
	the firmware does not tell is never switched off.

	Backend has, for a handle:
		bool GetState(void* handle, bool* _on);
		bool SetState(void* handle, bool on);
	Apart from ACPICA, so that scripts/test-sleep-order.sh can test it.
*/


#include <SupportDefs.h>


struct r5_power_resource {
	void*	handle;
	uint32	order;
		// lowest first when they are switched on, last when switched off
	uint32	deepest;
		// the deepest sleep state in which it can stay on
	int32	users;
	bool	was_on;
	bool	known;
};


template<typename Backend>
class R5WakePower {
public:
	constexpr R5WakePower(Backend& backend)
		// no code that would have to run when the module is loaded
		:
		fBackend(backend),
		fResources(NULL),
		fCount(0),
		fCapacity(0)
	{
	}

	void SetTo(r5_power_resource* resources, int32 capacity)
	{
		fResources = resources;
		fCapacity = capacity;
		fCount = 0;
	}

	bool Add(void* handle, uint32 order, uint32 deepest)
	{
		if (fCount == fCapacity)
			return false;
		int32 index = fCount++;
		for (; index > 0 && fResources[index - 1].order > order; index--)
			fResources[index] = fResources[index - 1];
		r5_power_resource resource = { handle, order, deepest, 0, false,
			false };
		fResources[index] = resource;
		return true;
	}

	// before the first TurnOn() of a sleep
	void NoteStates()
	{
		for (int32 i = 0; i < fCount; i++) {
			r5_power_resource& resource = fResources[i];
			resource.users = 0;
			resource.was_on = false;
			resource.known = fBackend.GetState(resource.handle,
				&resource.was_on);
		}
	}

	// Whether all \a handles are known and can stay on in \a state
	bool CanWakeFrom(void* const* handles, int32 count, uint32 state) const
	{
		for (int32 i = 0; i < count; i++) {
			int32 index = _Find(handles[i]);
			if (index < 0 || fResources[index].deepest < state)
				return false;
		}
		return true;
	}

	// All or none
	bool TurnOn(void* const* handles, int32 count)
	{
		for (int32 i = 0; i < fCount; i++) {
			r5_power_resource& resource = fResources[i];
			if (!_IsIn(handles, count, resource.handle))
				continue;
			if (resource.users++ == 0 && !resource.was_on
				&& !fBackend.SetState(resource.handle, true)) {
				resource.users--;
				_Release(handles, count, i);
				return false;
			}
		}
		return true;
	}

	void TurnOff(void* const* handles, int32 count)
	{
		_Release(handles, count, fCount);
	}

	// After the firmware's wake method. Returns how many it had left off.
	int32 Restore()
	{
		int32 restored = 0;
		for (int32 i = 0; i < fCount; i++) {
			r5_power_resource& resource = fResources[i];
			bool on;
			if (resource.known && resource.was_on
				&& fBackend.GetState(resource.handle, &on) && !on
				&& fBackend.SetState(resource.handle, true)) {
				restored++;
			}
		}
		return restored;
	}

private:
	static bool _IsIn(void* const* handles, int32 count, void* handle)
	{
		for (int32 i = 0; i < count; i++) {
			if (handles[i] == handle)
				return true;
		}
		return false;
	}

	int32 _Find(void* handle) const
	{
		for (int32 i = 0; i < fCount; i++) {
			if (fResources[i].handle == handle)
				return i;
		}
		return -1;
	}

	// those before \a end, last one first
	void _Release(void* const* handles, int32 count, int32 end)
	{
		for (int32 i = end - 1; i >= 0; i--) {
			r5_power_resource& resource = fResources[i];
			if (!_IsIn(handles, count, resource.handle) || resource.users == 0)
				continue;
			if (--resource.users == 0 && resource.known && !resource.was_on)
				fBackend.SetState(resource.handle, false);
		}
	}

	Backend&			fBackend;
	r5_power_resource*	fResources;
	int32				fCount;
	int32				fCapacity;
};


#endif	/* R5_WAKE_POWER_H */
