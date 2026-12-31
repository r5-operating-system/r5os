/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Gives app_server the screens of the card. The accelerant r5_screen.accelerant
	makes the calls; the core behind r5_drm_screen.h does the work.

	Everything but making a buffer runs in a thread of the kernel of its own, one
	call after the other: the calculations for a mode take much of the stack, and the
	call may come in with half of it used. How much was left is measured each time,
	and the lowest goes to the log. Moving the pointer does not wait for that thread:
	it takes the last place when it gets there.
*/


#include "Screen.h"

#include <new>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <driver_settings.h>
#include <graphic_driver.h>
#include <KernelExport.h>

#include <frame_buffer_console.h>
#include <lock.h>
#include <util/AutoLock.h>
#include <r5_sleep_gate.h>
#include <util/atomic.h>

#include "HDRTest.h"
#include "r5_drm_screen.h"
#include "r5_screen_calls.h"
#ifdef R5_SCREEN_TEST
#	include "ScreenTest.h"
#endif
#include "Shell.h"
#include "StartTrail.h"
#include "StartWatch.h"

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
		r5_screen_flip			flip;
		r5_screen_cursor		cursor;
		uint32					changes;
		r5_screen_brightness	brightness;
#ifdef R5_SCREEN_TEST
		struct {
			status_t			(*function)(r5_drm_screen* screen, void* data);
			void*				data;
		}						call;
#endif
	};
	status_t					result;
};

// not a call: the last file is closed
static const uint32 kClose = 0;
// the same when no screen was opened
static const uint32 kNothing = 1;
// before and after the core sleeps
static const uint32 kSleep = 3;
static const uint32 kWake = 4;
#ifdef R5_SCREEN_TEST
static const uint32 kCall = 2;
#endif

static drm_device* sDevice;
static gpu_driver_card sCard;
static bool sPointer;
static char sNode[B_DEV_NAME_LENGTH];
static mutex sLock = MUTEX_INITIALIZER("gpu screen");
static r5_drm_screen* sScreen;
static bool sIsOpen;
// The computer goes off: nobody gets at the core any more.
static int32 sRests;
static Job sLastJob;
static bool sWorked;
static unsigned long sStackLeft;
// What the kernel's debugger has: the picture that is shown, and of a screen in HDR
// also the one that it takes turns with.
static uint32 sBufferShown;
static uint32 sBufferOther;
static r5_screen_mode sModeShown;
static bool sHDRShown;
static uint32 sFirstConnector;
// what the log said last of each connector: 0 nothing yet, 1 empty, 2 connected
static uint8 sSaid[R5_SCREEN_MAX_CONNECTORS];
static bool sSaidFlip;
static bool sSaidPointer;
static bool sSaidNoPointer;
static bool sSaidBrightness[2];

// The thread, from the first call on until the last file closes. "sJob" and
// "sDone" are for whoever has "sLock".
static thread_id sWorker = -1;
static Job* sJob;
static sem_id sDone = -1;
// where the pointer has to go; after sLock when somebody needs both
static mutex sMoveLock = MUTEX_INITIALIZER("gpu pointer");
static sem_id sWork = -1;
static r5_screen_cursor sMoves[R5_SCREEN_MAX_CONNECTORS];
static uint32 sMoved;			// a bit for each connector

// Calls from programs wait here while the computer sleeps.
static R5SleepGate sGate;
// calls in wait_blank(), which do not have sLock
static int32 sBlankWaits;
// "display_retrace" of the settings
static bool sBlanks;
// The thread leaves the pointers alone. Only that thread uses these three.
static bool sAsleep;
static bool sMovedBefore;
static uint32 sBufferBefore;
static bool sHDRBefore;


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


static void
note_brightness(bool sets, int answer, const r5_screen_brightness& brightness)
{
	if (sSaidBrightness[sets])
		return;
	sSaidBrightness[sets] = true;
	dprintf("%s: screen: brightness %s: %s, %" B_PRIu32 "\n", kMaker.name,
		sets ? "set" : "found", strerror(R5Shell::to_status(answer)),
		brightness.level);
}


// #pragma mark - the work, in a thread of the kernel


