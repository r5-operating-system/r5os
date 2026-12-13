// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// setitimer(ITIMER_PROF) and setitimer(ITIMER_VIRTUAL) signal the threads
// that use the CPU (GitHub #3706, Haiku ticket #19828). Four threads spin
// while the main thread waits in pthread_join(); every spinning thread must
// receive SIGPROF (then SIGVTALRM) itself. Before the fix every signal went
// to the main thread. Prints one PASS or FAIL line per check; the exit
// status is the number of failures.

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

static volatile sig_atomic_t sCounts[kThreads];
static volatile sig_atomic_t sMainCount;
static __thread int sIndex = -1;


static void
handler(int)
{
	if (sIndex >= 0)
		sCounts[sIndex]++;
	else
		sMainCount++;
}


static void*
spinner(void* data)
{
	sIndex = (int)(long)data;
	bigtime_t start = system_time();
	volatile unsigned long work = 0;
	while (sCounts[sIndex] < kWanted && system_time() - start < kDeadline)
		work++;
	return NULL;
}


static int
run(int which, int signal, const char* name)
{
	memset((void*)sCounts, 0, sizeof(sCounts));
	sMainCount = 0;

	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = handler;
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_RESTART;
	if (sigaction(signal, &action, NULL) != 0) {
		printf("FAIL %s: sigaction\n", name);
		return 1;
	}

	struct itimerval timer;
	memset(&timer, 0, sizeof(timer));
	timer.it_interval.tv_usec = 10000;
	timer.it_value.tv_usec = 10000;
	if (setitimer(which, &timer, NULL) != 0) {
		printf("FAIL %s: setitimer\n", name);
		return 1;
	}

	pthread_t threads[kThreads];
	int started = 0;
	for (; started < kThreads; started++) {
		if (pthread_create(&threads[started], NULL, spinner,
				(void*)(long)started) != 0)
			break;
	}
	for (int i = 0; i < started; i++)
		pthread_join(threads[i], NULL);

	memset(&timer, 0, sizeof(timer));
	setitimer(which, &timer, NULL);
	action.sa_handler = SIG_IGN;
	sigaction(signal, &action, NULL);

	int failures = 0;
	if (started != kThreads) {
		printf("FAIL %s: only %d threads started\n", name, started);
		failures++;
	}
	for (int i = 0; i < started; i++) {
		bool ok = sCounts[i] >= 1;
		printf("%s %s: spinning thread %d got %d signal(s)\n",
			ok ? "PASS" : "FAIL", name, i, (int)sCounts[i]);
		if (!ok)
			failures++;
	}
	printf("info %s: the waiting main thread got %d signal(s)\n", name,
		(int)sMainCount);
	return failures;
}


int
main()
{
	int failures = run(ITIMER_PROF, SIGPROF, "ITIMER_PROF");
	failures += run(ITIMER_VIRTUAL, SIGVTALRM, "ITIMER_VIRTUAL");
	printf("sigprof_threads_test: %d failure(s)\n", failures);
	return failures;
}
