/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_NVME_SLEEP_H
#define R5_NVME_SLEEP_H


/*!	How an NVMe disk goes to sleep, in which order. Apart from the driver, so
	that scripts/test-sleep-order.sh can test it with a disk that is played.
	Disk has:
		void CloseGate();
			// waits for the commands that run; new ones wait outside
		bool Flush();
			// the cache of the disk, without going through the gate
		bool Rest();
			// the deepest power state, while the function stays in D0
		bool Shutdown();
			// writes the cache, too
*/


#include <SupportDefs.h>


/*!	\a loses_power: the disk gets no power during the sleep, so it has to be
	shut down. False when it can do neither; the gate is closed in any case.

	The gate comes first: a write that finishes after the flush would be in
	nothing but the cache of the disk, for the whole sleep.
*/
template<typename Disk>
static bool
r5_nvme_put_to_sleep(Disk& disk, bool losesPower)
{
	disk.CloseGate();
	if (!losesPower && disk.Flush() && disk.Rest())
		return true;
	return disk.Shutdown();
}


#endif	/* R5_NVME_SLEEP_H */
