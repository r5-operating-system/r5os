/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * C23 roundeven(), roundevenf() and roundevenl() (GitHub #3382, Haiku
 * ticket #19072): round to the nearest integer, and a value exactly halfway
 * between two integers to the even one, whatever the current rounding mode
 * is. round() takes a halfway value away from zero; only there do the two
 * differ, and then the even neighbour is 2 * round(x / 2).
 *
 * Exactness: a halfway value has |x| < 2^(mantissa bits), so r - x is exact
 * (r and x are within a factor of two of each other, or r is 0) and x / 2
 * is exact (no halfway value is subnormal). From 2^(mantissa bits) up every
 * value is an integer, r == x and the test is false. NaN and infinity pass
 * through round() unchanged and fail the test as well. The sign of zero is
 * kept: roundeven(-0.5) is -0.0, from 2 * round(-0.25).
 */

#include <math.h>


double
roundeven(double x)
{
	double r = round(x);
	if (fabs(r - x) == 0.5)
		r = 2.0 * round(x * 0.5);
	return r;
}


float
roundevenf(float x)
{
	float r = roundf(x);
	if (fabsf(r - x) == 0.5f)
		r = 2.0f * roundf(x * 0.5f);
	return r;
}


long double
roundevenl(long double x)
{
	long double r = roundl(x);
	if (fabsl(r - x) == 0.5L)
		r = 2.0L * roundl(x * 0.5L);
	return r;
}
