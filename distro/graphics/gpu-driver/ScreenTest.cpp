/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Only in a driver for a test stick (R5_SCREEN_TEST, issue #5649): the node of
	r5-screen-test. While the test has the screen, what app_server wants to show is
	kept, and shown at the end. However the test ends, the screen goes back: the
	driver does that, not the program.
*/


#include "ScreenTest.h"

#include <new>
#include <string.h>

#include <KernelExport.h>

#include <lock.h>
#include <util/AutoLock.h>

#include "Driver.h"
#include "r5_screen_test.h"
#include "Screen.h"
#include "Shell.h"

#include <r5_layer_haiku.h>


const char* const kScreenTestNode = R5_SCREEN_TEST_NODE;

static const bigtime_t kPatience = 20000000;
static const bigtime_t kFlipLimit = 1000000;
static const uint32 kMostSleep = 30;	// seconds

// All of this belongs to the thread of the screens.
// what app_server asked last for its first screen
static r5_screen_flip sShown;
static uint32 sWidth;
static uint32 sHeight;
static r5_screen_cursor sPointer[R5_SCREEN_MAX_CONNECTORS];
static bool sIsHeld;
static bigtime_t sEnd;

static mutex sOpenLock = MUTEX_INITIALIZER("gpu screen test");
static bool sIsOpen;


// #pragma mark - in the thread of the screens


void
screen_test_saw(const r5_screen_commit& commit)
{
	memset(&sShown, 0, sizeof(sShown));
	memset(sPointer, 0, sizeof(sPointer));
	if (commit.count == 0)
		return;
	const r5_screen_output& first = commit.outputs[0];
	sShown.connector = first.connector;
	sShown.buffer = first.buffer;
	sWidth = first.mode.h_active;
	sHeight = first.mode.v_active;
}


bool
screen_test_keeps_flip(const r5_screen_flip& flip)
{
	if (flip.connector != sShown.connector)
		return false;
	sShown.buffer = flip.buffer;
	return sIsHeld;
}


bool
screen_test_keeps_pointer(const r5_screen_cursor& cursor)
{
	if (cursor.connector < R5_SCREEN_MAX_CONNECTORS)
		sPointer[cursor.connector] = cursor;
	return sIsHeld && cursor.connector == sShown.connector;
}


bigtime_t
screen_test_wait()
{
	if (!sIsHeld)
		return B_INFINITE_TIMEOUT;
	bigtime_t left = sEnd - system_time();
	// with 0 acquire_sem_etc() does not say B_TIMED_OUT
	return left > 0 ? left : 1;
}


static status_t
show(r5_drm_screen* screen, uint32 buffer)
{
	int answer = r5_drm_screen_flip(screen, sShown.connector, buffer);
	bigtime_t limit = system_time() + kFlipLimit;
	while (answer == R5_CORE_OK
		&& r5_drm_screen_flip_pending(screen, sShown.connector) > 0) {
		if (system_time() > limit)
			return B_TIMED_OUT;
		snooze(1000);
	}
	return R5Shell::to_status(answer);
}


static status_t
hold(r5_drm_screen* screen, r5_screen_test* test)
{
	if (sShown.buffer == 0)
		return B_NO_INIT;
	r5_screen_cursor none;
	memset(&none, 0, sizeof(none));
	none.connector = sShown.connector;
	r5_drm_screen_cursor(screen, &none);
	sIsHeld = true;
	test->width = sWidth;
	test->height = sHeight;
	// as r5_drm_screen_buffer_create() would have it, and what app_server uses
	test->bytes_per_row = (sWidth * 4 + 255) & ~255;
	dprintf("%s: screen: a test has the screen\n", kMaker.name);
	return B_OK;
}


void
screen_test_end(r5_drm_screen* screen)
{
	if (!sIsHeld)
		return;
	sIsHeld = false;
	r5_screen_test* test = new(std::nothrow) r5_screen_test;
	if (test != NULL) {
		memset(test, 0, sizeof(*test));
		int answer = kMaker.measure(screen, sShown.connector,
			R5_SCREEN_TEST_MOCS_BACK, test);
		if (answer != R5_CORE_OK) {
			dprintf("%s: screen: MOCS is NOT as it was before the test: %s\n",
				kMaker.name, strerror(R5Shell::to_status(answer)));
		}
		delete test;
	}
	status_t status = show(screen, sShown.buffer);
	const r5_screen_cursor& pointer = sPointer[sShown.connector];
	if (pointer.buffer != 0)
		r5_drm_screen_cursor(screen, &pointer);
	dprintf("%s: screen: app_server has the screen again: %s\n", kMaker.name,
		strerror(status));
}


struct Call {
	uint32				op;
	r5_screen_test*		test;
};


static status_t
do_call(r5_drm_screen* screen, void* data)
{
	Call* call = (Call*)data;
	r5_screen_test* test = call->test;
	if (call->op == R5_SCREEN_TEST_GIVE_BACK) {
		screen_test_end(screen);
		return B_OK;
	}
	if (call->op != R5_SCREEN_TEST_HOLD && !sIsHeld)
		return B_CANCELED;

	status_t status;
	if (call->op == R5_SCREEN_TEST_HOLD)
		status = hold(screen, test);
	else {
		status = R5Shell::to_status(kMaker.measure(screen, sShown.connector,
			call->op, test));
	}
	sEnd = system_time() + kPatience;
	return status;
}


// #pragma mark - the node


static status_t
test_open(const char* /*name*/, uint32 /*flags*/, void** _cookie)
{
	if (lx_haiku_is_root() == 0)
		return B_NOT_ALLOWED;
	MutexLocker locker(sOpenLock);
	if (sIsOpen)
		return B_BUSY;
	sIsOpen = true;
	*_cookie = NULL;
	return B_OK;
}


static status_t
test_close(void* /*cookie*/)
{
	return B_OK;
}


static status_t
test_free(void* /*cookie*/)
{
	Call call = { R5_SCREEN_TEST_GIVE_BACK, NULL };
	// without memory for it, the thread of the screens ends the test itself
	gpu_screen_run(do_call, &call);
	MutexLocker locker(sOpenLock);
	sIsOpen = false;
	return B_OK;
}


static status_t
test_control(void* /*cookie*/, uint32 op, void* buffer, size_t length)
{
	if (op < R5_SCREEN_TEST_HOLD || op > R5_SCREEN_TEST_SLEEP)
		return B_DEV_INVALID_IOCTL;
	if (length != sizeof(r5_screen_test))
		return B_BAD_VALUE;
	r5_screen_test* test = new(std::nothrow) r5_screen_test;
	if (test == NULL)
		return B_NO_MEMORY;
	status_t status = user_memcpy(test, buffer, length);
	if (status == B_OK && op == R5_SCREEN_TEST_SLEEP) {
		// not in the thread of the screens, which has to go to sleep too
		bigtime_t down = 0;
		bigtime_t up = 0;
		status = test->index > kMostSleep ? B_BAD_VALUE : gpu_driver_test_sleep(
			test->source == R5_SCREEN_TEST_OF_IDLE, test->index * 1000000LL, &down,
			&up);
		test->first = down / 1000;
		test->crc = up / 1000;
	} else if (status == B_OK) {
		Call call = { op, test };
		status = gpu_screen_run(do_call, &call);
	}
	// also after an error: the text says what is wrong
	if (user_memcpy(buffer, test, length) != B_OK && status == B_OK)
		status = B_BAD_ADDRESS;
	delete test;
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


device_hooks gScreenTestHooks = {
	test_open,
	test_close,
	test_free,
	test_control,
	no_read,
	no_write
};
