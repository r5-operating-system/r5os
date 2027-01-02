// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef HDA_HOST_AUTO_LOCK_H
#define HDA_HOST_AUTO_LOCK_H

#include <lock.h>

template<status_t (*Take)(rw_lock*), void (*Give)(rw_lock*)>
class HostLocker {
public:
	HostLocker(rw_lock& lock) : fLock(&lock) { Take(fLock); }
	~HostLocker() { Unlock(); }
	void Unlock()
	{
		if (fLock != NULL)
			Give(fLock);
		fLock = NULL;
	}
private:
	rw_lock* fLock;
};

typedef HostLocker<&rw_lock_read_lock, &rw_lock_read_unlock> ReadLocker;
typedef HostLocker<&rw_lock_write_lock, &rw_lock_write_unlock> WriteLocker;

#endif
