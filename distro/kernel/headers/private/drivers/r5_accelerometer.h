/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_ACCELEROMETER_H
#define _R5_ACCELEROMETER_H


/*!	What R5 adds to <accelerometer.h>: the numbers of the sensor as they are,
	and which edge of the screen is down.

	A driver that does not know the largest force its sensor measures gives 0
	as accelerometer_info.range.

	The time of a sample is when it was read, not when the sensor measured it:
	the hub does not say that. Two reads can give the same measurement with
	another time.
*/


#include <accelerometer.h>


enum {
	R5_ACCELEROMETER_GET_RAW = B_DEVICE_OP_CODES_END + 0x4140
		// r5_accelerometer_raw; B_DEV_INVALID_IOCTL where a driver has none
};

typedef struct r5_accelerometer_raw {
	bigtime_t	time;			// system_time() of reading, not measuring
	int32		x;				// as the sensor gave them: its own unit, and
	int32		y;				// not turned to the axes of <accelerometer.h>
	int32		z;
	int32		per_g;			// what the driver takes for 1 g
} r5_accelerometer_raw;


// The side of the screen that is down, for someone who looks at it
enum {
	R5_DOWN_UNKNOWN = 0,		// between two edges, or it is being moved
	R5_DOWN_BOTTOM,				// as a laptop stands
	R5_DOWN_LEFT,
	R5_DOWN_TOP,
	R5_DOWN_RIGHT,
	R5_DOWN_BACK,				// it lies flat, the picture up
	R5_DOWN_FRONT				// it lies flat, the picture down
};


/*!	Which side is down, from one sample of the accelerometer behind the screen
	(mg, the axes of <accelerometer.h>).

	An edge counts when the force along it is at least 1.5 times the force
	along the other two edges, so within about 34 degrees. A screen that is
	less than about 20 degrees from flat has no edge that is down. One sample
	says nothing about how long it was so: whoever turns the picture waits for
	a few that agree, and keeps the last edge while there is none.
*/
static inline uint32
r5_accelerometer_down(int32 _x, int32 _y, int32 _z)
{
	const int64 x = _x;
	const int64 y = _y;
	const int64 z = _z;
	// (three squares of an int32 do not fit an int64)
	const int64 kMost = 100000;
	if (x > kMost || x < -kMost || y > kMost || y < -kMost || z > kMost
		|| z < -kMost) {
		return R5_DOWN_UNKNOWN;
	}

	const int64 flat = x * x + y * y;
	const int64 all = flat + z * z;
	if (all < 500 * 500 || all > 1500 * 1500)
		return R5_DOWN_UNKNOWN;
	if (flat < 350 * 350)
		return z > 0 ? R5_DOWN_BACK : R5_DOWN_FRONT;

	const int64 alongX = x < 0 ? -x : x;
	const int64 alongY = y < 0 ? -y : y;
	if (2 * alongY >= 3 * alongX)
		return y > 0 ? R5_DOWN_BOTTOM : R5_DOWN_TOP;
	if (2 * alongX >= 3 * alongY)
		return x > 0 ? R5_DOWN_LEFT : R5_DOWN_RIGHT;
	return R5_DOWN_UNKNOWN;
}


#endif	/* _R5_ACCELEROMETER_H */
