/*
 * Copyright 2008-2023, Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Lotz <mmlr@mlotz.ch>
 *		Augustin Cavalier <waddlesplash>
 */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * The R5 changes in this file are the SPDX snippets. The one of Witold Bołt is
 * haiku-pi d3cc8e3fd1 (star row 54). The Haiku copyright and the license above
 * still cover the original work. The snippets are MIT.
 */
// SPDX-SnippetEnd


#include "usb_disk.h"

#include <ByteOrder.h>
#include <StackOrHeapArray.h>
#include <Drivers.h>
#include <bus/USB.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kernel.h>
#include <fs/devfs.h>
#include <syscall_restart.h>
#include <util/AutoLock.h>

#include "IOSchedulerSimple.h"

#include "scsi_sense.h"
#include "usb_disk_scsi.h"

#include "icons.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <r5_usb.h>

#include "usb_disk_wake.h"
// SPDX-SnippetEnd


#define USB_DISK_DEVICE_MODULE_NAME		"drivers/disk/usb_disk/device_v1"
#define USB_DISK_DRIVER_MODULE_NAME		"drivers/disk/usb_disk/driver_v1"
#define USB_DISK_DEVICE_ID_GENERATOR	"usb_disk/device_id"

#define DRIVER_NAME			"usb_disk"
#define DEVICE_NAME_BASE	"disk/usb/"
#define DEVICE_NAME			DEVICE_NAME_BASE "%" B_PRIu32 "/%d/raw"


//#define TRACE_USB_DISK
#ifdef TRACE_USB_DISK
#define TRACE(x...)			dprintf(DRIVER_NAME ": " x)
#define TRACE_ALWAYS(x...)	dprintf(DRIVER_NAME ": " x)
#define CALLED() 			TRACE("CALLED %s\n", __PRETTY_FUNCTION__)
#else
#define TRACE(x...)			/* nothing */
#define CALLED()
#define TRACE_ALWAYS(x...)	dprintf(DRIVER_NAME ": " x)
#endif


device_manager_info* gDeviceManager;
static usb_module_info* gUSBModule = NULL;

struct {
	const char* vendor;
	const char* product;
	device_icon* icon;
	const char* name;
} kIconMatches[] = {
	// matches for Hama USB 2.0 Card Reader 35 in 1
	// vendor: "Transcend Information, Inc."
	// product: "63-in-1 Multi-Card Reader/Writer" ver. 0100
	// which report things like "Generic " "USB  CF Reader  "
//	{ NULL, " CF Reader", &kCFIconData, "devices/drive-removable-media-flash" },
	{ NULL, " SD Reader", &kSDIconData, "devices/drive-removable-media-flash" },
	{ NULL, " MS Reader", &kMSIconData, "devices/drive-removable-media-flash" },
//	{ NULL, " SM Reader", &kSMIconData, "devices/drive-removable-media-flash" },
	// match for my Kazam mobile phone
	// stupid thing says "MEDIATEK" " FLASH DISK     " even for internal memory
	{ "MEDIATEK", NULL, &kMobileIconData,
		"devices/drive-removable-media-flash" },
	{ NULL, NULL, NULL, NULL }
};


//
//#pragma mark - Forward Declarations
//


static void	usb_disk_callback(void* cookie, status_t status, void* data, size_t actualLength);
static status_t	usb_disk_do_io(void* cookie, IOOperation* operation);

uint8		usb_disk_get_max_lun(disk_device* device);
void		usb_disk_reset_recovery(disk_device* device, err_act* _action);
status_t	usb_disk_receive_csw(disk_device* device,
				usb_massbulk_command_status_wrapper* status);

status_t	usb_disk_send_diagnostic(device_lun* lun);
status_t	usb_disk_request_sense(device_lun* lun, err_act* action);
status_t	usb_disk_mode_sense(device_lun* lun);
status_t	usb_disk_test_unit_ready(device_lun* lun, err_act* action = NULL);
status_t	usb_disk_inquiry(device_lun* lun);
status_t	usb_disk_reset_capacity(device_lun* lun);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t	usb_disk_update_capacity(device_lun* lun,
				bool keepScheduler = false);
// SPDX-SnippetEnd
status_t	usb_disk_synchronize(device_lun* lun, bool force);


// #pragma mark - disk_device helper functions


disk_device_s::disk_device_s()
	:
	notify(-1),
	interruptLock(-1)
{
	recursive_lock_init(&io_lock, "usb_disk i/o lock");
	mutex_init(&lock, "usb_disk device lock");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	asleep = false;
	awake.Init(this, "usb_disk awake");
	start_buffer = NULL;
	transfer_timeout = USB_DISK_TIMEOUT;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	interruptStatus = B_OK;
	interruptLength = 0;
	// SPDX-SnippetEnd
}


