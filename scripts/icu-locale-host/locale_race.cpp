// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// setlocale() from several threads (issue #5620), with libroot's own
// setlocale.cpp, locale_t.cpp and LocaleBackend.cpp and the add-on's backend,
// on a stand-in for ICU. Start: scripts/test-setlocale-race.sh
//
//   locale_race <test>     race, fork, names, objects, shared, memory or speed

#include <algorithm>
#include <atomic>
#include <langinfo.h>
#include <locale.h>
#include <new>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <vector>

#include "HostData.h"
#include "LocaleInternal.h"

using namespace BPrivate::Libroot;


static const char* const kEnglish = "en_US.utf-8";
static const char* const kMixed = "LC_COLLATE=en_US.utf-8;"
	"LC_CTYPE=de_DE.ISO8859-1;LC_MESSAGES=en_US.utf-8;"
	"LC_MONETARY=de_DE.ISO8859-1;LC_NUMERIC=POSIX;LC_TIME=en_US.utf-8";

static std::atomic<bool> sStop;
static std::atomic<long> sSets, sCompares;

std::atomic<int> gConverters;


// #pragma mark - what the files need


static void ask_locale() { setlocale(LC_ALL, NULL); }
void (*gAskLocale)() = &ask_locale;

extern "C" LocaleBackend* CreateInstance();
extern "C" void DestroyInstance(LocaleBackend*);
// (not in the files from before the fix)
extern "C" void LocaleAddOnFork(int) __attribute__((weak));
extern "C" void __locale_before_fork() __attribute__((weak));
extern "C" void __locale_after_fork_parent() __attribute__((weak));
extern "C" void __locale_after_fork_child() __attribute__((weak));

extern "C" void* dlopen(const char*, int) { return (void*)&sStop; }
extern "C" int dlclose(void*) { return 0; }

extern "C" void*
dlsym(void*, const char* name)
{
	if (strcmp(name, "CreateInstance") == 0)
		return (void*)&CreateInstance;
	if (strcmp(name, "DestroyInstance") == 0)
		return (void*)&DestroyInstance;
	return (void*)&LocaleAddOnFork;
}


// The allocation that fails, counted down in the thread that asks for it.
static thread_local int sFailAt = -1;


static bool
allocation_fails()
{
	return sFailAt >= 0 && sFailAt-- == 0;
}


extern "C" void*
host_malloc(size_t size)
{
	return allocation_fails() ? NULL : (malloc)(size);
}


void*
operator new(size_t size, const std::nothrow_t&) noexcept
{
	return allocation_fails() ? NULL : ::operator new(size);
}


namespace BPrivate {
namespace Libroot {

status_t GetLocalesFromEnvironment(int, const char**) { return B_OK; }

ThreadLocale*
GetCurrentThreadLocale()
{
	static thread_local ThreadLocale sLocale;
	return &sLocale;
}

LocaleCtypeDataBridge::LocaleCtypeDataBridge(bool)
	: posixClassInfo(NULL), posixToLowerMap(NULL), posixToUpperMap(NULL) {}
LocaleMessagesDataBridge::LocaleMessagesDataBridge() : posixLanginfo(NULL) {}
LocaleMonetaryDataBridge::LocaleMonetaryDataBridge() : posixLocaleConv(NULL) {}
LocaleNumericDataBridge::LocaleNumericDataBridge(bool) : posixLocaleConv(NULL)
	{}
LocaleNumericDataBridge::~LocaleNumericDataBridge() {}
LocaleTimeDataBridge::LocaleTimeDataBridge() : posixLCTimeInfo(NULL) {}
TimeConversionDataBridge::TimeConversionDataBridge(bool) {}
LocaleDataBridge::LocaleDataBridge(bool global) : ctypeDataBridge(global),
	numericDataBridge(global), timeConversionDataBridge(global),
	posixLanginfo(NULL) {}
void LocaleDataBridge::ApplyToCurrentThread() {}

}
}


// #pragma mark - tests


static void
fail(const char* what, const char* detail = "")
{
	fprintf(stderr, "FAIL %s %s\n", what, detail != NULL ? detail : "NULL");
	_exit(1);
}


/*!	The only names that are ever set as a whole; anything else was read while
	another thread was halfway.
*/
static void
check_name(const char* name)
{
	if (name == NULL || (strcmp(name, "POSIX") != 0
			&& strcmp(name, kEnglish) != 0 && strcmp(name, kMixed) != 0)) {
		fail("torn locale name", name);
	}
}


static void
compare()
{
	int result = 0;
	char key[32];
	size_t size;
	wchar_t wide[32];
	if (gGlobalLocaleBackend->Strcoll("alpha", "beta", result) != B_OK
		|| result >= 0) {
		fail("strcoll()");
	}
	gGlobalLocaleBackend->Strxfrm(key, "alpha", sizeof(key), size);
	gGlobalLocaleBackend->Wcscoll(L"alpha", L"beta", result);
	gGlobalLocaleBackend->Wcsxfrm(wide, L"alpha", 32, size);
}


