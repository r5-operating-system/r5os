/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5 out-of-memory handling (docs/KERNEL.md, "Out of memory").
 *
 * A page fault that cannot get memory waits a bounded time and tries again
 * instead of panicking. While it waits it asks the out-of-memory killer to
 * close the team with the most committed anonymous memory. A few system
 * teams are never closed; when one of them takes what a close gives back,
 * the killer closes nothing more and the waiting program gets an
 * error. The kernel only records which team it closed;
 * user space (the registrar, then the notification server) tells the person.
 */
#ifndef _KERNEL_R5_OOM_H
#define _KERNEL_R5_OOM_H


#include <OS.h>


struct vm_page_reservation;


#ifdef __cplusplus
extern "C" {
#endif

/* Starts the out-of-memory killer thread. Called once from
   vm_init_post_thread(). */
void r5_oom_init_post_thread(void);

/* Waits until memory may be available again or until deadline (absolute
   system_time()). Asks the killer to act while it waits. Returns B_OK when
   the caller should try again, B_TIMED_OUT at the deadline, or, when
   killable is true, B_INTERRUPTED once the calling thread is being killed,
   and, when failWhenHeld is true, B_NO_MEMORY while the killer has found
   that the memory cannot be freed by closing teams (a protected team took
   what a close gave back, or closing did not help). Must be called without
   locks. */
status_t r5_oom_wait_for_memory(bigtime_t deadline, bool killable,
	bool failWhenHeld);

/* Like vm_page_reserve_pages(), but the wait for free pages ends when the
   calling thread is being killed. Returns B_OK with the pages reserved, or
   B_INTERRUPTED with nothing reserved (reservation->count is 0 then). For a
   page fault that can give up, so a closed team can really exit. */
status_t r5_vm_page_reserve_pages_killable(
	struct vm_page_reservation* reservation, uint32 count, int priority);

/* True when team was closed by the out-of-memory killer. Fills in its name
   (nameSize bytes) and the committed anonymous memory it had (bytes). The
   record stays until 8 newer teams have been closed. */
bool r5_oom_closed_team(team_id team, char* name, size_t nameSize,
	uint64* _memory);

#ifdef __cplusplus
}
#endif


#endif	/* _KERNEL_R5_OOM_H */
