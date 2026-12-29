/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Gives app_server the screens of the card. The accelerant r5_screen.accelerant
	makes the calls; the core behind r5_drm_screen.h does the work.

	Everything but making a buffer runs in a thread of the kernel of its own: the
	calculations for a mode take much of the stack, and the call may come in with
	half of it used. How much was left is measured each time, and the lowest goes
	to the log.
*/


#include "Screen.h"

#include <new>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <graphic_driver.h>
#include <KernelExport.h>

#include <frame_buffer_console.h>
#include <lock.h>
#include <util/AutoLock.h>

#include "r5_drm_screen.h"
#include "r5_screen_calls.h"
#include "Shell.h"
#include "StartTrail.h"

#include <r5_layer_haiku.h>


// less than this of the stack left, and the next card may have too little
static const uint32 kStackLow = 4096;

static const char* const kAccelerant = "r5_screen.accelerant";
static const char* const kAccelerantFiles[] = {
	"/boot/system/add-ons/accelerants/r5_screen.accelerant",
	"/boot/system/non-packaged/add-ons/accelerants/r5_screen.accelerant"
};

struct Job {
	uint32						op;
	union {
		r5_screen_info			info;
		r5_screen_connector		connector;
		r5_screen_buffer		buffer;
		r5_screen_commit		commit;
	};
};

// not a call: the last file is closed
static const uint32 kClose = 0;

static drm_device* sDevice;
static gpu_driver_card sCard;
static char sNode[B_DEV_NAME_LENGTH];
static mutex sLock = MUTEX_INITIALIZER("gpu screen");
static r5_drm_screen* sScreen;
static bool sIsOpen;
static bool sWorked;
static unsigned long sStackLeft;
static uint32 sBufferShown;
// what the log said last of each connector: 0 nothing yet, 1 empty, 2 connected
static uint8 sSaid[R5_SCREEN_MAX_CONNECTORS];


// #pragma mark - what goes to the log


static void
note_stack(const char* what)
{
	unsigned long left = lx_haiku_stack_untouched();
	if (sStackLeft != 0 && left >= sStackLeft)
		return;
	sStackLeft = left;
	dprintf("%s: screen: %lu bytes of the stack left after %s%s\n", kMaker.name,
		left, what, left < kStackLow ? ", TOO LITTLE" : "");
}


static void
note_connector(const r5_screen_connector& connector)
{
	uint8 now = connector.connected ? 2 : 1;
	if (connector.index >= R5_SCREEN_MAX_CONNECTORS
		|| sSaid[connector.index] == now)
		return;
	sSaid[connector.index] = now;
	if (!connector.connected) {
		dprintf("%s: screen: %s has no screen\n", kMaker.name, connector.name);
		return;
	}
	dprintf("%s: screen: %s has a screen, %" B_PRIu32 " modes, best %ux%u, EDID "
		"%" B_PRIu32 " bytes\n", kMaker.name, connector.name,
		connector.mode_count, connector.modes[0].h_active,
		connector.modes[0].v_active, connector.edid_size);
}


// #pragma mark - the work, in a thread of the kernel


/*!	The kernel's debugger draws in the picture that is shown. Without a picture it
	gets back the one of the computer's firmware.
*/
static void
tell_debugger(uint32 number, const r5_screen_mode* mode)
{
	uint32 bytesPerRow;
	void* address = number != 0
		? r5_drm_screen_kernel_address(sScreen, number, &bytesPerRow) : NULL;
	if (address != NULL) {
		frame_buffer_update((addr_t)address, mode->h_active, mode->v_active, 32,
			bytesPerRow);
	} else
		frame_buffer_update(0, 0, 0, 0, 0);
	sBufferShown = address != NULL ? number : 0;
}


static int
commit(const r5_screen_commit& what)
{
	// First only the calculation. A core that refuses has not touched a screen.
	start_trail_add("R5: calculate a mode\n");
	int answer = r5_drm_screen_commit(sScreen, &what, 1);
	note_stack("the calculation of a mode");
	if (answer == R5_CORE_OK) {
		start_trail_add("R5: show a picture\n");
		answer = r5_drm_screen_commit(sScreen, &what, 0);
		note_stack("showing a picture");
	}
	if (answer != R5_CORE_OK) {
		dprintf("%s: screen: the core refused %" B_PRIu32 " screens: %s\n",
			kMaker.name, what.count, strerror(R5Shell::to_status(answer)));
		return answer;
	}
	if (what.count == 0) {
		tell_debugger(0, NULL);
		dprintf("%s: screen: all off\n", kMaker.name);
		return answer;
	}

	const r5_screen_mode& mode = what.outputs[0].mode;
	tell_debugger(what.outputs[0].buffer, &mode);
	int frames = r5_drm_screen_frames(sScreen);
	dprintf("%s: screen: %" B_PRIu32 " on, the first %ux%u at %" B_PRIu32 " kHz, "
		"%d frames in 100 ms%s\n", kMaker.name, what.count, mode.h_active,
		mode.v_active, mode.clock, frames, frames == 0 ? ", IT STANDS STILL" : "");
	if (frames > 0 && !sWorked) {
		sWorked = true;
		start_trail_add("R5: the screen shows it, the start is good\n");
		gpu_driver_start_is_good();
	}
	return answer;
}


