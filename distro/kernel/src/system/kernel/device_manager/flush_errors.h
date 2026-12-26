/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef FLUSH_ERRORS_H
#define FLUSH_ERRORS_H


#include <Drivers.h>
#include <lock.h>


/*!	The flushes of a disk that failed. A drive may say only once that it could
	not write its cache. When another volume on it, sync() or a program asked for
	that flush, the next one works, and the file system would go on as if
	everything is on the disk. So every open file of the disk, and of its
	partitions, hears of every failure once.
*/
struct FlushErrors {
	mutex	lock;
	int32	count;
	bool	changed;
		// the last one failed because there is another medium in the drive

	void Init()
	{
		mutex_init(&lock, "device flush");
		count = 0;
		changed = false;
	}

	void Uninit()
	{
		mutex_destroy(&lock);
	}

	/*!	For a file that is being opened. It does not wait for a flush that runs:
		that can take a minute, and a mount would hold up all other mounts. When
		that flush fails, this file hears of it as well.
	*/
	int32 Seen()
	{
		return atomic_get(&count);
	}

	/*!	One flush at a time: a second one that works must not end before the
		first one, that failed, is counted.
	*/
	template<typename Send>
	status_t Flush(int32& seen, Send send)
	{
		mutex_lock(&lock);
		status_t status = send();
		if (_IsLoss(status)) {
			changed = status == B_DEV_MEDIA_CHANGED;
			atomic_add(&count, 1);
			seen = count;
		} else if (status == B_OK && seen != count) {
			// A volume on the old medium has to stop. The file of the disk
			// device manager stays open for the new one, and fs_sync() does
			// not take this error for a loss.
			seen = count;
			status = changed ? B_DEV_MEDIA_CHANGED : B_IO_ERROR;
		}
		mutex_unlock(&lock);
		return status;
	}

private:
	/*!	Not when there is nothing to flush, or when the command did not get to
		the drive: the cache is still there then.
	*/
	static bool _IsLoss(status_t status)
	{
		switch (status) {
			case B_OK:
			case B_DEV_INVALID_IOCTL:
			case ENOTTY:
			case B_UNSUPPORTED:
			case B_NOT_SUPPORTED:
			case B_BAD_VALUE:
			case B_DEV_NO_MEDIA:
			case B_READ_ONLY_DEVICE:
			case B_NO_MEMORY:
			case B_INTERRUPTED:
			case B_BUSY:
				return false;
			default:
				return true;
		}
	}
};


#endif	// FLUSH_ERRORS_H
