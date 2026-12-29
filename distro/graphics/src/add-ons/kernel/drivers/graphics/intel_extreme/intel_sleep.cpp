/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The card around sleep: the screens off, then the drawing side of another
	driver asleep (intel_extreme_share.h, set_power_hook()), then the power; and
	the other way round. Only for graphics version 9 with the screens as this
	driver knows them. On every other card there is no hook, and the kernel then
	says that the computer cannot sleep. "intel_sleep false" in the settings does
	the same. docs/GRAPHICS.md, "The screen of an Intel card around sleep".
*/


#include <stdlib.h>
#include <string.h>

#include <driver_settings.h>

#include <kernel/lock.h>
#include <r5_sleep.h>
#include <util/AutoLock.h>

#include "driver.h"
#include "intel_gpu.h"
#include "intel_sleep_screen.h"


#define SLEEP_LOG(x...) dprintf("intel_extreme: sleep: " x)


// TLB of the global page table, GFX_FLSH_CNTL_GEN6
static const uint32 kFlushTable = 0x101008;
// the old ring of the engine for 3D: tail, head, start, control
static const uint32 kRing = 0x2030;


struct intel_sleep_state {
	intel_saved_screens	screens;
	uint32*				table;
		// the screen's part of the global page table
	uint32				tableWords;
	uint32				ring[4];
	bool				hasRing;
	bool				asleep;
};


/*!	The table of devices has some chips of other families under the name of a
	Kaby Lake: Apollo Lake and Gemini Lake, whose screens work in another way.
*/
static bool
is_known_card(const intel_info& info)
{
	const DeviceType& type = info.device_type;
	const uint16 family = info.pci->device_id & 0xff00;
	return type.Generation() == 9
		&& (type.InGroup(INTEL_GROUP_SKY) || type.InGroup(INTEL_GROUP_KBY)
			|| type.InGroup(INTEL_GROUP_CFL) || type.InGroup(INTEL_GROUP_CML))
		&& family != 0x5a00 && family != 0x3100
		&& (info.pch_info == INTEL_PCH_SPT || info.pch_info == INTEL_PCH_CNP);
}


//! With gLock. NULL, or why the card cannot sleep now.
static const char*
why_not(intel_info& info)
{
	if (info.card_users == 0)
		return "it is not started";
	if (info.render_gpu != NULL || (info.id == 0 && gIntelGpuNode))
		return "R5's own drawing side cannot";
	if (info.gt_taken && info.power_hook == NULL)
		return "its drawing side cannot";
	const char* why;
	return intel_screens_known(info, &why) ? NULL : why;
}


static status_t
sleep_check(void* cookie, char* reason, size_t size)
{
	intel_info& info = *(intel_info*)cookie;
	mutex_lock(&gLock);
	const char* why = why_not(info);
	mutex_unlock(&gLock);
	if (why == NULL)
		return B_OK;
	// the words of the PCI bus manager, which Deskbar knows
	r5_sleep_refuse(reason, size, "the graphics card %04x:%04x has no driver "
		"that can sleep: %s", info.pci->vendor_id, info.pci->device_id, why);
	return B_NOT_SUPPORTED;
}


static uint32
table_start(const intel_info& info)
{
	// the second half of the registers
	return info.pci->u.h0.base_register_sizes[0] / 2;
}


static status_t
save_table(intel_info& info, intel_sleep_state& state)
{
	state.tableWords = info.pci->u.h0.base_register_sizes[2] / B_PAGE_SIZE * 2;
	const uint32 room = table_start(info) / sizeof(uint32);
	// an aperture of 4 GB has a size of 0 here, and all of the table
	if (state.tableWords == 0 || state.tableWords > room)
		state.tableWords = room;
	state.table = (uint32*)malloc(state.tableWords * sizeof(uint32));
	if (state.table == NULL)
		return B_NO_MEMORY;
	for (uint32 i = 0; i < state.tableWords; i++)
		state.table[i] = read32(info, table_start(info) + i * 4);
	return B_OK;
}


static void
restore_table(intel_info& info, intel_sleep_state& state)
{
	for (uint32 i = 0; i < state.tableWords; i++)
		write32(info, table_start(info) + i * 4, state.table[i]);
	write32(info, kFlushTable, 1);
	read32(info, kFlushTable);
	free(state.table);
	state.table = NULL;
}


/*!	The last steps of a wake, and of a sleep that did not happen. */
static void
show_screens(intel_info& info, intel_sleep_state& state)
{
	restore_table(info, state);
	if (intel_screens_on(info, state.screens) != B_OK)
		r5_sleep_restart("the screens of the graphics card did not come back");
	intel_display_watch_pause(false);
}


