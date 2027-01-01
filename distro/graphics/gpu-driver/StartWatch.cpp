/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "StartWatch.h"

#include <new>
#include <stddef.h>
#include <string.h>
#include <unistd.h>

#include <KernelExport.h>

#include <kernel.h>
#include <lock.h>
#include <ksystem_info.h>
#include <real_time_clock.h>
#include <util/AutoLock.h>

#include <r5_gpu.h>
#include <r5_screen_calls.h>
#include <r5_shutdown.h>
#include <r5_start_calls.h>

#include "Driver.h"
#include "StartCheck.h"

#include <r5_firmware_list.h>
#include <r5_layer_haiku.h>


static const char* const kFolder = "/boot/system/settings/kernel/drivers/";
static const char* const kFirmware[] = R5_FIRMWARE_FOLDERS;

// long enough to wait for a dark panel and give up
static const bigtime_t kWatchTime = 180000000;
// A panel can need a moment after a new mode.
static const int32 kLinkTries = 20;
static const bigtime_t kLinkPause = 100000;
// R5_DISPLAY_CONNECTOR_EDP of <R5Display.h>, which is not for the kernel
static const uint32 kBuiltIn = 3;

static mutex sLock = MUTEX_INITIALIZER("gpu start check");
static StartCheck* sCheck;
static gpu_driver_card sCard;
static int32 sCardOff;
static sem_id sWatchEnds = -1;
static thread_id sWatch = -1;


static StartCheck*
new_check()
{
	return new(std::nothrow) StartCheck(kMaker.marks, kFolder, sCard.vendor,
		sCard.device, kFirmware, B_COUNT_OF(kFirmware), kMaker.firmware, get_haiku_revision(),
		rtc_boot_time(), kMaker.next_marks);
}


// #pragma mark - the start


bool
start_watch_begin(const gpu_driver_card& card, bool screen, bool once)
{
	MutexLocker locker(sLock);
	sCard = card;
	atomic_set(&sCardOff, 0);
	delete sCheck;
	sCheck = new_check();
	status_t status = sCheck != NULL ? sCheck->Begin(once) : B_NO_MEMORY;
	// Without a mark a dark screen would be dark at every start. A core that only
	// renders cannot do that.
	return status == B_OK || (status != B_NOT_ALLOWED && !screen);
}


void
start_watch_nothing_touched()
{
	MutexLocker locker(sLock);
	if (sCheck != NULL)
		sCheck->NothingTouched();
}


static status_t
watch_thread(void* /*data*/)
{
	status_t status;
	do {
		status = acquire_sem_etc(sWatchEnds, 1, B_RELATIVE_TIMEOUT, kWatchTime);
	} while (status == B_INTERRUPTED);
	if (status == B_TIMED_OUT) {
		MutexLocker locker(sLock);
		sCheck->TimeIsUp();
	}
	return B_OK;
}


/*!	The kernel has written everything to the disk before this, and goes off after it. */
static void
shutdown_hook(bool /*reboot*/, void* /*cookie*/)
{
	if (!r5_shutdown_can_sync())
		return;
	MutexLocker locker(sLock);
	if (sCheck == NULL || sCheck->IsOver())
		return;
	sCheck->EndsInOrder();
	sync();
}


void
start_watch_ready()
{
	if (sCheck == NULL)
		return;
	if (r5_register_shutdown_hook(shutdown_hook, NULL) != B_OK) {
		dprintf("%s: start check: a restart in the first minutes counts as a bad "
			"start\n", kMaker.name);
	}
	sWatchEnds = create_sem(0, "gpu start watch");
	if (sWatchEnds < 0)
		return;
	sWatch = spawn_kernel_thread(watch_thread, "gpu start watch",
		B_LOW_PRIORITY, NULL);
	if (sWatch >= 0)
		resume_thread(sWatch);
}


static status_t
end_thread(void* _inOrder)
{
	MutexLocker locker(sLock);
	if (*(bool*)_inOrder && sCheck != NULL)
		sCheck->EndsInOrder();
	delete sCheck;
	sCheck = NULL;
	return B_OK;
}


void
start_watch_end(bool inOrder)
{
	r5_unregister_shutdown_hook(shutdown_hook, NULL);
	if (sWatchEnds >= 0) {
		delete_sem(sWatchEnds);
		status_t status;
		while (sWatch >= 0 && wait_for_thread(sWatch, &status) == B_INTERRUPTED)
			;
	}
	sWatchEnds = -1;
	sWatch = -1;
	// The thread uses "sCheck", and its code is about to go.
	while (gpu_driver_run(end_thread, &inOrder, "gpu start check") != B_OK)
		snooze(100000);
}