static status_t
work_thread(void* _job)
{
	Job* job = (Job*)_job;
	int answer = R5_CORE_BAD_VALUE;

	if (lx_task_enter() != 0)
		return B_NO_MEMORY;
	lx_haiku_stack_fill();
	switch (job->op) {
		case R5_SCREEN_GET_INFO:
			answer = R5_CORE_OK;
			if (sScreen == NULL)
				answer = r5_drm_screen_open(sDevice, &sScreen);
			if (answer != R5_CORE_OK)
				break;
			r5_drm_screen_info(sScreen, &job->info);
			job->info.vendor = sCard.vendor;
			job->info.device = sCard.device;
			break;
		case R5_SCREEN_DETECT:
			answer = r5_drm_screen_detect(sScreen, &job->connector);
			note_stack("looking for a screen");
			if (answer == R5_CORE_OK)
				note_connector(job->connector);
			break;
		case R5_SCREEN_BUFFER_DELETE:
			if (job->buffer.number == sBufferShown)
				tell_debugger(0, NULL);
			answer = r5_drm_screen_buffer_delete(sScreen, job->buffer.number);
			note_stack("deleting a picture");
			break;
		case R5_SCREEN_COMMIT:
			answer = commit(job->commit);
			break;
		case kClose:
			tell_debugger(0, NULL);
			r5_drm_screen_close(sScreen);
			sScreen = NULL;
			note_stack("closing the screens");
			answer = R5_CORE_OK;
			break;
	}
	return R5Shell::to_status(answer);
}


// #pragma mark - the node


static status_t
screen_open(const char* /*name*/, uint32 /*flags*/, void** _cookie)
{
	// what it shows is what everybody sees
	if (lx_haiku_is_root() == 0)
		return B_NOT_ALLOWED;
	MutexLocker locker(sLock);
	if (sIsOpen)
		return B_BUSY;
	sIsOpen = true;
	*_cookie = NULL;
	return B_OK;
}


static status_t
screen_close(void* /*cookie*/)
{
	return B_OK;
}


static status_t
screen_free(void* /*cookie*/)
{
	MutexLocker locker(sLock);
	if (sScreen != NULL) {
		Job* job = new(std::nothrow) Job;
		// Nobody can be told, and the card must not go on reading memory that
		// is given back.
		while (job == NULL) {
			snooze(100000);
			job = new(std::nothrow) Job;
		}
		job->op = kClose;
		while (gpu_driver_run(work_thread, job, "gpu screens close") != B_OK)
			snooze(100000);
		delete job;
	}
	sIsOpen = false;
	return B_OK;
}


static size_t
size_of(uint32 op)
{
	switch (op) {
		case R5_SCREEN_GET_INFO:
			return sizeof(r5_screen_info);
		case R5_SCREEN_DETECT:
			return sizeof(r5_screen_connector);
		case R5_SCREEN_BUFFER_CREATE:
		case R5_SCREEN_BUFFER_DELETE:
			return sizeof(r5_screen_buffer);
		case R5_SCREEN_COMMIT:
			return sizeof(r5_screen_commit);
		default:
			return 0;
	}
}


static status_t
screen_control(void* /*cookie*/, uint32 op, void* buffer, size_t length)
{
	if (op == B_GET_ACCELERANT_SIGNATURE) {
		return user_strlcpy((char*)buffer, kAccelerant, B_FILE_NAME_LENGTH) < 0
			? B_BAD_ADDRESS : B_OK;
	}

	size_t size = size_of(op);
	if (size == 0)
		return B_DEV_INVALID_IOCTL;
	if (length != size)
		return B_BAD_VALUE;
	Job* job = new(std::nothrow) Job;
	if (job == NULL)
		return B_NO_MEMORY;
	memset(job, 0, sizeof(*job));
	job->op = op;
	status_t status = user_memcpy(&job->info, buffer, size);
	if (status == B_OK) {
		MutexLocker locker(sLock);
		if (sScreen == NULL && op != R5_SCREEN_GET_INFO)
			status = B_NO_INIT;
		else if (op == R5_SCREEN_BUFFER_CREATE) {
			// here, because it gets into the memory of the caller
			status = lx_task_enter() != 0 ? B_NO_MEMORY : R5Shell::to_status(
				r5_drm_screen_buffer_create(sScreen, &job->buffer));
		} else
			status = gpu_driver_run(work_thread, job, "gpu screens");
	}
	if (status == B_OK && op != R5_SCREEN_COMMIT
		&& op != R5_SCREEN_BUFFER_DELETE)
		status = user_memcpy(buffer, &job->info, size);
	delete job;
	return status;
}


static status_t
no_read(void* /*cookie*/, off_t /*position*/, void* /*buffer*/, size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static status_t
no_write(void* /*cookie*/, off_t /*position*/, const void* /*buffer*/,
	size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static device_hooks sHooks = {
	screen_open,
	screen_close,
	screen_free,
	screen_control,
	no_read,
	no_write
};


// #pragma mark - for Driver.cpp


/*!	Without its accelerant app_server could not use the node, and the core has
	turned off the picture of the firmware by then.
*/
static bool
screen_can_be_used()
{
	for (size_t i = 0; i < B_COUNT_OF(kAccelerantFiles); i++) {
		struct stat info;
		if (stat(kAccelerantFiles[i], &info) == 0)
			return true;
	}
	dprintf("%s: screen: %s is not installed\n", kMaker.name, kAccelerant);
	return false;
}


static const char*
screen_start(const gpu_driver_card& card, r5_core_card* core)
{
	sCard = card;
	sDevice = kMaker.screen_device(core);
	sWorked = false;
	sStackLeft = 0;
	memset(sSaid, 0, sizeof(sSaid));
	snprintf(sNode, sizeof(sNode), "%s_%02x%02x%02x", kMaker.screen_node,
		card.bus, card.slot, card.function);
	return sNode;
}


const gpu_driver_screen kScreen = {
	screen_can_be_used,
	screen_start,
	&sHooks
};