static status_t
go_to_sleep(intel_info& info, intel_sleep_state& state)
{
	mutex_lock(&gLock);
	const char* why = why_not(info);
	mutex_unlock(&gLock);
	if (why != NULL) {
		SLEEP_LOG("no: %s\n", why);
		return B_NOT_SUPPORTED;
	}

	status_t status = save_table(info, state);
	if (status != B_OK)
		return status;
	intel_display_watch_pause(true);
	status = intel_screens_read(info, state.screens, &why);
	if (status != B_OK) {
		SLEEP_LOG("no: %s\n", why);
		intel_display_watch_pause(false);
		free(state.table);
		state.table = NULL;
		return status;
	}

	const bigtime_t start = system_time();
	intel_screens_off(info, state.screens);
	intel_screen_interrupts(info, false);
	const bigtime_t dark = system_time();
	if (info.power_hook != NULL) {
		// It needs its interrupts until it sleeps.
		status = info.power_hook(info.power_cookie, false);
		if (status != B_OK) {
			SLEEP_LOG("the drawing side does not go to sleep: %s\n",
				strerror(status));
			intel_screen_interrupts(info, true);
			show_screens(info, state);
			return status;
		}
	}
	state.hasRing = !info.gt_taken && info.open_count > 0 && info.legacy_ring;
	for (int i = 0; i < 4; i++)
		state.ring[i] = state.hasRing ? read32(info, kRing + i * 4) : 0;
	intel_interrupts_sleep(info);
	intel_screens_power_off(info, state.screens);
	state.asleep = true;
	SLEEP_LOG("%" B_PRIu32 " screens off in %" B_PRId64 " ms, the rest in %"
		B_PRId64 " ms\n", state.screens.count, (dark - start) / 1000,
		(system_time() - dark) / 1000);
	return B_OK;
}


static status_t
wake_up(intel_info& info, intel_sleep_state& state)
{
	const bigtime_t start = system_time();
	// Without a part of it the screens are tried all the same.
	intel_screens_power_on(info, state.screens);
	intel_interrupts_wake(info);
	if (state.hasRing) {
		// setup_ring_buffer() of the accelerant
		write32(info, kRing, state.ring[0]);
		write32(info, kRing + 8, state.ring[2]);
		write32(info, kRing + 12, state.ring[3]);
	}

	const bigtime_t powered = system_time();
	status_t status = B_OK;
	if (info.power_hook != NULL) {
		status = info.power_hook(info.power_cookie, true);
		if (status != B_OK) {
			SLEEP_LOG("the drawing side did not wake up: %s\n",
				strerror(status));
		}
	}
	const bigtime_t drawing = system_time();
	show_screens(info, state);
	state.asleep = false;
	SLEEP_LOG("awake: power %" B_PRId64 " ms, drawing side %" B_PRId64
		" ms, screens %" B_PRId64 " ms\n", (powered - start) / 1000,
		(drawing - powered) / 1000, (system_time() - drawing) / 1000);
	return status;
}


/*!	The programs are stopped. sleep_lock keeps the power hook where it is: it is
	never taken while one of the callers has gLock.
*/
static status_t
sleep_hook(void* cookie, bool resume)
{
	intel_info& info = *(intel_info*)cookie;
	MutexLocker _(info.sleep_lock);
	intel_sleep_state& state = *info.sleep;
	if (!resume)
		return go_to_sleep(info, state);
	return state.asleep ? wake_up(info, state) : B_OK;
}


void
intel_sleep_register(intel_info& info)
{
	mutex_init(&info.sleep_lock, "intel extreme sleep");
	if (!is_known_card(info))
		return;
	void* settings = load_driver_settings("intel_extreme");
	const bool wanted = settings == NULL
		|| get_driver_boolean_parameter(settings, "intel_sleep", true, true);
	if (settings != NULL)
		unload_driver_settings(settings);
	if (!wanted) {
		SLEEP_LOG("turned off in the settings\n");
		return;
	}

	info.sleep = (intel_sleep_state*)calloc(1, sizeof(intel_sleep_state));
	status_t status = info.sleep != NULL ? B_OK : B_NO_MEMORY;
	if (status == B_OK)
		status = r5_register_sleep_check(sleep_check, &info);
	if (status == B_OK) {
		const r5_sleep_pci_device device = { info.pci->bus, info.pci->device,
			info.pci->function };
		status = r5_register_sleep_hook("intel_extreme", &device, sleep_hook,
			&info);
		if (status != B_OK)
			r5_unregister_sleep_check(sleep_check, &info);
	}
	if (status != B_OK) {
		SLEEP_LOG("no hook: %s\n", strerror(status));
		free(info.sleep);
		info.sleep = NULL;
	}
}


//! Without gLock, which the hook takes.
void
intel_sleep_unregister(intel_info& info)
{
	if (info.sleep != NULL) {
		r5_unregister_sleep_hook(sleep_hook, &info);
		r5_unregister_sleep_check(sleep_check, &info);
		free(info.sleep);
		info.sleep = NULL;
	}
	mutex_destroy(&info.sleep_lock);
}
