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


// How long to wait for a transfer, and for the answer to a flush. A slow disk
// with a full cache can need a minute to write it. Linux waits that long as well
// (SD_TIMEOUT times SD_FLUSH_TIMEOUT_MULTIPLIER).
#define USB_DISK_TIMEOUT		10000000LL
#define USB_DISK_FLUSH_TIMEOUT	60000000LL


enum usb_disk_flush_again {
	USB_DISK_FLUSH_DONE,
	USB_DISK_FLUSH_AGAIN,
		// the disk did not do it for a reason that goes away
	USB_DISK_FLUSH_WAIT
		// it is becoming ready
};


/*!	How long to wait for the first answer to a command. A disk that never did a
	flush may not know the command, and be silent.
*/
static inline bigtime_t
usb_disk_answer_timeout(const usb_disk_flush_state& state, bool flush)
{
	return flush && state.worked ? USB_DISK_FLUSH_TIMEOUT : USB_DISK_TIMEOUT;
}


/*!	Whether the disk is there and only needs more time ("in process of becoming
	ready"). It keeps its size then, and is asked again later. An answer that it
	is ready now would not bring those back.
*/
static inline bool
usb_disk_becoming_ready(status_t status, bool manyRetries)
{
	return status == B_DEV_NOT_READY && manyRetries;
}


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
	earlier write was lost is in \a state. \a send sends the command once. A
	disk that was silent for a long time is not asked again: everybody else who
	uses it waits, and so does the shutdown.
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
	const bigtime_t start = system_time();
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
		const bool wait = again == USB_DISK_FLUSH_WAIT;
		if (again == USB_DISK_FLUSH_DONE || tries >= (wait ? 30 : 3)
			|| system_time() - start
				>= (wait ? USB_DISK_FLUSH_TIMEOUT : USB_DISK_TIMEOUT)) {
			break;
		}
		if (wait)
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
	once that a write failed, so it is kept for the next flush. Not after a change
	of the medium: that next flush is for the new one.
*/
static inline void
usb_disk_keep_lost(usb_disk_flush_state& state, status_t status)
{
	if (status != B_OK && status != B_UNSUPPORTED
		&& status != B_DEV_INVALID_IOCTL && status != B_DEV_NO_MEDIA
		&& status != B_DEV_MEDIA_CHANGED) {
		state.lost = true;
	}
}


#endif	// _USB_DISK_FLUSH_H_
