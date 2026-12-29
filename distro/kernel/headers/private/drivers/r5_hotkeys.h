/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-FileCopyrightText: 2026 Haiku, Inc. (the key queue, from air/OS's acpi_video)
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_HOTKEYS_H
#define _R5_HOTKEYS_H


/*!	Kernel helpers for drivers whose keys reach the system as firmware
	events instead of keyboard scan codes: ACPI notifications (acpi_video,
	acpi_thinkpad) and WMI events (the wmi driver's HP part).

	R5HotkeyQueue is the keyboard of such a driver. The driver publishes it
	as input/keyboard/<driver>/<n>; the keyboard input_server add-on reads it
	with KB_READ like any other keyboard, and the Shortcuts bindings act on
	the keys (HID usages, (page << 16) | usage, as usb_hid sends them).

	R5KeyboardLight is the level of a keyboard light that the firmware
	changes by itself, published as power/keyboard_light/<driver>/<n>
	(<r5_keyboard_light.h>).

	Header only: each driver compiles its own copy, as hid_shared does.
*/


#include <KernelExport.h>
#include <keyboard_mouse_driver.h>

#include <string.h>

#include <condition_variable.h>
#include <kernel.h>
#include <lock.h>
#include <util/AutoLock.h>

#include <r5_keyboard_light.h>


class R5HotkeyQueue {
public:
	status_t Init(const char* name)
	{
		B_INITIALIZE_SPINLOCK(&fLock);
		fStart = 0;
		fCount = 0;
		fOpenCount = 0;
		fSem = create_sem(0, name);
		return fSem >= 0 ? B_OK : fSem;
	}

	void Uninit()
	{
		delete_sem(fSem);
	}

	// A press and its release. The firmware tells only about the press.
	// Nobody reading: the key is of no use later, and is dropped.
	void Press(uint32 keycode)
	{
		if (atomic_get(&fOpenCount) == 0)
			return;

		bigtime_t now = system_time();
		_Queue(keycode, true, now);
		_Queue(keycode, false, now);
	}

	void Opened()
	{
		atomic_add(&fOpenCount, 1);
	}

	// Wakes a reader, which sees no key and the close.
	void Closed()
	{
		atomic_add(&fOpenCount, -1);
		release_sem_etc(fSem, 1, B_RELEASE_ALL);
	}

	// The device's control hook, for a cookie that knows whether it was
	// closed. It is a keyboard of its own only for these keys: the layout
	// and the lights stay with the real keyboard.
	status_t Control(uint32 op, void* buffer, const bool* closed)
	{
		switch (op) {
			case KB_READ:
			{
				if (!IS_USER_ADDRESS(buffer))
					return B_BAD_ADDRESS;

				raw_key_info info;
				status_t status = _Read(&info, closed);
				if (status != B_OK)
					return status;

				return user_memcpy(buffer, &info, sizeof(info));
			}

			case KB_GET_KEYBOARD_ID:
				return B_NOT_SUPPORTED;

			case KB_SET_LEDS:
			case KB_SET_KEY_REPEATING:
			case KB_SET_KEY_NONREPEATING:
			case KB_SET_KEY_REPEAT_RATE:
			case KB_SET_KEY_REPEAT_DELAY:
			case KB_SET_CONTROL_ALT_DEL_TIMEOUT:
			case KB_CANCEL_CONTROL_ALT_DEL:
			case KB_DELAY_CONTROL_ALT_DEL:
				// nothing that repeats, no lights
				return B_OK;
		}

		return B_DEV_INVALID_IOCTL;
	}

private:
	enum { kQueueSize = 32 };

	void _Queue(uint32 keycode, bool down, bigtime_t when)
	{
		InterruptsSpinLocker locker(fLock);

		if (fCount == kQueueSize) {
			// the oldest press is of no use any more
			fStart = (fStart + 1) % kQueueSize;
			fCount--;
		} else
			release_sem_etc(fSem, 1, B_DO_NOT_RESCHEDULE);

		raw_key_info& info = fQueue[(fStart + fCount) % kQueueSize];
		info.keycode = keycode;
		info.is_keydown = down;
		info.timestamp = when;
		fCount++;
	}

	status_t _Read(raw_key_info* _info, const bool* closed)
	{
		while (true) {
			status_t status = acquire_sem_etc(fSem, 1, B_CAN_INTERRUPT, 0);
			if (status != B_OK)
				return status;

			InterruptsSpinLocker locker(fLock);
			if (fCount > 0) {
				*_info = fQueue[fStart];
				fStart = (fStart + 1) % kQueueSize;
				fCount--;
				return B_OK;
			}
			locker.Unlock();

			if (*closed)
				return B_FILE_ERROR;
		}
	}

	spinlock		fLock;
	raw_key_info	fQueue[kQueueSize];
	uint32			fStart;
	uint32			fCount;
	sem_id			fSem;
	int32			fOpenCount;
};


class R5KeyboardLight {
public:
	status_t Init(const char* name, int32 maximum)
	{
		mutex_init(&fLock, "keyboard light");
		fLevel = 0;
		fMaximum = maximum > 0 ? maximum : 1;
		fChanges = 1;
		fCondition.Init(this, name);
		return B_OK;
	}

	void Uninit()
	{
		MutexLocker locker(fLock);
		fCondition.NotifyAll(B_FILE_ERROR);
		locker.Unlock();
		mutex_destroy(&fLock);
	}

	// From the driver's event handler (not an interrupt).
	void Set(int32 level)
	{
		MutexLocker locker(fLock);
		if (level < 0)
			level = 0;
		if (level > fMaximum)
			level = fMaximum;
		if (level == fLevel && fChanges > 1)
			return;
		fLevel = level;
		fChanges++;
		fCondition.NotifyAll();
	}

	// The device's read hook. *seen is the cookie's last change, 0 at the
	// open: the first read answers at once.
	status_t Read(uint32* seen, void* buffer, size_t* _length,
		const bool* closed)
	{
		if (*_length < sizeof(r5_keyboard_light)) {
			*_length = 0;
			return B_BAD_VALUE;
		}

		MutexLocker locker(fLock);
		while (*seen == fChanges) {
			if (*closed) {
				*_length = 0;
				return B_FILE_ERROR;
			}
			ConditionVariableEntry entry;
			fCondition.Add(&entry);
			locker.Unlock();
			status_t status = entry.Wait(B_CAN_INTERRUPT);
			locker.Lock();
			if (status != B_OK) {
				*_length = 0;
				return status;
			}
		}

		r5_keyboard_light light = { fLevel, fMaximum };
		*seen = fChanges;
		locker.Unlock();

		*_length = sizeof(light);
		if (IS_USER_ADDRESS(buffer))
			return user_memcpy(buffer, &light, sizeof(light));
		memcpy(buffer, &light, sizeof(light));
		return B_OK;
	}

	// Wakes a reader of a cookie that is being closed.
	void Closed()
	{
		MutexLocker locker(fLock);
		fCondition.NotifyAll(B_FILE_ERROR);
	}

private:
	mutex				fLock;
	ConditionVariable	fCondition;
	int32				fLevel;
	int32				fMaximum;
	uint32				fChanges;
};


#endif	// _R5_HOTKEYS_H
