// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// wcstoimax() and wcstoumax() from <inttypes.h> (POSIX; GitHub #3025,
// Haiku ticket #18207): declared, exported by libroot, and converting like
// strtoimax() and strtoumax(), with the end pointer, the base, and ERANGE.
// Prints one PASS or FAIL line per check; the exit status is the number of
// failures.

#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>


// Declared here too: the cross compiler's own headers may be older than
// the tree's <inttypes.h> (the same declaration twice is allowed).
extern "C" {
intmax_t wcstoimax(const wchar_t* string, wchar_t** _end, int base);
uintmax_t wcstoumax(const wchar_t* string, wchar_t** _end, int base);
}


static int sFailures = 0;


static void
check_signed(const wchar_t* text, int base, intmax_t expected,
	size_t expectedEnd, int expectedErrno, const char* name)
{
	wchar_t* end = NULL;
	errno = 0;
	intmax_t value = wcstoimax(text, &end, base);
	int error = errno;
	bool ok = value == expected && end == text + expectedEnd
		&& error == expectedErrno;
	printf("%s wcstoimax %s: got %jd, end %td, errno %d\n",
		ok ? "PASS" : "FAIL", name, value, end - text, error);
	if (!ok)
		sFailures++;
}


static void
check_unsigned(const wchar_t* text, int base, uintmax_t expected,
	size_t expectedEnd, int expectedErrno, const char* name)
{
	wchar_t* end = NULL;
	errno = 0;
	uintmax_t value = wcstoumax(text, &end, base);
	int error = errno;
	bool ok = value == expected && end == text + expectedEnd
		&& error == expectedErrno;
	printf("%s wcstoumax %s: got %ju, end %td, errno %d\n",
		ok ? "PASS" : "FAIL", name, value, end - text, error);
	if (!ok)
		sFailures++;
}


int
main()
{
	check_signed(L"123", 10, 123, 3, 0, "decimal");
	check_signed(L"  -42xyz", 10, -42, 5, 0, "spaces, sign, stops at x");
	check_signed(L"0x1F", 16, 31, 4, 0, "hex with 0x");
	check_signed(L"0x1F", 0, 31, 4, 0, "base 0 finds hex");
	check_signed(L"017", 0, 15, 3, 0, "base 0 finds octal");
	check_signed(L"zz", 36, 35 * 36 + 35, 2, 0, "base 36");
	check_signed(L"abc", 10, 0, 0, 0, "no digits: end is the start");
	check_signed(L"9223372036854775807", 10, INTMAX_MAX, 19, 0, "INTMAX_MAX");
	check_signed(L"99999999999999999999", 10, INTMAX_MAX, 20, ERANGE,
		"overflow gives INTMAX_MAX and ERANGE");
	check_signed(L"-99999999999999999999", 10, INTMAX_MIN, 21, ERANGE,
		"underflow gives INTMAX_MIN and ERANGE");

	check_unsigned(L"18446744073709551615", 10, UINTMAX_MAX, 20, 0,
		"UINTMAX_MAX");
	check_unsigned(L"18446744073709551616", 10, UINTMAX_MAX, 20, ERANGE,
		"overflow gives UINTMAX_MAX and ERANGE");
	check_unsigned(L"ff", 16, 255, 2, 0, "hex");
	check_unsigned(L"-1", 10, UINTMAX_MAX, 2, 0,
		"-1 wraps like strtoumax");

	// The same results as the narrow functions.
	char* narrowEnd = NULL;
	wchar_t* wideEnd = NULL;
	bool same = strtoimax("  -0x7fff!", &narrowEnd, 0)
			== wcstoimax(L"  -0x7fff!", &wideEnd, 0)
		&& strtoumax("777", NULL, 8) == wcstoumax(L"777", NULL, 8);
	printf("%s the same as strtoimax() and strtoumax()\n",
		same ? "PASS" : "FAIL");
	if (!same)
		sFailures++;

	printf("wcstoimax_test: %d failure(s)\n", sFailures);
	return sFailures;
}