/*!	The kernel's debugger draws in this picture, whose memory stays in its place as
	long as the debugger has the address. app_server may flip to another picture in
	between; then the text of the debugger is right but not on the screen. In HDR it
	hears of each flip, because nobody shows the ordinary picture then. Without a
	picture the debugger gets back the one of the computer's firmware.
*/
static void
tell_debugger(uint32 number, const r5_screen_mode* mode, bool hdr = false)
{
	const uint32 before[] = { sBufferShown, sBufferOther };
	if (mode != NULL)
		sModeShown = *mode;
	sHDRShown = hdr;
	uint32 bytesPerRow;
	void* address = number != 0
		? r5_drm_screen_kernel_address(sScreen, number, &bytesPerRow) : NULL;
	if (address != NULL) {
		frame_buffer_update((addr_t)address, sModeShown.h_active,
			sModeShown.v_active, hdr ? FRAME_BUFFER_DEPTH_HDR : 32, bytesPerRow);
	} else
		frame_buffer_update(0, 0, 0, 0, 0);
	sBufferShown = address != NULL ? number : 0;
	// an address costs too much to ask for it at every flip
	sBufferOther = hdr && address != NULL
		? before[before[0] != number ? 0 : 1] : 0;
	for (size_t i = 0; i < B_COUNT_OF(before); i++) {
		if (before[i] != 0 && before[i] != sBufferShown
			&& before[i] != sBufferOther)
			r5_drm_screen_kernel_forget(sScreen, before[i]);
	}
}


static int
commit(r5_screen_commit& what)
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
	hdr_test_saw(what);
	if (what.count == 0) {
		tell_debugger(0, NULL);
		dprintf("%s: screen: all off\n", kMaker.name);
		return answer;
	}

	const r5_screen_mode& mode = what.outputs[0].mode;
	sFirstConnector = what.outputs[0].connector;
	tell_debugger(what.outputs[0].buffer, &mode, what.outputs[0].colors.hdr != 0);
	int frames = r5_drm_screen_frames(sScreen);
	dprintf("%s: screen: %" B_PRIu32 " on, the first %ux%u at %" B_PRIu32 " kHz, "
		"%d frames in 100 ms%s\n", kMaker.name, what.count, mode.h_active,
		mode.v_active, mode.clock, frames, frames == 0 ? ", IT STANDS STILL" : "");
	if (frames > 0 && !sWorked) {
		sWorked = true;
		start_trail_add("R5: the screen shows it, the start is good\n");
		gpu_driver_start_is_good();
	}
	start_watch_screen(frames, r5_drm_screen_link, sScreen);
	return answer;
}


static int
move_pointer(const r5_screen_cursor& cursor)
{
#ifdef R5_SCREEN_TEST
	if (screen_test_keeps_pointer(cursor))
		return R5_CORE_OK;
#endif
	int answer = r5_drm_screen_cursor(sScreen, &cursor);
	note_stack("the pointer");
	if (answer == R5_CORE_OK) {
		if (cursor.buffer != 0 && !sSaidPointer) {
			sSaidPointer = true;
			dprintf("%s: screen: the card draws the pointer, %" B_PRIu32 "x%"
				B_PRIu32 "\n", kMaker.name, cursor.width, cursor.height);
		}
	} else if (!sSaidNoPointer) {
		sSaidNoPointer = true;
		dprintf("%s: screen: the core refused the pointer: %s\n", kMaker.name,
			strerror(R5Shell::to_status(answer)));
	}
	return answer;
}


static void
move_pointers()
{
	while (true) {
		mutex_lock(&sMoveLock);
		uint32 index = 0;
		while (index < R5_SCREEN_MAX_CONNECTORS && (sMoved & (1 << index)) == 0)
			index++;
		if (index == R5_SCREEN_MAX_CONNECTORS) {
			mutex_unlock(&sMoveLock);
			return;
		}
		sMoved &= ~(1 << index);
		r5_screen_cursor cursor = sMoves[index];
		mutex_unlock(&sMoveLock);
		lx_haiku_stack_fill();
		move_pointer(cursor);
	}
}


