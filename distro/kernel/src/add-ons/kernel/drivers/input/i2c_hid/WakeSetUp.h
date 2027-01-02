/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef I2C_HID_WAKE_SET_UP_H
#define I2C_HID_WAKE_SET_UP_H


#include <KernelExport.h>


/*!	When a touchpad has to be set up after a sleep. Shared by i2c_hid and
	i2c_elan: whoever reads the device next does it, not the wake.

	One that fails is tried again after 1, 2, 4 and 8 seconds, and then left
	alone until the next sleep. Begin() and End() are called with a lock of the
	device held; Slept() and IsNeeded() are not.
*/
class WakeSetUp {
public:
	WakeSetUp()
		:
		fSleepCount(0),
		fDoneCount(0),
		fTriedCount(0),
		fTries(0),
		fNextTry(0)
	{
	}

	void Slept()
	{
		atomic_add(&fSleepCount, 1);
	}

	bool IsNeeded()
	{
		return atomic_get(&fDoneCount) != atomic_get(&fSleepCount);
	}

	/*!	Whether to set the device up now. A sleep that begins after this has a
		number of its own, so that the device is set up again after that one.
	*/
	bool Begin()
	{
		const int32 sleepCount = atomic_get(&fSleepCount);
		if (atomic_get(&fDoneCount) == sleepCount)
			return false;
		if (fTriedCount != sleepCount) {
			fTriedCount = sleepCount;
			fTries = 0;
			return true;
		}
		return system_time() >= fNextTry;
	}

	void End(bool isSetUp)
	{
		if (isSetUp || ++fTries == kMaxTries)
			atomic_set(&fDoneCount, fTriedCount);
		else
			fNextTry = system_time() + (kFirstPause << (fTries - 1));
	}

private:
	static const int32		kMaxTries = 5;
	static const bigtime_t	kFirstPause = 1000000;

	int32		fSleepCount;
	int32		fDoneCount;
	int32		fTriedCount;
	int32		fTries;
	bigtime_t	fNextTry;
};


#endif	// I2C_HID_WAKE_SET_UP_H
