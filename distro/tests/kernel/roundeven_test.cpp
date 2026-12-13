// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// roundeven(), roundevenf() and roundevenl() (C23; GitHub #3382, Haiku
// ticket #19072): halfway values go to the even integer, everything else to
// the nearest, the sign of zero is kept, NaN and infinity pass through, and
// the result does not depend on the rounding mode. Prints one PASS or FAIL
// line per check; the exit status is the number of failures.

#include <fenv.h>
#include <math.h>
#include <stdio.h>


// Declared here too: the cross compiler's own headers may be older than
// the tree's <math.h> (the same declaration twice is allowed).
extern "C" {
double roundeven(double x);
float roundevenf(float x);
long double roundevenl(long double x);
}


static int sFailures = 0;


static bool
same(long double a, long double b)
{
	if (isnan(a) || isnan(b))
		return isnan(a) && isnan(b);
	return a == b && signbit(a) == signbit(b);
}


static void
check(long double input, long double expected)
{
	// volatile: the compiler must not fold the calls at compile time.
	volatile double d = (double)input;
	volatile float f = (float)input;
	volatile long double l = input;
	double rd = roundeven(d);
	float rf = roundevenf(f);
	long double rl = roundevenl(l);

	bool ok = same(rd, (double)expected) && same(rf, (float)expected)
		&& same(rl, expected);
	printf("%s roundeven(%Lg): double %g, float %g, long double %Lg,"
		" expected %Lg\n", ok ? "PASS" : "FAIL", input, rd, (double)rf, rl,
		expected);
	if (!ok)
		sFailures++;
}


static void
check_all()
{
	check(0.5L, 0.0L);
	check(1.5L, 2.0L);
	check(2.5L, 2.0L);
	check(3.5L, 4.0L);
	check(-0.5L, -0.0L);
	check(-1.5L, -2.0L);
	check(-2.5L, -2.0L);
	check(2.4L, 2.0L);
	check(2.6L, 3.0L);
	check(-2.6L, -3.0L);
	check(0.0L, 0.0L);
	check(-0.0L, -0.0L);
	check(0.25L, 0.0L);
	check(-0.25L, -0.0L);
	check(1048575.5L, 1048576.0L);
	check(1048574.5L, 1048574.0L);
	check(16777216.0L, 16777216.0L);
	check(HUGE_VALL, HUGE_VALL);
	check(-HUGE_VALL, -HUGE_VALL);
	check(NAN, NAN);

	// Halfway at the edge of each type's precision.
	volatile double bigHalf = 4503599627370495.5;	// 2^52 - 0.5
	double r = roundeven(bigHalf);
	bool ok = r == 4503599627370496.0;
	printf("%s roundeven(2^52 - 0.5): %.1f\n", ok ? "PASS" : "FAIL", r);
	if (!ok)
		sFailures++;
	volatile float bigHalfF = 8388607.5f;	// 2^23 - 0.5
	float rf = roundevenf(bigHalfF);
	ok = rf == 8388608.0f;
	printf("%s roundevenf(2^23 - 0.5): %.1f\n", ok ? "PASS" : "FAIL",
		(double)rf);
	if (!ok)
		sFailures++;
	volatile double bigEven = 4503599627370494.5;	// 2^52 - 1.5
	r = roundeven(bigEven);
	ok = r == 4503599627370494.0;
	printf("%s roundeven(2^52 - 1.5): %.1f\n", ok ? "PASS" : "FAIL", r);
	if (!ok)
		sFailures++;
}


int
main()
{
	static const struct {
		int mode;
		const char* name;
	} kModes[] = {
		{ FE_TONEAREST, "to nearest" },
		{ FE_UPWARD, "upward" },
		{ FE_DOWNWARD, "downward" },
		{ FE_TOWARDZERO, "toward zero" },
	};
	for (unsigned i = 0; i < sizeof(kModes) / sizeof(kModes[0]); i++) {
		if (fesetround(kModes[i].mode) != 0) {
			printf("FAIL fesetround %s\n", kModes[i].name);
			sFailures++;
			continue;
		}
		printf("-- rounding mode %s\n", kModes[i].name);
		check_all();
	}
	fesetround(FE_TONEAREST);

	printf("roundeven_test: %d failure(s)\n", sFailures);
	return sFailures;
}