static status_t
do_job(Job* job)
{
	int answer = R5_CORE_BAD_VALUE;

	lx_haiku_stack_fill();
#ifdef R5_SCREEN_TEST
	if (job->op == kCall)
		return job->call.function(sScreen, job->call.data);
	if (job->op == R5_SCREEN_FLIP && screen_test_keeps_flip(job->flip))
		return B_OK;
	if (job->op == R5_SCREEN_COMMIT || job->op == R5_SCREEN_BUFFER_DELETE
		|| job->op == kClose || job->op == kSleep)
		screen_test_end(sScreen);
#endif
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
			if (!sPointer)
				job->info.max_cursor = 0;
			break;
		case R5_SCREEN_DETECT:
			answer = r5_drm_screen_detect(sScreen, &job->connector);
			note_stack("looking for a screen");
			if (answer == R5_CORE_OK) {
				note_connector(job->connector);
				start_watch_connector(job->connector);
			}
			break;
		case R5_SCREEN_BUFFER_DELETE:
			if (job->buffer.number == sBufferShown)
				tell_debugger(0, NULL);
			answer = r5_drm_screen_buffer_delete(sScreen, job->buffer.number);
			note_stack("deleting a picture");
			break;
		case R5_SCREEN_COMMIT:
			// places from before it; the accelerant gives them again
			mutex_lock(&sMoveLock);
			sMoved = 0;
			mutex_unlock(&sMoveLock);
			answer = commit(job->commit);
#ifdef R5_SCREEN_TEST
			if (answer == R5_CORE_OK)
				screen_test_saw(job->commit);
#endif
			break;
		case R5_SCREEN_FLIP:
			answer = r5_drm_screen_flip(sScreen, job->flip.connector,
				job->flip.buffer);
			if (answer == R5_CORE_OK)
				hdr_test_saw_flip(job->flip);
			if (answer == R5_CORE_OK && sHDRShown
				&& job->flip.connector == sFirstConnector
				&& job->flip.buffer != sBufferShown)
				tell_debugger(job->flip.buffer, NULL, true);
			note_stack("a flip");
			if (!sSaidFlip) {
				sSaidFlip = true;
				dprintf("%s: screen: the first flip: %s\n", kMaker.name,
					strerror(R5Shell::to_status(answer)));
			}
			break;
		case R5_SCREEN_CURSOR:
			answer = move_pointer(job->cursor);
			break;
		case R5_SCREEN_GET_BRIGHTNESS:
		case R5_SCREEN_SET_BRIGHTNESS:
			answer = r5_drm_screen_brightness(sScreen, &job->brightness,
				job->op == R5_SCREEN_SET_BRIGHTNESS);
			note_stack("the brightness");
			note_brightness(job->op == R5_SCREEN_SET_BRIGHTNESS, answer,
				job->brightness);
			break;
		case kSleep:
			sMovedBefore = r5_drm_screen_moves(sScreen) != 0;
			sAsleep = true;
			// memory that stays in its place is not kept by a card without power
			sBufferBefore = sBufferShown;
			sHDRBefore = sHDRShown;
			tell_debugger(0, NULL);
			return B_OK;
		case kWake:
		{
			sAsleep = false;
			if (sBufferBefore != 0)
				tell_debugger(sBufferBefore, &sModeShown, sHDRBefore);
			bool moves = r5_drm_screen_moves(sScreen) != 0;
			hdr_test_woke();
			dprintf("%s: screen: after the sleep %s%s\n", kMaker.name,
				moves ? "there is a picture" : "NO SCREEN MOVES",
				sMovedBefore ? "" : ", it was off before");
			return moves || !sMovedBefore ? B_OK : B_ERROR;
		}
		case kClose:
			hdr_test_forget();
			tell_debugger(0, NULL);
			r5_drm_screen_close(sScreen);
			sScreen = NULL;
			note_stack("closing the screens");
			start_watch_screens_closed();
			answer = R5_CORE_OK;
			break;
	}
	return R5Shell::to_status(answer);
}


