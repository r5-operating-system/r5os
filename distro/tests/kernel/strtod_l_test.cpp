// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// strtod_l(), strtof_l() and strtold_l() (GitHub #3235, Haiku ticket
// #18695): they read the decimal point of the locale they are given, not of
// the global or thread locale, leave the thread's locale as it was, and
// keep the conversion's errno. Prints one PASS or FAIL line per check; the
// exit status is the number of failures.

#include <errno.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>


// Declared here too: the cross compiler's own headers may be older than
// the tree's <stdlib.h> (the same declaration twice is allowed).
extern "C" {
double strtod_l(const char* string, char** end, locale_t locale);
float strtof_l(const char* string, char** end, locale_t locale);
long double strtold_l(const char* string, char** end, locale_t locale);
}


static int sFailures = 0;


static void
check(bool ok, const char* name, const char* detail = "")
{
	printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name, detail[0] ? ": " : "",
		detail);
	if (!ok)
		sFailures++;
}


static void
check_double(const char* text, locale_t locale, double expected,
	int expectedEnd, const char* name)
{
	char* end = NULL;
	double value = strtod_l(text, &end, locale);
	char detail[96];
	snprintf(detail, sizeof(detail), "\"%s\" -> %g, end %d", text, value,
		(int)(end - text));
	check(value == expected && end - text == expectedEnd, name, detail);
}


int
main()
{
	locale_t cLocale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
	locale_t german = newlocale(LC_ALL_MASK, "de_DE.UTF-8", (locale_t)0);
	check(cLocale != (locale_t)0, "newlocale C");
	check(german != (locale_t)0, "newlocale de_DE.UTF-8");
	if (cLocale == (locale_t)0 || german == (locale_t)0)
		return sFailures;

	locale_t saved = uselocale(german);
	char germanPoint = localeconv()->decimal_point[0];
	uselocale(saved);
	char detail[64];
	snprintf(detail, sizeof(detail), "decimal point '%c'", germanPoint);
	check(germanPoint == ',', "de_DE has a decimal comma", detail);

	// 1. The given locale decides; the global locale is C.
	check_double("1,5", german, 1.5, 3, "strtod_l de_DE reads 1,5");
	check_double("1.5", german, 1.0, 1, "strtod_l de_DE stops at the point");
	check_double("1.5", cLocale, 1.5, 3, "strtod_l C reads 1.5");
	check_double("1,5", cLocale, 1.0, 1, "strtod_l C stops at the comma");
	check(strtod("1,5", NULL) == 1.0, "strtod keeps the global C locale");

	char* end = NULL;
	float f = strtof_l("2,25", &end, german);
	check(f == 2.25f && *end == '\0', "strtof_l de_DE reads 2,25");
	long double ld = strtold_l("3,125", &end, german);
	check(ld == 3.125L && *end == '\0', "strtold_l de_DE reads 3,125");

	// 2. The thread's locale is the same before and after.
	locale_t before = uselocale((locale_t)0);
	strtod_l("4,5", NULL, german);
	check(uselocale((locale_t)0) == before,
		"the thread's locale is unchanged");

	// 3. With a German global locale, C still reads a point.
	if (setlocale(LC_ALL, "de_DE.UTF-8") != NULL) {
		check(strtod("5,5", NULL) == 5.5, "strtod follows the global de_DE");
		check_double("5.5", cLocale, 5.5, 3,
			"strtod_l C reads 5.5 under a de_DE global locale");
		setlocale(LC_ALL, "C");
	} else
		check(false, "setlocale de_DE.UTF-8");

	// 4. errno is the conversion's.
	errno = 0;
	double huge = strtod_l("1e999", NULL, cLocale);
	int error = errno;
	check(huge == HUGE_VAL && error == ERANGE,
		"strtod_l keeps ERANGE from the conversion");
	errno = 0;
	strtod_l("1,5", NULL, german);
	check(errno == 0, "strtod_l leaves errno 0 when it worked");

	freelocale(german);
	freelocale(cLocale);
	printf("strtod_l_test: %d failure(s)\n", sFailures);
	return sFailures;
}
