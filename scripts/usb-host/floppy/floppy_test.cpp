/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The part of usb_disk for floppy drives, with a made-up drive and controller:
 * does every command get its own status, and does nothing stay queued? The
 * controller takes 8 transfers for an endpoint, like the xHCI driver.
 * scripts/test-usb-floppy.sh cuts the tested part out of usb_disk.cpp.
 */

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/uio.h>

#include <deque>

typedef int32_t int32;
typedef uint32_t uint32;
typedef uint16_t uint16;
typedef uint8_t uint8;
typedef int64_t bigtime_t;
typedef int32 status_t;
typedef int32 sem_id;
typedef int usb_pipe;
typedef int usb_device;
typedef int err_act;

enum {
	B_OK = 0, B_ERROR = -1, B_IO_ERROR = -2, B_TIMED_OUT = -3,
	B_WOULD_BLOCK = -4, B_INTERRUPTED = -5, B_CANCELED = -6,
	B_DEV_STALLED = -7, B_DEV_NOT_READY = -8, B_NO_MORE = -9
};
enum { err_act_retry = 1 };
enum { SCSI_REQUEST_SENSE_6 = 0x03, SCSI_READ_10 = 0x28 };

#define B_PRIuSIZE "zu"
#define B_RELATIVE_TIMEOUT 0
#define USB_REQTYPE_CLASS 0x20
#define USB_REQTYPE_INTERFACE_OUT 1
#define USB_FEATURE_ENDPOINT_HALT 0
#define USB_DISK_TIMEOUT 10000000LL
#define TRACE(x...)
#define TRACE_ALWAYS(x...)
#define ASSERT_LOCKED_RECURSIVE(lock)

struct physical_entry {
};

struct mutex {
	bool locked;
};

struct disk_device {
	int io_lock;
	mutex lock;
	usb_device device;
	usb_pipe bulk_in, bulk_out, interrupt;
	uint8 interface;
	bool is_ufi, removed;
	bigtime_t transfer_timeout;
	sem_id notify, interruptLock;
	status_t status;
	size_t actual_length;
	unsigned char interruptBuffer[2];
	status_t interruptStatus;
	size_t interruptLength;
};

struct device_lun {
	disk_device* device;
	uint8 logical_unit_number;
};

struct interrupt_status_wrapper {
	uint8 status, misc;
};

typedef void (*usb_callback)(void* cookie, status_t status, void* data,
	size_t length);


// #pragma mark - the drive and the controller


enum { kNotify = 1, kInterruptLock = 2 };
enum { kBulkIn = 1, kBulkOut = 2, kInterrupt = 3 };
enum answer { ANSWER, SILENT, STALL, SHORT, BROKEN };

struct transfer {
	usb_callback callback;
	void* cookie;
	void* data;
	uint32 command;
};

static std::deque<transfer> sQueued;	// on the interrupt endpoint
static std::deque<uint32> sStatus;		// kept by the drive, by command
static uint32 sCommand;
static answer sAnswer;
static int sCount[3];
static int sRefused, sWrongStatus, sSensed, sResets, sMostQueued;
static bool sInterruptHalted, sBulkInCleared, sWaitedLocked;
static disk_device sDevice;


static void
run_controller()
{
	while (!sQueued.empty() && !sStatus.empty() && !sInterruptHalted) {
		transfer done = sQueued.front();
		sQueued.pop_front();
		uint32 command = sStatus.front();
		sStatus.pop_front();
		if (command != done.command)
			sWrongStatus++;
		memset(done.data, 0, 2);

		status_t status = B_OK;
		size_t length = 2;
		if (sAnswer == STALL) {
			sInterruptHalted = true;
			status = B_DEV_STALLED;
			length = 0;
		} else if (sAnswer == SHORT)
			length = 1;
		else if (sAnswer == BROKEN) {
			status = B_IO_ERROR;
			length = 0;
		}
		done.callback(done.cookie, status, done.data, length);
	}
}


static status_t
queue_interrupt(usb_pipe, void* data, size_t, usb_callback callback,
	void* cookie)
{
	if (sQueued.size() >= 8) {
		sRefused++;
		return B_NO_MORE;
	}
	sQueued.push_back({callback, cookie, data, sCommand});
	if ((int)sQueued.size() > sMostQueued)
		sMostQueued = sQueued.size();
	return B_OK;
}


static status_t
queue_bulk_v(usb_pipe, iovec* vecs, size_t, usb_callback callback, void* cookie)
{
	callback(cookie, B_OK, vecs[0].iov_base, vecs[0].iov_len);
	return B_OK;
}


static status_t
queue_bulk_v_physical(usb_pipe, physical_entry*, size_t, usb_callback, void*)
{
	return B_ERROR;
}


static status_t
cancel_queued_transfers(usb_pipe pipe)
{
	if (pipe != kInterrupt)
		return B_OK;
	std::deque<transfer> canceled;
	canceled.swap(sQueued);
	for (transfer& entry : canceled)
		entry.callback(entry.cookie, B_CANCELED, entry.data, 0);
	return B_OK;
}


static status_t
clear_feature(usb_pipe pipe, uint16)
{
	if (pipe == kInterrupt)
		sInterruptHalted = false;
	else if (pipe == kBulkIn)
		sBulkInCleared = true;
	return B_OK;
}