static status_t
work_thread(void* /*data*/)
{
	const bool entered = lx_task_enter() == 0;
	bool goesOn = true;
	while (goesOn) {
#ifdef R5_SCREEN_TEST
		status_t status = acquire_sem_etc(sWork, 1, B_RELATIVE_TIMEOUT,
			screen_test_wait());
		if (status == B_TIMED_OUT || status == B_WOULD_BLOCK) {
			screen_test_end(sScreen);
			continue;
		}
#else
		status_t status = acquire_sem_etc(sWork, 1, B_ABSOLUTE_TIMEOUT,
			sAsleep ? B_INFINITE_TIMEOUT : hdr_test_time());
		if (status == B_TIMED_OUT) {
			if (entered)
				hdr_test_run(sScreen, &sRests);
			else
				hdr_test_forget();
			continue;
		}
#endif
		if (status != B_OK)
			break;
		Job* job = atomic_pointer_get_and_set(&sJob, (Job*)NULL);
		if (job != NULL) {
			goesOn = job->op != kClose && job->op != kNothing;
			job->result = entered ? do_job(job) : B_NO_MEMORY;
			release_sem(sDone);
		}
		if (entered && goesOn && sScreen != NULL && !sAsleep)
			move_pointers();
	}
	return B_OK;
}


// #pragma mark - the thread; the caller has sLock


static void
stop_worker()
{
	if (sWorker >= 0) {
		status_t status;
		while (wait_for_thread(sWorker, &status) == B_INTERRUPTED)
			;
	}
	sWorker = -1;
	MutexLocker locker(sMoveLock);
	delete_sem(sWork);
	delete_sem(sDone);
	sWork = sDone = -1;
	sMoved = 0;
}


static status_t
start_worker()
{
	if (sWorker >= 0)
		return B_OK;
	sem_id done = create_sem(0, "gpu screens done");
	sem_id work = create_sem(0, "gpu screens work");
	mutex_lock(&sMoveLock);
	sDone = done;
	sWork = work;
	mutex_unlock(&sMoveLock);
	status_t status = B_NO_MORE_SEMS;
	if (sDone >= 0 && sWork >= 0) {
		status = sWorker = spawn_kernel_thread(work_thread, "gpu screens",
			B_DISPLAY_PRIORITY, NULL);
	}
	if (status < 0) {
		stop_worker();
		return status;
	}
	return resume_thread(sWorker);
}


/*!	B_TIMED_OUT, only with an "end": the thread still has the job. */
static status_t
run_job(Job* job, bigtime_t end = B_INFINITE_TIMEOUT)
{
	atomic_pointer_set(&sJob, job);
	release_sem(sWork);
	status_t status;
	do {
		status = acquire_sem_etc(sDone, 1, B_ABSOLUTE_TIMEOUT, end);
	} while (status == B_INTERRUPTED);
	return status == B_TIMED_OUT ? status : job->result;
}


#ifdef R5_SCREEN_TEST
status_t
gpu_screen_run(status_t (*function)(r5_drm_screen* screen, void* data), void* data)
{
	Job* job = new(std::nothrow) Job;
	if (job == NULL)
		return B_NO_MEMORY;
	job->op = kCall;
	job->call.function = function;
	job->call.data = data;
	R5SleepGateLocker gateLocker(sGate);
	MutexLocker locker(sLock);
	status_t status = B_NO_INIT;
	// at rest its thread is gone
	if (sScreen != NULL && atomic_get(&sRests) == 0)
		status = run_job(job);
	locker.Unlock();
	delete job;
	return status;
}


#endif


