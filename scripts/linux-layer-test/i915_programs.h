/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The programs of shell.cpp on Intel's own driver: what they give to the card is
 * the commands of a real one, and what they see of a buffer comes from the
 * driver's own mapping.
 */
#ifndef I915_PROGRAMS_H
#define I915_PROGRAMS_H


#include "intel_card.h"
#include "r5_core.h"

extern "C" {
/* r5_i915.c */
extern const struct r5_core_ops kI915Core;

/* i915.c */
struct r5_core_card* shell_card_start(void);
void shell_card_lose(void);
void shell_card_rest(void);
void shell_card_refuses_firmware(void);
void shell_card_video(int video, unsigned short device, int files);
int shell_card_end(void);

/* i915_look.c */
int i915_may_drop(uint64_t bytes);

/* i915_shell.cpp */
void i915_programs(int seconds);
void i915_one_by_one(void);
void i915_video(int seconds);
int i915_teams_gone(void);

#ifdef R5_I915_SCREEN
/* i915.c: shows what R5_GPU_SCANOUT_BO gave, or 0 for app_server's own */
int i915_flip(unsigned int number);
void i915_pointer(void);
#endif
}

#define CARD_VA		0x100000000ull
#define CARD_PAGES	16
#define CARD_COUNT	1	/* the word at "target" times 3, and the number added */
#define CARD_HANG	2

#define CARD_OPS		(&gI915Ops)
#define LOST_BY_HANG	true

/* 2 with the engine for video */
static uint32 gRings = 1;
#define kRings gRings
static const int kOpens = 40;
static const uint32 kCommandPages = 3;
static const uint32 kCommandBytes = 256;

/* i915's, but for the area that shows a buffer: that is also one of this test */
static r5_core_ops gI915Ops;
static int32 gTeamsGone;


static inline void
be_team(team_id team)
{
	tHostTeam = team;
	host_be_team(team);
}


static inline uint32
get_word(uint32* place)
{
	unsigned int value = 0;
	if (!host_word(place, &value, false))
		host_fail("a program cannot read its buffer");
	return value;
}


static inline void
put_word(uint32* place, uint32 value)
{
	unsigned int word = value;
	if (!host_word(place, &word, true))
		host_fail("a program cannot write its buffer");
}


/* what the card made of it so far */
static inline uint32
watch_word(uint32* place)
{
	unsigned int value = 0;
	if (!host_word_meanwhile(place, &value, false))
		host_fail("a program cannot read its buffer");
	return value;
}


/* registers 0 to 2 of those that the engine for 3D counts with */
#define NUMBER(n)	(0x2600 + (n) * 8)
#define LOAD(to, n)	(0x080u << 20 | (to) << 10 | (n))
#define ADD			(0x100u << 20)
#define STORE(n)	(0x180u << 20 | (n) << 10 | 0x31)
#define PLUS(to, a, b) \
	LOAD(0x20, a), LOAD(0x21, b), ADD, STORE(to)


/* for the number of a CARD_HANG */
static const uint32 kHangTells = 4;

/* the word of a CARD_COUNT where it ends */
static const uint32 kCountEnd = 28;


static void
put_command(uint32* commands, uint32 slot, uint32 what, uint32 number,
	uint64 target, uint32)
{
	uint32* place = commands + slot * kCommandBytes / 4;
	const uint64 here = CARD_VA + slot * kCommandBytes;
	const uint32 low = (uint32)target;
	const uint32 high = (uint32)(target >> 32);
	const uint32 count[] = {
		// number 0 is the word, number 2 what comes to it
		0x22u << 23 | 5, NUMBER(0) + 4, 0, NUMBER(2), number, NUMBER(2) + 4, 0,
		0x29u << 23 | 2, NUMBER(0), low, high,
		0x1au << 23 | 11, PLUS(1, 0, 0), PLUS(1, 1, 0), PLUS(1, 1, 2),
		0x24u << 23 | 2, NUMBER(1), low, high,
		0x0au << 23, 0
	};
	// round and round; every other one does not let another job go first, and one
	// with kHangTells puts a 1 in its word when it has the engine
	const bool tells = (number & kHangTells) != 0;
	const uint32 hang[] = {
		(number & 1) != 0 ? 0x08u << 23 : 0,
		tells ? 0x20u << 23 | 2 : 0, tells ? low : 0, tells ? high : 0, tells ? 1u : 0,
		0x31u << 23 | 1 << 8 | 1, (uint32)here + 5 * 4, (uint32)(here >> 32)
	};
	static_assert(sizeof(count) <= kCommandBytes, "a command fits");

	static_assert(sizeof(count) / 4 == kCountEnd + 2, "that is its end");

	const uint32* from = what == CARD_HANG ? hang : count;
	const size_t words = (what == CARD_HANG ? sizeof(hang) : sizeof(count)) / 4;
	for (size_t i = 0; i < words; i++)
		put_word(place + i, from[i]);
}


/* A CARD_COUNT that has done its work goes round and round until it may end. */
static inline void
hold_command(uint32* commands, uint32 slot, bool hold)
{
	uint32* place = commands + slot * kCommandBytes / 4 + kCountEnd;
	const uint64 here = CARD_VA + slot * kCommandBytes + kCountEnd * 4;
	if (hold) {
		put_word(place + 1, (uint32)here);
		put_word(place + 2, (uint32)(here >> 32));
	}
	unsigned int word = hold ? 0x31u << 23 | 1 << 8 | 1 : 0x0au << 23;
	if (!host_word_meanwhile(place, &word, true))
		host_fail("a program cannot write its buffer");
}


#endif	/* I915_PROGRAMS_H */