static status_t
forget_thread(void* /*data*/)
{
	StartCheck* check = new_check();
	if (check == NULL)
		return B_NO_MEMORY;
	check->Forget();
	delete check;
	return B_OK;
}


void
start_watch_forget()
{
	gpu_driver_run(forget_thread, NULL, "gpu start check");
}


// #pragma mark - the screen


void
start_watch_screen(int frames, int (*link)(r5_drm_screen* screen),
	r5_drm_screen* screen)
{
	int works = link(screen);
	for (int32 i = 1; works == 0 && i < kLinkTries; i++) {
		snooze(kLinkPause);
		works = link(screen);
	}
	MutexLocker locker(sLock);
	if (sCheck == NULL)
		return;
	sCheck->Picture(frames > 0);
	if (works >= 0)
		sCheck->Link(works != 0);
}


void
start_watch_connector(const r5_screen_connector& connector)
{
	MutexLocker locker(sLock);
	if (sCheck != NULL) {
		sCheck->Looked(connector.connected != 0 && connector.mode_count > 0,
			connector.type == kBuiltIn);
	}
}


void
start_watch_screens_closed()
{
	MutexLocker locker(sLock);
	if (sCheck != NULL)
		sCheck->ScreensClosed();
}


bool
start_watch_has_passed()
{
	MutexLocker locker(sLock);
	return sCheck != NULL && sCheck->IsOver();
}


// #pragma mark - programs


static status_t
tell_thread(void* _news)
{
	const r5_start_news& news = *(const r5_start_news*)_news;
	MutexLocker locker(sLock);
	if (sCheck == NULL)
		return B_NO_INIT;
	const bool aboutThis = r5_start_is_about(&news, sCard.vendor, sCard.device);
	// The desktop of another card says that nobody will ask this one.
	if (!aboutThis && news.what != R5_START_DESKTOP)
		return B_ENTRY_NOT_FOUND;
	switch (news.what) {
		case R5_START_CHECK_BEGINS:
			sCheck->CheckBegins();
			break;
		case R5_START_CARD_RENDERS:
			sCheck->CardRenders();
			break;
		case R5_START_WRONG_PICTURE:
			sCheck->WrongPicture();
			break;
		case R5_START_CARD_HANGS:
			sCheck->CardHangs();
			break;
		case R5_START_NOT_CHECKED:
			sCheck->NotChecked();
			break;
		case R5_START_DESKTOP:
			dprintf("%s: start check: the %s renders the desktop\n", kMaker.name,
				news.value == 0 ? "processor" : aboutThis ? "card" : "other card");
			sCheck->Desktop();
			break;
		case R5_START_PERSON:
			sCheck->Person();
			break;
		case R5_START_POWER_BUTTON:
			sCheck->PowerButton();
			break;
		default:
			return B_BAD_VALUE;
	}
	if (sCheck->IsCardOff())
		atomic_set(&sCardOff, 1);
	return B_OK;
}


status_t
start_watch_tell(void* buffer, size_t length)
{
	r5_start_news news;
	if (lx_haiku_is_root() == 0)
		return B_NOT_ALLOWED;
	if (length != sizeof(news))
		return B_BAD_VALUE;
	if (!IS_USER_ADDRESS(buffer) || user_memcpy(&news, buffer, sizeof(news)) != B_OK)
		return B_BAD_ADDRESS;
	return gpu_driver_run(tell_thread, &news, "gpu start check");
}


status_t
start_watch_info(void* buffer, size_t length)
{
	const size_t end = offsetof(r5_gpu_info, capabilities) + sizeof(uint32);
	if (atomic_get(&sCardOff) == 0 || length < end)
		return B_OK;
	// The shell has just written here, so it is the memory of the program.
	void* address = (uint8*)buffer + offsetof(r5_gpu_info, capabilities);
	uint32 capabilities;
	if (user_memcpy(&capabilities, address, sizeof(capabilities)) != B_OK)
		return B_BAD_ADDRESS;
	capabilities &= ~(R5_GPU_CAP_RENDER | R5_GPU_CAP_AVAILABLE | R5_GPU_CAP_RELEASE);
	capabilities |= R5_GPU_CAP_LOST;
	return user_memcpy(address, &capabilities, sizeof(capabilities)) == B_OK
		? B_OK : B_BAD_ADDRESS;
}
