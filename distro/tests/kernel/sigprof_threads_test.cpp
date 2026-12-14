// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// setitimer(ITIMER_PROF) and setitimer(ITIMER_VIRTUAL) signal the threads
// that use the CPU (GitHub #3706, Haiku ticket #19828). Four threads spin
// while the main thread waits in pthread_join(); every spinning thread must
// receive SIGPROF (then SIGVTALRM) itself. Before the fix every signal went
// to the main thread.
//
// Each timer is checked twice. First the main thread spins alone: if it gets
// no signal, the timer or the delivery is broken and the thread check says
// nothing. Then four threads spin. The handler counts by thread id
// (find_thread()), so the counts do not depend on thread-local storage
// working inside a signal handler. Every check prints a PASS or FAIL line,
// and "info" lines say where the signals went. The exit status is the number
// of failures.

#include <OS.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>


static const int kThreads = 4;
static const int kWanted = 3;
	// signals each thread should see before it stops spinning
static const bigtime_t kDeadline = 15000000;
	// microseconds of wall time a spinning thread waits at most
static const bigtime_t kControlTime = 3000000;
	// microseconds of wall time the main thread spins alone

static volatile thread_id sIds[kThreads];
static volatile sig_atomic_t sCounts[kThreads];
static volatile thread_id sMainId;
static volatile sig_atomic_t sMainCount;
static volatile sig_atomic_t sOtherCount;
static bigtime_t sCPUTime[kThreads];


static void
handler(int)
{
	thread_id self = find_thread(NULL);
	for (int i = 0; i < kThreads; i++) {
		if (sIds[i] == self) {
			sCounts[i]++;
			return;
		}
	}
	if (self == sMainId)
		sMainCount++;
	else
		sOtherCount++;
}


static void*
spinner(void* data)
{
	int index = (int)(long)data;
	sIds[index] = find_thread(NULL);
	bigtime_t start = system_time();
	volatile unsigned long work = 0;
	while (sCounts[index] < kWanted && system_time() - start < kDeadline)
		work++;

	thread_info info;
	if (get_thread_info(find_thread(NULL), &info) == B_OK)
		sCPUTime[index] = info.user_time + info.kernel_time;
	return NULL;
}


static void
reset_counts()
{
	for (int i = 0; i < kThreads; i++) {
		sIds[i] = -1;
		sCounts[i] = 0;
		sCPUTime[i] = 0;
	}
	sMainCount = 0;
	sOtherCount = 0;
}


static bool
arm(int which, bigtime_t interval)
{
	struct itimerval timer;
	memset(&timer, 0, sizeof(timer));
	timer.it_interval.tv_usec = interval;
	timer.it_value.tv_usec = interval;
	return setitimer(which, &timer, NULL) == 0;
}


static int
run(int which, int signal, const char* name)
{
	reset_counts();
	sMainId = find_thread(NULL);

	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = handler;
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_RESTART;
	if (sigaction(signal, &action, NULL) != 0) {
		printf("FAIL %s: sigaction\n", name);
		return 1;
	}

	sigset_t blocked;
	sigemptyset(&blocked);
	pthread_sigmask(SIG_SETMASK, NULL, &blocked);
	if (sigismember(&blocked, signal)) {
		printf("FAIL %s: the main thread blocks the signal\n", name);
		return 1;
	}

	if (!arm(which, 10000)) {
		printf("FAIL %s: setitimer\n", name);
		return 1;
	}

	int failures = 0;

	// control: the main thread spins alone
	bigtime_t start = system_time();
	volatile unsigned long work = 0;
	while (sMainCount < kWanted && system_time() - start < kControlTime)
		work++;
	struct itimerval left;
	memset(&left, 0, sizeof(left));
	getitimer(which, &left);
	bool controlOk = sMainCount >= 1;
	printf("%s %s: the main thread spinning alone got %d signal(s) in %d ms"
		" (timer interval now %d us)\n", controlOk ? "PASS" : "FAIL", name,
		(int)sMainCount, (int)((system_time() - start) / 1000),
		(int)left.it_interval.tv_usec);
	if (!controlOk)
		failures++;

	// the real check: four threads spin, the main thread waits
	sMainCount = 0;
	sOtherCount = 0;
	pthread_t threads[kThreads];
	int started = 0;
	for (; started < kThreads; started++) {
		if (pthread_create(&threads[started], NULL, spinner,
				(void*)(long)started) != 0)
			break;
	}
	for (int i = 0; i < started; i++)
		pthread_join(threads[i], NULL);

	arm(which, 0);
	action.sa_handler = SIG_IGN;
	sigaction(signal, &action, NULL);

	if (started != kThreads) {
		printf("FAIL %s: only %d threads started\n", name, started);
		failures++;
	}
	int total = sMainCount + sOtherCount;
	for (int i = 0; i < started; i++) {
		bool ok = sCounts[i] >= 1;
		total += sCounts[i];
		printf("%s %s: spinning thread %d got %d signal(s), used %d ms CPU\n",
			ok ? "PASS" : "FAIL", name, i, (int)sCounts[i],
			(int)(sCPUTime[i] / 1000));
		if (!ok)
			failures++;
	}
	printf("info %s: the waiting main thread got %d, other threads %d,"
		" all %d signal(s)\n", name, (int)sMainCount, (int)sOtherCount, total);
	return failures;
}


int
main()
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int failures = run(ITIMER_PROF, SIGPROF, "ITIMER_PROF");
	failures += run(ITIMER_VIRTUAL, SIGVTALRM, "ITIMER_VIRTUAL");
	printf("sigprof_threads_test: %d failure(s)\n", failures);
	return failures;
}