static status_t
send_request(usb_device, uint8, uint8, uint16, uint16, uint16, void* command,
	size_t* _length)
{
	*_length = 12;
	sCommand++;
	if (((uint8*)command)[0] != SCSI_REQUEST_SENSE_6 && sAnswer != SILENT)
		sStatus.push_back(sCommand);
	return B_OK;
}


static struct {
	decltype(&::queue_interrupt) queue_interrupt;
	decltype(&::queue_bulk_v) queue_bulk_v;
	decltype(&::queue_bulk_v_physical) queue_bulk_v_physical;
	decltype(&::cancel_queued_transfers) cancel_queued_transfers;
	decltype(&::clear_feature) clear_feature;
	decltype(&::send_request) send_request;
} sModule = {queue_interrupt, queue_bulk_v, queue_bulk_v_physical,
	cancel_queued_transfers, clear_feature, send_request};
static auto* gUSBModule = &sModule;


static void
release_sem(sem_id id)
{
	sCount[id]++;
}


static status_t
acquire_sem_etc(sem_id id, int, int, bigtime_t timeout)
{
	if (timeout > 0 && sDevice.lock.locked)
		sWaitedLocked = true;
	run_controller();
	if (sCount[id] == 0)
		return timeout > 0 ? B_TIMED_OUT : B_WOULD_BLOCK;
	sCount[id]--;
	return B_OK;
}


static void
mutex_lock(mutex* lock)
{
	lock->locked = true;
}


static void
mutex_unlock(mutex* lock)
{
	lock->locked = false;
}


static void
usb_disk_callback(void* cookie, status_t status, void*, size_t length)
{
	disk_device* device = (disk_device*)cookie;
	device->status = status;
	device->actual_length = length;
	release_sem(device->notify);
}


static status_t
usb_disk_request_sense(device_lun*, err_act*)
{
	sSensed++;
	return B_OK;
}


static void usb_disk_clear_halt(usb_pipe pipe);


static void
usb_disk_reset_recovery(disk_device* device, err_act*)
{
	sResets++;
	usb_disk_clear_halt(device->interrupt);
	sStatus.clear();
}


#include "tested.h"


// #pragma mark - the test


static int sFailures;

#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("FAIL line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (false)


static status_t
run_command(answer how)
{
	static char buffer[512];
	uint8 command[12] = {SCSI_READ_10};
	device_lun lun = {&sDevice, 0};
	iovec vec = {buffer, sizeof(buffer)};
	transfer_data data;
	data.vecs = &vec;
	data.vec_count = 1;
	size_t length = sizeof(buffer);
	sAnswer = how;
	sSensed = sResets = 0;
	sBulkInCleared = false;
	return usb_disk_operation_interrupt(&lun, command, data, &length, true,
		NULL);
}


static void
check_nothing_left()
{
	CHECK(sQueued.empty());
	CHECK(sCount[kInterruptLock] == 0 && sCount[kNotify] == 0);
	CHECK(!sInterruptHalted);
}


int
main()
{
	sDevice.bulk_in = kBulkIn;
	sDevice.bulk_out = kBulkOut;
	sDevice.interrupt = kInterrupt;
	sDevice.notify = kNotify;
	sDevice.interruptLock = kInterruptLock;
	sDevice.is_ufi = true;
	sDevice.transfer_timeout = USB_DISK_TIMEOUT;
	sDevice.lock.locked = true;

	// a whole disk, one track at a time, two times
	for (int i = 0; i < 320; i++) {
		if (run_command(ANSWER) != B_OK || sSensed != 1)
			sFailures++;
	}
	check_nothing_left();
	printf("320 reads: %d refused, %d with the status of another command, "
		"at most %d queued\n", sRefused, sWrongStatus, sMostQueued);
	CHECK(sRefused == 0 && sWrongStatus == 0 && sMostQueued == 1);

	// a drive that stalls the status: REQUEST SENSE decides
	CHECK(run_command(STALL) == B_OK && sSensed == 1 && sResets == 0);
	CHECK(!sBulkInCleared);
	check_nothing_left();
	CHECK(run_command(ANSWER) == B_OK);

	// one that says nothing, too little, or breaks off
	CHECK(run_command(SILENT) == B_TIMED_OUT && sResets == 1 && sSensed == 0);
	check_nothing_left();
	CHECK(run_command(SHORT) != B_OK && sResets == 1 && sSensed == 0);
	check_nothing_left();
	CHECK(run_command(BROKEN) != B_OK && sResets == 1 && sSensed == 0);
	check_nothing_left();

	// and a good one after that
	CHECK(run_command(ANSWER) == B_OK && sSensed == 1 && sResets == 0);
	check_nothing_left();
	CHECK(sWrongStatus == 0);

	// a full endpoint is an error and no wait
	for (int i = 0; i < 8; i++)
		sQueued.push_back({usb_disk_callback_interrupt, &sDevice,
			sDevice.interruptBuffer, 0});
	CHECK(run_command(SILENT) == B_NO_MORE && sResets == 1);
	CHECK(!sWaitedLocked && sDevice.lock.locked);

	printf("%d failures\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