/*!	The last place counts; the ones before it are never shown. */
static status_t
move_later(const r5_screen_cursor& cursor)
{
	if (cursor.connector >= R5_SCREEN_MAX_CONNECTORS)
		return B_BAD_VALUE;
	MutexLocker locker(sMoveLock);
	if (atomic_get(&sRests) != 0)
		return ECANCELED;
	if (sWork < 0)
		return B_NO_INIT;
	const bool wakes = sMoved == 0;
	sMoves[cursor.connector] = cursor;
	sMoved |= 1 << cursor.connector;
	return wakes ? release_sem_etc(sWork, 1, B_DO_NOT_RESCHEDULE) : B_OK;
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
	R5SleepGateLocker gateLocker(sGate);
	MutexLocker locker(sLock);
	// at rest the core turns the screens off itself
	if (sScreen != NULL && atomic_get(&sRests) == 0) {
		// Nobody can be told, and the card must not go on reading memory that
		// is given back.
		Job* job = new(std::nothrow) Job;
		while (job == NULL) {
			snooze(100000);
			job = new(std::nothrow) Job;
		}
		job->op = kClose;
		run_job(job);
		delete job;
		stop_worker();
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
		case R5_SCREEN_FLIP:
		case R5_SCREEN_FLIP_PENDING:
			return sizeof(r5_screen_flip);
		case R5_SCREEN_CURSOR:
			return sizeof(r5_screen_cursor);
		case R5_SCREEN_CHANGES:
		case R5_SCREEN_WAIT_BLANK:
			return sizeof(uint32);
		case R5_SCREEN_GET_BRIGHTNESS:
		case R5_SCREEN_SET_BRIGHTNESS:
			return sizeof(r5_screen_brightness);
		default:
			return 0;
	}
}


static bool
has_answer(uint32 op)
{
	return op == R5_SCREEN_GET_INFO || op == R5_SCREEN_DETECT
		|| op == R5_SCREEN_BUFFER_CREATE || op == R5_SCREEN_COMMIT
		|| op == R5_SCREEN_FLIP_PENDING
		|| op == R5_SCREEN_CHANGES || op == R5_SCREEN_GET_BRIGHTNESS;
}


/*!	These are short, or have to be in the program that calls. */
static status_t
do_here(Job* job)
{
	if (job->op == R5_SCREEN_CHANGES) {
		job->changes = r5_drm_screen_changes();
		return B_OK;
	}
	if (lx_task_enter() != 0)
		return B_NO_MEMORY;
	if (job->op == R5_SCREEN_BUFFER_CREATE) {
		return R5Shell::to_status(r5_drm_screen_buffer_create(sScreen,
			&job->buffer));
	}
	int pending = r5_drm_screen_flip_pending(sScreen, job->flip.connector);
	job->flip.pending = pending > 0;
	return pending < 0 ? B_BAD_VALUE : B_OK;
}


static status_t
wait_blank_counted(uint32 connector)
{
	// after sBlankWaits: screen_rest() first sets this and then reads that
	if (atomic_get(&sRests) != 0)
		return ECANCELED;
	mutex_lock(&sLock);
	r5_drm_screen* screen = sScreen;
	mutex_unlock(&sLock);
	// it may have waited there while the computer goes off
	if (atomic_get(&sRests) != 0)
		return ECANCELED;
	if (screen == NULL)
		return B_NO_INIT;
	if (lx_task_enter() != 0)
		return B_NO_MEMORY;
	return R5Shell::to_status(r5_drm_screen_wait_blank(screen, connector));
}


