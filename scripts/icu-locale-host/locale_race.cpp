// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Several threads read numbers the way libstdc++ does (setlocale(LC_ALL, "C"),
// strtod(), setlocale() back) while others compare strings (issue #5620).
// libroot's own setlocale.cpp, ICUCategoryData.cpp and ICUCollateData.cpp, on
// a stand-in for ICU. Start: scripts/test-setlocale-race.sh

#include <atomic>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <vector>

#include <LocaleBackend.h>
#include "ICUCollateData.h"

using namespace BPrivate::Libroot;


static pthread_key_t sKey;
static ICUCollateData* sData;
static LocaleBackend sBackend;
static thread_local char sName[128];
static std::atomic<bool> sStop;
static std::atomic<long> sSets, sCompares;

LocaleBackend* BPrivate::Libroot::gGlobalLocaleBackend = &sBackend;


static void ask_locale() { host_getlocalename(LC_ALL); }
void (*gAskLocale)() = &ask_locale;


status_t
BPrivate::Libroot::GetLocalesFromEnvironment(int, const char**)
{
	return B_OK;
}


extern "C" const char*
host_getlocalename(int category)
{
	return sBackend.SetLocale(category, NULL);
}


const char*
LocaleBackend::SetLocale(int, const char* name)
{
	if (name == NULL) {
#ifdef BEFORE_5620
		return sData->PosixLocaleName();
#else
		sData->CopyPosixLocaleName(sName, sizeof(sName));
		return sName;
#endif
	}
	if (strcmp(name, "C") == 0 || strcmp(name, "POSIX") == 0) {
		sData->SetToPosix();
		return "POSIX";
	}
	Locale locale(name);
	return sData->SetTo(locale, name) == B_OK ? name : NULL;
}


static void
read_numbers()
{
	while (!sStop) {
		// std::__convert_to_v() of libstdc++'s generic locale model
		char* old = setlocale(LC_ALL, NULL);
		if (strcmp(old, "POSIX") != 0 && strcmp(old, "en_US.utf-8") != 0) {
			fprintf(stderr, "FAIL torn locale name \"%s\"\n", old);
			_exit(1);
		}
		char* saved = strdup(old);
		setlocale(LC_ALL, "C");
		strtod("3.25", NULL);
		setlocale(LC_ALL, saved);
		free(saved);
		// Others restore "C" they saw; go back, as a program that uses a
		// locale would start.
		setlocale(LC_ALL, "en_US.utf-8");
		sSets++;
	}
}


static void
compare_strings()
{
	while (!sStop) {
		int result;
		char key[32];
		size_t size;
		wchar_t wide[32];
		sData->Strcoll("alpha", "beta", result);
		sData->Strxfrm(key, "alpha", sizeof(key), size);
		sData->Wcscoll(L"alpha", L"beta", result);
		sData->Wcsxfrm(wide, L"alpha", 32, size);
		sCompares++;
	}
}


static void
delete_value(void* value)
{
	delete static_cast<ICUThreadLocalStorageValue*>(value);
}


int
main(int argc, char** argv)
{
	double seconds = argc > 1 ? atof(argv[1]) : 3;
	// A hang is a failure too, not a test that never ends.
	alarm((unsigned)seconds + 20);
	pthread_key_create(&sKey, &delete_value);
	sData = new ICUCollateData(sKey);
	sData->SetToPosix();
	setlocale(LC_ALL, "en_US.utf-8");

	std::vector<std::thread> threads;
	for (int i = 0; i < 4; i++) {
		threads.emplace_back(&read_numbers);
		if (i % 2 == 0)
			threads.emplace_back(&compare_strings);
	}
	usleep((useconds_t)(seconds * 1000000));
	sStop = true;
	for (std::thread& thread : threads)
		thread.join();
	printf("PASS %ld numbers, %ld comparisons\n", sSets.load(),
		sCompares.load());
	delete sData;
	return 0;
}
