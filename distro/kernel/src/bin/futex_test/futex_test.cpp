/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * futex_test: checks r5_futex_wait() and r5_futex_wake() (docs/KERNEL.md,
 * "Futex").
 *
 *   futex_test		runs every check once
 *
 * Every check prints PASS or FAIL; the exit status is the number of FAILs.
 * The waits that should block are bounded by a timeout, so a broken wake
 * makes a check fail instead of hanging the test.
 */


#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>
#include <R5Futex.h>


static const bigtime_t kSettle = 500000;
	// time for spawned threads to reach their wait
static const bigtime_t kGuard = 5000000;
	// timeout of a wait that a wake should end
static const int32 kManyWaiters = 8;

static int sFailures = 0;


/*!	\a result is a status (printed as its message) or, when 0 or more, a
	count.
*/
static void
check(bool ok, const char* what, int32 result)
{
	if (result < 0) {
		printf("%s  %s (%s)\n", ok ? "PASS" : "FAIL", what,
			strerror(result));
	} else {
		printf("%s  %s (%" B_PRId32 ")\n", ok ? "PASS" : "FAIL", what,
			result);
	}
	if (!ok)
		sFailures++;
}


struct waiter_args {
	int32*		address;
	int32		value;
	uint32		flags;
	status_t	result;
	int32*		returned;
};


static status_t
waiter_thread(void* data)
{
	waiter_args* args = (waiter_args*)data;
	args->result = r5_futex_wait(args->address, args->value,
		args->flags | B_RELATIVE_TIMEOUT, kGuard);
	if (args->returned != NULL)
		atomic_add(args->returned, 1);
	return B_OK;
}


static thread_id
start_waiter(waiter_args* args, int32* address, int32 value, uint32 flags,
	int32* returned = NULL)
{
	args->address = address;
	args->value = value;
	args->flags = flags;
	args->result = B_ERROR;
	args->returned = returned;

	thread_id thread = spawn_thread(waiter_thread, "futex waiter",
		B_NORMAL_PRIORITY, args);
	if (thread >= 0)
		resume_thread(thread);
	return thread;
}


static void
join(thread_id thread)
{
	status_t exitValue;
	wait_for_thread(thread, &exitValue);
}


static void
test_no_sleep()
{
	int32 word = 1;
	bigtime_t start = system_time();
	status_t result = r5_futex_wait(&word, 0, 0, 0);
	check(result == B_WOULD_BLOCK && system_time() - start < kSettle,
		"a word that differs returns at once", result);

	result = r5_futex_wait(&word, 1, B_RELATIVE_TIMEOUT, 0);
	check(result == B_TIMED_OUT, "a zero timeout times out", result);

	result = r5_futex_wait(&word, 1, B_ABSOLUTE_TIMEOUT, system_time() - 1000);
	check(result == B_TIMED_OUT, "an absolute timeout in the past times out",
		result);

	start = system_time();
	result = r5_futex_wait(&word, 1, B_RELATIVE_TIMEOUT, 50000);
	bigtime_t waited = system_time() - start;
	check(result == B_TIMED_OUT && waited >= 50000,
		"a 50 ms timeout waits at least 50 ms", result);

	int32 woken = r5_futex_wake(&word, 1, 0);
	check(woken == 0, "a wake without waiters wakes nobody", woken);
}


static void
test_wait_wake()
{
	int32 word = 0;
	waiter_args args;
	thread_id thread = start_waiter(&args, &word, 0, 0);
	snooze(kSettle);

	int32 other = 0;
	int32 woken = r5_futex_wake(&other, 1, 0);
	check(woken == 0, "a wake on another word wakes nobody", woken);

	atomic_set(&word, 1);
	woken = r5_futex_wake(&word, 1, 0);
	join(thread);
	check(woken == 1, "a wake reports one waiter woken", woken);
	check(args.result == B_OK, "the waiter returns B_OK after the wake",
		args.result);
}


static void
test_many_waiters()
{
	int32 word = 0;
	int32 returned = 0;
	waiter_args args[kManyWaiters];
	thread_id threads[kManyWaiters];
	for (int32 i = 0; i < kManyWaiters; i++) {
		threads[i] = start_waiter(&args[i], &word, 0, 0, &returned);
	}
	snooze(kSettle);

	int32 woken = r5_futex_wake(&word, 3, 0);
	snooze(kSettle);
	check(woken == 3 && atomic_get(&returned) == 3,
		"a wake of 3 out of 8 waiters wakes exactly 3", woken);

	atomic_set(&word, 1);
	woken = r5_futex_wake(&word, INT32_MAX, 0);
	for (int32 i = 0; i < kManyWaiters; i++)
		join(threads[i]);
	check(woken == kManyWaiters - 3, "a wake of all wakes the other 5", woken);

	int32 ok = 0;
	for (int32 i = 0; i < kManyWaiters; i++) {
		if (args[i].result == B_OK)
			ok++;
	}
	check(ok == kManyWaiters, "all 8 waiters return B_OK", ok);
}