/*!	In the core without sLock: the other calls go on meanwhile. The screens are only
	closed when no call is under way (screen_free()). A sleep waits for it at the
	gate, and a shutdown by the count, because it must not wait for ever and who comes
	later must get an answer. It takes 100 ms at most.
*/
static status_t
wait_blank(uint32 connector)
{
	R5SleepGateLocker gateLocker(sGate);
	atomic_add(&sBlankWaits, 1);
	status_t status = wait_blank_counted(connector);
	atomic_add(&sBlankWaits, -1);
	return status;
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
	if (atomic_get(&sRests) != 0)
		return ECANCELED;
	if (op == R5_SCREEN_WAIT_BLANK) {
		if (!sBlanks)
			return B_UNSUPPORTED;
		uint32 connector;
		if (user_memcpy(&connector, buffer, size) != B_OK)
			return B_BAD_ADDRESS;
		return wait_blank(connector);
	}
	if (op == R5_SCREEN_CURSOR) {
		r5_screen_cursor cursor;
		if (user_memcpy(&cursor, buffer, size) != B_OK)
			return B_BAD_ADDRESS;
		if ((cursor.flags & R5_SCREEN_CURSOR_LATER) != 0)
			return move_later(cursor);
	}
	Job* job = new(std::nothrow) Job;
	if (job == NULL)
		return B_NO_MEMORY;
	memset(job, 0, sizeof(*job));
	job->op = op;
	status_t status = user_memcpy(&job->info, buffer, size);
	if (status == B_OK) {
		R5SleepGateLocker gateLocker(sGate);
		MutexLocker locker(sLock);
		// again, now that nobody else is at work
		if (atomic_get(&sRests) != 0)
			status = ECANCELED;
		else if (sScreen == NULL && op != R5_SCREEN_GET_INFO)
			status = B_NO_INIT;
		else if (op == R5_SCREEN_BUFFER_CREATE || op == R5_SCREEN_FLIP_PENDING
			|| op == R5_SCREEN_CHANGES)
			status = do_here(job);
		else {
			if (op == R5_SCREEN_CURSOR
				&& job->cursor.connector < R5_SCREEN_MAX_CONNECTORS) {
				// an older place must not come after this one
				MutexLocker moveLocker(sMoveLock);
				sMoved &= ~(1 << job->cursor.connector);
			}
			status = start_worker();
			if (status == B_OK)
				status = run_job(job);
			// without a screen the last file has nothing to close
			if (sScreen == NULL && sWorker >= 0) {
				job->op = kNothing;
				run_job(job);
				stop_worker();
			}
		}
	}
	if (status == B_OK && has_answer(op))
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


static void
read_settings()
{
	void* settings = load_driver_settings(kMaker.name);
	// the same word as for R5's own driver for AMD (docs/DISPLAY-CORE.md)
	sBlanks = get_driver_boolean_parameter(settings, "display_retrace", true, true);
	hdr_test_start(get_driver_boolean_parameter(settings, "gpu_hdr_test", false,
		true));
	if (settings != NULL)
		unload_driver_settings(settings);
}


static const char*
screen_start(const gpu_driver_card& card, r5_core_card* core, bool pointer)
{
	sCard = card;
	sPointer = pointer;
	read_settings();
	sDevice = kMaker.screen_device(core);
	sWorked = false;
	atomic_set(&sRests, 0);
	sStackLeft = 0;
	sSaidFlip = sSaidPointer = sSaidNoPointer = false;
	memset(sSaid, 0, sizeof(sSaid));
	sGate.Init("gpu screen awake");
	snprintf(sNode, sizeof(sNode), "%s_%02x%02x%02x", kMaker.screen_node,
		card.bus, card.slot, card.function);
	return sNode;
}


static status_t
tell_worker(uint32 op)
{
	// too large for the stack that the core has just used
	static Job sTold;
	MutexLocker locker(sLock);
	sTold.op = op;
	// at rest its thread is gone
	if (sScreen == NULL || atomic_get(&sRests) != 0)
		return B_OK;
	return run_job(&sTold);
}


static void
screen_sleep()
{
	sGate.Close();
	tell_worker(kSleep);
}


static bool
screen_wake()
{
	bool shows = tell_worker(kWake) == B_OK;
	sGate.Open();
	return shows;
}


/*!	Every call for the core has "sLock", leaves the work to the thread, or is counted
	in "sBlankWaits". So with the lock, the thread gone and that count at 0, nobody is
	in there; and who comes later sees "sRests". A job or a flip that does not end
	keeps this waiting, but not for ever.
*/
static status_t
screen_rest(bigtime_t end)
{
	atomic_set(&sRests, 1);
	status_t status = mutex_lock_with_timeout(&sLock, B_ABSOLUTE_TIMEOUT, end);
	if (status != B_OK)
		return status;
	if (sWorker >= 0) {
		mutex_lock(&sMoveLock);
		sMoved = 0;
		mutex_unlock(&sMoveLock);
		sLastJob.op = kNothing;
		status = run_job(&sLastJob, end);
		if (status != B_TIMED_OUT) {
			status = B_OK;
			stop_worker();
		}
	}
	mutex_unlock(&sLock);
	while (status == B_OK && atomic_get(&sBlankWaits) != 0) {
		if (system_time() >= end)
			return B_TIMED_OUT;
		snooze(1000);
	}
	return status;
}


const gpu_driver_screen kScreen = {
	screen_can_be_used,
	screen_start,
	screen_sleep,
	screen_wake,
	&sHooks,
	screen_rest
};
