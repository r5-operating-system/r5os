/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in for the kits, for scripts/test-touch-*.cpp.
 */
#ifndef TOUCH_HOST_KITS_H
#define TOUCH_HOST_KITS_H


#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <map>
#include <new>
#include <string>
#include <vector>


// message codes
#pragma GCC diagnostic ignored "-Wmultichar"


typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int64 bigtime_t;
typedef int32 status_t;
typedef int32 team_id;

#define B_OK				0
#define B_ERROR				(-1)
#define B_NO_MEMORY			(-2)
#define B_BAD_VALUE			(-3)
#define B_BUSY				(-4)
#define B_INTERRUPTED		(-5)
#define B_BAD_ADDRESS		(-6)
#define B_DEV_NOT_READY		(-7)
#define B_FILE_ERROR		(-8)
#define B_BUFFER_OVERFLOW	(-9)
#define B_NO_INIT			(-10)
#define B_BAD_DATA			(-11)
#define B_NOT_SUPPORTED		(-12)
#define B_CANCELED			(-13)
#define B_INFINITE_TIMEOUT	INT64_MAX

#ifndef _PACKED
#	define _PACKED			__attribute__((packed))
#endif

#ifndef min_c
#	define min_c(a, b)		((a) > (b) ? (b) : (a))
#	define max_c(a, b)		((a) > (b) ? (a) : (b))
#endif


extern bigtime_t gNow;

inline bigtime_t
system_time()
{
	return gNow;
}


inline int32
atomic_add(int32* value, int32 add)
{
	int32 old = *value;
	*value += add;
	return old;
}


inline int32
atomic_get(int32* value)
{
	return *value;
}


inline void
snooze(bigtime_t time)
{
	gNow += time;
}


inline int32
atomic_test_and_set(int32* value, int32 to, int32 from)
{
	int32 old = *value;
	if (old == from)
		*value = to;
	return old;
}


enum {
	B_MOUSE_DOWN = '_MDN',
	B_MOUSE_UP = '_MUP',
	B_MOUSE_MOVED = '_MMV',
	B_MOUSE_WHEEL_CHANGED = '_MWC'
};
enum {
	B_PRIMARY_MOUSE_BUTTON = 1,
	B_SECONDARY_MOUSE_BUTTON = 2,
	B_TERTIARY_MOUSE_BUTTON = 4
};
#define B_MAX_MOUSE_BUTTONS	16
#ifndef B_OS_NAME_LENGTH
#	define B_OS_NAME_LENGTH	32
#endif


class BPoint {
public:
	BPoint() : x(0), y(0) {}
	BPoint(float x, float y) : x(x), y(y) {}
	bool operator==(const BPoint& o) const { return x == o.x && y == o.y; }
	bool operator!=(const BPoint& o) const { return !(*this == o); }
	BPoint operator+(const BPoint& o) const { return BPoint(x + o.x, y + o.y); }
	BPoint operator-(const BPoint& o) const { return BPoint(x - o.x, y - o.y); }

	float x;
	float y;
};


class BRect {
public:
	BRect() : left(0), top(0), right(-1), bottom(-1) {}
	BRect(float l, float t, float r, float b)
		: left(l), top(t), right(r), bottom(b) {}
	bool operator==(const BRect& o) const
		{ return left == o.left && top == o.top && right == o.right
			&& bottom == o.bottom; }

	float left;
	float top;
	float right;
	float bottom;
};


class BMessage {
public:
	BMessage(uint32 what = 0) : what(what) {}
	void AddInt32(const char* n, int32 v) { _Add(n, v); }
	void AddInt64(const char* n, int64 v) { numbers[n] = v; }
	void AddBool(const char* n, bool v) { _Add(n, v); }
	void AddFloat(const char* n, float v) { _Add(n, v); }
	void AddPoint(const char* n, BPoint v)
	{
		points[n] = v;
		pointLists[n].push_back(v);
	}
	void AddString(const char* n, const char* v) { strings[n].push_back(v); }

	int32 GetInt32(const char* n, int32 other) const
		{ return numbers.count(n) != 0 ? (int32)numbers.at(n) : other; }
	bool GetBool(const char* n, bool other) const
		{ return numbers.count(n) != 0 ? numbers.at(n) != 0 : other; }
	status_t FindString(const char* n, int32 i, const char** v) const
	{
		if (strings.count(n) == 0 || i >= (int32)strings.at(n).size())
			return B_ERROR;
		*v = strings.at(n)[i].c_str();
		return B_OK;
	}
	status_t FindPoint(const char* n, int32 i, BPoint* v) const
	{
		if (pointLists.count(n) == 0 || i >= (int32)pointLists.at(n).size())
			return B_ERROR;
		*v = pointLists.at(n)[i];
		return B_OK;
	}
	void MakeEmpty() { *this = BMessage(what); }

	uint32 what;
	std::map<std::string, double> numbers;
		// the last one
	std::map<std::string, BPoint> points;
	std::map<std::string, std::vector<BPoint> > pointLists;
	std::map<std::string, std::vector<std::string> > strings;
	std::map<std::string, std::vector<double> > lists;

private:
	void _Add(const char* n, double v)
	{
		numbers[n] = v;
		lists[n].push_back(v);
	}
};


class BInputServerDevice {
public:
	status_t EnqueueMessage(BMessage* message)
	{
		sent.push_back(*message);
		delete message;
		return B_OK;
	}

	std::vector<BMessage> sent;
};


#endif	// TOUCH_HOST_KITS_H
