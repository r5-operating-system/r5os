/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sets the clock while timers with an absolute time on that clock are set and
 * go off on the other processors (#6351). Before the repair two processors
 * could wait for each other for ever. Setting the clock needs an
 * administrator: run it with sudo, on two or more processors. It takes 20
 * seconds; the clock is put back at the end.
 *
 *	timer_clock_test [seconds]
 */


#include <OS.h>

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>


static const int kTimerThreads = 4;
static const int kTimersPerThread = 8;

static volatile bool sStop = false;
static int32 sSet = 0;
static int32 sFired = 0;
static int32 sErrors = 0;


static void
signal_hook(int)
{
	atomic_add(&sFired, 1);
}


static timespec
real_time_in(int64 nanoseconds)
{
	timespec time;
	clock_gettime(CLOCK_REALTIME, &time);
	nanoseconds += time.tv_nsec;
	time.tv_sec += nanoseconds / 1000000000;
	time.tv_nsec = nanoseconds % 1000000000;
	return time;
}


static status_t
timer_thread(void* data)
{
	unsigned int seed = (unsigned int)(addr_t)data;
	timer_t timers[kTimersPerThread];
	for (int i = 0; i < kTimersPerThread; i++) {
		sigevent event;
		memset(&event, 0, sizeof(event));
		event.sigev_notify = SIGEV_SIGNAL;
		event.sigev_signo = SIGUSR1;
		if (timer_create(CLOCK_REALTIME, &event, &timers[i]) != 0) {
			atomic_add(&sErrors, 1);
			return errno;
		}
	}

	while (!sStop) {
		itimerspec spec;
		memset(&spec, 0, sizeof(spec));
		// it goes off now, or soon, or again and again
		spec.it_value = real_time_in(rand_r(&seed) % 300000);
		if (rand_r(&seed) % 4 == 0)
			spec.it_interval.tv_nsec = 100000;
		if (timer_settime(timers[rand_r(&seed) % kTimersPerThread],
				TIMER_ABSTIME, &spec, NULL) != 0) {
			atomic_add(&sErrors, 1);
		}
		atomic_add(&sSet, 1);
	}

	for (int i = 0; i < kTimersPerThread; i++)
		timer_delete(timers[i]);
	return B_OK;
}


/*!	A timer that is set for 10 seconds ahead has to go off at once when the
	clock is set past it.
*/
static bool
clock_set_past_timer_works()
{
	signal(SIGUSR2, &signal_hook);
	sigevent event;
	memset(&event, 0, sizeof(event));
	event.sigev_notify = SIGEV_SIGNAL;
	event.sigev_signo = SIGUSR2;
	timer_t timer;
	if (timer_create(CLOCK_REALTIME, &event, &timer) != 0)
		return false;

	itimerspec spec;
	memset(&spec, 0, sizeof(spec));
	spec.it_value = real_time_in(10000000000LL);
	const int32 before = atomic_get(&sFired);
	if (timer_settime(timer, TIMER_ABSTIME, &spec, NULL) != 0)
		return false;
	snooze(200000);
	const bool isEarly = atomic_get(&sFired) != before;

	set_real_time_clock(real_time_clock() + 20);
	snooze(200000);
	const bool hasFired = atomic_get(&sFired) != before;
	set_real_time_clock(real_time_clock() - 20);
	timer_delete(timer);
	return !isEarly && hasFired;
}


int
main(int argc, char** argv)
{
	const int seconds = argc > 1 ? atoi(argv[1]) : 20;
	if (geteuid() != 0) {
		printf("SKIP: setting the clock needs an administrator\n");
		return 2;
	}

	int failures = 0;
	const bool works = clock_set_past_timer_works();
	printf("%s: a timer goes off when the clock is set past it\n",
		works ? "PASS" : "FAIL");
	fflush(stdout);
	if (!works)
		failures++;

	signal(SIGUSR1, &signal_hook);
	thread_id threads[kTimerThreads];
	for (int i = 0; i < kTimerThreads; i++) {
		threads[i] = spawn_thread(&timer_thread, "timers",
			B_NORMAL_PRIORITY, (void*)(addr_t)(i + 1));
		resume_thread(threads[i]);
	}

	const uint32 startClock = real_time_clock();
	const bigtime_t start = system_time();
	int32 changes = 0;
	while (system_time() - start < (bigtime_t)seconds * 1000000) {
		set_real_time_clock(real_time_clock() + (changes % 2 == 0 ? 2 : -2));
		changes++;
	}
	sStop = true;
	for (int i = 0; i < kTimerThreads; i++) {
		status_t result;
		while (wait_for_thread(threads[i], &result) == B_INTERRUPTED) {
			// by a signal of a timer
		}
	}
	set_real_time_clock(startClock + (system_time() - start) / 1000000);

	printf("info: %" B_PRId32 " clock changes, %" B_PRId32 " timers set, %"
		B_PRId32 " went off\n", changes, sSet, sFired);
	const bool passed = sErrors == 0 && sSet > 1000 && sFired > 1000;
	printf("%s: setting the clock and timers go on together\n",
		passed ? "PASS" : "FAIL");
	if (!passed)
		failures++;
	printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
	return failures == 0 ? 0 : 1;
}
