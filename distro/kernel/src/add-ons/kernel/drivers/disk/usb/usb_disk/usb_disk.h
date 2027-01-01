/*
 * Copyright 2008-2023, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Lotz <mmlr@mlotz.ch>
 */
#ifndef _USB_DISK_H_
#define _USB_DISK_H_


#include <util/DoublyLinkedList.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <condition_variable.h>

#include "usb_disk_flush.h"
// SPDX-SnippetEnd
#include <lock.h>
#include <USB3.h>
#include <device_manager.h>
#include <usb/USB_massbulk.h>


#define REQUEST_MASS_STORAGE_RESET	0xff
#define REQUEST_GET_MAX_LUN			0xfe
#define MAX_LOGICAL_UNIT_NUMBER		15
#define ATAPI_COMMAND_LENGTH		12

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#define USB_DISK_START_SIZE			4096
	// the partition table, or the volume's own first blocks
// SPDX-SnippetEnd

struct IOScheduler;
typedef struct device_lun_s device_lun;

// holds common information about an attached device (pointed to by luns)
typedef struct disk_device_s {
	disk_device_s();
	~disk_device_s();

	int32			number;
	device_node*	node;

	usb_device		device;
	bool			removed;
	uint32			open_count;
	recursive_lock	io_lock;
	mutex			lock;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// While the computer sleeps: no operation starts until it is awake.
	// "asleep" belongs to io_lock.
	bool				asleep;
	ConditionVariable	awake;
	uint8*				start_buffer;
		// USB_DISK_START_SIZE bytes, for usb_disk_read_start()
	bigtime_t			transfer_timeout;
		// belongs to io_lock, too
	// SPDX-SnippetEnd

	// device state
	usb_pipe		bulk_in;
	usb_pipe		bulk_out;
	usb_pipe		interrupt;
	uint8			interface;
	uint32			current_tag;
	bool			tur_supported;
	bool			is_atapi;
	bool			is_ufi;

	// used to store callback information
	sem_id			notify;
	status_t		status;
	size_t			actual_length;

	// used to store interrupt result
	unsigned char	interruptBuffer[2];
	sem_id			interruptLock;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	// how the last status transfer ended (usb_disk_callback_interrupt())
	status_t		interruptStatus;
	size_t			interruptLength;
	// SPDX-SnippetEnd

	// logical units of this device
	uint8			lun_count;
	device_lun**	luns;
} disk_device;


// represents a logical unit on the pointed to device - this gets published
struct device_lun_s {
	disk_device*	device;
	char			name[32];
	uint8			logical_unit_number;

	IOScheduler*	io_scheduler;
	bool			should_sync;

	// device information through read capacity/inquiry
	bool			media_present;
	bool			media_changed;
	uint64			block_count;
	uint32			block_size;
	uint32			physical_block_size;
	uint8			device_type;
	bool			removable;
	bool			write_protected;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT

	// What the disk was before the sleep, to know it again after it
	bool			had_media;
	bool			start_known;
	uint64			start_hash;

	usb_disk_flush_state	flush;
	bool			unit_attention;
		// The last answer was only news for us (a reset, other settings). The
		// command has to be sent again.
	// SPDX-SnippetEnd

	char			vendor_name[8];
	char			product_name[16];
	char			product_revision[4];
};


typedef struct interrupt_status_wrapper_s {
	uint8		status;
	uint8		misc;
} _PACKED interrupt_status_wrapper;


#endif // _USB_DISK_H_
