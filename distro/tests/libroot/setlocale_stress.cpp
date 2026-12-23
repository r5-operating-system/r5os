/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// Eight threads read numbers from a stream, set and ask the locale, and
// compare strings (issue #5620). Before the fix this ended in the debugger
// with a double free in ICUCollateData. Start: scripts/setlocale-race-guest.sh
// The argument is the number of seconds, 20 without one.

#include <atomic>
#include <locale.h>
#include <sstream>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>


static std::atomic<bool> sStop(false);
static std::atomic<long> sRounds(0);
static std::atomic<long> sFailures(0);


static void
fail(const char* what)
{
	if (sFailures++ < 10)
		printf("FAIL %s\n", what);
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
		const char* name = setlocale(LC_ALL, NULL);
		if (name == NULL || name[0] == '\0' || strlen(name) > 600)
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


int
main(int argc, char** argv)
{
	int seconds = argc > 1 ? atoi(argv[1]) : 20;
	// A hang ends the program too.
	alarm(seconds + 30);

	std::vector<std::thread> threads;
	for (int i = 0; i < 4; i++)
		threads.emplace_back(&read_streams);
	for (int i = 0; i < 2; i++) {
		threads.emplace_back(&set_locale);
		threads.emplace_back(&compare);
	}

	sleep(seconds);
	sStop = true;
	for (std::thread& thread : threads)
		thread.join();
	printf("%s %ld rounds, %ld failures\n",
		sFailures == 0 && sRounds > 0 ? "PASS" : "FAIL", sRounds.load(),
		sFailures.load());
	return sFailures == 0 && sRounds > 0 ? 0 : 1;
}
