/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// Eight threads read numbers from a stream, set and ask the locale, and
// compare strings (issue #5620). Before the fix this ended in the debugger
// with a double free in ICUCollateData. Start: scripts/setlocale-race-guest.sh
// The argument is the number of seconds, 20 without one.
// Meanwhile the program forks. Afterwards: names that are kept, newlocale() and
// freelocale() in a loop, one locale in several threads, and the time
// mbrtowc() and strcoll() take.

#include <atomic>
#include <langinfo.h>
#include <locale.h>
#include <OS.h>
#include <sched.h>
#include <sstream>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <wchar.h>


static std::atomic<bool> sStop(false);
static std::atomic<long> sRounds(0);
static std::atomic<long> sFailures(0);


static void
fail(const char* what)
{
	if (sFailures++ < 10)
		printf("FAIL %s\n", what);
}


/*!	All threads set all categories, so a name with "LC_" is a mix. */
static bool
is_whole(const char* name)
{
	return name != NULL && name[0] != '\0' && strstr(name, "LC_") == NULL;
}


static void
read_streams()
{
	while (!sStop) {
		// libstdc++ sets the locale to "C" and back for this.
		std::istringstream stream("3.25 1e3");
		double a = 0;
		double b = 0;
		stream >> a >> b;
		if (a != 3.25 || b != 1000)
			fail("a number read from a stream");
		if (strtod("2.5", NULL) != 2.5)
			fail("strtod()");
		sRounds++;
	}
}


static void
set_locale()
{
	// Both use a point in numbers, so the numbers above stay the same.
	while (!sStop) {
		setlocale(LC_ALL, "en_US.UTF-8");
		if (!is_whole(setlocale(LC_ALL, NULL)))
			fail("the name of the locale");
		setlocale(LC_ALL, "C");
	}
}


static void
compare()
{
	while (!sStop) {
		if (strcoll("alpha", "beta") >= 0)
			fail("strcoll()");
		char key[64];
		strxfrm(key, "alpha", sizeof(key));
		wchar_t wide[16];
		if (mbstowcs(wide, "alpha", 16) != 5)
			fail("mbstowcs()");
	}
}


static void
fork_children(int seconds)
{
	bigtime_t end = system_time() + seconds * 1000000LL;
	for (int i = 0; system_time() < end; i++) {
		pid_t child = i % 2 == 0 ? fork() : vfork();
		if (child == 0) {
			alarm(10);
			bool good = is_whole(setlocale(LC_ALL, NULL))
				&& setlocale(LC_ALL, "en_US.UTF-8") != NULL
				&& strcoll("alpha", "beta") < 0;
			time_t now = 0;
			struct tm tm;
			localtime_r(&now, &tm);
			_exit(good ? 0 : 1);
		}
		int status = -1;
		if (child < 0 || waitpid(child, &status, 0) != child || status != 0)
			fail("the child of fork()");
		usleep(20000);
	}
}


static void
check_names()
{
	const char* name = NULL;
	const char* charset = NULL;
	std::thread([&]() {
		setlocale(LC_ALL, "en_US.UTF-8");
		name = setlocale(LC_CTYPE, NULL);
		charset = nl_langinfo(CODESET);
	}).join();
	setlocale(LC_ALL, "C");
	if (strcmp(name, "en_US.UTF-8") != 0 || strcasecmp(charset, "UTF-8") != 0)
		fail("a name that was kept");
}


/*!	Eight threads are the first to use one "C" locale: strtod_l() makes the
	backend of it.
*/
static void
check_shared_locale()
{
	for (int i = 0; i < 50; i++) {
		locale_t locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
		if (locale == (locale_t)0) {
			fail("newlocale() of the C locale");
			return;
		}
		std::atomic<int> waiting(8);
		std::vector<std::thread> threads;
		for (int j = 0; j < 8; j++) {
			threads.emplace_back([locale, &waiting]() {
				waiting--;
				while (waiting > 0)
					sched_yield();
				if (strtod_l("2.5", NULL, locale) != 2.5)
					fail("strtod_l()");
			});
		}
		for (std::thread& thread : threads)
			thread.join();
		freelocale(locale);
	}
}


static size_t
team_memory()
{
	size_t size = 0;
	ssize_t cookie = 0;
	area_info info;
	while (get_next_area_info(B_CURRENT_TEAM, &cookie, &info) == B_OK)
		size += info.ram_size;
	return size;
}


static void
check_objects()
{
	size_t before = 0;
	for (int i = 0; i < 400; i++) {
		// the first 100 fill the caches of ICU and malloc()
		if (i == 100)
			before = team_memory();
		locale_t locale = newlocale(LC_ALL_MASK, "en_US.UTF-8", (locale_t)0);
		if (locale == (locale_t)0) {
			fail("newlocale()");
			return;
		}
		freelocale(locale);
	}
	ssize_t grown = (ssize_t)(team_memory() - before) / 1024;
	printf("300 locales: %ld KiB more memory\n", (long)grown);
	if (grown > 1024)
		fail("memory of freed locales");
}


static void
many_mbrtowc(int calls)
{
	mbstate_t state;
	memset(&state, 0, sizeof(state));
	wchar_t wide;
	for (int call = 0; call < calls; call++)
		mbrtowc(&wide, "a", 1, &state);
}


static void
many_strcoll(int calls)
{
	static std::atomic<int> sum;
	int before = 0;
	for (int call = 0; call < calls; call++)
		before += strcoll("alpha", "beta") < 0;
	sum += before;
}


static double
measure(void (*function)(int), int count)
{
	static const int kCalls = 1000000;
	std::vector<std::thread> threads;
	bigtime_t start = system_time();
	for (int i = 0; i < count; i++) {
		threads.emplace_back(function, kCalls);
	}
	for (std::thread& thread : threads)
		thread.join();
	return (system_time() - start) * 1000.0 / kCalls;
}


int
main(int argc, char** argv)
{
	int seconds = argc > 1 ? atoi(argv[1]) : 20;
	// A hang ends the program too.
	alarm(seconds + 60);

	std::vector<std::thread> threads;
	for (int i = 0; i < 4; i++)
		threads.emplace_back(&read_streams);
	for (int i = 0; i < 2; i++) {
		threads.emplace_back(&set_locale);
		threads.emplace_back(&compare);
	}

	fork_children(seconds);
	sStop = true;
	for (std::thread& thread : threads)
		thread.join();

	check_names();
	check_shared_locale();
	check_objects();
	setlocale(LC_ALL, "en_US.UTF-8");
	double one = measure(&many_mbrtowc, 1);
	printf("mbrtowc(): %.0f ns with 1 thread, %.0f ns with 8\n", one,
		measure(&many_mbrtowc, 8));
	one = measure(&many_strcoll, 1);
	printf("strcoll(): %.0f ns with 1 thread, %.0f ns with 8\n", one,
		measure(&many_strcoll, 8));

	printf("%s %ld rounds, %ld failures\n",
		sFailures == 0 && sRounds > 0 ? "PASS" : "FAIL", sRounds.load(),
		sFailures.load());
	return sFailures == 0 && sRounds > 0 ? 0 : 1;
}