static void
set_locales()
{
	while (!sStop) {
		// std::__convert_to_v() of libstdc++'s generic locale model
		char* old = setlocale(LC_ALL, NULL);
		check_name(old);
		char* saved = strdup(old);
		setlocale(LC_ALL, "C");
		strtod("3.25", NULL);
		setlocale(LC_ALL, saved);
		free(saved);
		// Others restore "C" they saw; go back, as a program that uses a
		// locale would start.
		setlocale(LC_ALL, sSets % 2 == 0 ? kEnglish : kMixed);
		sSets++;
	}
}


static void
compare_strings()
{
	while (!sStop) {
		compare();
		wchar_t wide;
		size_t length;
		gGlobalLocaleBackend->MultibyteToWchar(&wide, "a", 1, NULL, length);
		locale_t copy = duplocale(LC_GLOBAL_LOCALE);
		check_name(getlocalename_l(LC_ALL, copy));
		freelocale(copy);
		sCompares++;
	}
}


static void
run_threads(void (*during)())
{
	std::vector<std::thread> threads;
	for (int i = 0; i < 4; i++) {
		threads.emplace_back(&set_locales);
		if (i % 2 == 0)
			threads.emplace_back(&compare_strings);
	}
	during();
	sStop = true;
	for (std::thread& thread : threads)
		thread.join();
}


static void
fork_children()
{
	for (int i = 0; i < 300; i++) {
		if (__locale_before_fork != NULL)
			__locale_before_fork();
		pid_t child = fork();
		if (child == 0) {
			alarm(5);
			if (__locale_after_fork_child != NULL)
				__locale_after_fork_child();
			// All categories have to belong together, and the locks be free.
			check_name(setlocale(LC_ALL, NULL));
			if (setlocale(LC_ALL, kMixed) == NULL)
				fail("setlocale() in the child");
			check_name(setlocale(LC_ALL, NULL));
			compare();
			_exit(0);
		}
		if (__locale_after_fork_parent != NULL)
			__locale_after_fork_parent();
		int status = -1;
		waitpid(child, &status, 0);
		if (WIFSIGNALED(status))
			fail("the child ended with", strsignal(WTERMSIG(status)));
		if (status != 0)
			fail("the child");
	}
}


static void
test_names()
{
	// Kept by a library, used after the thread that asked has ended and after
	// the locale has changed (iconv's localcharset.c does this).
	const char* names[4] = {};
	std::thread([&names]() {
		names[0] = setlocale(LC_ALL, kMixed);
		names[1] = setlocale(LC_ALL, NULL);
		names[2] = setlocale(LC_CTYPE, NULL);
		names[3] = gGlobalLocaleBackend->GetLanginfo(CODESET);
	}).join();
	setlocale(LC_ALL, "C");
	if (strcmp(names[0], kMixed) != 0 || strcmp(names[1], kMixed) != 0)
		fail("the name of all categories", names[1]);
	if (strcmp(names[2], "de_DE.ISO8859-1") != 0)
		fail("the name of a category", names[2]);
	if (strcmp(names[3], "ISO8859-1") != 0)
		fail("the charset", names[3]);
	if (setlocale(LC_ALL, names[1]) == NULL)
		fail("setting the name again");
}


static void
test_objects()
{
	int before = gConverters;
	for (int i = 0; i < 1000; i++) {
		locale_t locale = newlocale(LC_ALL_MASK, kEnglish, (locale_t)0);
		// another thread uses it, and ends before or after freelocale()
		std::atomic<bool> used(false);
		std::thread thread([locale, &used]() {
			wchar_t wide;
			size_t length;
			((LocaleBackendData*)locale)->backend->MultibyteToWchar(&wide, "a",
				1, NULL, length);
			used = true;
		});
		while (!used)
			std::this_thread::yield();
		freelocale(locale);
		thread.join();
	}
	int left = gConverters - before;
	if (left != 0) {
		char text[64];
		snprintf(text, sizeof(text), "%d after 1000 locales", left);
		fail("converters left:", text);
	}
}