disk_device_s::~disk_device_s()
{
	recursive_lock_destroy(&io_lock);
	mutex_destroy(&lock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	free(start_buffer);
	// SPDX-SnippetEnd

	if (notify >= 0)
		delete_sem(notify);
	if (interruptLock >= 0)
		delete_sem(interruptLock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Takes the lock around a whole operation. While the computer sleeps the
	operation waits here. The caller has no other lock of the device.
*/
static void
lock_io_when_awake(disk_device* device)
{
	while (true) {
		recursive_lock_lock(&device->io_lock);
		if (!device->asleep)
			return;

		ConditionVariableEntry entry;
		device->awake.Add(&entry);
		recursive_lock_unlock(&device->io_lock);
		entry.Wait();
	}
}
// SPDX-SnippetEnd


void
usb_disk_free_device_and_luns(disk_device* device)
{
	ASSERT_LOCKED_MUTEX(&device->lock);
	CALLED();

	for (uint8 i = 0; i < device->lun_count; i++) {
		delete device->luns[i]->io_scheduler;
		free(device->luns[i]);
	}
	free(device->luns);
	delete device;
}


//
//#pragma mark - Bulk-only Mass Storage Functions
//


static status_t
usb_disk_mass_storage_reset(disk_device* device)
{
	return gUSBModule->send_request(device->device, USB_REQTYPE_INTERFACE_OUT | USB_REQTYPE_CLASS,
		USB_MASSBULK_REQUEST_MASS_STORAGE_RESET, 0x0000, device->interface, 0, NULL, NULL);
}


uint8
usb_disk_get_max_lun(disk_device* device)
{
	ASSERT_LOCKED_RECURSIVE(&device->io_lock);

	uint8 result = 0;
	size_t actualLength = 0;

	// devices that do not support multiple LUNs may stall this request
	if (gUSBModule->send_request(device->device, USB_REQTYPE_INTERFACE_IN | USB_REQTYPE_CLASS,
		USB_MASSBULK_REQUEST_GET_MAX_LUN, 0x0000, device->interface, 1, &result, &actualLength)
			!= B_OK || actualLength != 1) {
		return 0;
	}

	if (result > MAX_LOGICAL_UNIT_NUMBER) {
		// invalid max lun
		return 0;
	}

	return result;
}


static void
usb_disk_clear_halt(usb_pipe pipe)
{
	gUSBModule->cancel_queued_transfers(pipe);
	gUSBModule->clear_feature(pipe, USB_FEATURE_ENDPOINT_HALT);
}


void
usb_disk_reset_recovery(disk_device* device, err_act* _action)
{
	TRACE("reset recovery\n");
	ASSERT_LOCKED_RECURSIVE(&device->io_lock);

	if (device->removed)
		return;

	usb_disk_mass_storage_reset(device);
	usb_disk_clear_halt(device->bulk_in);
	usb_disk_clear_halt(device->bulk_out);
	if (device->is_ufi)
		usb_disk_clear_halt(device->interrupt);

	if (_action != NULL)
		*_action = err_act_retry;
}


struct transfer_data {
	union {
		physical_entry* phys_vecs;
		iovec* vecs;
	};
	uint32 vec_count = 0;
	bool physical = false;
};


static status_t
usb_disk_transfer_data(disk_device* device, bool directionIn, const transfer_data& data)
{
	usb_pipe pipe = directionIn ? device->bulk_in : device->bulk_out;
	status_t result;
	if (data.physical) {
		result = gUSBModule->queue_bulk_v_physical(pipe, data.phys_vecs, data.vec_count,
			usb_disk_callback, device);
	} else {
		result = gUSBModule->queue_bulk_v(pipe, data.vecs, data.vec_count,
			usb_disk_callback, device);
	}

	if (result != B_OK) {
		TRACE_ALWAYS("failed to queue data transfer: %s\n", strerror(result));
		return result;
	}

	mutex_unlock(&device->lock);
	do {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		result = acquire_sem_etc(device->notify, 1, B_RELATIVE_TIMEOUT,
			device->transfer_timeout);
		// SPDX-SnippetEnd
		if (result == B_TIMED_OUT) {
			// Cancel the transfer and collect the sem that should now be
			// released through the callback on cancel. Handling of device
			// reset is done in usb_disk_operation() when it detects that
			// the transfer failed.
			gUSBModule->cancel_queued_transfers(pipe);
			acquire_sem_etc(device->notify, 1, B_RELATIVE_TIMEOUT, 0);
		}
	} while (result == B_INTERRUPTED);
	mutex_lock(&device->lock);

	if (result != B_OK) {
		TRACE_ALWAYS("acquire_sem failed while waiting for data transfer: %s\n",
			strerror(result));
		return result;
	}

	return B_OK;
}


static status_t
usb_disk_transfer_data(disk_device* device, bool directionIn, void* buffer, size_t dataLength)
{
	iovec vec;
	vec.iov_base = buffer;
	vec.iov_len = dataLength;

	struct transfer_data data;
	data.vecs = &vec;
	data.vec_count = 1;

	return usb_disk_transfer_data(device, directionIn, data);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 David Beckman
// SPDX-License-Identifier: MIT
static void
usb_disk_callback_interrupt(void* cookie, int32 status, void* data, size_t dataLength)
{
	disk_device* device = (disk_device*)cookie;

	// Only receive_csw_interrupt() queues the status transfer, once per
	// command: an interrupt endpoint keeps its data until the host asks for
	// it. Queuing the next one here as well left one more transfer pending
	// after every command, until the controller refused more (xHCI takes 8
	// per endpoint) and a status could be collected by the wrong command.
	device->interruptStatus = status;
	device->interruptLength = dataLength;
	release_sem(device->interruptLock);
}
// SPDX-SnippetEnd


static status_t
receive_csw_interrupt(disk_device* device, interrupt_status_wrapper* status)
{
	TRACE("Waiting for result...\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	status_t result = gUSBModule->queue_interrupt(device->interrupt,
		device->interruptBuffer, 2, usb_disk_callback_interrupt, device);
	if (result != B_OK) {
		TRACE_ALWAYS("failed to queue the status interrupt: %s\n",
			strerror(result));
		return result;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// With the limit of a data transfer, and unlocked like that one: a drive
	// that does not answer can be pulled out.
	mutex_unlock(&device->lock);
	result = acquire_sem_etc(device->interruptLock, 1, B_RELATIVE_TIMEOUT,
		USB_DISK_TIMEOUT);
	if (result != B_OK) {
		gUSBModule->cancel_queued_transfers(device->interrupt);
		while (acquire_sem_etc(device->interruptLock, 1, B_RELATIVE_TIMEOUT, 0)
				== B_OK) {
			// The canceled transfer released it, or one that ended just now.
		}
	}
	mutex_lock(&device->lock);
	if (result != B_OK) {
		TRACE_ALWAYS("no status from the drive: %s\n", strerror(result));
		return result;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	if (device->interruptStatus != B_OK)
		return device->interruptStatus;
	if (device->interruptLength != 2) {
		TRACE_ALWAYS("interrupt of length %" B_PRIuSIZE "! (expected 2)\n",
			device->interruptLength);
		return B_IO_ERROR;
	}
	// SPDX-SnippetEnd

	status->status = device->interruptBuffer[0];
	status->misc = device->interruptBuffer[1];

	return B_OK;
}


static status_t
receive_csw_bulk(disk_device* device, usb_massbulk_command_status_wrapper* status)
{
	status_t result = usb_disk_transfer_data(device, true, status,
		sizeof(usb_massbulk_command_status_wrapper));
	if (result != B_OK)
		return result;

	if (device->status != B_OK
		|| device->actual_length != sizeof(usb_massbulk_command_status_wrapper)) {
		// receiving the command status wrapper failed
		return B_ERROR;
	}

	return B_OK;
}


status_t
usb_disk_operation_interrupt(device_lun* lun, uint8* operation,
	const transfer_data& data, size_t* dataLength, bool directionIn, err_act* _action)
{
	TRACE("operation: lun: %u; op: 0x%x; data: %p; dlen: %p (%lu); in: %c\n",
		lun->logical_unit_number, operation[0], data.vecs, dataLength,
		dataLength ? *dataLength : 0, directionIn ? 'y' : 'n');
	ASSERT_LOCKED_RECURSIVE(&lun->device->io_lock);

	disk_device* device = lun->device;

	// Step 1 : send the SCSI operation as a class specific request
	size_t actualLength = 12;
	status_t result = gUSBModule->send_request(device->device,
		USB_REQTYPE_CLASS | USB_REQTYPE_INTERFACE_OUT, 0 /*request*/,
		0 /*value*/, device->interface /*index*/, 12, operation, &actualLength);

	if (result != B_OK || actualLength != 12) {
		TRACE("Command stage: wrote %ld bytes (error: %s)\n",
			actualLength, strerror(result));

		// There was an error, we have to do a request sense to reset the device
		if (operation[0] != SCSI_REQUEST_SENSE_6)
			usb_disk_request_sense(lun, _action);

		return result;
	}

	// Step 2 : data phase : send or receive data
	size_t transferedData = 0;
	if (data.vec_count != 0) {
		// we have data to transfer in a data stage
		result = usb_disk_transfer_data(device, directionIn, data);
		if (result != B_OK) {
			TRACE("Error %s in data phase\n", strerror(result));
			return result;
		}

		transferedData = device->actual_length;
		if (device->status != B_OK || transferedData != *dataLength) {
			// sending or receiving of the data failed
			if (device->status == B_DEV_STALLED) {
				TRACE("stall while transfering data\n");
				usb_disk_clear_halt(directionIn ? device->bulk_in : device->bulk_out);
			} else {
				TRACE_ALWAYS("sending or receiving of the data failed\n");
				usb_disk_reset_recovery(device, _action);
				return B_IO_ERROR;
			}
		}
	}

	// step 3 : wait for the device to send the interrupt ACK
	if (operation[0] != SCSI_REQUEST_SENSE_6) {
		interrupt_status_wrapper status;
		result = receive_csw_interrupt(device, &status);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 David Beckman
		// SPDX-License-Identifier: MIT
		if (result == B_DEV_STALLED) {
			// The interrupt pipe stalled: clear that pipe and go on to
			// REQUEST SENSE, which decides the result. The status bytes are
			// not used.
			TRACE("stall on the status interrupt\n");
			usb_disk_clear_halt(device->interrupt);
			result = B_OK;
		}
		// SPDX-SnippetEnd

		if (result != B_OK) {
			TRACE_ALWAYS("receiving the command status interrupt failed\n");
			usb_disk_reset_recovery(device, _action);
			return result;
		}

		// wait for the device to finish the operation.
		result = usb_disk_request_sense(lun, _action);
	}

	return result;
}


status_t
usb_disk_operation_bulk(device_lun* lun, uint8* operation, size_t operationLength,
	const transfer_data& data, size_t* dataLength, bool directionIn, err_act* _action)
{
	TRACE("operation: lun: %u; op: %u; data: %p; dlen: %p (%lu); in: %c\n",
		lun->logical_unit_number, operation[0],
		data.vecs, dataLength, dataLength ? *dataLength : 0,
		directionIn ? 'y' : 'n');
	ASSERT_LOCKED_RECURSIVE(&lun->device->io_lock);

	disk_device* device = lun->device;
	usb_massbulk_command_block_wrapper command;
	command.signature = USB_MASSBULK_CBW_SIGNATURE;
	command.tag = device->current_tag++;
	command.data_transfer_length = (dataLength != NULL ? *dataLength : 0);
	command.flags = (directionIn ? USB_MASSBULK_CBW_DATA_INPUT : USB_MASSBULK_CBW_DATA_OUTPUT);
	command.lun = lun->logical_unit_number;
	command.command_block_length = device->is_atapi ? ATAPI_COMMAND_LENGTH : operationLength;
	memset(command.command_block, 0, sizeof(command.command_block));
	memcpy(command.command_block, operation, operationLength);

	status_t result = usb_disk_transfer_data(device, false, &command,
		sizeof(usb_massbulk_command_block_wrapper));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (result != B_OK) {
		// The device may have accepted the CBW even when the host timed out.
		usb_disk_reset_recovery(device, _action);
		return result;
	}
	// SPDX-SnippetEnd

	if (device->status != B_OK ||
		device->actual_length != sizeof(usb_massbulk_command_block_wrapper)) {
		// sending the command block wrapper failed
		TRACE_ALWAYS("sending the command block wrapper failed: %s\n",
			strerror(device->status));
		usb_disk_reset_recovery(device, _action);
		return B_IO_ERROR;
	}

	size_t transferedData = 0;
	if (data.vec_count != 0) {
		// we have data to transfer in a data stage
		result = usb_disk_transfer_data(device, directionIn, data);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if (result != B_OK) {
			// A partially completed data phase must end before another CBW.
			usb_disk_reset_recovery(device, _action);
			return result;
		}
		// SPDX-SnippetEnd

		transferedData = device->actual_length;
		if (device->status != B_OK || transferedData != *dataLength) {
			// sending or receiving of the data failed
			if (device->status == B_DEV_STALLED) {
				TRACE("stall while transfering data\n");
				usb_disk_clear_halt(directionIn ? device->bulk_in : device->bulk_out);
			} else {
				TRACE_ALWAYS("sending or receiving of the data failed: %s\n",
					strerror(device->status));
				usb_disk_reset_recovery(device, _action);
				return B_IO_ERROR;
			}
		}
	}

	usb_massbulk_command_status_wrapper status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	device->transfer_timeout = usb_disk_answer_timeout(lun->flush,
		operation[0] == SCSI_SYNCHRONIZE_CACHE_10);
	// SPDX-SnippetEnd
	result = receive_csw_bulk(device, &status);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	device->transfer_timeout = USB_DISK_TIMEOUT;
	// SPDX-SnippetEnd
	if (result != B_OK) {
		// in case of a stall or error clear the stall and try again
		usb_disk_clear_halt(device->bulk_in);
		result = receive_csw_bulk(device, &status);
	}

	if (result != B_OK) {
		TRACE_ALWAYS("receiving the command status wrapper failed: %s\n",
			strerror(result));
		usb_disk_reset_recovery(device, _action);
		return result;
	}

	if (status.signature != USB_MASSBULK_CSW_SIGNATURE
		|| status.tag != command.tag) {
		// the command status wrapper is not valid
		TRACE_ALWAYS("command status wrapper is not valid: %#" B_PRIx32 "\n",
			status.signature);
		usb_disk_reset_recovery(device, _action);
		return B_ERROR;
	}

	switch (status.status) {
		case USB_MASSBULK_CSW_STATUS_COMMAND_PASSED:
		case USB_MASSBULK_CSW_STATUS_COMMAND_FAILED:
		{
			// The residue from "status.data_residue" is not maintained
			// correctly by some devices, so calculate it instead.
			uint32 residue = command.data_transfer_length - transferedData;

			if (dataLength != NULL) {
				*dataLength -= residue;
				if (transferedData < *dataLength) {
					TRACE_ALWAYS("less data transfered than indicated: %"
						B_PRIuSIZE " vs. %" B_PRIuSIZE "\n",
						transferedData, *dataLength);
					*dataLength = transferedData;
				}
			}

			if (status.status == USB_MASSBULK_CSW_STATUS_COMMAND_PASSED) {
				// the operation is complete and has succeeded
				return B_OK;
			} else {
				if (operation[0] == SCSI_REQUEST_SENSE_6)
					return B_ERROR;

				// the operation is complete but has failed at the SCSI level
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
				// SPDX-License-Identifier: MIT
				// SYNCHRONIZE CACHE on a stick that rejects it is handled
				// below, after request sense, so the rejection is not logged
				// five times.
				if (operation[0] != SCSI_TEST_UNIT_READY_6
					&& operation[0] != SCSI_SYNCHRONIZE_CACHE_10) {
				// SPDX-SnippetEnd
					TRACE_ALWAYS("operation %#" B_PRIx8
						" failed at the SCSI level\n", operation[0]);
				}

				result = usb_disk_request_sense(lun, _action);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
				// SPDX-License-Identifier: MIT
				if (operation[0] == SCSI_SYNCHRONIZE_CACHE_10
					&& result != B_DEV_INVALID_IOCTL) {
					TRACE_ALWAYS("operation %#" B_PRIx8
						" failed at the SCSI level\n", operation[0]);
				}
				// SPDX-SnippetEnd
				return result == B_OK ? B_ERROR : result;
			}
		}

		case USB_MASSBULK_CSW_STATUS_PHASE_ERROR:
			// a protocol or device error occured
			TRACE_ALWAYS("phase error in operation %#" B_PRIx8 "\n",
				operation[0]);
			usb_disk_reset_recovery(device, _action);
			return B_ERROR;

		default:
			// command status wrapper is not meaningful
			TRACE_ALWAYS("command status wrapper has invalid status\n");
			usb_disk_reset_recovery(device, _action);
			return B_ERROR;
	}
}


static status_t
usb_disk_operation(device_lun* lun, uint8* operation, size_t operationLength,
	const transfer_data& data, size_t* dataLength, bool directionIn, err_act* _action = NULL)
{
	if (lun->device->is_ufi) {
		return usb_disk_operation_interrupt(lun, operation,
			data, dataLength, directionIn, _action);
	} else {
		return usb_disk_operation_bulk(lun, operation, operationLength,
			data, dataLength, directionIn, _action);
	}
}


static status_t
usb_disk_operation(device_lun* lun, uint8* operation, size_t operationLength,
	void* buffer, size_t* dataLength, bool directionIn, err_act* _action = NULL)
{
	iovec vec;
	vec.iov_base = buffer;

	struct transfer_data data;
	data.vecs = &vec;

	if (dataLength != NULL && *dataLength != 0) {
		vec.iov_len = *dataLength;
		data.vec_count = 1;
	} else {
		vec.iov_len = 0;
		data.vec_count = 0;
	}

	return usb_disk_operation(lun, operation, operationLength, data, dataLength,
		directionIn, _action);
}


//
//#pragma mark - Helper/Convenience Functions
//


status_t
usb_disk_send_diagnostic(device_lun* lun)
{
	uint8 commandBlock[12];
	memset(commandBlock, 0, sizeof(commandBlock));

	commandBlock[0] = SCSI_SEND_DIAGNOSTIC;
	commandBlock[1] = (lun->logical_unit_number << 5) | 4;

	status_t result = usb_disk_operation(lun, commandBlock, 6, NULL, NULL, false);

	int retry = 100;
	err_act action = err_act_ok;
	while (result == B_DEV_NO_MEDIA && retry > 0) {
		snooze(10000);
		result = usb_disk_request_sense(lun, &action);
		retry--;
	}

	if (result != B_OK)
		TRACE("Send Diagnostic failed: %s\n", strerror(result));

	return result;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	The block size a READ CAPACITY reply means, or 0 when it cannot be used.
	Everything after it divides by the block size and sizes buffers with it,
	and it is whatever the device (a card reader's firmware, a damaged stick)
	put there.
*/
static uint32
usb_disk_block_size(uint32 reported)
{
	if (reported == 0) {
		// Such devices exist, and their blocks are 512 bytes (Linux takes
		// them so, too: "Sector size 0 reported, assuming 512").
		return 512;
	}

	if (reported != 512 && reported != 1024 && reported != 2048
		&& reported != 4096) {
		return 0;
	}

	return reported;
}
// SPDX-SnippetEnd


status_t
usb_disk_request_sense(device_lun* lun, err_act* _action)
{
	status_t result = B_ERROR;
	size_t dataLength = sizeof(scsi_request_sense_6_parameter);
	scsi_request_sense_6_parameter parameter;
	uint8 commandBlock[12];
	memset(commandBlock, 0, sizeof(commandBlock));

	commandBlock[0] = SCSI_REQUEST_SENSE_6;
	commandBlock[1] = lun->logical_unit_number << 5;
	commandBlock[2] = 0; // page code
	commandBlock[4] = dataLength;

	for (uint32 tries = 0; tries < 3; tries++) {
		result = usb_disk_operation(lun, commandBlock, 6, &parameter, &dataLength, true);
		if (result != B_TIMED_OUT)
			break;

		snooze(100000);
	}

	if (result != B_OK) {
		TRACE_ALWAYS("getting request sense data failed: %s\n",
			strerror(result));
		return result;
	}

	const char* label = NULL;
	err_act action = err_act_fail;
	status_t status = B_ERROR;
	uint16 code = (parameter.additional_sense_code << 8)
		| parameter.additional_sense_code_qualifier;
	scsi_get_sense_asc_info(code, &label, &action, &status);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Illegal request, invalid field in CDB: the device rejected the
	// command. usb_disk_synchronize() treats that as "no cache".
	const bool rejected = parameter.sense_key == SCSI_SENSE_KEY_ILLEGAL_REQUEST
		&& parameter.additional_sense_code == 0x24
		&& parameter.additional_sense_code_qualifier == 0x00;
	// SPDX-SnippetEnd

	if (parameter.sense_key > SCSI_SENSE_KEY_NOT_READY
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		&& parameter.sense_key != SCSI_SENSE_KEY_UNIT_ATTENTION
		&& !rejected) {
		// SPDX-SnippetEnd
		TRACE_ALWAYS("request_sense: key: 0x%02x; asc: 0x%02x; ascq: 0x%02x; %s\n",
			parameter.sense_key, parameter.additional_sense_code,
			parameter.additional_sense_code_qualifier, label ? label : "(unknown)");
	}

	if ((parameter.additional_sense_code == 0 && parameter.additional_sense_code_qualifier == 0)
		|| label == NULL) {
		scsi_get_sense_key_info(parameter.sense_key, &label, &action, &status);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (parameter.sense_key == SCSI_SENSE_KEY_UNIT_ATTENTION) {
		usb_disk_note_reset(lun->flush, lun->should_sync,
			parameter.additional_sense_code,
			parameter.additional_sense_code_qualifier);
		lun->unit_attention = status != B_DEV_MEDIA_CHANGED
			&& status != B_DEV_NO_MEDIA;
	}
	if (status == B_DEV_MEDIA_CHANGED) {
		// what was lost was on the old one
		lun->flush.lost = false;
		lun->should_sync = false;
	}

	if (status == B_DEV_MEDIA_CHANGED) {
		lun->media_changed = true;
		lun->media_present = true;
	} else if (parameter.sense_key == SCSI_SENSE_KEY_UNIT_ATTENTION
		&& status != B_DEV_NO_MEDIA) {
		lun->media_present = true;
	} else if (usb_disk_becoming_ready(status, action == err_act_many_retries)) {
		// the medium is still there
	} else if (status == B_DEV_NOT_READY || status == B_DEV_NO_MEDIA) {
		lun->media_present = false;
		usb_disk_reset_capacity(lun);
	} else if (status == B_READ_ONLY_DEVICE) {
		lun->write_protected = true;
	}
	// SPDX-SnippetEnd

	if (_action != NULL)
		*_action = action;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (rejected)
		return B_DEV_INVALID_IOCTL;
	// SPDX-SnippetEnd

	return status;
}


status_t
usb_disk_mode_sense(device_lun* lun)
{
	status_t result = B_ERROR;
	size_t dataLength = sizeof(scsi_mode_sense_6_parameter);

	uint8 commandBlock[12];
	memset(commandBlock, 0, sizeof(commandBlock));

	commandBlock[0] = SCSI_MODE_SENSE_6;
	commandBlock[1] = SCSI_MODE_SENSE_DISABLE_BLOCK_DESCRIPTORS;
	commandBlock[2] = SCSI_MODE_PAGE_DEVICE_CONFIGURATION;
	commandBlock[3] = 0;
	commandBlock[4] = dataLength;

	scsi_mode_sense_6_parameter parameter;
	result = usb_disk_operation(lun, commandBlock, 6, &parameter, &dataLength, true);
	if (result != B_OK) {
		TRACE_ALWAYS("getting mode sense data failed: %s\n", strerror(result));
		return result;
	}

	lun->write_protected = (parameter.device_specific & SCSI_DEVICE_SPECIFIC_WRITE_PROTECT) != 0;
	TRACE_ALWAYS("write protected: %s\n", lun->write_protected ? "yes" : "no");

	return B_OK;
}


status_t
usb_disk_test_unit_ready(device_lun* lun, err_act* _action)
{
	// if unsupported we assume the unit is fixed and therefore always ok
	if (lun->device->is_ufi || !lun->device->tur_supported)
		return B_OK;

	if (lun->device->removed)
		return B_DEV_NOT_READY;

	status_t result = B_OK;
	uint8 commandBlock[12];
	memset(commandBlock, 0, sizeof(commandBlock));

	if (lun->device->is_atapi) {
		commandBlock[0] = SCSI_START_STOP_UNIT_6;
		commandBlock[1] = lun->logical_unit_number << 5;
		commandBlock[2] = 0;
		commandBlock[3] = 0;
		commandBlock[4] = 1;

		result = usb_disk_operation(lun, commandBlock, 6, NULL, NULL, false, _action);
	} else {
		commandBlock[0] = SCSI_TEST_UNIT_READY_6;
		commandBlock[1] = lun->logical_unit_number << 5;
		commandBlock[2] = 0;
		commandBlock[3] = 0;
		commandBlock[4] = 0;
		result = usb_disk_operation(lun, commandBlock, 6, NULL, NULL, true, _action);
	}

	if (result == B_DEV_INVALID_IOCTL) {
		lun->device->tur_supported = false;
		return B_OK;
	}

	return result;
}


status_t
usb_disk_inquiry(device_lun* lun)
{
	size_t dataLength = sizeof(scsi_inquiry_6_parameter);

	uint8 commandBlock[12];
	memset(commandBlock, 0, sizeof(commandBlock));

	commandBlock[0] = SCSI_INQUIRY_6;
	commandBlock[1] = lun->logical_unit_number << 5;
	commandBlock[2] = 0; // page code
	commandBlock[4] = dataLength;

	scsi_inquiry_6_parameter parameter;
	status_t result = B_ERROR;
	err_act action = err_act_ok;
	for (uint32 tries = 0; tries < 3; tries++) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 David Beckman
		// SPDX-License-Identifier: MIT
		// a failed try leaves dataLength at the bytes received
		dataLength = sizeof(scsi_inquiry_6_parameter);
		// SPDX-SnippetEnd
		result = usb_disk_operation(lun, commandBlock, 6, &parameter,
			&dataLength, true, &action);
		if (result == B_OK || (action != err_act_retry
				&& action != err_act_many_retries)) {
			break;
		}
	}
	if (result != B_OK) {
		TRACE_ALWAYS("getting inquiry data failed: %s\n", strerror(result));
		lun->device_type = B_DISK;
		lun->removable = true;
		return result;
	}

	TRACE("peripherial_device_type  0x%02x\n",
		parameter.peripherial_device_type);
	TRACE("peripherial_qualifier    0x%02x\n",
		parameter.peripherial_qualifier);
	TRACE("removable_medium         %s\n",
		parameter.removable_medium ? "yes" : "no");
	TRACE("version                  0x%02x\n",
		parameter.version);
	TRACE("response_data_format     0x%02x\n",
		parameter.response_data_format);
	TRACE_ALWAYS("vendor_identification    \"%.8s\"\n",
		parameter.vendor_identification);
	TRACE_ALWAYS("product_identification   \"%.16s\"\n",
		parameter.product_identification);
	TRACE_ALWAYS("product_revision_level   \"%.4s\"\n",
		parameter.product_revision_level);

	memcpy(lun->vendor_name, parameter.vendor_identification,
		MIN(sizeof(lun->vendor_name), sizeof(parameter.vendor_identification)));
	memcpy(lun->product_name, parameter.product_identification,
		MIN(sizeof(lun->product_name), sizeof(parameter.product_identification)));
	memcpy(lun->product_revision, parameter.product_revision_level,
		MIN(sizeof(lun->product_revision), sizeof(parameter.product_revision_level)));

	lun->device_type = parameter.peripherial_device_type; /* 1:1 mapping */
	lun->removable = (parameter.removable_medium == 1);

	return B_OK;
}


status_t
usb_disk_reset_capacity(device_lun* lun)
{
	lun->block_size = 512;
	lun->block_count = 0;

	return B_OK;
}


static status_t
usb_disk_update_capacity_16(device_lun* lun)
{
	size_t dataLength = sizeof(scsi_read_capacity_16_parameter);
	scsi_read_capacity_16_parameter parameter;
	status_t result = B_ERROR;
	err_act action = err_act_ok;

	uint8 commandBlock[16];
	memset(commandBlock, 0, sizeof(commandBlock));

	commandBlock[0] = SCSI_SERVICE_ACTION_IN;
	commandBlock[1] = SCSI_SAI_READ_CAPACITY_16;
	commandBlock[10] = dataLength >> 24;
	commandBlock[11] = dataLength >> 16;
	commandBlock[12] = dataLength >> 8;
	commandBlock[13] = dataLength;

	// Retry reading the capacity up to three times. The first try might only
	// yield a unit attention telling us that the device or media status
	// changed, which is more or less expected if it is the first operation
	// on the device or the device only clears the unit atention for capacity
	// reads.
	for (int32 i = 0; i < 5; i++) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 David Beckman
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// a failed try leaves dataLength at the bytes received
		dataLength = sizeof(scsi_read_capacity_16_parameter);
		result = usb_disk_operation(lun, commandBlock, 16, &parameter,
			&dataLength, true, &action);

		// The sense table has "medium may have changed" (28/00) as
		// err_act_fail, so retry that unit attention explicitly.
		if (result == B_OK || (action != err_act_retry
				&& action != err_act_many_retries
				&& result != B_DEV_MEDIA_CHANGED)) {
			break;
		}
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// A reply that ends before the block size leaves the rest of the
	// parameter as it was on the stack; one with a block size nothing can be
	// done with is no better.
	uint32 blockSize = 0;
	if (result == B_OK
		&& dataLength >= offsetof(scsi_read_capacity_16_parameter, reserved))
		blockSize = usb_disk_block_size(B_BENDIAN_TO_HOST_INT32(
			parameter.logical_block_length));
	if (result == B_OK && blockSize == 0)
		result = B_BAD_DATA;
	// SPDX-SnippetEnd

	if (result != B_OK) {
		TRACE_ALWAYS("failed to update capacity: %s\n", strerror(result));
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!usb_disk_becoming_ready(result, action == err_act_many_retries)) {
			// (otherwise the next one who wants to know asks again, and until
			// then the medium keeps its size: a mounted volume may still write)
			lun->media_present = false;
			lun->media_changed = false;
			usb_disk_reset_capacity(lun);
		}
		// SPDX-SnippetEnd
		return result;
	}

	lun->media_present = true;
	lun->media_changed = false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	lun->block_size = blockSize;
	// SPDX-SnippetEnd
	lun->physical_block_size = lun->block_size;
	lun->block_count = B_BENDIAN_TO_HOST_INT64(parameter.last_logical_block_address) + 1;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Reads the size of the medium. The wake from a sleep keeps the scheduler: no
	request can finish until the disk is awake, and deleting it waits for them.
*/
status_t
usb_disk_update_capacity(device_lun* lun, bool keepScheduler)
// SPDX-SnippetEnd
{
	size_t dataLength = sizeof(scsi_read_capacity_10_parameter);
	scsi_read_capacity_10_parameter parameter;
	status_t result = B_ERROR;
	err_act action = err_act_ok;

	uint8 commandBlock[12];
	memset(commandBlock, 0, sizeof(commandBlock));

	commandBlock[0] = SCSI_READ_CAPACITY_10;
	commandBlock[1] = lun->logical_unit_number << 5;

	// Retry reading the capacity up to three times. The first try might only
	// yield a unit attention telling us that the device or media status
	// changed, which is more or less expected if it is the first operation
	// on the device or the device only clears the unit atention for capacity
	// reads.
	for (int32 i = 0; i < 5; i++) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 David Beckman
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// a failed try leaves dataLength at the bytes received
		dataLength = sizeof(scsi_read_capacity_10_parameter);
		result = usb_disk_operation(lun, commandBlock, 10, &parameter,
			&dataLength, true, &action);

		// The sense table has "medium may have changed" (28/00) as
		// err_act_fail, so retry that unit attention explicitly.
		if (result == B_OK || (action != err_act_retry
				&& action != err_act_many_retries
				&& result != B_DEV_MEDIA_CHANGED)) {
			break;
		}
		// SPDX-SnippetEnd

		// It's best to wait a little for the device to settle before retrying.
		if (lun->device->is_ufi
			&& (result == B_DEV_NO_MEDIA || result == B_TIMED_OUT || result == B_DEV_STALLED)) {
			snooze(10000);
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// As in usb_disk_update_capacity_16(): a short reply holds stack
	// contents, and the block size is the device's.
	uint32 blockSize = 0;
	if (result == B_OK) {
		if (dataLength != sizeof(scsi_read_capacity_10_parameter)) {
			TRACE_ALWAYS("capacity reply of %" B_PRIuSIZE " bytes\n",
				dataLength);
			result = B_BAD_DATA;
		} else {
			blockSize = usb_disk_block_size(
				B_BENDIAN_TO_HOST_INT32(parameter.logical_block_length));
			if (blockSize == 0) {
				TRACE_ALWAYS("unusable block size %" B_PRIu32 "\n",
					(uint32)B_BENDIAN_TO_HOST_INT32(
						parameter.logical_block_length));
				result = B_BAD_DATA;
			}
		}
	}
	// SPDX-SnippetEnd

	if (result != B_OK) {
		TRACE_ALWAYS("failed to update capacity: %s\n", strerror(result));
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!usb_disk_becoming_ready(result, action == err_act_many_retries)) {
			// (otherwise the next one who wants to know asks again, and until
			// then the medium keeps its size: a mounted volume may still write)
			lun->media_present = false;
			lun->media_changed = false;
			usb_disk_reset_capacity(lun);
		}
		// SPDX-SnippetEnd
		return result;
	}

	lun->media_present = true;
	lun->media_changed = false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	lun->block_size = blockSize;
	// SPDX-SnippetEnd
	lun->physical_block_size = lun->block_size;
	lun->block_count =
		B_BENDIAN_TO_HOST_INT32(parameter.last_logical_block_address) + 1;
	if (lun->block_count == 0) {
		// try SCSI_READ_CAPACITY_16
		result = usb_disk_update_capacity_16(lun);
		if (result != B_OK)
			return result;
	}

#if 0
	if (usb_disk_mode_sense(lun) != B_OK)
		lun->write_protected = false;
#else
	lun->write_protected = (lun->device_type == B_CD);
#endif

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (keepScheduler)
		return B_OK;
	// SPDX-SnippetEnd

	if (lun->io_scheduler != NULL
			&& lun->io_scheduler->GetDMAResource()->BlockSize() != lun->block_size) {
		// We need to replace the IOScheduler.
		IOScheduler* oldScheduler = lun->io_scheduler;
		lun->io_scheduler = NULL;

		// Release the locks so any pending operations can finish cleanly.
		mutex_unlock(&lun->device->lock);
		recursive_lock_unlock(&lun->device->io_lock);

		delete oldScheduler;

		recursive_lock_lock(&lun->device->io_lock);
		mutex_lock(&lun->device->lock);
	}

	if (lun->io_scheduler == NULL) {
		dma_restrictions restrictions = {};
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// USB3.h does not expose the host controller's 64-bit DMA width, so
		// stay at 32-bit DMA; raise DMAResource pool from (1, 1) to (8, 4)
		// to allow multiple transfers in flight.
		// SPDX-SnippetEnd
		restrictions.high_address = UINT32_MAX;
		restrictions.max_transfer_size = USB_MAX_FRAGMENT_SIZE;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		DMAResource* dmaResource = new(std::nothrow) DMAResource;
		if (dmaResource == NULL)
			return B_NO_MEMORY;
		result = dmaResource->Init(restrictions, lun->block_size, 8, 4);
		if (result != B_OK) {
			delete dmaResource;
		// SPDX-SnippetEnd
			return result;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		}
		// SPDX-SnippetEnd

		lun->io_scheduler = new IOSchedulerSimple(dmaResource);
		result = lun->io_scheduler->Init(DRIVER_NAME);
		if (result != B_OK)
			panic("initializing IOScheduler failed: %s", strerror(result));

		lun->io_scheduler->SetCallback(usb_disk_do_io, lun);
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Sends SYNCHRONIZE CACHE. For those who do not pass an error on:
	usb_disk_synchronize() then still reports it.
*/
static status_t
usb_disk_flush(device_lun* lun, bool force)
{
	if (lun->device->is_ufi) {
		// UFI use interrupt because it runs all commands immediately, and
		// tells us when its done. There is no cache involved in that case,
		// so nothing to synchronize.
		return B_UNSUPPORTED;
	}

	if (lun->flush.support == 0)
		return B_UNSUPPORTED;

	if (!lun->should_sync && !force)
		return B_OK;

	if (!lun->media_present)
		return B_DEV_NO_MEDIA;

	status_t status = usb_disk_empty_cache(lun->flush, lun->should_sync,
		[lun](usb_disk_flush_again& again) -> status_t {
			if (lun->device->removed)
				return B_DEV_NOT_READY;

			uint8 commandBlock[12];
			memset(commandBlock, 0, sizeof(commandBlock));
			commandBlock[0] = SCSI_SYNCHRONIZE_CACHE_10;
			commandBlock[1] = lun->logical_unit_number << 5;

			err_act action = err_act_ok;
			lun->unit_attention = false;
			status_t result = usb_disk_operation(lun, commandBlock, 10, NULL,
				NULL, false, &action);
			if (action == err_act_many_retries)
				again = USB_DISK_FLUSH_WAIT;
			else if (action == err_act_retry || lun->unit_attention)
				again = USB_DISK_FLUSH_AGAIN;
			return result;
		},
		[lun]() {
			// (unlocked, so that it can be taken away)
			mutex_unlock(&lun->device->lock);
			snooze(100000);
			mutex_lock(&lun->device->lock);
		});
	if (status != B_OK && lun->flush.worked) {
		TRACE_ALWAYS("%s did not write its cache: %s\n", lun->name,
			strerror(status));
	}
	return status;
}


status_t
usb_disk_synchronize(device_lun* lun, bool force)
{
	return usb_disk_report_lost(lun->flush, usb_disk_flush(lun, force));
}
// SPDX-SnippetEnd


//
//#pragma mark - Device Attach/Detach Notifications and Callback
//


static void
usb_disk_callback(void* cookie, status_t status, void* data, size_t actualLength)
{
	//TRACE("callback()\n");
	disk_device* device = (disk_device*)cookie;
	device->status = status;
	device->actual_length = actualLength;

	release_sem(device->notify);
}


static status_t
usb_disk_attach(device_node* node, usb_device newDevice, void** cookie)
{
	TRACE("device_added(0x%08" B_PRIx32 ")\n", newDevice);
	disk_device* device = new(std::nothrow) disk_device;
	recursive_lock_lock(&device->io_lock);
	mutex_lock(&device->lock);

	device->node = node;
	device->device = newDevice;
	device->removed = false;
	device->open_count = 0;
	device->interface = 0xff;
	device->current_tag = 0;
	device->tur_supported = true;
	device->is_atapi = false;
	device->is_ufi = false;
	device->luns = NULL;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	device->start_buffer = (uint8*)malloc(USB_DISK_START_SIZE);
	if (device->start_buffer == NULL) {
		delete device;
		return B_NO_MEMORY;
	}
	// SPDX-SnippetEnd

	// scan through the interfaces to find our bulk-only or CBI data interface
	const usb_configuration_info* configuration = gUSBModule->get_configuration(newDevice);
	if (configuration == NULL) {
		delete device;
		return B_ERROR;
	}

	for (size_t i = 0; i < configuration->interface_count; i++) {
		usb_interface_info* interface = configuration->interface[i].active;
		if (interface == NULL)
			continue;

		if (interface->descr->interface_class == USB_MASS_STORAGE_DEVICE_CLASS
			&& (((interface->descr->interface_subclass == 0x06 /* SCSI */
					|| interface->descr->interface_subclass == 0x02 /* ATAPI */
					|| interface->descr->interface_subclass == 0x05 /* ATAPI */)
				&& interface->descr->interface_protocol == 0x50 /* bulk-only */)
			|| (interface->descr->interface_subclass == 0x04 /* UFI */
				&& interface->descr->interface_protocol == 0x00))) {

			bool hasIn = false;
			bool hasOut = false;
			bool hasInt = false;
			for (size_t j = 0; j < interface->endpoint_count; j++) {
				usb_endpoint_info* endpoint = &interface->endpoint[j];
				if (endpoint == NULL)
					continue;

				if (!hasIn
					&& (endpoint->descr->endpoint_address & USB_ENDPOINT_ADDR_DIR_IN) != 0
					&& endpoint->descr->attributes == USB_ENDPOINT_ATTR_BULK) {
					device->bulk_in = endpoint->handle;
					hasIn = true;
				} else if (!hasOut
					&& (endpoint->descr->endpoint_address & USB_ENDPOINT_ADDR_DIR_IN) == 0
					&& endpoint->descr->attributes == USB_ENDPOINT_ATTR_BULK) {
					device->bulk_out = endpoint->handle;
					hasOut = true;
				} else if (!hasInt
					&& (endpoint->descr->endpoint_address & USB_ENDPOINT_ADDR_DIR_IN) != 0
					&& endpoint->descr->attributes == USB_ENDPOINT_ATTR_INTERRUPT) {
					device->interrupt = endpoint->handle;
					hasInt = true;
				}

				if (hasIn && hasOut && hasInt)
					break;
			}

			if (!(hasIn && hasOut)) {
				// Missing one of the required endpoints, try next interface
				continue;
			}

			device->interface = interface->descr->interface_number;
			device->is_atapi = interface->descr->interface_subclass != 0x06
				&& interface->descr->interface_subclass != 0x04;
			device->is_ufi = interface->descr->interface_subclass == 0x04;

			if (device->is_ufi && !hasInt) {
				// UFI without interrupt endpoint is not possible.
				continue;
			}
			break;
		}
	}

	if (device->interface == 0xff) {
		TRACE_ALWAYS("no valid bulk-only or CBI interface found\n");
		delete device;
		return B_ERROR;
	}

	device->notify = create_sem(0, "usb_disk callback notify");
	if (device->notify < B_OK) {
		status_t result = device->notify;
		delete device;
		return result;
	}

	if (device->is_ufi) {
		device->interruptLock = create_sem(0, "usb_disk interrupt lock");
		if (device->interruptLock < B_OK) {
			status_t result = device->interruptLock;
			delete device;
			return result;
		}
	}

	device->lun_count = usb_disk_get_max_lun(device) + 1;
	device->luns = (device_lun**)malloc(device->lun_count * sizeof(device_lun*));
	for (uint8 i = 0; i < device->lun_count; i++)
		device->luns[i] = NULL;

	status_t result = B_OK;

	TRACE_ALWAYS("device reports a lun count of %d\n", device->lun_count);
	for (uint8 i = 0; i < device->lun_count; i++) {
		// create the individual luns present on this device
		device_lun* lun = (device_lun*)malloc(sizeof(device_lun));
		if (lun == NULL) {
			result = B_NO_MEMORY;
			break;
		}

		device->luns[i] = lun;
		lun->device = device;
		lun->logical_unit_number = i;
		lun->should_sync = false;
		lun->media_present = true;
		lun->media_changed = true;
		lun->io_scheduler = NULL;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		lun->flush = usb_disk_flush_state();
		lun->unit_attention = false;
		// SPDX-SnippetEnd

		memset(lun->vendor_name, 0, sizeof(lun->vendor_name));
		memset(lun->product_name, 0, sizeof(lun->product_name));
		memset(lun->product_revision, 0, sizeof(lun->product_revision));

		usb_disk_reset_capacity(lun);

		// initialize this lun
		result = usb_disk_inquiry(lun);

		if (device->is_ufi) {
			// Reset the device
			// If we don't do it all the other commands except inquiry and send
			// diagnostics will be stalled.
			result = usb_disk_send_diagnostic(lun);
		}

		err_act action = err_act_ok;
		for (uint32 tries = 0; tries < 8; tries++) {
			TRACE("usb lun %" B_PRIu8 " inquiry attempt %" B_PRIu32 " begin\n",
				i, tries);
			status_t ready = usb_disk_test_unit_ready(lun, &action);
			if (ready == B_OK || ready == B_DEV_NO_MEDIA || ready == B_DEV_MEDIA_CHANGED) {
				TRACE("usb lun %" B_PRIu8 " ready. %s\n",
					i, ready == B_DEV_NO_MEDIA ? " (no media inserted)" : "");
				break;
			}

			TRACE("usb lun %" B_PRIu8 " inquiry attempt %" B_PRIu32 " failed\n",
				i, tries);
			if (action != err_act_retry && action != err_act_many_retries)
				break;
			bigtime_t snoozeTime = 1000000 * tries;
			TRACE("snoozing %" B_PRIu64 " microseconds for usb lun\n",
				snoozeTime);
			snooze(snoozeTime);
		}

		if (result != B_OK)
			break;
	}

	if (result != B_OK) {
		TRACE_ALWAYS("failed to initialize logical units: %s\n",
			strerror(result));

		if (device->is_ufi)
			gUSBModule->cancel_queued_transfers(device->interrupt);
		usb_disk_free_device_and_luns(device);
		return result;
	}

	mutex_unlock(&device->lock);
	recursive_lock_unlock(&device->io_lock);

	TRACE("new device: 0x%p\n", device);
	*cookie = (void*)device;

	return B_OK;
}


static void
usb_disk_device_removed(void* cookie)
{
	TRACE("device_removed(0x%p)\n", cookie);
	disk_device* device = (disk_device*)cookie;
	mutex_lock(&device->lock);

	for (uint8 i = 0; i < device->lun_count; i++)
		device->luns[i]->media_present = false;

	device->removed = true;
	gUSBModule->cancel_queued_transfers(device->bulk_in);
	gUSBModule->cancel_queued_transfers(device->bulk_out);
	if (device->is_ufi)
		gUSBModule->cancel_queued_transfers(device->interrupt);

	mutex_unlock(&device->lock);
}


static status_t
usb_disk_block_read(device_lun* lun, uint64 blockPosition, size_t blockCount,
	struct transfer_data data, size_t* dataLength)
{
	if (!lun->media_present)
		return B_DEV_NO_MEDIA;

	uint8 commandBlock[16];
	memset(commandBlock, 0, sizeof(commandBlock));

	if (lun->device->is_ufi) {
		commandBlock[0] = SCSI_READ_12;
		commandBlock[1] = lun->logical_unit_number << 5;
		commandBlock[2] = blockPosition >> 24;
		commandBlock[3] = blockPosition >> 16;
		commandBlock[4] = blockPosition >> 8;
		commandBlock[5] = blockPosition;
		commandBlock[6] = blockCount >> 24;
		commandBlock[7] = blockCount >> 16;
		commandBlock[8] = blockCount >> 8;
		commandBlock[9] = blockCount;

		status_t result = B_OK;
		for (int tries = 0; tries < 5; tries++) {
			result = usb_disk_operation(lun, commandBlock, 12, data, dataLength, true);
			if (result == B_OK)
				break;
			else
				snooze(10000);
		}
		return result;
	} else if (blockPosition + blockCount < 0x100000000LL && blockCount <= 0x10000) {
		commandBlock[0] = SCSI_READ_10;
		commandBlock[1] = 0;
		commandBlock[2] = blockPosition >> 24;
		commandBlock[3] = blockPosition >> 16;
		commandBlock[4] = blockPosition >> 8;
		commandBlock[5] = blockPosition;
		commandBlock[7] = blockCount >> 8;
		commandBlock[8] = blockCount;
		status_t result = usb_disk_operation(lun, commandBlock, 10, data, dataLength, true);

		return result;
	} else {
		commandBlock[0] = SCSI_READ_16;
		commandBlock[1] = 0;
		commandBlock[2] = blockPosition >> 56;
		commandBlock[3] = blockPosition >> 48;
		commandBlock[4] = blockPosition >> 40;
		commandBlock[5] = blockPosition >> 32;
		commandBlock[6] = blockPosition >> 24;
		commandBlock[7] = blockPosition >> 16;
		commandBlock[8] = blockPosition >> 8;
		commandBlock[9] = blockPosition;
		commandBlock[10] = blockCount >> 24;
		commandBlock[11] = blockCount >> 16;
		commandBlock[12] = blockCount >> 8;
		commandBlock[13] = blockCount;
		status_t result = usb_disk_operation(lun, commandBlock, 16, data, dataLength, true);

		return result;
	}
}


static status_t
usb_disk_block_write(device_lun* lun, uint64 blockPosition, size_t blockCount,
	struct transfer_data data, size_t* dataLength)
{
	if (!lun->media_present)
		return B_DEV_NO_MEDIA;
	if (lun->write_protected)
		return B_READ_ONLY_DEVICE;

	uint8 commandBlock[16];
	memset(commandBlock, 0, sizeof(commandBlock));

	if (lun->device->is_ufi) {
		commandBlock[0] = SCSI_WRITE_12;
		commandBlock[1] = lun->logical_unit_number << 5;
		commandBlock[2] = blockPosition >> 24;
		commandBlock[3] = blockPosition >> 16;
		commandBlock[4] = blockPosition >> 8;
		commandBlock[5] = blockPosition;
		commandBlock[6] = blockCount >> 24;
		commandBlock[7] = blockCount >> 16;
		commandBlock[8] = blockCount >> 8;
		commandBlock[9] = blockCount;

		status_t result;
		result = usb_disk_operation(lun, commandBlock, 12, data, dataLength, false);

		int retry = 10;
		err_act action = err_act_ok;
		while (result == B_DEV_NO_MEDIA && retry > 0) {
			snooze(10000);
			result = usb_disk_request_sense(lun, &action);
			retry--;
		}

		if (result == B_OK)
			lun->should_sync = true;

		return result;
	} else if (blockPosition + blockCount < 0x100000000LL && blockCount <= 0x10000) {
		commandBlock[0] = SCSI_WRITE_10;
		commandBlock[2] = blockPosition >> 24;
		commandBlock[3] = blockPosition >> 16;
		commandBlock[4] = blockPosition >> 8;
		commandBlock[5] = blockPosition;
		commandBlock[7] = blockCount >> 8;
		commandBlock[8] = blockCount;
		status_t result = usb_disk_operation(lun, commandBlock, 10, data, dataLength, false);
		if (result == B_OK)
			lun->should_sync = true;

		return result;
	} else {
		commandBlock[0] = SCSI_WRITE_16;
		commandBlock[1] = 0;
		commandBlock[2] = blockPosition >> 56;
		commandBlock[3] = blockPosition >> 48;
		commandBlock[4] = blockPosition >> 40;
		commandBlock[5] = blockPosition >> 32;
		commandBlock[6] = blockPosition >> 24;
		commandBlock[7] = blockPosition >> 16;
		commandBlock[8] = blockPosition >> 8;
		commandBlock[9] = blockPosition;
		commandBlock[10] = blockCount >> 24;
		commandBlock[11] = blockCount >> 16;
		commandBlock[12] = blockCount >> 8;
		commandBlock[13] = blockCount;
		status_t result = usb_disk_operation(lun, commandBlock, 16, data, dataLength, false);
		if (result == B_OK)
			lun->should_sync = true;

		return result;
	}
}


//
//#pragma mark - Driver Hooks
//


static status_t
usb_disk_init_device(void* _info, void** _cookie)
{
	CALLED();
	*_cookie = _info;

	return B_OK;
}


static void
usb_disk_uninit_device(void* _cookie)
{
	// Nothing to do.
}


static status_t
usb_disk_open(void* deviceCookie, const char* path, int flags, void** _cookie)
{
	TRACE("open(%s)\n", path);
	if (strncmp(path, DEVICE_NAME_BASE, strlen(DEVICE_NAME_BASE)) != 0)
		return B_NAME_NOT_FOUND;

	int32 lastPart = 0;
	size_t nameLength = strlen(path);
	for (int32 i = nameLength - 1; i >= 0; i--) {
		if (path[i] == '/') {
			lastPart = i;
			break;
		}
	}

	char rawName[nameLength + 4];
	strncpy(rawName, path, lastPart + 1);
	rawName[lastPart + 1] = 0;
	strcat(rawName, "raw");

	disk_device* device = (disk_device*)deviceCookie;
	MutexLocker locker(device->lock);
	for (uint8 i = 0; i < device->lun_count; i++) {
		device_lun* lun = device->luns[i];
		if (strncmp(rawName, lun->name, 32) == 0) {
			// found the matching device/lun
			if (device->removed)
				return B_ERROR;

			device->open_count++;
			*_cookie = lun;
			return B_OK;
		}
	}

	return B_NAME_NOT_FOUND;
}


static status_t
usb_disk_close(void* cookie)
{
	TRACE("close()\n");
	device_lun* lun = (device_lun*)cookie;
	disk_device* device = lun->device;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	lock_io_when_awake(device);
	RecursiveLocker ioLocker(device->io_lock, true);
	// SPDX-SnippetEnd
	MutexLocker deviceLocker(device->lock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!device->removed)
		usb_disk_keep_lost(lun->flush, usb_disk_flush(lun, false));
	// SPDX-SnippetEnd

	return B_OK;
}


static status_t
usb_disk_free(void* cookie)
{
	TRACE("free()\n");
	device_lun* lun = (device_lun*)cookie;
	disk_device* device = lun->device;
	mutex_lock(&device->lock);
	device->open_count--;
	mutex_unlock(&device->lock);

	// The device will actually be freed by uninit_driver.
	return B_OK;
}


static inline void
normalize_name(char* name, size_t nameLength)
{
	bool wasSpace = false;
	size_t insertIndex = 0;
	for (size_t i = 0; i < nameLength; i++) {
		bool isSpace = name[i] == ' ';
		if (isSpace && (wasSpace || insertIndex == 0))
			continue;

		name[insertIndex++] = name[i];
		wasSpace = isSpace;
	}

	if (insertIndex > 0 && name[insertIndex - 1] == ' ')
		insertIndex--;

	name[insertIndex] = 0;
}


static status_t
acquire_io_lock(disk_device* device, MutexLocker& locker, RecursiveLocker& ioLocker)
{
	locker.Unlock();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	lock_io_when_awake(device);
	ioLocker.SetTo(device->io_lock, true);
	// SPDX-SnippetEnd
	locker.Lock();

	if (!locker.IsLocked() || !ioLocker.IsLocked())
		return B_ERROR;

	if (device->removed)
		return B_DEV_NOT_READY;

	return B_OK;
}


static status_t
handle_media_change(device_lun* lun, MutexLocker& locker)
{
	RecursiveLocker ioLocker;
	status_t result = acquire_io_lock(lun->device, locker, ioLocker);
	if (result != B_OK)
		return result;

	// It may have been handled while we were waiting for locks.
	if (lun->media_changed) {
		result = usb_disk_update_capacity(lun);
		if (result != B_OK)
			return result;
	}

	return B_OK;
}


static status_t
usb_disk_ioctl(void* cookie, uint32 op, void* buffer, size_t length)
{
	device_lun* lun = (device_lun*)cookie;
	disk_device* device = lun->device;
	MutexLocker locker(&device->lock);
	if (device->removed)
		return B_DEV_NOT_READY;
	RecursiveLocker ioLocker;

	switch (op) {
		case B_GET_DEVICE_SIZE:
		{
			if (lun->media_changed) {
				status_t result = handle_media_change(lun, locker);
				if (result != B_OK)
					return result;
			}

			size_t size = lun->block_size * lun->block_count;
			return user_memcpy(buffer, &size, sizeof(size));
		}

		case B_GET_MEDIA_STATUS:
		{
			status_t result = acquire_io_lock(lun->device, locker, ioLocker);
			if (result != B_OK)
				return result;

			err_act action = err_act_ok;
			status_t ready;
			for (uint32 tries = 0; tries < 3; tries++) {
				ready = usb_disk_test_unit_ready(lun, &action);
				if (ready == B_OK || ready == B_DEV_NO_MEDIA
					|| (action != err_act_retry && action != err_act_many_retries)) {
					if (IS_USER_ADDRESS(buffer)) {
						if (user_memcpy(buffer, &ready, sizeof(status_t)) != B_OK)
							return B_BAD_ADDRESS;
					} else if (is_called_via_syscall()) {
						return B_BAD_ADDRESS;
					} else {
						*(status_t*)buffer = ready;
					}
					break;
				}
				snooze(500000);
			}

			TRACE("B_GET_MEDIA_STATUS: 0x%08" B_PRIx32 "\n", ready);
			return B_OK;
		}

		case B_GET_GEOMETRY:
		{
			if (buffer == NULL || length > sizeof(device_geometry))
				return B_BAD_VALUE;
			if (lun->media_changed) {
				status_t result = handle_media_change(lun, locker);
				if (result != B_OK)
					return result;
			}

			device_geometry geometry;
			devfs_compute_geometry_size(&geometry, lun->block_count, lun->block_size);
			geometry.bytes_per_physical_sector = lun->physical_block_size;

			geometry.device_type = lun->device_type;
			geometry.removable = lun->removable;
			geometry.read_only = lun->write_protected;
			geometry.write_once = lun->device_type == B_WORM;
			TRACE("B_GET_GEOMETRY: %" B_PRId32 " sectors at %" B_PRId32 " bytes per sector\n",
				geometry.cylinder_count, geometry.bytes_per_sector);
			return user_memcpy(buffer, &geometry, length);
		}

		case B_FLUSH_DRIVE_CACHE:
		{
			TRACE("B_FLUSH_DRIVE_CACHE\n");

			status_t result = acquire_io_lock(lun->device, locker, ioLocker);
			if (result != B_OK)
				return result;

			return usb_disk_synchronize(lun, true);
		}

		case B_EJECT_DEVICE:
		{
			status_t result = acquire_io_lock(lun->device, locker, ioLocker);
			if (result != B_OK)
				return result;

			uint8 commandBlock[12];
			memset(commandBlock, 0, sizeof(commandBlock));

			commandBlock[0] = SCSI_START_STOP_UNIT_6;
			commandBlock[1] = lun->logical_unit_number << 5;
			commandBlock[4] = 2;

			return usb_disk_operation(lun, commandBlock, 6, NULL, NULL, false);
		}

		case B_LOAD_MEDIA:
		{
			status_t result = acquire_io_lock(lun->device, locker, ioLocker);
			if (result != B_OK)
				return result;

			uint8 commandBlock[12];
			memset(commandBlock, 0, sizeof(commandBlock));

			commandBlock[0] = SCSI_START_STOP_UNIT_6;
			commandBlock[1] = lun->logical_unit_number << 5;
			commandBlock[4] = 3;

			return usb_disk_operation(lun, commandBlock, 6, NULL, NULL, false);
		}

		case B_GET_ICON:
			// We don't support this legacy ioctl anymore, but the two other
			// icon ioctls below instead.
			break;

		case B_GET_ICON_NAME:
		{
			const char* iconName = "devices/drive-removable-media-usb";
			if (device->is_ufi)
				iconName = "devices/drive-floppy-usb";

			char vendor[sizeof(lun->vendor_name) + 1];
			char product[sizeof(lun->product_name) + 1];

			switch (lun->device_type) {
				case B_CD:
				case B_OPTICAL:
					iconName = "devices/drive-optical";
					break;

				case B_TAPE:	// TODO
				default:
					snprintf(vendor, sizeof(vendor), "%.8s", lun->vendor_name);
					snprintf(product, sizeof(product), "%.16s", lun->product_name);
					for (int i = 0; kIconMatches[i].icon; i++) {
						if (kIconMatches[i].vendor != NULL
							&& strstr(vendor, kIconMatches[i].vendor) == NULL) {
							continue;
						}

						if (kIconMatches[i].product != NULL
							&& strstr(product, kIconMatches[i].product) == NULL) {
							continue;
						}

						iconName = kIconMatches[i].name;
					}
					break;
			}

			return user_strlcpy((char*)buffer, iconName, B_FILE_NAME_LENGTH);
		}

		case B_GET_VECTOR_ICON:
		{
			device_icon* icon = &kKeyIconData;
			if (device->is_ufi)
				icon = &kFloppyIconData;

			char vendor[sizeof(lun->vendor_name) + 1];
			char product[sizeof(lun->product_name) + 1];

			if (length != sizeof(device_icon))
				return B_BAD_VALUE;

			switch (lun->device_type) {
				case B_CD:
				case B_OPTICAL:
					icon = &kCDIconData;
					break;

				case B_TAPE:	// TODO
				default:
					snprintf(vendor, sizeof(vendor), "%.8s", lun->vendor_name);
					snprintf(product, sizeof(product), "%.16s", lun->product_name);
					for (int i = 0; kIconMatches[i].icon; i++) {
						if (kIconMatches[i].vendor != NULL
							&& strstr(vendor, kIconMatches[i].vendor) == NULL) {
							continue;
						}

						if (kIconMatches[i].product != NULL
							&& strstr(product, kIconMatches[i].product) == NULL) {
							continue;
						}

						icon = kIconMatches[i].icon;
					}
					break;
			}

			device_icon iconData;
			if (user_memcpy(&iconData, buffer, sizeof(device_icon)) != B_OK)
				return B_BAD_ADDRESS;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// R5 (kernel audit, same as K1): icon_data is a pointer inside
			// the request; user_memcpy() does not check where it writes.
			if (iconData.icon_size >= icon->icon_size
				&& !is_user_address_range(iconData.icon_data,
					(size_t)icon->icon_size))
				return B_BAD_ADDRESS;
			// SPDX-SnippetEnd
			if (iconData.icon_size >= icon->icon_size
				&& user_memcpy(iconData.icon_data, icon->icon_data, (size_t)icon->icon_size)
					!= B_OK) {
				return B_BAD_ADDRESS;
			}

			iconData.icon_size = icon->icon_size;
			return user_memcpy(buffer, &iconData, sizeof(device_icon));
		}

		case B_GET_DEVICE_NAME:
		{
			size_t nameLength = sizeof(lun->vendor_name)
				+ sizeof(lun->product_name) + sizeof(lun->product_revision) + 3;

			char name[nameLength];
			snprintf(name, nameLength, "%.8s %.16s %.4s", lun->vendor_name,
				lun->product_name, lun->product_revision);

			normalize_name(name, nameLength);

			status_t result = user_strlcpy((char*)buffer, name, length);
			if (result > 0)
				result = B_OK;

			TRACE_ALWAYS("got device name \"%s\": %s\n", name, strerror(result));
			return result;
		}
	}

	TRACE_ALWAYS("unhandled ioctl %" B_PRId32 "\n", op);
	return B_DEV_INVALID_IOCTL;
}


static status_t
usb_disk_do_io(void* cookie, IOOperation* operation)
{
	device_lun* lun = (device_lun*)cookie;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	lock_io_when_awake(lun->device);
	RecursiveLocker ioLocker(lun->device->io_lock, true);
	// SPDX-SnippetEnd
	MutexLocker deviceLocker(lun->device->lock);

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	if (lun->device->removed) {
		// Operations still queued when the device went away: every command
		// would only wait for its timeout.
		lun->io_scheduler->OperationCompleted(operation, B_DEV_NOT_READY, 0);
		return B_DEV_NOT_READY;
	}
	// SPDX-SnippetEnd

	TRACE("%p: IOO offset: %" B_PRIdOFF ", length: %" B_PRIuGENADDR
		", write: %s\n", operation->Parent(), operation->Offset(),
		operation->Length(), operation->IsWrite() ? "yes" : "no");

	struct transfer_data data;
	data.physical = true;
	data.phys_vecs = (physical_entry*)operation->Vecs();
	data.vec_count = operation->VecCount();

	size_t length = operation->Length();
	const uint64 blockPosition = operation->Offset() / lun->block_size;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 wainohito
	// SPDX-License-Identifier: MIT
	size_t blockCount = length / lun->block_size;

	// Nothing above us checks the size of the raw device. Transfer only the
	// blocks the medium has, so that a request crossing its end becomes a
	// short transfer instead of a command the device refuses as a whole.
	// Only while block_count describes the medium in the drive: with no
	// medium it is 0, and after a change it is the old medium's until the
	// capacity is read again. A unit attention that is not a media change
	// sets media_present again without reading the capacity, so a block_count
	// of 0 is not trusted either. Those requests go to the device as before,
	// and fail with B_DEV_NO_MEDIA or the device's answer.
	const bool knownSize = lun->media_present && !lun->media_changed
		&& lun->block_count > 0;
	if (knownSize) {
		if (blockPosition >= lun->block_count)
			blockCount = 0;
		else if (blockCount > lun->block_count - blockPosition)
			blockCount = lun->block_count - blockPosition;
	}

	if (knownSize && blockCount == 0) {
		// At or past the end: a read finds nothing there, a write can't be
		// done (devfs answers the same for a partition).
		const status_t status = operation->IsWrite() ? B_BAD_VALUE : B_OK;
		lun->io_scheduler->OperationCompleted(operation, status, 0);
		return status;
	}

	// The data stage must not be longer than the command asks for: cut the
	// vectors at the new length, and restore them afterwards.
	int32 lastVec = -1;
	phys_size_t lastVecSize = 0;
	if (blockCount * lun->block_size < length) {
		length = blockCount * lun->block_size;
		phys_size_t covered = 0;
		for (uint32 i = 0; i < data.vec_count; i++) {
			if (covered + data.phys_vecs[i].size >= length) {
				lastVec = i;
				lastVecSize = data.phys_vecs[i].size;
				data.phys_vecs[i].size = length - covered;
				data.vec_count = i + 1;
				break;
			}
			covered += data.phys_vecs[i].size;
		}
	}
	// SPDX-SnippetEnd

	status_t status;
	if (operation->IsWrite())
		status = usb_disk_block_write(lun, blockPosition, blockCount, data, &length);
	else
		status = usb_disk_block_read(lun, blockPosition, blockCount, data, &length);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 wainohito
	// SPDX-License-Identifier: MIT
	if (lastVec >= 0)
		data.phys_vecs[lastVec].size = lastVecSize;
	// SPDX-SnippetEnd

	lun->io_scheduler->OperationCompleted(operation, status, length);
	return status;
}


static status_t
usb_disk_io(void* cookie, io_request* request)
{
	TRACE("io(%p)\n", request);
	device_lun* lun = (device_lun*)cookie;

	MutexLocker deviceLocker(lun->device->lock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// A request we do not take is finished here, as devfs does it: for one
	// of the parts of a file's I/O nobody else would, and the whole request
	// would be waited for for ever (a write to a stick that was pulled).
	status_t status = B_OK;
	if (lun->device->removed)
		status = B_DEV_NOT_READY;
	else if (!lun->media_present)
		status = B_DEV_NO_MEDIA;
	else if (lun->io_scheduler == NULL) {
		// We must be in the middle of a media change.
		status = B_BUSY;
	}
	if (status != B_OK) {
		// (finishing it can run callbacks)
		deviceLocker.Unlock();
		request->SetStatusAndNotify(status);
		return status;
	}
	// SPDX-SnippetEnd

	return lun->io_scheduler->ScheduleRequest(request);
}


//	#pragma mark - driver module API


static float
usb_disk_supports_device(device_node* parent)
{
	CALLED();
	const char* bus;

	// make sure parent is really the usb bus manager
	if (gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false) != B_OK)
		return -1;
	if (strcmp(bus, "usb") != 0)
		return 0.0;

	usb_device device;
	if (gDeviceManager->get_attr_uint32(parent, USB_DEVICE_ID_ITEM, &device, true) != B_OK)
		return -1;

	const usb_configuration_info* configuration = gUSBModule->get_configuration(device);
	if (configuration == NULL)
		return -1;

	static usb_support_descriptor supportedDevices[] = {
		{ USB_MASS_STORAGE_DEVICE_CLASS, 0x06 /* SCSI */, 0x50 /* bulk */, 0, 0 },
		{ USB_MASS_STORAGE_DEVICE_CLASS, 0x02 /* ATAPI */, 0x50 /* bulk */, 0, 0 },
		{ USB_MASS_STORAGE_DEVICE_CLASS, 0x05 /* ATAPI */, 0x50 /* bulk */, 0, 0 },
		{ USB_MASS_STORAGE_DEVICE_CLASS, 0x04 /* UFI */, 0x00, 0, 0 }
	};

	for (size_t i = 0; i < configuration->interface_count; i++) {
		usb_interface_info* interface = configuration->interface[i].active;
		if (interface == NULL)
			continue;

		for (size_t i = 0; i < B_COUNT_OF(supportedDevices); i++) {
			if (interface->descr->interface_class != supportedDevices[i].dev_class)
				continue;
			if (interface->descr->interface_subclass != supportedDevices[i].dev_subclass)
				continue;
			if (interface->descr->interface_protocol != supportedDevices[i].dev_protocol)
				continue;

			TRACE("USB disk device found!\n");
			return 0.6;
		}
	}

	return 0.0;
}


static status_t
usb_disk_register_device(device_node* node)
{
	CALLED();

	device_attr attrs[] = {
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = "USB Disk"} },
		{ NULL }
	};

	return gDeviceManager->register_node(node, USB_DISK_DRIVER_MODULE_NAME,
		attrs, NULL, NULL);
}


static status_t
usb_disk_init_driver(device_node* node, void** cookie)
{
	CALLED();

	usb_device usb_device;
	if (gDeviceManager->get_attr_uint32(node, USB_DEVICE_ID_ITEM, &usb_device, true) != B_OK)
		return B_BAD_VALUE;

	return usb_disk_attach(node, usb_device, cookie);
}


static void
usb_disk_uninit_driver(void* _cookie)
{
	CALLED();
	disk_device* device = (disk_device*)_cookie;
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	mutex_lock(&device->lock);
	const bool removed = device->removed;
	mutex_unlock(&device->lock);

	if (!removed)
		usb_disk_device_removed(_cookie);

	// Deleting an I/O scheduler waits for its threads, and its scheduler
	// thread may be in usb_disk_do_io(), which takes the device locks: delete
	// them before taking the lock.
	for (uint8 i = 0; i < device->lun_count; i++) {
		delete device->luns[i]->io_scheduler;
		device->luns[i]->io_scheduler = NULL;
	}

	mutex_lock(&device->lock);
	// SPDX-SnippetEnd
	ASSERT(device->open_count == 0);
	usb_disk_free_device_and_luns(device);
}


static status_t
usb_disk_register_child_devices(void* _cookie)
{
	CALLED();
	disk_device* device = (disk_device*)_cookie;

	device->number = gDeviceManager->create_id(USB_DISK_DEVICE_ID_GENERATOR);
	if (device->number < 0)
		return device->number;

	status_t status = B_OK;
	for (uint8 i = 0; i < device->lun_count; i++) {
		sprintf(device->luns[i]->name, DEVICE_NAME, device->number, i);
		status = gDeviceManager->publish_device(device->node, device->luns[i]->name,
			USB_DISK_DEVICE_MODULE_NAME);
	}

	return status;
}


static void
usb_disk_removed(void* _cookie)
{
	CALLED();
	disk_device* device = (disk_device*)_cookie;
	mutex_lock(&device->lock);

	for (uint8 i = 0; i < device->lun_count; i++) {
		// unpublish_device() can call close().
		mutex_unlock(&device->lock);
		gDeviceManager->unpublish_device(device->node, device->luns[i]->name);
		mutex_lock(&device->lock);
	}

	mutex_unlock(&device->lock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - sleep


// How long a disk may take to be ready after a wake. It is under
// R5_SLEEP_HOOK_LIMIT.
static const bigtime_t kWakeLimit = 15000000;


/*!	Makes a number of the first blocks of the medium: the partition table with
	the disk's identifier, or the start of a file system with its own. Another
	disk of the same size has something else there.
*/
static status_t
usb_disk_read_start(device_lun* lun, uint64& hash,
	bigtime_t end = B_INFINITE_TIMEOUT)
{
	size_t blockCount = max_c(USB_DISK_START_SIZE / lun->block_size, 1);
	if (blockCount > lun->block_count)
		blockCount = lun->block_count;

	iovec vec;
	vec.iov_base = lun->device->start_buffer;
	vec.iov_len = blockCount * lun->block_size;
	struct transfer_data data;
	data.vecs = &vec;
	data.vec_count = 1;

	status_t status = B_ERROR;
	for (int32 tries = 0; tries < 3 && status != B_OK; tries++) {
		size_t length = vec.iov_len;
		status = usb_disk_block_read(lun, 0, blockCount, data, &length);
		if (status == B_OK && length != vec.iov_len)
			status = B_IO_ERROR;
		if (system_time() >= end)
			break;
	}
	if (status != B_OK)
		return status;

	// FNV-1a
	hash = 0xcbf29ce484222325ULL;
	for (size_t i = 0; i < vec.iov_len; i++) {
		hash ^= lun->device->start_buffer[i];
		hash *= 0x100000001b3ULL;
	}
	return B_OK;
}


/*!	Lets the disk write its cache, and notes what disk it is. */
static status_t
usb_disk_prepare_sleep(device_lun* lun)
{
	lun->had_media = lun->media_present && !lun->media_changed
		&& lun->block_count > 0;
	if (!lun->had_media)
		return B_OK;

	const uint8 syncSupport = lun->flush.support;
	status_t status = usb_disk_flush(lun, false);
	if (status == B_UNSUPPORTED || status == B_DEV_INVALID_IOCTL) {
		// it has no cache
		status = B_OK;
	}
	if (status != B_OK) {
		// The next attempt must not take these errors for a missing cache.
		lun->flush.support = syncSupport;
		usb_disk_keep_lost(lun->flush, status);
		TRACE_ALWAYS("%s did not empty its cache, not sleeping: %s\n",
			lun->name, strerror(status));
		return status;
	}

	// (an audio CD has no data there)
	lun->start_known = usb_disk_read_start(lun, lun->start_hash) == B_OK;
	return B_OK;
}


/*!	Waits until the disk is ready and has told what happened to it (a reset, a
	power up, a medium that may be another one): the first commands get that
	for an answer, and the block writer would take it for an error. Then sees
	whether it is the same disk.
*/
static status_t
usb_disk_wake(device_lun* lun, bigtime_t end)
{
	if (!lun->had_media)
		return B_OK;

	const uint64 blockCount = lun->block_count;
	const uint32 blockSize = lun->block_size;

	if (lun->device->is_ufi)
		usb_disk_send_diagnostic(lun);
			// as at the start: until then it stalls the others

	status_t status = usb_disk_wait_ready(
		[lun]() -> status_t {
			status_t answer = usb_disk_test_unit_ready(lun);
			if (answer == B_OK) {
				// (the only answer of a disk that does not know the other
				// command)
				answer = usb_disk_update_capacity(lun, true);
			}
			return lun->device->removed ? B_CANCELED : answer;
		},
		[lun]() {
			// (unlocked, so that it can be taken away)
			mutex_unlock(&lun->device->lock);
			snooze(100000);
			mutex_lock(&lun->device->lock);
		},
		&system_time, end);
	if (status != B_OK) {
		TRACE_ALWAYS("%s is not ready after the sleep: %s\n", lun->name,
			strerror(status));
		return status;
	}

	status = usb_disk_compare(
		lun->block_count == blockCount && lun->block_size == blockSize,
		lun->start_known, lun->start_hash,
		[lun, end](uint64& hash) {
			return usb_disk_read_start(lun, hash, end);
		});
	if (status == B_DEV_MEDIA_CHANGED) {
		TRACE_ALWAYS("%s is another disk than before the sleep\n", lun->name);
	} else if (status != B_OK) {
		TRACE_ALWAYS("the first blocks of %s are not readable after the sleep: "
			"%s\n", lun->name, strerror(status));
	}
	return status;
}


/*!	Before the computer sleeps, and before the host controller stops. Waits for
	the operation that runs; each of its transfers has a limit. New ones wait
	in lock_io_when_awake().
*/
static status_t
usb_disk_suspend(void* _cookie, int32 /*state*/)
{
	disk_device* device = (disk_device*)_cookie;
	RecursiveLocker ioLocker(device->io_lock);
	MutexLocker locker(device->lock);

	for (uint8 i = 0; i < device->lun_count && !device->removed; i++) {
		status_t status = usb_disk_prepare_sleep(device->luns[i]);
		if (status != B_OK && !device->removed)
			return status;
	}
	device->asleep = true;
	return B_OK;
}


/*!	After the wake, when the host controller has set the device up again. A disk
	that does not come back, or another one in its place, counts as pulled out:
	nothing more is written to it. The USB stack then finds the device anew, so
	that a card reader and the card that is in it now work. That goes for the
	whole device: a volume on another card in the same reader goes with it.
*/
static status_t
usb_disk_resume(void* _cookie)
{
	disk_device* device = (disk_device*)_cookie;
	RecursiveLocker ioLocker(device->io_lock);
	MutexLocker locker(device->lock);

	const bigtime_t end = system_time() + kWakeLimit;
	status_t status = usb_disk_wake_units(device->lun_count,
		[device, end](int32 i) {
			return device->removed ? B_DEV_NOT_READY
				: usb_disk_wake(device->luns[i], end);
		},
		[device, &locker]() {
			locker.Unlock();
			usb_disk_device_removed(device);
		},
		[device]() {
			usb_device id = device->device;
			gUSBModule->usb_ioctl(R5_USB_IOCTL_ADD_AGAIN, &id, sizeof(id));
				// (an error: the stack has taken it away already)
		});
	locker.Unlock();

	device->asleep = false;
	device->awake.NotifyAll();
	return status;
}
// SPDX-SnippetEnd


//	#pragma mark -


module_dependency module_dependencies[] = {
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&gDeviceManager },
	{ B_USB_MODULE_NAME, (module_info**)&gUSBModule},
	{ NULL }
};

struct device_module_info sUsbDiskDevice = {
	{
		USB_DISK_DEVICE_MODULE_NAME,
		0,
		NULL
	},

	usb_disk_init_device,
	usb_disk_uninit_device,
	usb_disk_device_removed,

	usb_disk_open,
	usb_disk_close,
	usb_disk_free,
	NULL,	// read
	NULL,	// write
	usb_disk_io,
	usb_disk_ioctl,

	NULL,	// select
	NULL,	// deselect
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
struct driver_module_info sUsbDiskDriver = {
	{
		USB_DISK_DRIVER_MODULE_NAME,
		0,
		NULL
	},

	usb_disk_supports_device,
	usb_disk_register_device,
	usb_disk_init_driver,
	usb_disk_uninit_driver,
	usb_disk_register_child_devices,
	NULL,	// rescan
	usb_disk_removed,
	usb_disk_suspend,
	usb_disk_resume,
};
// SPDX-SnippetEnd

module_info* modules[] = {
	(module_info*)&sUsbDiskDriver,
	(module_info*)&sUsbDiskDevice,
	NULL
};