static void
test_shared()
{
	int32* word;
	area_id area = create_area("futex_test shared", (void**)&word,
		B_ANY_ADDRESS, B_PAGE_SIZE, B_NO_LOCK,
		B_READ_AREA | B_WRITE_AREA | B_CLONEABLE_AREA);
	int32* alias;
	area_id clone = clone_area("futex_test alias", (void**)&alias,
		B_ANY_ADDRESS, B_READ_AREA | B_WRITE_AREA, area);
	if (area < 0 || clone < 0) {
		check(false, "make a shared area and a second mapping",
			area < 0 ? area : clone);
		delete_area(clone);
		delete_area(area);
		return;
	}
	*word = 0;

	waiter_args args;
	thread_id thread = start_waiter(&args, word, 0, R5_FUTEX_SHARED);
	snooze(kSettle);

	int32 woken = r5_futex_wake(alias, 1, 0);
	check(woken == 0, "a private wake does not reach a shared waiter", woken);

	atomic_set(alias, 1);
	woken = r5_futex_wake(alias, 1, R5_FUTEX_SHARED);
	join(thread);
	check(woken == 1 && args.result == B_OK,
		"a shared wake through a second mapping wakes the waiter", woken);

	delete_area(clone);
	delete_area(area);
}


static void
test_bad_arguments()
{
	int32 words[2] = { 0, 0 };
	status_t result = r5_futex_wait(NULL, 0, 0, 0);
	check(result == B_BAD_ADDRESS, "a NULL address", result);

	result = r5_futex_wait((int32*)((addr_t)words + 1), 0, 0, 0);
	check(result == B_BAD_ADDRESS, "an address that is not 4-byte aligned",
		result);

	result = r5_futex_wait((int32*)(addr_t)0xffffffff80000000ULL, 0, 0, 0);
	check(result == B_BAD_ADDRESS, "a kernel address", result);

	int32* gone;
	area_id area = create_area("futex_test gone", (void**)&gone,
		B_ANY_ADDRESS, B_PAGE_SIZE, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA);
	delete_area(area);
	result = r5_futex_wait(gone, 0, B_RELATIVE_TIMEOUT, 1000);
	check(result == B_BAD_ADDRESS, "an unmapped address", result);

	result = r5_futex_wait(gone, 0, R5_FUTEX_SHARED | B_RELATIVE_TIMEOUT,
		1000);
	check(result == B_BAD_ADDRESS, "an unmapped address, shared", result);

	int32 woken = r5_futex_wake(gone, 1, R5_FUTEX_SHARED);
	check(woken == B_BAD_ADDRESS, "a shared wake on an unmapped address",
		woken);

	result = r5_futex_wait(&words[0], 0, B_CAN_INTERRUPT, 0);
	check(result == B_BAD_VALUE, "an unknown wait flag", result);

	result = r5_futex_wait(&words[0], 0,
		B_RELATIVE_TIMEOUT | B_ABSOLUTE_TIMEOUT, 0);
	check(result == B_BAD_VALUE, "a relative and an absolute timeout",
		result);

	woken = r5_futex_wake(&words[0], 0, 0);
	check(woken == B_BAD_VALUE, "a wake of 0 waiters", woken);

	woken = r5_futex_wake(&words[0], 1, B_RELATIVE_TIMEOUT);
	check(woken == B_BAD_VALUE, "an unknown wake flag", woken);
}


static void
signal_handler(int)
{
}


static void
test_interrupt()
{
	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = signal_handler;
	sigemptyset(&action.sa_mask);
	action.sa_flags = 0;
		// no SA_RESTART: the wait returns B_INTERRUPTED
	sigaction(SIGUSR1, &action, NULL);

	int32 word = 0;
	waiter_args args;
	thread_id thread = start_waiter(&args, &word, 0, 0);
	snooze(kSettle);
	send_signal(thread, SIGUSR1);
	join(thread);
	check(args.result == B_INTERRUPTED, "a signal interrupts the wait",
		args.result);

	signal(SIGUSR1, SIG_DFL);
}


static void
test_team_exit(uint32 flags, const char* what)
{
	pid_t child = fork();
	if (child == 0) {
		int32 word = 0;
		r5_futex_wait(&word, 0, flags, 0);
		_exit(0);
	}
	if (child < 0) {
		check(false, what, child);
		return;
	}

	snooze(kSettle);
	kill(child, SIGKILL);
	int status = 0;
	pid_t result = waitpid(child, &status, 0);
	check(result == child && WIFSIGNALED(status), what, B_OK);
}


int
main()
{
	test_no_sleep();
	test_wait_wake();
	test_many_waiters();
	test_shared();
	test_bad_arguments();
	test_interrupt();
	test_team_exit(0, "a team killed while it waits exits");
	test_team_exit(R5_FUTEX_SHARED,
		"a team killed while it waits on a shared word exits");

	printf("%d FAIL\n", sFailures);
	return sFailures;
}
