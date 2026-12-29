/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	intel_hotplug_log true (#5263): what the display ports do when a screen
	is plugged in, in the syslog. Nothing reacts to it: no mode is set and
	no interrupt is unmasked. Every 2 s it reads the live state of the ports
	in the PCH and the display registers a second screen would need, and
	logs a line when one of them changed.

	Off by default. Only for a Gen 9 GPU with a Cannon Point PCH, whose
	registers these are.
*/


#include "intel_extreme_private.h"

#include <driver_settings.h>
#include <KernelExport.h>

#include <string.h>

#include <kernel/lock.h>
#include <util/AutoLock.h>

#include "driver.h"
#include "intel_gpu.h"


#define WATCH_LOG(x...) dprintf("intel_display: " x)


// PCH_PORT_HOTPLUG (SHOTPLUG_CTL_DDI in intel_extreme.h): detection on for
// ports A, B and C, the three ports in this computer's VBT. Linux 6.18 writes
// the same value, 0x10001010 (trace-x1-gpu-1, W 0xc4030).
static const uint32 kHotplugEnable = (1u << 28) | (1u << 12) | (1u << 4);
// the "a pulse came" bits, cleared by writing 1; never written here
static const uint32 kHotplugStatus = (3u << 24) | (3u << 16) | (3u << 8) | 3u;

// SDEISR: a screen is on the port
static const uint32 kLiveA = 1u << 24;
static const uint32 kLiveB = 1u << 21;
static const uint32 kLiveC = 1u << 22;

// HSW_PWR_WELL_CTL2, state bit of power well 2, which holds pipes B and C and the lanes
// of ports B and C. Its registers are read only while it is on.
static const uint32 kPowerWell2On = 1u << 30;

static const bigtime_t kWatchInterval = 20;
	// in 1/10 s, register_kernel_daemon()
static const uint32 kMaxLines = 200;

struct display_state {
	uint32	live;
	uint32	hotplug;
	uint32	wells;
	uint32	pll[3];
	uint32	buffer[3];
	uint32	transcoder[4];
};

static intel_info* sWatched = NULL;
static mutex sPauseLock = MUTEX_INITIALIZER("intel display watch");
static bool sPaused = false;
static display_state sLast;
static uint32 sLines = 0;


static void
read_state(intel_info& info, display_state& state)
{
	memset(&state, 0, sizeof(state));
	state.live = read32(info, SDEISR);
	state.hotplug = read32(info, SHOTPLUG_CTL_DDI);
	state.wells = read32(info, HSW_PWR_WELL_CTL2);
	// DPLL_CTRL1, DPLL_CTRL2, DPLL_STATUS
	state.pll[0] = read32(info, 0x6c058);
	state.pll[1] = read32(info, 0x6c05c);
	state.pll[2] = read32(info, 0x6c060);
	// DDI_BUF_CTL and TRANS_DDI_FUNC_CTL: port A and the panel's transcoder
	// first, the rest needs power well 2
	state.buffer[0] = read32(info, 0x64000);
	state.transcoder[3] = read32(info, 0x6f400);
	if ((state.wells & kPowerWell2On) != 0) {
		state.buffer[1] = read32(info, 0x64100);
		state.buffer[2] = read32(info, 0x64200);
		state.transcoder[0] = read32(info, 0x60400);
		state.transcoder[1] = read32(info, 0x61400);
		state.transcoder[2] = read32(info, 0x62400);
	}
}


static void
log_state(const display_state& state)
{
	WATCH_LOG("screen on port A %d B %d C %d (SDEISR 0x%08" B_PRIx32
		", hotplug 0x%08" B_PRIx32 ", wells 0x%08" B_PRIx32 ")\n",
		(state.live & kLiveA) != 0, (state.live & kLiveB) != 0,
		(state.live & kLiveC) != 0, state.live, state.hotplug, state.wells);
	WATCH_LOG("pll 0x%" B_PRIx32 " 0x%" B_PRIx32 " 0x%" B_PRIx32
		", port A 0x%" B_PRIx32 " B 0x%" B_PRIx32 " C 0x%" B_PRIx32
		", transcoder A 0x%" B_PRIx32 " B 0x%" B_PRIx32 " C 0x%" B_PRIx32
		" panel 0x%" B_PRIx32 "%s\n", state.pll[0], state.pll[1],
		state.pll[2], state.buffer[0], state.buffer[1], state.buffer[2],
		state.transcoder[0], state.transcoder[1], state.transcoder[2],
		state.transcoder[3], (state.wells & kPowerWell2On) != 0
			? "" : " (power well 2 off: B, C not read)");
}


static void
watch_daemon(void* data, int iteration)
{
	MutexLocker _(sPauseLock);
	if (sPaused)
		return;
	display_state state;
	read_state(*(intel_info*)data, state);
	if (memcmp(&state, &sLast, sizeof(state)) == 0 || sLines >= kMaxLines)
		return;
	sLast = state;
	log_state(state);
	if (++sLines == kMaxLines)
		WATCH_LOG("%" B_PRIu32 " changes logged, no more\n", kMaxLines);
}


void
intel_display_watch_start(intel_info& info)
{
	if (sWatched != NULL || info.device_type.Generation() != 9
		|| info.pch_info != INTEL_PCH_CNP)
		return;

	void* settings = load_driver_settings("intel_extreme");
	if (settings == NULL)
		return;
	bool on = get_driver_boolean_parameter(settings, "intel_hotplug_log",
		false, true);
	unload_driver_settings(settings);
	if (!on)
		return;

	uint32 hotplug = read32(info, SHOTPLUG_CTL_DDI);
	if ((hotplug & kHotplugEnable) != kHotplugEnable) {
		write32(info, SHOTPLUG_CTL_DDI,
			(hotplug & ~kHotplugStatus) | kHotplugEnable);
		WATCH_LOG("hotplug detection on (was 0x%08" B_PRIx32 ")\n", hotplug);
	}

	read_state(info, sLast);
	sLines = 0;
	status_t status = register_kernel_daemon(&watch_daemon, &info,
		kWatchInterval);
	if (status != B_OK) {
		WATCH_LOG("no watch: %s\n", strerror(status));
		return;
	}
	sWatched = &info;
	WATCH_LOG("watching the ports (intel_hotplug_log true)\n");
	log_state(sLast);
}


//! Around sleep. When this returns nothing reads any more.
void
intel_display_watch_pause(bool pause)
{
	MutexLocker _(sPauseLock);
	sPaused = pause;
}


void
intel_display_watch_stop(intel_info& info)
{
	if (sWatched != &info)
		return;
	unregister_kernel_daemon(&watch_daemon, &info);
	sWatched = NULL;
}
