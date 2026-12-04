/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_MEASURE_H
#define R5_MEASURE_H


// Lengths read from a file and written to one, for every translator of a
// document (DOCX, ODT, RTF). A length past these is not a real one: an
// overflow, "inf" or a broken file.

#include <math.h>


// 200 inches, the largest page, indent or picture the Document Kit keeps.
static const float kMaxMeasurePoints = 14400.0f;


// `points`, or `fallback` when it is not finite or past kMaxMeasurePoints.
inline float
finite_measure(float points, float fallback)
{
	if (!isfinite(points) || fabsf(points) > kMaxMeasurePoints)
		return fallback;
	return points;
}


// lroundf() that cannot overflow: 0 for a value that is not finite, and
// a value past a billion at a billion.
inline long
round_measure(float value)
{
	if (!isfinite(value))
		return 0;
	if (value > 1e9f)
		value = 1e9f;
	else if (value < -1e9f)
		value = -1e9f;
	return lroundf(value);
}


#endif	// R5_MEASURE_H
