/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What usb_disk makes of the answers to SYNCHRONIZE CACHE. Apart from the
 * driver, so that scripts/test-disk-errors.cpp can test it on any computer.
 */
#ifndef _USB_DISK_FLUSH_H_
#define _USB_DISK_FLUSH_H_


#include <KernelExport.h>


#define SYNC_SUPPORT_RELOAD			5


/*!	Of one logical unit. The disks in one card reader or dock can differ. */
struct usb_disk_flush_state {
	uint8	support = SYNC_SUPPORT_RELOAD;
		// 0: this disk has no cache that can be flushed
	bool	worked = false;
		// it did a flush, so it knows the command
	bool	lost = false;
		// Something that was written may not be on the disk, and nobody heard
		// of it yet. The next flush says so.
};


// How long to wait for a transfer. A slow disk with a full cache can need a
// minute to write it: Linux waits that long as well (SD_FLUSH_TIMEOUT).
#define USB_DISK_TIMEOUT		10000000LL
#define USB_DISK_FLUSH_TIMEOUT	60000000LL


enum usb_disk_flush_again {
	USB_DISK_FLUSH_DONE,
	USB_DISK_FLUSH_AGAIN,
		// the disk did not do it for a reason that goes away
	USB_DISK_FLUSH_WAIT
		// it is becoming ready
};


/*!	The disk said "unit attention" with this code (ASC, ASCQ). After a power up
	or a reset its cache can be empty. \a unflushed says whether something was
	written since the last flush. A change of the way it is connected (29/05 to
	29/07) leaves its cache alone.
*/
static inline void
usb_disk_note_reset(usb_disk_flush_state& state, bool unflushed, uint8 code,
	uint8 qualifier)
{
	if (code == 0x29 && qualifier <= 0x04 && unflushed)
		state.lost = true;
}


/*!	Lets the disk write its cache. With B_OK the cache is empty; whether an
	earlier write was lost is in \a state. \a send sends the command once.
*/
template<typename Send, typename Pause>
static status_t
usb_disk_empty_cache(usb_disk_flush_state& state, bool& unflushed, Send send,
	Pause pause)
{
	if (state.support == 0) {
		// this disk reported an illegal request when syncing or repeatedly
		// returned an other error, it apparently does not support syncing...
		return B_UNSUPPORTED;
	}

	status_t status;
	int32 tries = 0;
	while (true) {
		usb_disk_flush_again again = USB_DISK_FLUSH_DONE;
		status = send(again);
		tries++;
		if (status == B_OK) {
			state.support = SYNC_SUPPORT_RELOAD;
			state.worked = true;
			unflushed = false;
			return B_OK;
		}
		if (again == USB_DISK_FLUSH_DONE
			|| tries >= (again == USB_DISK_FLUSH_WAIT ? 30 : 3)) {
			break;
		}
		if (again == USB_DISK_FLUSH_WAIT)
			pause();
	}

	if (state.worked) {
		// It is not that it has no cache: what is in there is not on the disk.
		return status == B_DEV_INVALID_IOCTL || status == B_UNSUPPORTED
			|| status == B_ERROR ? B_IO_ERROR : status;
	}

	if (status == B_DEV_INVALID_IOCTL)
		state.support = 0;
	else
		state.support--;
	return status;
}


/*!	The answer for somebody who wants to know whether everything is on the
	disk. \a status is that of usb_disk_empty_cache().
*/
static inline status_t
usb_disk_report_lost(usb_disk_flush_state& state, status_t status)
{
	if (status != B_OK || !state.lost)
		return status;
	state.lost = false;
	return B_IO_ERROR;
}


/*!	The same for somebody who does not pass the error on: a disk may say only
	once that a write failed, so it is kept for the next flush.
*/
static inline void
usb_disk_keep_lost(usb_disk_flush_state& state, status_t status)
{
	if (status != B_OK && status != B_UNSUPPORTED
		&& status != B_DEV_INVALID_IOCTL && status != B_DEV_NO_MEDIA) {
		state.lost = true;
	}
}


#endif	// _USB_DISK_FLUSH_H_
