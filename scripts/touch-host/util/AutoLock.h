/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in: the test has one thread.
 */
#ifndef TOUCH_HOST_AUTO_LOCK_H
#define TOUCH_HOST_AUTO_LOCK_H


typedef int spinlock;
#define B_INITIALIZE_SPINLOCK(lock)	(*(lock) = 0)


class InterruptsSpinLocker {
public:
	InterruptsSpinLocker(spinlock& lock) { (void)lock; }
	~InterruptsSpinLocker() {}
};


#endif	// TOUCH_HOST_AUTO_LOCK_H
