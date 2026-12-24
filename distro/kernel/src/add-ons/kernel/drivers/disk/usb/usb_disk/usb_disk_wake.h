/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What usb_disk decides after a wake (docs/POWER.md, section 6). Apart from
 * the driver, so that scripts/test-sleep-order.sh can test it on any computer.
 */
#ifndef _USB_DISK_WAKE_H_
#define _USB_DISK_WAKE_H_


#include <KernelExport.h>
#include <OS.h>


// A card reader that has just got its power back can say "no card" before it
// has looked. After this time it is the answer.
static const bigtime_t kUSBDiskNoMediaLimit = 1000000;


/*!	Asks a disk until it is ready, at most until \a end. \a ask returns
	B_CANCELED when the device was pulled out.
*/
template<typename Ask, typename Pause, typename Clock>
static status_t
usb_disk_wait_ready(Ask ask, Pause pause, Clock clock, bigtime_t end)
{
	const bigtime_t begin = clock();
	while (true) {
		const bigtime_t start = clock();
		status_t status = ask();
		if (status == B_OK || status == B_CANCELED)
			return status;

		const bigtime_t now = clock();
		if (status == B_DEV_NO_MEDIA && now - begin >= kUSBDiskNoMediaLimit)
			return status;
		if (now + now - start >= end) {
			// another try can take as long as this one
			return status;
		}
		pause();
	}
}


/*!	Whether a disk that is ready is the one from before the sleep. \a readStart
	reads the number of its first blocks. When that fails its error is the
	answer: that disk is not known to be another one.
*/
template<typename ReadStart>
static status_t
usb_disk_compare(bool sameSize, bool startKnown, uint64 startHash,
	ReadStart readStart)
{
	if (!sameSize)
		return B_DEV_MEDIA_CHANGED;
	if (!startKnown)
		return B_OK;

	uint64 hash = 0;
	status_t status = readStart(hash);
	if (status != B_OK)
		return status;
	return hash == startHash ? B_OK : B_DEV_MEDIA_CHANGED;
}


/*!	Wakes the units of a device. One that is not the same any more ends it: the
	old device goes, so that nothing that was kept in memory can reach what is
	there now, and the USB stack adds the device again, with all its units.
*/
template<typename Wake, typename Remove, typename AddAgain>
static status_t
usb_disk_wake_units(int32 count, Wake wake, Remove remove, AddAgain addAgain)
{
	for (int32 i = 0; i < count; i++) {
		status_t status = wake(i);
		if (status != B_OK) {
			remove();
			addAgain();
			return status;
		}
	}
	return B_OK;
}


#endif	/* _USB_DISK_WAKE_H_ */
