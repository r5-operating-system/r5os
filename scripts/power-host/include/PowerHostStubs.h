// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The little of libbe that power_holds.cpp uses, for the host test of
// issue #5596. The headers of the same names next to it include this one.
#ifndef POWER_HOST_STUBS_H
#define POWER_HOST_STUBS_H

#include <inttypes.h>
#include <string.h>
#include <string>
#include <sys/types.h>

typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint8_t uint8;
typedef int64 bigtime_t;
typedef int32 status_t;
typedef int32 team_id;
typedef int32 image_id;
#define B_PRId32 PRId32
#define B_PRIx32 PRIx32
enum { B_OK = 0, B_BAD_VALUE = -1, B_BUSY = -2, B_NOT_ALLOWED = -3,
	B_ERROR = -4 };
enum { B_APP_IMAGE = 1 };
struct image_info { image_id id; int type; char name[64]; };
status_t get_next_image_info(team_id team, int32* cookie, image_info* info);
bigtime_t system_time();

class BString {
public:
	BString() {}
	BString(const char* text, size_t length) : fText(text, length) {}
	void SetTo(const char* text) { fText = text; }
	const char* String() const { return fText.c_str(); }
	int32 Length() const { return (int32)fText.size(); }
	char operator[](int32 index) const { return fText[index]; }
	void SetByteAt(int32 index, char byte) { fText[index] = byte; }
private:
	std::string fText;
};

class BLocker {
public:
	BLocker(const char*) {}
};
template<typename Lock> struct AutoLocker { AutoLocker(Lock&) {} };

class BMessage {
public:
	BMessage(uint32 = 0) : count(0) {}
	void AddString(const char*, const BString&) {}
	void AddString(const char*, const char*) {}
	void AddInt32(const char*, int32) {}
	void AddBool(const char*, bool) {}
	void MakeEmpty() {}
	void AddMessage(const char*, const BMessage*) { count++; }
	int count;
};

struct r5_admin_sender { uid_t uid; gid_t gid; team_id team; };
enum { B_HOLD_DISPLAY_ON = 1, B_HOLD_SYSTEM_AWAKE = 2 };

#endif
