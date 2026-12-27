/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the host tests of xhci.cpp share: the kernel for one thread.
 */
#ifndef USB_HOST_XHCI_HOST_H
#define USB_HOST_XHCI_HOST_H


#define Pipe UHCITestPipe
#define Transfer UHCITestTransfer
#define BusManager UHCITestBusManager
#define Stack UHCITestStack
#define system_time uhci_test_system_time
#include "usb_private.h"
#undef Pipe
#undef Transfer
#undef BusManager
#undef Stack
#undef system_time

#include <new>

#undef TRACE
#undef TRACE_ERROR
#undef TRACE_ALWAYS
#define TRACE(x...)
#define TRACE_ERROR(x...)
#define TRACE_ALWAYS(x...)
#define ASSERT_LOCKED_MUTEX(lock)
#define max_c(a, b) ((a) > (b) ? (a) : (b))
#define B_LENDIAN_TO_HOST_INT32(x) (x)
#define B_LENDIAN_TO_HOST_INT64(x) (x)
#define B_HOST_TO_LENDIAN_INT32(x) (x)
#define B_HOST_TO_LENDIAN_INT64(x) (x)

enum { B_DEV_TOO_LATE = -900, B_NO_INIT = -902 };
#ifndef B_DEV_NOT_READY
#define B_DEV_NOT_READY -901
#endif

#include "DoublyLinkedList.h"
#include "xhci_hardware.h"


static inline status_t
mutex_trylock(mutex* lock)
{
	return mutex_lock(lock);
}


class MutexLocker {
public:
				MutexLocker(mutex& lock) : fLock(&lock), fLocked(false)
					{ Lock(); }
				MutexLocker(mutex* lock, bool locked)
					: fLock(lock), fLocked(locked) { if (!locked) Lock(); }
				MutexLocker(mutex& lock, bool locked)
					: MutexLocker(&lock, locked) {}
				~MutexLocker() { Unlock(); }
	void		Lock() { mutex_lock(fLock); fLocked = true; }
	void		Unlock()
					{ if (fLocked) mutex_unlock(fLock); fLocked = false; }
	bool		IsLocked() const { return fLocked; }
private:
	mutex*		fLock;
	bool		fLocked;
};


#endif	// USB_HOST_XHCI_HOST_H
