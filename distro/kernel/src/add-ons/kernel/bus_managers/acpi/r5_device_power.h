/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_DEVICE_POWER_H
#define R5_DEVICE_POWER_H


/*!	The firmware's part of putting a device into D3hot and back (ACPI 6.5, 7.3):
	the power resources that it needs there (_PR3) on, _PS3, and those of D0
	(_PR0) off, once no other device needs them. A device without _PR3 keeps
	its resources: without them it would be in D3cold, and R5 does not do that.

	Only what was changed here is changed back. Backend has:
		bool GetState(void* resource, bool* _on);
		bool SetState(void* resource, bool on);
		int32 CountUsers(void* resource);
			// the devices of this computer that name it in _PR0
		bool Call(void* device, bool on);
			// _PS0 or _PS3; true when there is none
	Apart from ACPICA, so that scripts/test-sleep-order.sh can test it.
*/


#include <SupportDefs.h>


struct r5_device_resources_list {
	void*	d0[8];
	int32	d0_count;
	void*	d3[8];
	int32	d3_count;
		// 0 without _PR3
};


template<typename Backend>
class R5DevicePower {
public:
	constexpr R5DevicePower(Backend& backend)
		// no code that would have to run when the module is loaded
		:
		fBackend(backend),
		fStates(),
		fCount(0)
	{
	}

	// False when the device stays as it was.
	bool Down(void* device, const r5_device_resources_list& list)
	{
		for (int32 i = 0; i < list.d3_count; i++) {
			if (!_Need(list.d3[i])) {
				while (--i >= 0)
					_Release(list.d3[i]);
				return false;
			}
		}
		if (!fBackend.Call(device, false)) {
			fBackend.Call(device, true);
			for (int32 i = list.d3_count - 1; i >= 0; i--)
				_Release(list.d3[i]);
			return false;
		}
		for (int32 i = list.d0_count - 1; list.d3_count > 0 && i >= 0; i--) {
			state* resource = _Get(list.d0[i]);
			if (resource == NULL)
				continue;
			resource->down++;
			bool on;
			if (resource->needed == 0
				&& resource->down >= fBackend.CountUsers(list.d0[i])
				&& fBackend.GetState(list.d0[i], &on) && on) {
				resource->turned_off = fBackend.SetState(list.d0[i], false);
			}
		}
		return true;
	}

	// False when it may not be on.
	bool Up(void* device, const r5_device_resources_list& list)
	{
		bool ok = true;
		for (int32 i = 0; list.d3_count > 0 && i < list.d0_count; i++) {
			state* resource = _Get(list.d0[i]);
			if (resource == NULL)
				continue;
			resource->down--;
			if (resource->turned_off) {
				resource->turned_off = false;
				ok &= fBackend.SetState(list.d0[i], true);
			}
		}
		ok &= fBackend.Call(device, true);
		for (int32 i = list.d3_count - 1; i >= 0; i--)
			_Release(list.d3[i]);
		return ok;
	}

private:
	struct state {
		void*	resource;
		int32	down;
			// devices in D3 that need it for D0
		int32	needed;
			// devices in D3 that need it there
		bool	turned_off;
		bool	turned_on;
	};

	static const int32 kMaxResources = 32;

	state* _Get(void* resource)
	{
		for (int32 i = 0; i < fCount; i++) {
			if (fStates[i].resource == resource)
				return fStates + i;
		}
		if (fCount == kMaxResources)
			return NULL;
		state* entry = fStates + fCount++;
		*entry = { resource, 0, 0, false, false };
		return entry;
	}

	bool _Need(void* handle)
	{
		state* resource = _Get(handle);
		bool on;
		if (resource == NULL || !fBackend.GetState(handle, &on))
			return false;
		if (!on) {
			if (!fBackend.SetState(handle, true))
				return false;
			if (resource->turned_off)
				resource->turned_off = false;
			else
				resource->turned_on = true;
		}
		resource->needed++;
		return true;
	}

	void _Release(void* handle)
	{
		state* resource = _Get(handle);
		if (resource == NULL || --resource->needed > 0
			|| !resource->turned_on) {
			return;
		}
		// Off again, unless a device needs it in D0. That one may be on by now.
		if (fBackend.CountUsers(handle) == 0)
			fBackend.SetState(handle, false);
		resource->turned_on = false;
	}

	Backend&	fBackend;
	state		fStates[kMaxResources];
	int32		fCount;
};


#endif	/* R5_DEVICE_POWER_H */
