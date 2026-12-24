/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _KERNEL_R5_SLEEP_GATE_H
#define _KERNEL_R5_SLEEP_GATE_H


#include <condition_variable.h>
#include <lock.h>


/*!	Keeps requests away from a device while the computer sleeps.

	A driver goes through the gate around each request. Its suspend hook closes
	the gate, which waits for the requests that are inside, and its resume hook
	opens it. Requests that come in between wait.

	It is not one lock that is held during the sleep: the resume hook can run
	in another thread than the suspend hook, and only the thread that took a
	lock may release it.
	Enter() does not nest.
*/
class R5SleepGate {
public:
	void Init(const char* name)
	{
		rw_lock_init(&fLock, name);
		fOpened.Init(this, "device awake");
		fClosed = false;
	}

	void Uninit()
	{
		rw_lock_destroy(&fLock);
	}

	void Enter()
	{
		while (true) {
			rw_lock_read_lock(&fLock);
			if (!fClosed)
				return;

			ConditionVariableEntry entry;
			fOpened.Add(&entry);
			rw_lock_read_unlock(&fLock);
			entry.Wait();
		}
	}

	void Leave()
	{
		rw_lock_read_unlock(&fLock);
	}

	void Close()
	{
		rw_lock_write_lock(&fLock);
		fClosed = true;
		rw_lock_write_unlock(&fLock);
	}

	void Open()
	{
		rw_lock_write_lock(&fLock);
		fClosed = false;
		rw_lock_write_unlock(&fLock);
		fOpened.NotifyAll();
	}

private:
	rw_lock				fLock;
	ConditionVariable	fOpened;
	bool				fClosed;
};


class R5SleepGateLocker {
public:
	R5SleepGateLocker(R5SleepGate& gate)
		:
		fGate(gate)
	{
		fGate.Enter();
	}

	~R5SleepGateLocker()
	{
		fGate.Leave();
	}

private:
	R5SleepGateLocker(const R5SleepGateLocker&);
	R5SleepGateLocker& operator=(const R5SleepGateLocker&);

	R5SleepGate&		fGate;
};


#endif	// _KERNEL_R5_SLEEP_GATE_H