/*!	Several threads are the first to use one "C" locale: strtod_l() makes the
	backend of it.
*/
static void
test_shared()
{
	int before = gConverters;
	for (int i = 0; i < 300; i++) {
		locale_t locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
		std::atomic<int> waiting(8);
		std::vector<std::thread> threads;
		for (int j = 0; j < 8; j++) {
			threads.emplace_back([locale, &waiting]() {
				waiting--;
				while (waiting > 0)
					std::this_thread::yield();
				if (strtod_l("2.5", NULL, locale) != 2.5)
					fail("strtod_l()");
				if (uselocale(locale) != LC_GLOBAL_LOCALE)
					fail("uselocale()");
				int result;
				if (GetCurrentLocaleBackend()->Strcoll("a", "b", result)
						!= B_OK || result >= 0) {
					fail("strcoll() in a shared locale");
				}
				check_name(getlocalename_l(LC_ALL, locale));
				freelocale(duplocale(locale));
				uselocale(LC_GLOBAL_LOCALE);
			});
		}
		for (std::thread& thread : threads)
			thread.join();
		freelocale(locale);
	}
	if (gConverters != before)
		fail("converters left after shared locales");

	// no memory for the backend or its data: an error, and it can be tried
	// again and freed
	locale_t locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
	for (int at = 0;; at++) {
		sFailAt = at;
		locale_t old = uselocale(locale);
		bool failed = sFailAt < 0;
		int error = errno;
		sFailAt = -1;
		if (old == (locale_t)0 && error != ENOMEM && error != B_NO_MEMORY)
			fail("the error of uselocale()");
		if (old == (locale_t)0 && uselocale((locale_t)0) != LC_GLOBAL_LOCALE)
			fail("a failed uselocale() changed the locale");
		if (!failed)
			break;
		uselocale(LC_GLOBAL_LOCALE);
	}
	uselocale(LC_GLOBAL_LOCALE);
	freelocale(locale);
}


static void
test_memory()
{
	const char* const locales[] = { kEnglish, kMixed, "C", "de_DE.ISO8859-1",
		"fr_FR.utf-8" };
	int failures = 0;
	for (const char* locale : locales) {
		// a fresh thread has no converter yet
		std::thread([locale, &failures]() {
			for (int at = 0; at < 100; at++) {
				sFailAt = at;
				setlocale(LC_ALL, locale);
				bool failed = sFailAt < 0;
				sFailAt = 0;
				const char* name = setlocale(LC_ALL, NULL);
				sFailAt = -1;
				if (name == NULL)
					fail("no name when memory has run out");
				compare();

				sFailAt = at;
				locale_t copy = duplocale(LC_GLOBAL_LOCALE);
				failed |= sFailAt < 0;
				sFailAt = -1;
				if (copy != (locale_t)0) {
					if (strcmp(getlocalename_l(LC_ALL, copy),
							setlocale(LC_ALL, NULL)) != 0) {
						fail("duplocale() is not a copy");
					}
					freelocale(copy);
				}
				if (!failed)
					break;
				failures++;
			}
		}).join();
		if (setlocale(LC_ALL, locale) == NULL)
			fail("setlocale() with memory", locale);
	}
	if (failures < 20)
		fail("too few allocations failed");
	printf("%d failed allocations. ", failures);
}


static void
one_mbrtowc()
{
	wchar_t wide;
	size_t length;
	gGlobalLocaleBackend->MultibyteToWchar(&wide, "a", 1, NULL, length);
}


static void
one_strcoll()
{
	int result;
	gGlobalLocaleBackend->Strcoll("alpha", "beta", result);
}


static double
measure_once(void (*function)(), int count)
{
	static const long kCalls = 1000000;
	std::vector<std::thread> threads;
	timespec start, end;
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (int i = 0; i < count; i++) {
		threads.emplace_back([function]() {
			for (long call = 0; call < kCalls; call++)
				function();
		});
	}
	for (std::thread& thread : threads)
		thread.join();
	clock_gettime(CLOCK_MONOTONIC, &end);
	return ((end.tv_sec - start.tv_sec) * 1e9 + end.tv_nsec - start.tv_nsec)
		/ kCalls;
}


/*!	The best of ten: something else on the computer only makes it slower. */
static double
measure(void (*function)(), int count)
{
	double best = 1e9;
	for (int i = 0; i < 10; i++)
		best = std::min(best, measure_once(function, count));
	return best;
}


int
main(int argc, char** argv)
{
	const char* test = argc > 1 ? argv[1] : "race";
	// A hang is a failure too, not a test that never ends.
	alarm(40);
	if (setlocale(LC_ALL, kEnglish) == NULL)
		fail("setlocale()");

	if (strcmp(test, "race") == 0)
		run_threads([]() { usleep(3000000); });
	else if (strcmp(test, "fork") == 0)
		run_threads(&fork_children);
	else if (strcmp(test, "names") == 0)
		test_names();
	else if (strcmp(test, "objects") == 0)
		test_objects();
	else if (strcmp(test, "shared") == 0)
		test_shared();
	else if (strcmp(test, "memory") == 0)
		test_memory();
	else if (strcmp(test, "speed") == 0) {
		// printf() before the next call: the order of arguments is not fixed
		printf("ns with 1 and 8 threads: mbrtowc() %.1f", measure(one_mbrtowc, 1));
		printf(" %.1f,", measure(one_mbrtowc, 8));
		printf(" strcoll() %.1f", measure(one_strcoll, 1));
		printf(" %.1f,", measure(one_strcoll, 8));
		setlocale(LC_ALL, "C");
		printf(" in the C locale %.1f", measure(one_strcoll, 1));
		printf(" %.1f\n", measure(one_strcoll, 8));
	} else
		fail("no such test:", test);

	printf("PASS %s, %ld sets, %ld comparisons\n", test, sSets.load(),
		sCompares.load());
	return 0;
}
