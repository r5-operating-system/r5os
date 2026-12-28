/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Faults in Haiku's kernel changes of December 2026 that R5 does not take over
	(pull request #6329): threads that were never resumed, event queues that are
	closed, and timers that are over. A fault in an event queue shows as a kernel
	panic. Run by scripts/haiku-merge-guest.sh.
*/


#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>

#include <event_queue_defs.h>
#include <syscalls.h>


static int sFailures = 0;


static void
check(bool condition, const char* what)
{
	printf("%s: %s\n", condition ? "PASS" : "FAIL", what);
	fflush(stdout);
	if (!condition)
		sFailures++;
}


static status_t
nothing(void*)
{
	return B_OK;
}


static bool
is_gone(thread_id thread)
{
	for (int i = 0; i < 50; i++) {
		thread_info info;
		if (get_thread_info(thread, &info) != B_OK)
			return true;
		snooze(100000);
	}
	return false;
}


static void
test_threads()
{
	thread_id thread = spawn_thread(nothing, "never resumed",
		B_NORMAL_PRIORITY, NULL);
	thread_info info;
	check(thread >= 0 && get_thread_info(thread, &info) == B_OK
		&& info.state == B_THREAD_SUSPENDED,
		"a new thread is reported as suspended");
	check(kill_thread(thread) == B_OK && is_gone(thread),
		"a thread that was never resumed can be killed");

	thread = spawn_thread(nothing, "resumed", B_NORMAL_PRIORITY, NULL);
	status_t result = B_ERROR;
	check(resume_thread(thread) == B_OK
		&& wait_for_thread(thread, &result) == B_OK && result == B_OK,
		"a thread that is resumed runs");

	pid_t child = fork();
	if (child == 0) {
		spawn_thread(nothing, "never resumed", B_NORMAL_PRIORITY, NULL);
		exit(0);
	}
	pid_t ended = 0;
	for (int i = 0; i < 100 && ended == 0; i++) {
		int status;
		ended = waitpid(child, &status, WNOHANG);
		if (ended == 0)
			snooze(100000);
	}
	check(child > 0 && ended == child,
		"a program with a thread that was never resumed can exit");
	if (child > 0 && ended != child)
		kill(child, SIGKILL);
}


static status_t
select_object(int queue, int32 object, uint16 type, int32 events)
{
	event_wait_info info = {};
	info.object = object;
	info.type = type;
	info.events = events;
	return _kern_event_queue_select(queue, &info, 1);
}


static void
test_event_queues()
{
	bool selected = true;
	bool seen = true;
	for (int i = 0; i < 200; i++) {
		int queue = _kern_event_queue_create(0);
		port_id port = create_port(4, "event queue test");
		sem_id sem = create_sem(1, "event queue test");
		selected &= queue >= 0
			&& select_object(queue, port, B_OBJECT_TYPE_PORT, B_EVENT_READ)
				== B_OK
			&& select_object(queue, sem, B_OBJECT_TYPE_SEMAPHORE,
				B_EVENT_ACQUIRE_SEMAPHORE | B_EVENT_LEVEL_TRIGGERED) == B_OK;

		if (i % 4 == 1) {
			// A level-triggered event is there every time.
			for (int j = 0; j < 2; j++) {
				event_wait_info info = {};
				seen &= _kern_event_queue_wait(queue, &info, 1,
						B_RELATIVE_TIMEOUT, 1000000) == 1
					&& info.object == sem;
			}
		}
		if (i % 4 == 2)
			delete_port(port);
		if (i % 4 == 3) {
			delete_port(port);
			delete_sem(sem);
		}
		// with events that are valid, queued and invalid
		close(queue);
		delete_port(port);
		delete_sem(sem);
	}
	check(selected, "a port and a semaphore can be selected");
	check(seen, "a level-triggered event is seen every time");
	check(true, "event queues with selected objects can be closed");
}


static status_t
semaphore_deleter(void* data)
{
	snooze(200);
	delete_sem(*(sem_id*)data);
	return B_OK;
}


static void
test_vanishing_objects()
{
	// The semaphore goes away while its level-triggered event is taken.
	for (int i = 0; i < 2000; i++) {
		int queue = _kern_event_queue_create(0);
		sem_id sem = create_sem(1, "event queue test");
		select_object(queue, sem, B_OBJECT_TYPE_SEMAPHORE,
			B_EVENT_ACQUIRE_SEMAPHORE | B_EVENT_LEVEL_TRIGGERED);
		thread_id thread = spawn_thread(semaphore_deleter, "deleter",
			B_NORMAL_PRIORITY, &sem);
		resume_thread(thread);
		for (int j = 0; j < 200; j++) {
			event_wait_info info = {};
			ssize_t count = _kern_event_queue_wait(queue, &info, 1,
				B_RELATIVE_TIMEOUT, 0);
			if (count == 1 && (info.events & B_EVENT_INVALID) != 0)
				break;
		}
		status_t result;
		wait_for_thread(thread, &result);
		close(queue);
	}
	check(true, "an object can go away while its event is taken");
}


static volatile sig_atomic_t sAlarms = 0;


static void
alarm_handler(int)
{
	sAlarms = sAlarms + 1;
}


static void
test_timers()
{
	signal(SIGALRM, alarm_handler);
	alarm(1);
	for (int i = 0; i < 30 && sAlarms == 0; i++)
		snooze(100000);
	check(sAlarms == 1, "alarm(1) sends its signal");
	check(alarm(0) == 0, "alarm(0) after that says that nothing was left");

	itimerval timer = {};
	timer.it_value.tv_usec = 100000;
	setitimer(ITIMER_REAL, &timer, NULL);
	snooze(300000);
	itimerval left = {};
	getitimer(ITIMER_REAL, &left);
	check(sAlarms == 2 && left.it_value.tv_sec == 0
		&& left.it_value.tv_usec == 0, "a timer that is over has no time left");

	alarm(100);
	unsigned int seconds = alarm(0);
	check(seconds >= 99 && seconds <= 100,
		"alarm(0) before the end says what was left");
}


int
main()
{
	test_threads();
	test_event_queues();
	test_vanishing_objects();
	test_timers();
	printf("%d failure%s\n", sFailures, sFailures == 1 ? "" : "s");
	return sFailures == 0 ? 0 : 1;
}
