/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of a USB network driver whose notifications end with an error
 * (#6194). It is built once for each driver, with the real file of the driver
 * and a USB module that does what the test says.
 */


#define private public
#include DEVICE_FILE
#undef private

#include <pthread.h>
#include <time.h>
#include <unistd.h>


static const usb_pipe kNotify = 11;
static const uint8 kNotifyAddress = 0x83;

struct waiting_transfer {
	usb_callback_func	callback;
	void*				cookie;
};

static waiting_transfer sNotification;
static waiting_transfer sRequest;
static int sNotifications;
static int sRequests;
static bool sWaited;
static bool sWrongRequest;
static bool sTwoAtOnce;
static status_t sRequestResult;

usb_module_info* gUSBModule;
device_manager_info* gDeviceManager;


// #pragma mark - kernel


bigtime_t
system_time()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000LL + now.tv_nsec / 1000;
}


void
snooze(bigtime_t time)
{
	usleep(time);
}


sem_id
create_sem(int32, const char*)
{
	static sem_id next;
	return ++next;
}


status_t
delete_sem(sem_id)
{
	return B_OK;
}


status_t
acquire_sem(sem_id)
{
	return B_OK;
}


status_t
acquire_sem_etc(sem_id, int32, uint32, bigtime_t)
{
	return B_OK;
}


status_t
release_sem(sem_id)
{
	return B_OK;
}


status_t
release_sem_etc(sem_id, int32, uint32)
{
	return B_OK;
}


// #pragma mark - USB


static void
finish(waiting_transfer& transfer, status_t status)
{
	const waiting_transfer done = transfer;
	transfer.callback = NULL;
	if (done.callback != NULL)
		done.callback(done.cookie, status, NULL, 0);
}


static status_t
queue_interrupt(usb_pipe pipe, void*, size_t, usb_callback_func callback,
	void* cookie)
{
	if (sNotification.callback != NULL || pipe != kNotify)
		sTwoAtOnce = true;
	sNotification.callback = callback;
	sNotification.cookie = cookie;
	sNotifications++;
	return B_OK;
}


static status_t
queue_request(usb_device, uint8 type, uint8 request, uint16 value, uint16 index,
	uint16 length, void*, usb_callback_func callback, void* cookie)
{
	sRequests++;
	if (type != (USB_REQTYPE_STANDARD | USB_REQTYPE_ENDPOINT_OUT)
		|| request != USB_REQUEST_CLEAR_FEATURE
		|| value != USB_FEATURE_ENDPOINT_HALT || index != kNotifyAddress
		|| length != 0) {
		sWrongRequest = true;
	}
	if (sRequestResult != B_OK)
		return sRequestResult;
	sRequest.callback = callback;
	sRequest.cookie = cookie;
	return B_OK;
}


static status_t
clear_feature(usb_id, uint16)
{
	// The callbacks run in the thread that has to finish this.
	sWaited = true;
	return B_TIMED_OUT;
}


static status_t
cancel_queued_transfers(usb_pipe pipe)
{
	if (pipe == kNotify)
		finish(sNotification, B_CANCELED);
	return B_OK;
}


static status_t
cancel_queued_requests(usb_device)
{
	finish(sRequest, B_CANCELED);
	return B_OK;
}


static const usb_device_descriptor*
get_device_descriptor(usb_device)
{
	return NULL;
}


static bool
check(bool good, const char* what)
{
	if (!good)
		printf("FAIL: " DRIVER_NAME ": %s\n", what);
	return good;
}


static DEVICE*
new_device()
{
	memset(&sNotification, 0, sizeof(sNotification));
	memset(&sRequest, 0, sizeof(sRequest));
	sNotifications = sRequests = 0;
	sRequestResult = B_OK;
	DEVICE* device = new DEVICE(1);
	device->fNotifyEndpoint = kNotify;
	device->fNotifyAddress = kNotifyAddress;
	atomic_set(&device->fStopNotify, 0);
	device->fOpen = true;
	queue_interrupt(kNotify, NULL, 0, DEVICE::_NotifyCallback, device);
	return device;
}


static void*
answer_later(void*)
{
	usleep(50000);
	finish(sRequest, B_OK);
	return NULL;
}


int
main()
{
	static usb_module_info module;
	module.queue_interrupt = queue_interrupt;
	module.queue_request = queue_request;
	module.clear_feature = clear_feature;
	module.cancel_queued_transfers = cancel_queued_transfers;
	module.cancel_queued_requests = cancel_queued_requests;
	module.get_device_descriptor = get_device_descriptor;
	gUSBModule = &module;
	alarm(30);
	bool good = true;

	// A stall: the next one comes when the device has answered, not before.
	DEVICE* device = new_device();
	finish(sNotification, B_DEV_STALLED);
	good &= check(sRequests == 1 && sNotifications == 1, "one request");
	finish(sRequest, B_OK);
	good &= check(sNotifications == 2, "the next notification");
	finish(sNotification, B_OK);
	good &= check(sNotifications == 3 && sRequests == 1, "and one more");
	device->Removed();
	good &= check(sNotification.callback == NULL && sNotifications == 3
		&& device->fInsideNotify == 0, "nothing after it was removed");
	delete device;

	// The device refuses, or the request cannot be sent: no endless tries.
	for (int refuse = 0; refuse < 2; refuse++) {
		device = new_device();
		sRequestResult = refuse != 0 ? B_NO_MEMORY : B_OK;
		finish(sNotification, B_DEV_STALLED);
		finish(sRequest, B_DEV_STALLED);
		good &= check(sNotifications == 1 && sRequests == 1
			&& device->fInsideNotify == 0, "no more after a refusal");
		device->Removed();
		delete device;
	}

	// Removed while the device still has to answer: it waits for the callback.
	device = new_device();
	finish(sNotification, B_DEV_STALLED);
	pthread_t thread;
	pthread_create(&thread, NULL, answer_later, NULL);
	device->Removed();
	good &= check(sRequest.callback == NULL && sNotification.callback == NULL
		&& sNotifications == 1, "it waits for the answer");
	pthread_join(thread, NULL);
	delete device;

	// The device never answers.
	device = new_device();
	finish(sNotification, B_DEV_STALLED);
	const bigtime_t start = system_time();
	device->Removed();
	good &= check(sRequest.callback == NULL && sNotifications == 1
		&& system_time() - start < 8000000, "it does not wait for ever");
	delete device;

	good &= check(!sWaited, "nobody waits in a callback");
	good &= check(!sWrongRequest, "the right request");
	good &= check(!sTwoAtOnce, "one notification at a time");
	if (good)
		printf("ok: " DRIVER_NAME "\n");
	return good ? 0 : 1;
}
