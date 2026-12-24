/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The order of a sleep, apart from what each step does, so that
 * scripts/test-sleep-order.sh can test it on any computer.
 *
 * The steps are entered in order. The last one is the sleep itself: its
 * enter() returns after the wake. Then the others are left in reverse
 * order. A step that fails has undone its own work; the ones before it are
 * left, also in reverse order, and no later one is entered. So every step
 * that was entered is left exactly once, whatever happens.
 */
#ifndef _KERNEL_R5_SLEEP_ORDER_H
#define _KERNEL_R5_SLEEP_ORDER_H


#include <SupportDefs.h>


struct r5_sleep_step {
	const char*	name;
	status_t	(*enter)(void* cookie);
	void		(*leave)(void* cookie);
		// NULL when there is nothing to undo
};


/*!	Returns B_OK when every step was entered. Otherwise the error of the
	step that failed, whose index is stored in _failed (-1 for none).
*/
static inline status_t
r5_sleep_run_steps(const r5_sleep_step* steps, int32 count, void* cookie,
	void (*note)(void* cookie, const char* step, bool enter), int32* _failed)
{
	status_t status = B_OK;
	*_failed = -1;

	int32 entered = 0;
	for (; entered < count; entered++) {
		if (note != NULL)
			note(cookie, steps[entered].name, true);
		status = steps[entered].enter(cookie);
		if (status != B_OK) {
			*_failed = entered;
			break;
		}
	}

	for (int32 i = entered - 1; i >= 0; i--) {
		if (steps[i].leave == NULL)
			continue;
		if (note != NULL)
			note(cookie, steps[i].name, false);
		steps[i].leave(cookie);
	}
	return status;
}


// How a processor is stopped. The boot processor asks (kAsked), the other one
// answers (kParked). When the answer takes too long the boot processor takes
// the request back (kCancelled); a processor that comes late sees that and
// goes on with its work instead of halting for ever.
//
// The way back is the same the other way round. The boot processor starts one
// (kStarting) and that one answers when it is through the trampoline
// (kRunning). When that takes too long the boot processor takes the start back
// (kParked) before it tries again. So it never resets a processor that already
// went on with its work, and never takes the answer of an earlier try for one
// of this try.
enum {
	R5_PARK_NONE		= 0,
	R5_PARK_ASKED		= 1,
	R5_PARK_PARKED		= 2,
	R5_PARK_CANCELLED	= 3,
	R5_PARK_RUNNING		= 4,
	R5_PARK_STARTING	= 5
};


/*!	Called on the processor that is to stop. True: it is parked now. */
static inline bool
r5_park_answer(int32* state)
{
	return atomic_test_and_set(state, R5_PARK_PARKED, R5_PARK_ASKED)
		== R5_PARK_ASKED;
}


/*!	Called on the boot processor when the time is up. True: the request was
	taken back. False: the other processor parked just now after all.
*/
static inline bool
r5_park_cancel(int32* state)
{
	return atomic_test_and_set(state, R5_PARK_CANCELLED, R5_PARK_ASKED)
		== R5_PARK_ASKED;
}


/*!	Called on the processor that was started. True: it may go on. False: the
	boot processor gave up waiting and will reset it; it has to halt.
*/
static inline bool
r5_park_start_answer(int32* state)
{
	return atomic_test_and_set(state, R5_PARK_RUNNING, R5_PARK_STARTING)
		== R5_PARK_STARTING;
}


/*!	Called on the boot processor when the time is up. True: the start was
	taken back. False: the other processor runs after all.
*/
static inline bool
r5_park_start_cancel(int32* state)
{
	return atomic_test_and_set(state, R5_PARK_PARKED, R5_PARK_STARTING)
		== R5_PARK_STARTING;
}


/*!	How far the TSC of a processor has to go forward after S3. */
struct r5_tsc_move {
	uint64	target;
		// of the adjustment register
	bool	done;
};


/*!	The new value of the adjustment register, which is \a current now. It is
	the same one when the processor is started a second time: neither the
	register nor the TSC is reset by that.
*/
static inline uint64
r5_tsc_adjust_target(r5_tsc_move* move, uint64 current, uint64 delta)
{
	if (!move->done) {
		move->target = current + delta;
		move->done = true;
	}
	return move->target;
}


#endif	/* _KERNEL_R5_SLEEP_ORDER_H */
