/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up card for xe itself: enough of a Lunar Lake, or of an Arc A or an Arc B
 * with memory of its own, that Intel's own driver starts on it, unchanged. With I915_CARD it is
 * one for i915: an Alder Lake or a Meteor Lake (xe_card_i915.c).
 *
 * These cards have a small processor (the GuC) between the driver and the engines,
 * one for drawing and one for video. The driver loads its firmware, and writes it
 * letters in a ring of memory: here is a context, let it run, forget it. Here a
 * thread reads those letters and does what the engines do with a context: it reads
 * the commands of its ring and of the buffers of programs, through the page tables
 * that the driver wrote. It knows the commands that move numbers, fill, copy and
 * wait. A command that draws is read over. The firmware itself does not run.
 *
 * It says nothing about what a real card does differently: its caches, its table
 * of recent addresses, its power, its speed and the faults in its design are not
 * here. What it can see is whether the driver keeps to the safe way around faults of
 * graphics 20.x (r5_xe_safe.h in the layer): a step off it is a fault of the test. The numbers of registers, bits, letters and commands are those of xe's own
 * headers (MIT).
 */


#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#include <lx/haiku.h>
#include <r5_firmware_list.h>
#include <r5_layer_haiku.h>

#include "intel_card.h"
#include "test.h"
#include "xe_card.h"

#define PAGE			4096ul
#define REGISTERS		0x6000000000ull
#define REGISTERS_SIZE	0x1000000ul
#define TABLE			0x800000ul		/* in the registers: 8 MB of entries */
#define TABLE_SIZE		0x800000ul
#define WINDOW			0x4000000000ull	/* the memory that the card has itself */

/* of a Lunar Lake: 8 MB of entries, and 64 MB of the computer that is set apart */
#define SMALL_WINDOW	0x10000000ul
/* of an Arc B: 1 GB */
#define LARGE_WINDOW	0x40000000ul
#define STOLEN			0x3c000000ul	/* from here on it is not for the driver */
#define ENTRIES			0x3b000000ul
#define COMPRESSION		0x3a000000ul

/* the picture of the firmware: 1920 x 1080. Where it is in the card's memory, and
   where the table has it: once all of it where xe comes, once only the end */
#define PICTURE_BYTES	(1920ul * 1080 * 4)
#define SMALL_PICTURE	0x900000ul
#define SMALL_PICTURE_PLACE	0x4000000ul
#define LARGE_PICTURE_PLACE	0x400000ul

/* bits of an entry in a table of addresses */
#define PRESENT			0x1ull
#define OWN_DEVICE		0x2ull			/* in the card's own table */
#define TREE_DEVICE		0x800ull		/* in the tables of a program */
#define TREE_LARGE		0x80ull
#define TREE_NOTHING	0x200ull
#define TREE_COMPACT	0x40ull			/* its table has 32 pages of 64 KB */
#define TREE_64K		0x100ull		/* sixteen entries are one page */
#define ADDRESS_BITS	0x3ffffffff000ull

/* the second half of the card, for video, has the same registers again */
#define VIDEO_HALF		0x380000
#define HALF_SIZE		0x40000

/* registers of a half */
#define CLOCK_MODE		0xd00
#define VERSION			0xd8c
#define SEMAPHORE		0xfd0
#define RESET			0x941c
#define FUSES_CACHE		0x9118
#define FUSES_COUNT		0x9114
#define FUSES_SOLD		0x9120
#define FUSES_UNITS		0x9134
#define FUSES_DRAW		0x913c
#define FUSES_VIDEO		0x9140
#define FUSES_COMPUTE	0x9144
#define COMPRESSION_LOW	0x8800
#define COMPRESSION_OLD	0x4910			/* of an Arc A */
#define REPAIR_CACHE	0xb0b4
#define REPAIR_WATER	0x26c0
#define REPAIR_COPY		0x221d0
#define INVALIDATE		0xb404
#define FLUSH			0xb418
#define SLEEP			0xa090			/* the whole half */
#define SLEEP_IN_PARTS	0xa210
#define SMALL_STATUS	0xc000
#define SMALL_FENCE		0xc050
#define SMALL_SETTINGS	0xc194			/* where the settings of the small one are */
#define VIDEO_FIRMWARE	0xc1dc
#define COPY_FROM		0xc300
#define COPY_SIZE		0xc310
#define COPY_CONTROL	0xc314
#define SMALL_PLACE		0xc340

/* and of the whole card */
#define CONTROL			0x101010
#define CONTROL_DONE	0x101018
#define SECRET_STATE	0x116c40		/* of the processor for protected films */
#define SECRET_FILMS	0x116c68
#define MAILBOX			0x138124
#define ALL_IRQ			0x190008
#define MASTER_IRQ		0x190010
#define BANKS			0x190018
#define SMALL_ENABLE	0x190038
#define IDENTITY		0x190060
#define SELECT			0x190070
#define SMALL_MASK		0x1900e8

/* letters to the small processor, and from it */
#define LETTER_SET_UP		0x0508
#define LETTER_RUN			0x1000
#define LETTER_MODE			0x1001
#define LETTER_MODE_DONE	0x1002
#define LETTER_RESET		0x1008
#define LETTER_CLOCK		0x3003
#define LETTER_SLEEP		0x3004
#define LETTER_FIRMWARE		0x4000
#define LETTER_TABLE		0x4100
#define LETTER_CONTEXT		0x4502
#define LETTER_FORGET		0x4503
#define LETTER_SWITCH_ON	0x4509
#define LETTER_FORGOTTEN	0x4600
#define LETTER_GOODBYE		0x5507
#define LETTER_FAULT		0x6000
#define LETTER_INVALIDATE	0x7000
#define LETTER_INVALIDATED	0x7001
#define LETTER_INVALIDATE_ALL	0x7002
#define LETTER_RECLAIM		0x7003
#define LETTER_RECLAIMED	0x7004

#define FROM_SMALL		0x80000000u
#define SUCCESS			(FROM_SMALL | 7u << 28)
#define EVENT			(FROM_SMALL | 1u << 28)

/* words of a context, in the second page of it */
#define CONTEXT_HEAD	5
#define CONTEXT_TAIL	7
#define CONTEXT_START	9
#define CONTEXT_RING	11
#define CONTEXT_EACH	0x13			/* commands to do each time it starts */
#define CONTEXT_EXTRA	0x15
#define CONTEXT_TIME	0x23
#define CONTEXT_TREE_HIGH	0x31
#define CONTEXT_TREE	0x33

/* registers of an engine, from its base */
#define ENGINE_PATIENCE	0x54
#define ENGINE_NUMBER	0x8c
#define ENGINE_TIME		0x358
#define ENGINE_OWN_TIME	0x3a8
#define ENGINE_NUMBERS	0x600			/* 16 registers of 64 bits to count with */
#define ENGINE_SPACE	0x800

#ifdef I915_CARD
/* those below, a sixteenth, are for jobs on several engines at once */
#define FIRST_CONTEXT	0x0fff
#define CONTEXTS		0x2000
#else
#define CONTEXTS		4096
#endif
#define WORDS			1200
/* so many commands before another context has its turn */
#define TURN			512

struct engine {
	const char* name;
	int half;
	int class;							/* as the small processor counts */
	int place;							/* the bit in a letter */
	unsigned int base;
	int bank, bit;
	unsigned int identity;
};

struct context {
	bool known, enabled;
	bool stuck;							/* it did what it may not */
	bool rung;							/* the driver said that there is work */
	uint64_t place;						/* of its own pages */
	const struct engine* engine;
	uint64_t number[16];
	/* how long it ran, and when it was looked at */
	uint32_t time;
	uint64_t seen;
	bool busy;
	bool inBatch, batchHasTree;
	uint64_t batch, tree;
	bool mayStop;						/* between commands, for another context */
	uint64_t held;		/* where it waits for the small processor, or 0 */
	/* what the driver said of it: 0 goes first; both times in ticks */
	uint32_t priority;
	uint64_t quantum, patience;
	bool leaving;						/* the driver waits until it is off */
	uint32_t saved;						/* its clock when it last left the engine */
	bool ran;
	unsigned int clockReads;			/* in this start of it */
	bool forgot;						/* the engine forgot all addresses in its ring */
	bool keeps;							/* the engine, for good */
	uint64_t waits;						/* for one that keeps it, since then, or 0 */
};

/* one of the two small processors */
struct small {
	int half;
	bool runs;
	bool on;							/* it reads letters */
	bool asked;							/* the driver rang */
	bool keepsEngines;					/* it may not reset one engine */
	bool isAwake, sleeps;				/* the driver said that it may not sleep, or may */
	uint64_t in, inAbout, out, outAbout;
	unsigned int inSize, outSize;
	struct context* contexts;
	int count;							/* no context has a higher number */
	pthread_t thread;
};

/* the classes as the interrupts count them are others */
#define IDENTITY_OF(class, instance)	((class) << 16 | (instance) << 20)
static const struct engine kXeEngines[] = {
	{ "render", 0, 0, 0, 0x002000, 0, 0, IDENTITY_OF(0, 0) },
	{ "copy", 0, 3, 0, 0x022000, 0, 15, IDENTITY_OF(3, 0) },
	{ "copy 8", 0, 3, 1, 0x3ee000, 0, 23, IDENTITY_OF(3, 8) },
	{ "compute", 0, 4, 0, 0x01a000, 0, 4, IDENTITY_OF(5, 0) },
	{ "video", 1, 1, 0, 0x1c0000, 1, 0, IDENTITY_OF(1, 0) },
	{ "enhance", 1, 2, 0, 0x1c8000, 1, 31, IDENTITY_OF(2, 0) },
	{ "secret", 1, 5, 0, 0x11a000, 0, 31, IDENTITY_OF(4, 6) },
};

/* an Arc A has its engines for video in the same half */
static const struct engine kArcAEngines[] = {
	{ "render", 0, 0, 0, 0x002000, 0, 0, IDENTITY_OF(0, 0) },
	{ "copy", 0, 3, 0, 0x022000, 0, 15, IDENTITY_OF(3, 0) },
	{ "compute", 0, 4, 0, 0x01a000, 0, 4, IDENTITY_OF(5, 0) },
	{ "compute 1", 0, 4, 1, 0x01c000, 0, 5, IDENTITY_OF(5, 1) },
	{ "compute 2", 0, 4, 2, 0x01e000, 0, 6, IDENTITY_OF(5, 2) },
	{ "compute 3", 0, 4, 3, 0x026000, 0, 7, IDENTITY_OF(5, 3) },
	{ "video", 0, 1, 0, 0x1c0000, 1, 0, IDENTITY_OF(1, 0) },
	{ "enhance", 0, 2, 0, 0x1c8000, 1, 31, IDENTITY_OF(2, 0) },
};

struct model {
	unsigned short bridge, device;
	const struct engine* engines;
	unsigned int engineCount;
	int top;							/* bits of an address below the first table */
	bool hasMemory;
	bool hasTwoHalves;
	unsigned int awake;					/* where the first piece says that it is */
	unsigned int version, videoVersion;	/* 0: no register says it */
};

#define COUNT_OF(list)	(sizeof(list) / sizeof(list[0]))
static const struct model kLunarLake = { 0x6400, 0x64a0, kXeEngines,
	COUNT_OF(kXeEngines), 48, false, true, 0xdfc,
	20u << 22 | 4 << 14 | 4, 20u << 22 | 4 };
static const struct model kArcB = { 0x6400, 0xe20b, kXeEngines,
	COUNT_OF(kXeEngines), 48, true, true, 0xdfc,
	20u << 22 | 1 << 14 | 4, 13u << 22 | 1 << 14 | 4 };
static const struct model kArcA = { 0x6400, 0x56a0, kArcAEngines,
	COUNT_OF(kArcAEngines), 39, true, false, 0x130044, 0, 0 };
static const struct model* sModel = &kLunarLake;
#define kEngines	sModel->engines
#define ENGINES		sModel->engineCount
/* a chip with the faults that R5 goes around */
#define IS_SAFE_WAY	(sModel->version >> 22 == 20)

enum { BRIDGE, CARD, DEVICES };

static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sChanged = PTHREAD_COND_INITIALIZER;
static unsigned char sConfig[DEVICES][4096];
static char* sRegisters;
static char* sWindow;
static unsigned long sWindowSize;
/* how much of it the processor sees */
static unsigned long sSeenSize;
static bool sHasMemory, sFaultsExpected, sQuit;
static bool sVideoBad;					/* the firmware for video is no good */
static int sFiles = INTEL_FILES_GOOD;
static int sBroken;
static struct small sSmall[2];
static struct xe_card_counts sCounts;
static uint32_t sWaiting[2];			/* interrupts, for each bank */
static uint32_t sReasons[2][32];
static pthread_t sInterrupts;
static void (*sHook)(void*);
#ifndef I915_CARD
static void* sHookData;
static bool sHookRuns;
#endif
static bool sRings;
#ifndef I915_CARD
/* what an Arc A has to see: engines that are reset before all of it is, and commands
   each time that a context starts */
static bool sEnginesReset;
static unsigned int sWaterMarks, sSmallCopies;
/* xe_card_keep_engines() */
static bool sKeepsEngines;
/* how often the small processors had to forget a range of addresses, or all */
static unsigned int sRanges, sForgetsAll;
/* starts of a context with its clock read again, and jobs of programs before which the
   engine forgot all addresses */
static unsigned int sClocksRead, sForgetsFirst;
#endif
static int sMaps, sTables, sWrong;
/* what a program reads of memory without contents */
static __thread char tNothing[PAGE];

extern int (*gHostReadFile)(const char* path, void** data, unsigned long* size);
int host_frame_is_used(unsigned long frame);
/* of the compiler: where the driver was when it did something wrong */
void __sanitizer_print_stack_trace(void);


static void
wrong(const char* what, unsigned long long value)
{
	fprintf(stderr, "card: %s: %#llx\n", what, value);
	if (++sWrong == 1)
		__sanitizer_print_stack_trace();
	host_fail(what);
}


#ifdef I915_CARD
/* xe_card_i915.c: what is different when i915 has the card */
#define LETTER_POLICY	0x100b
#define LETTER_POLICIES	0x0509
static bool is_screen(uint64_t place);
static void table_written(uint64_t entry, uint64_t value);
static bool i915_written(unsigned int offset, uint32_t value);
static bool i915_read(unsigned int offset, uint32_t* value);
static bool is_heard(int bank, unsigned int identity);
static void engines_stop(const struct small* small);
static bool has_engine(const struct small* small, const struct context* context);
static void new_policy(struct small* small, const uint32_t* word,
	unsigned int count);
#endif


/* #pragma mark - registers */


static uint32_t
get(unsigned int offset)
{
	return *(uint32_t*)(sRegisters + offset);
}


static void
set(unsigned int offset, uint32_t value)
{
	*(uint32_t*)(sRegisters + offset) = value;
}


static unsigned int
half_base(int half)
{
	return half != 0 ? VIDEO_HALF : 0;
}


/* ticks of 19.2 MHz, as the clock of the engines gives them */
static uint64_t
clock_ticks(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 19200000ull + now.tv_nsec * 12 / 625;
}


static void
raise_interrupt(int bank, int bit, unsigned int identity, unsigned int reason)
{
#ifdef I915_CARD
	if (!is_heard(bank, identity))
		return;
#endif
	sWaiting[bank] |= 1u << bit;
	sReasons[bank][bit] |= identity | reason;
	sRings = true;
	pthread_cond_broadcast(&sChanged);
}


static void
small_rings(const struct small* small)
{
	/* the lowest bit that says why: a letter for the driver */
	const unsigned int why = 1 << 15;
	/* one switch for both, and a mask with a half for each */
	const uint32_t mask = get(SMALL_MASK) >> (small->half != 0 ? 0 : 16);

	if ((get(SMALL_ENABLE) >> 16 & why) == 0 || (mask & why) != 0)
		return;
	raise_interrupt(0, small->half != 0 ? 24 : 25,
		IDENTITY_OF(4, small->half != 0 ? 16 : 0), why);
}


static void
small_stops(struct small* small)
{
	int i;

	small->runs = small->on = small->asked = false;
	small->isAwake = small->sleeps = small->keepsEngines = false;
	for (i = 0; i < CONTEXTS; i++)
		small->contexts[i].known = false;
#ifdef I915_CARD
	engines_stop(small);
#endif
	/* it is held */
	set(half_base(small->half) + SMALL_STATUS, 0x1);
}


/* #pragma mark - memory as the card sees it */


static char*
memory_at(uint64_t address, bool device)
{
	if (device) {
		if (address >= sWindowSize) {
			wrong("an address behind the card's own memory", address);
			return NULL;
		}
		return sWindow + address;
	}
	if (!host_frame_is_used(address / PAGE)) {
		wrong("the card is sent to memory that nobody has", address);
		return NULL;
	}
	return (char*)lx_haiku_physical_map() + address;
}


/* an address in the card's own table, which only the driver uses */
static char*
own_place(uint64_t address)
{
	uint64_t entry;

	if (address / PAGE >= TABLE_SIZE / 8) {
		wrong("an address behind the table", address);
		return NULL;
	}
	entry = __atomic_load_n(
		(uint64_t*)(sRegisters + TABLE + address / PAGE * 8), __ATOMIC_ACQUIRE);
	if ((entry & PRESENT) == 0) {
		wrong("an address that is not in the table", address);
		return NULL;
	}
	return memory_at((entry & ADDRESS_BITS) + address % PAGE,
		(entry & OWN_DEVICE) != 0);
}


/* An address of a program, through tables of 512: five, or four. It has 48 bits; Mesa sets
   those above it when the highest is set, and the card does not look at them. */
static char*
tree_place(struct context* context, uint64_t address, bool write)
{
	/* the tables are where the card's own memory is, if it has any */
	uint64_t table = context->tree & ADDRESS_BITS;
	uint64_t entry;
	int shift;

	address &= (1ull << 48) - 1;
	for (shift = sModel->top; ; shift -= 9) {
		uint64_t* place = (uint64_t*)memory_at(
			table + (address >> shift & 511) * 8, sHasMemory);

		if (place == NULL)
			return NULL;
		entry = __atomic_load_n(place, __ATOMIC_ACQUIRE);
		if ((entry & PRESENT) == 0) {
			sCounts.faults++;
			if (!sFaultsExpected)
				wrong("an address that a program does not have", address);
			context->stuck = true;
			return NULL;
		}
		if ((entry & TREE_NOTHING) != 0 && (shift == 12
				|| (entry & TREE_LARGE) != 0)) {
			memset(tNothing, 0, PAGE);
			return tNothing + address % PAGE;
		}
		if (shift == 12 || (shift <= 30 && (entry & TREE_LARGE) != 0))
			break;
		if (shift == 21 && sHasMemory && (entry & TREE_COMPACT) != 0) {
			place = (uint64_t*)memory_at((entry & ADDRESS_BITS)
				+ (address >> 16 & 31) * 8, true);
			if (place == NULL)
				return NULL;
			entry = __atomic_load_n(place, __ATOMIC_ACQUIRE);
			shift = 16;
			if ((entry & PRESENT) == 0) {
				sCounts.faults++;
				if (!sFaultsExpected)
					wrong("a large page that a program does not have", address);
				context->stuck = true;
				return NULL;
			}
			if ((entry & TREE_NOTHING) != 0) {
				memset(tNothing, 0, PAGE);
				return tNothing + address % PAGE;
			}
			break;
		}
		if (shift == 21 && !sHasMemory && sModel->top == 39
				&& (entry & TREE_DEVICE) != 0) {
			/* its table has pages of 64 KB: one entry in sixteen counts */
			table = entry & ADDRESS_BITS;
			place = (uint64_t*)memory_at(table + (address >> 12 & 511 & ~15) * 8,
				false);
			if (place == NULL)
				return NULL;
			entry = __atomic_load_n(place, __ATOMIC_ACQUIRE);
			if ((entry & PRESENT) != 0) {
				return memory_at((entry & ADDRESS_BITS & ~0xffffull)
					+ address % 0x10000, false);
			}
			wrong("a large page that a program does not have", address);
			return NULL;
		}
		table = entry & ADDRESS_BITS;
	}
	if (write && (entry & 0x2) == 0) {
		sCounts.faults++;
		if (!sFaultsExpected)
			wrong("written where a program may only read", address);
		context->stuck = true;
		return NULL;
	}
	if (shift == 12 && sHasMemory && sModel->top == 39 && (entry & TREE_DEVICE) != 0
			&& (entry & TREE_64K) == 0)
		wrong("its own memory in pieces of 4 KB", address);
	address = (entry & ADDRESS_BITS & ~((1ull << shift) - 1))
		+ (address & ((1ull << shift) - 1));
	if (write && (entry & TREE_DEVICE) != 0) {
		sCounts.own++;
		sCounts.hidden += address >= sSeenSize;
	}
	return memory_at(address, (entry & TREE_DEVICE) != 0);
}


static uint32_t
load(struct context* context, uint64_t address, bool own)
{
	uint32_t* place = (uint32_t*)(own ? own_place(address)
		: tree_place(context, address, false));

	return place != NULL ? __atomic_load_n(place, __ATOMIC_ACQUIRE) : 0;
}


static void
store(struct context* context, uint64_t address, bool own, uint32_t value)
{
	uint32_t* place = (uint32_t*)(own ? own_place(address)
		: tree_place(context, address, true));

	if (place != NULL)
		__atomic_store_n(place, value, __ATOMIC_RELEASE);
}


static uint32_t
own_load(uint64_t address)
{
	return load(NULL, address, true);
}


static void
own_store(uint64_t address, uint32_t value)
{
	store(NULL, address, true, value);
}


/* #pragma mark - letters */


/* writes a letter to the driver; false when there is no room */
static bool
send(struct small* small, uint32_t head, uint32_t first, const uint32_t* more,
	unsigned int count)
{
	uint32_t from = own_load(small->outAbout);
	uint32_t tail = own_load(small->outAbout + 4);
	unsigned int room = (from + small->outSize - tail - 1) % small->outSize;
	unsigned int i;

	if (room < count + 2) {
		wrong("the driver does not read its letters", tail);
		return false;
	}
	for (i = 0; i < count + 2; i++) {
		own_store(small->out + tail * 4,
			i == 0 ? head | (count + 1) : i == 1 ? first : more[i - 2]);
		tail = (tail + 1) % small->outSize;
	}
	own_store(small->outAbout + 4, tail);
	small_rings(small);
	return true;
}


static void
send_event(struct small* small, uint32_t action, uint32_t a, uint32_t b,
	unsigned int count)
{
	const uint32_t more[2] = { a, b };

	send(small, 0, EVENT | action, more, count);
}


static struct context*
context_of(struct small* small, uint32_t number)
{
	if (number >= CONTEXTS || !small->contexts[number].known) {
		wrong("a context that the card does not know", number);
		return NULL;
	}
	return &small->contexts[number];
}


static void
new_context(struct small* small, const uint32_t* word)
{
	struct context* context;
	unsigned int i;

	/* flags, number, class, engines, and at the end the place */
	if (word[1] >= CONTEXTS || small->contexts[word[1]].known) {
		wrong("a context for the second time", word[1]);
		return;
	}
	context = &small->contexts[word[1]];
	memset(context, 0, sizeof(*context));
	for (i = 0; i < ENGINES; i++) {
		if (kEngines[i].half == small->half
				&& kEngines[i].class == (int)word[2]
				&& (word[3] >> kEngines[i].place & 1) != 0) {
			context->engine = &kEngines[i];
			break;
		}
	}
	if (context->engine == NULL)
		wrong("an engine that the card does not have", word[2] << 16 | word[3]);
	context->known = context->engine != NULL;
	context->mayStop = true;
	if ((int)word[1] >= small->count)
		small->count = word[1] + 1;
	context->place = word[9] & ~0xfffu;
	if (word[10] != 0)
		wrong("a context that is too far away", word[10]);
	sCounts.contexts++;
}


/* what the driver asks about clocks; the answer is in a buffer that it shares */
static void
clocks(const uint32_t* word)
{
	const unsigned int what = word[0] >> 8 & 0xff;

	/* 400 to 2050 MHz, in steps of 16.67 */
	if (what == 0 || what == 5)
		own_store(word[1] + 132, 24 << 24 | 123 << 16 | 24 << 8 | 123);
	/* it runs */
	if (what == 0)
		own_store(word[1] + 4, 3);
}


/* does what a letter says; the answer is the number in the reply */
static uint32_t
do_letter(struct small* small, uint32_t action, const uint32_t* word,
	unsigned int count)
{
	struct context* context;

	sCounts.letters++;
	if (host_looks()) {
		fprintf(stderr, "letter %x: %x %x %x %x\n", action, word[0], word[1],
			word[2], word[3]);
	}
	switch (action) {
		case LETTER_RUN:
			context = context_of(small, word[0]);
			if (context != NULL)
				context->rung = true;
			break;
		case LETTER_MODE:
			context = context_of(small, word[0]);
			if (context == NULL)
				break;
			context->enabled = word[1] != 0;
			context->rung = context->enabled;
#ifdef I915_CARD
			if (!context->enabled && has_engine(small, context)) {
				/* the answer comes when it is off */
				context->leaving = true;
				break;
			}
#else
			/*	In the middle of the commands of a program, and it may not reset the
				engine: no answer before those end. */
			if (!context->enabled && small->keepsEngines && context->inBatch
					&& !context->stuck) {
				context->enabled = context->rung = true;
				context->leaving = true;
				break;
			}
#endif
			send_event(small, LETTER_MODE_DONE, word[0], word[1], 2);
			break;
		case LETTER_CONTEXT:
			new_context(small, word);
			break;
		case LETTER_FORGET:
			context = context_of(small, word[0]);
			if (context == NULL)
				break;
			context->known = false;
			send_event(small, LETTER_FORGOTTEN, word[0], 0, 1);
			break;
		case LETTER_CLOCK:
			clocks(word);
			break;
#ifdef I915_CARD
		case LETTER_POLICY:
			new_policy(small, word, count);
			break;
		case LETTER_POLICIES:
		{
			/* for all of them; how many is what it answers */
			unsigned int at;
			int policies = 0;

			for (at = 0; at < count; at += 1 + (word[at] & 0xffff))
				policies++;
			return policies;
		}
#endif
#ifndef I915_CARD
		case LETTER_SLEEP:
			if (IS_SAFE_WAY && word[0] != 0)
				wrong("the card may sleep", word[0]);
			small->sleeps = word[0] != 0;
			small->isAwake = word[0] == 0;
			break;
#endif
		case LETTER_FIRMWARE:
			if (sVideoBad)
				break;
			set(half_base(small->half) + VIDEO_FIRMWARE, 0x1);
			break;
		case LETTER_INVALIDATE:
#ifndef I915_CARD
			/* 0 is all addresses, 1 a range, 2 a range of a context, and 3 are the
			   addresses of the card's own table */
			switch (word[1] & 0xf) {
				case 0:
					sForgetsAll++;
					if (count != 2)
						wrong("all addresses, and more than that is said", count);
					break;
				case 1:
				case 2:
					sRanges++;
					if (IS_SAFE_WAY)
						wrong("a range of addresses is to be forgotten", word[1]);
					break;
			}
#endif
			/* fall through */
		case LETTER_INVALIDATE_ALL:
			send_event(small, LETTER_INVALIDATED, word[0], 0, 1);
			break;
		case LETTER_RECLAIM:
			send_event(small, LETTER_RECLAIMED, word[0], 0, 1);
			break;
		default:
			/* policies, counters and the like: heard */
			break;
	}
	return 0;
}


static void
read_letters(struct small* small)
{
	uint32_t word[256];
	uint32_t head = own_load(small->inAbout);
	const uint32_t tail = own_load(small->inAbout + 4);

	while (head != tail) {
		const uint32_t about = own_load(small->in + head * 4);
		const unsigned int count = about & 0xff;
		unsigned int i;

		head = (head + 1) % small->inSize;
		/* the driver fills the end with nothing when a letter does not fit */
		if (count == 0)
			continue;
		for (i = 0; i < count; i++) {
			word[i] = own_load(small->in + head * 4);
			head = (head + 1) % small->inSize;
		}
		for (; i < 16; i++)
			word[i] = 0;
		if (sBroken != XE_CARD_NO_ANSWER) {
			uint32_t answer = do_letter(small, word[0] & 0xffff, word + 1,
				count - 1);

			/* the other kinds want no reply */
			if ((word[0] >> 28 & 7) == 0)
				send(small, about & 0xffff0000u, SUCCESS | answer, NULL, 0);
		}
	}
	own_store(small->inAbout, head);
}


/* the few letters that come before there is a ring for them, in registers */
static void
read_registers(struct small* small)
{
	const unsigned int place = small->half != 0 ? 0x190310 : 0x190240;
	/* what xe looks up: slices, and parts in all of them */
	static const uint32_t kTable[] = { 1, 1, 1, 70, 1, 8 };
	uint32_t word[4], answer = 0;
	uint64_t value;
	unsigned int i;

	for (i = 0; i < 4; i++)
		word[i] = get(place + i * 4);
	if (word[0] == 0 || (word[0] & FROM_SMALL) != 0)
		return;
	if (!small->runs) {
		wrong("a letter for a processor that does not run", word[0]);
		return;
	}
	value = (uint64_t)word[3] << 32 | word[2];
	switch (word[0] & 0xffff) {
		case LETTER_SET_UP:
			answer = 1;
			switch (word[1] >> 16) {
				case 0x0902:
					small->in = value;
					break;
				case 0x0903:
					small->inAbout = value;
					break;
				case 0x0904:
					small->inSize = value / 4;
					break;
				case 0x0905:
					small->out = value;
					break;
				case 0x0906:
					small->outAbout = value;
					break;
				case 0x0907:
					small->outSize = value / 4;
					break;
				default:
					wrong("something to set up that it does not know", word[1]);
			}
			break;
		case LETTER_GOODBYE:
			/* it forgets every context; after this their memory goes */
			small->on = false;
			for (i = 0; i < CONTEXTS; i++)
				small->contexts[i].known = false;
#ifdef I915_CARD
			engines_stop(small);
#endif
			break;
		case LETTER_SWITCH_ON:
			small->on = word[1] != 0;
			break;
		case LETTER_TABLE:
			answer = sizeof(kTable);
			for (i = 0; word[3] != 0 && i < sizeof(kTable) / 4; i++)
				own_store(word[1] + i * 4, kTable[i]);
			break;
		default:
			wrong("a letter in the registers that it does not know", word[0]);
	}
	set(place, SUCCESS | answer);
}


/* #pragma mark - the driver writes a register */


static void
firmware_comes(struct small* small, uint32_t value)
{
	const unsigned int base = half_base(small->half);
	const uint32_t from = get(base + COPY_FROM);
	const uint32_t size = get(base + COPY_SIZE);
	uint32_t at;

	for (at = 0; at < size; at += PAGE)
		own_place(from + at);
	if ((value & 1 << 9) != 0) {
		set(base + COPY_CONTROL, 0);
		return;
	}
	set(base + COPY_CONTROL, 0);
	if (sBroken == XE_CARD_NO_START) {
		/* out of reset, and still reading */
		set(base + SMALL_STATUS, 1 << 16);
		return;
	}
#ifdef I915_CARD
	if (sFiles == INTEL_FILES_CHECKER_BAD) {
		/* the signature is no good */
		set(base + SMALL_STATUS, 1u << 30 | 0x50 << 1 | 1);
		return;
	}
#endif
	/* the signature is good, and it runs */
	set(base + SMALL_STATUS, 2u << 30 | 1 << 16 | 0xf0 << 8 | 0x76 << 1);
	small->runs = true;
#ifndef I915_CARD
	{
		/* struct guc_ads says where its rules are, and in those are the flags */
		const uint32_t settings = (get(base + SMALL_SETTINGS) >> 1 & 0x1fffff) * PAGE;
		const uint32_t rules = own_load(settings + 16 * 32 * 8 + 4);

		if (own_load(rules + 16 * 4 + 4) != 1)
			wrong("the rules of the small processor are not there", rules);
		small->keepsEngines = (own_load(rules + 16 * 4 + 12) & 1) != 0;
		if (small->keepsEngines != IS_SAFE_WAY)
			wrong("who resets an engine is not as it should be", rules);
	}
#endif
}


static void
half_written(int half, unsigned int offset, uint32_t value)
{
	const unsigned int base = half_base(half);
	/* pieces that must be woken before they are used, and where they say so */
	static const unsigned int kAwake[][3] = {
		{ 0xa188, 0, 1 }, { 0xa278, 0xd84, 1 }, { 0xa540, 0xd50, 8 },
		{ 0xa560, 0xd70, 4 }, { 0xa618, 0xdf8, 1 }
	};
	unsigned int i;

	for (i = 0; i < sizeof(kAwake) / sizeof(kAwake[0]); i++) {
		unsigned int which = (offset - kAwake[i][0]) / 4;

		if (offset >= kAwake[i][0] && which < kAwake[i][2]) {
			unsigned int answer = base + which * 4
				+ (i == 0 ? sModel->awake : kAwake[i][1]);

			set(answer, (get(answer) & ~(value >> 16)) | (value & value >> 16));
			return;
		}
	}
	switch (offset) {
		case RESET:
#ifndef I915_CARD
			if (sModel == &kArcA && (value & (1 << 0 | 1 << 3)) == 0) {
				/* the engines that render and that copy, and not the rest */
				sEnginesReset = (value & (1 << 1 | 1 << 2)) == (1 << 1 | 1 << 2);
				set(base + offset, 0);
				break;
			}
			if (sModel == &kArcA && (value & 1) != 0) {
				if (!sEnginesReset)
					wrong("all of it is reset before its engines are", value);
				sEnginesReset = false;
			}
#endif
#ifndef I915_CARD
			/* all of the half, or the small processor before it loads */
			if (IS_SAFE_WAY && value != 1 << 0 && value != 1 << 3)
				wrong("a part of the renderer is reset", value);
			if ((value & 1) != 0)
				sCounts.full_resets++;
#endif
			sCounts.resets++;
			small_stops(&sSmall[half]);
			set(base + offset, 0);
			break;
#ifndef I915_CARD
		case SLEEP:
		case SLEEP_IN_PARTS:
			if (IS_SAFE_WAY && value != 0)
				wrong("a part of the card may sleep", offset);
			set(base + offset, value);
			break;
#endif
		case INVALIDATE:
		case FLUSH:
			set(base + offset, value & ~1u);
			break;
		case SMALL_FENCE:
		case SMALL_PLACE:
			/* both are locked by the first write */
			set(base + offset, value | 1);
			break;
		case COPY_CONTROL:
			value &= value >> 16;
			if ((value & 1) != 0)
				firmware_comes(&sSmall[half], value);
			break;
		case VERSION:
			/* the driver does so on purpose, to know that all before it arrived */
			break;
		case SMALL_STATUS:
			wrong("the driver writes what it can only read", offset);
			break;
		default:
			set(base + offset, value);
	}
}


static void
register_written(unsigned int offset, uint32_t value)
{
	int bank, i;

#ifdef I915_CARD
	if (i915_written(offset, value))
		return;
#endif
	if (offset < HALF_SIZE) {
		half_written(0, offset, value);
		return;
	}
	if (offset >= VIDEO_HALF && offset < VIDEO_HALF + HALF_SIZE) {
		half_written(1, offset - VIDEO_HALF, value);
		return;
	}
	bank = offset % 8 / 4;
	/* what the screens report: nothing, and it is cleared by writing it */
	if (offset >= 0x44000 && offset < 0x45000 && offset % 16 == 8)
		value = 0;
	switch (offset) {
		case CONTROL:
			/* the driver stops all of it, at the end */
			if ((value & 1u << 31) != 0) {
				small_stops(&sSmall[0]);
				small_stops(&sSmall[1]);
				set(CONTROL_DONE, get(CONTROL_DONE) | 1u << 31);
				set(SECRET_STATE, 0);
				set(SECRET_FILMS, 0);
				sCounts.resets++;
			}
			set(offset, (value & ~(1u << 31)) | 1 << 7);
			break;
		case CONTROL_DONE:
			set(offset, get(offset) & ~value);
			break;
		case MAILBOX:
			/* its first question is whether the memory is ready: yes */
			set(offset + 4, (value & 0xff) == 0x7e ? 1 : 0);
			set(offset, 0);
			break;
		case MASTER_IRQ:
			break;
		case ALL_IRQ:
			/* it rings once, and again when something came in the meantime */
			set(offset, value & 1u << 31);
			if (sWaiting[0] != 0 || sWaiting[1] != 0)
				sRings = true;
			break;
		case BANKS:
		case BANKS + 4:
	/* what came since the driver looked stays */
			for (i = 0; i < 32; i++) {
				if ((value >> i & 1) != 0 && sReasons[bank][i] == 0)
					sWaiting[bank] &= ~(1u << i);
			}
			break;
		case SELECT:
		case SELECT + 4:
		{
			int bit = __builtin_ctz(value);

			set(IDENTITY + bank * 4, 1u << 31 | sReasons[bank][bit]);
			sReasons[bank][bit] = 0;
			break;
		}
		case IDENTITY:
		case IDENTITY + 4:
			set(offset, 0);
			break;
		case 0x1901f0:
			sSmall[0].asked = true;
			read_registers(&sSmall[0]);
			break;
		case 0x190304:
			sSmall[1].asked = true;
			read_registers(&sSmall[1]);
			break;
		default:
			set(offset, value);
	}
}


static uint32_t
register_read(unsigned int offset)
{
	unsigned int i;

#ifdef I915_CARD
	uint32_t value;
	if (i915_read(offset, &value))
		return value;
#endif
	switch (offset) {
		case SEMAPHORE:
		case VIDEO_HALF + SEMAPHORE:
			/* nobody else has it */
			return 1;
		case ALL_IRQ:
			return sWaiting[0] != 0 || sWaiting[1] != 0 ? 1 : 0;
		case MASTER_IRQ:
			return (sWaiting[0] != 0 ? 1 : 0) | (sWaiting[1] != 0 ? 2 : 0);
		case BANKS:
		case BANKS + 4:
			return sWaiting[offset % 8 / 4];
	}
	for (i = 0; i < ENGINES; i++) {
		if (offset == kEngines[i].base + ENGINE_TIME)
			return clock_ticks();
		if (offset == kEngines[i].base + ENGINE_TIME + 4)
			return clock_ticks() >> 32;
	}
	return get(offset);
}


/* the driver's register, or -1 for memory that is not the card's */
static long
offset_of(const volatile void* address)
{
	char* base = __atomic_load_n(&sRegisters, __ATOMIC_ACQUIRE);
	unsigned long offset = (const volatile char*)address - base;

	return base != NULL && offset < REGISTERS_SIZE ? (long)offset : -1;
}


unsigned long long
host_register_read(const volatile void* address, unsigned int size)
{
	long offset = offset_of(address);
	unsigned long long value = 0;

	if (offset < 0 || offset >= (long)TABLE) {
		switch (size) {
			case 1:
				return *(const volatile uint8_t*)address;
			case 2:
				return *(const volatile uint16_t*)address;
			case 4:
				return __atomic_load_n((const volatile uint32_t*)address,
					__ATOMIC_ACQUIRE);
			default:
				return __atomic_load_n((const volatile uint64_t*)address,
					__ATOMIC_ACQUIRE);
		}
	}
	pthread_mutex_lock(&sLock);
	value = register_read(offset & ~3l) >> offset % 4 * 8;
	if (size == 8)
		value |= (unsigned long long)register_read(offset + 4) << 32;
	else if (size < 4)
		value &= (1u << size * 8) - 1;
	pthread_mutex_unlock(&sLock);
	return value;
}


void
host_register_write(volatile void* address, unsigned long long value,
	unsigned int size)
{
	long offset = offset_of(address);

	if (offset < 0 || offset >= (long)TABLE) {
#ifdef I915_CARD
		if (offset >= 0 && is_screen((offset - TABLE) / 8 * PAGE))
			return;
#endif
		switch (size) {
			case 1:
				*(volatile uint8_t*)address = value;
				break;
			case 2:
				*(volatile uint16_t*)address = value;
				break;
			case 4:
				__atomic_store_n((volatile uint32_t*)address, value,
					__ATOMIC_RELEASE);
				break;
			default:
				__atomic_store_n((volatile uint64_t*)address, value,
					__ATOMIC_RELEASE);
		}
		return;
	}
	if (size < 4) {
		wrong("a register is written in part", offset);
		return;
	}
	pthread_mutex_lock(&sLock);
	register_written(offset, value);
	if (size == 8)
		register_written(offset + 4, value >> 32);
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
}


/* #pragma mark - commands */


static uint64_t*
number_at(struct context* context, uint32_t offset)
{
	/* a program may name the first engine's; then it means this one's */
	offset %= 0x2000;
	return offset >= ENGINE_NUMBERS && offset < ENGINE_NUMBERS + 16 * 8
		? &context->number[(offset - ENGINE_NUMBERS) / 8] : NULL;
}


static uint32_t
command_register(struct context* context, uint32_t offset, bool ofEngine)
{
	uint64_t* number = number_at(context, offset);

	offset &= 0x7ffffc;
	if (number != NULL)
		return *number >> offset % 8 * 8;
	if (ofEngine)
		offset += context->engine->base;
	if (offset == context->engine->base + ENGINE_OWN_TIME)
		return context->time;
	return offset < TABLE ? register_read(offset) : 0;
}


static void
set_command_register(struct context* context, uint32_t offset, uint32_t value)
{
	uint64_t* number = number_at(context, offset);
	int shift = offset % 8 * 8;

	/* the rest is about drawing, and nothing happens */
	if (number != NULL) {
		*number = (*number & ~(0xffffffffull << shift))
			| (uint64_t)value << shift;
	}
}


/* the little calculator: one operation in a word */
static void
calculate(struct context* context, const uint32_t* word, unsigned int count)
{
	uint64_t a = 0, b = 0, result = 0;
	unsigned int i;

	for (i = 0; i < count; i++) {
		unsigned int to = word[i] >> 10 & 0x3ff;
		unsigned int from = word[i] & 0x3ff;

		switch (word[i] >> 20) {
			case 0x080:
			case 0x480:
				/* or turned round: every bit the other way */
				if (from < 16) {
					*(to == 0x20 ? &a : &b) = context->number[from]
						^ (word[i] >> 30 != 0 ? ~0ull : 0);
				}
				break;
			case 0x100:
				result = a + b;
				break;
			case 0x101:
				result = a - b;
				break;
			case 0x102:
				result = a & b;
				break;
			case 0x103:
				result = a | b;
				break;
			case 0x180:
				if (to < 16)
					context->number[to] = result;
				break;
			default:
				wrong("a calculation it does not know", word[i]);
		}
	}
}


static bool
compare(uint32_t how, uint32_t memory, uint32_t given)
{
	switch (how) {
		case 0:
			return memory > given;
		case 1:
			return memory >= given;
		case 2:
			return memory < given;
		case 3:
			return memory <= given;
		case 4:
			return memory == given;
		default:
			return memory != given;
	}
}


static void
store_result(struct context* context, bool index, bool own, uint64_t address,
	const uint32_t* value, int words)
{
	int i;

	address &= ~3ull;
	if (index) {
		address = context->place + address % PAGE;
		own = true;
	}
	/* the low word last: that is the one that the driver looks at */
	for (i = words - 1; i >= 0; i--)
		store(context, address + i * 4, own, value[i]);
}


/* fills or copies "bytes" in a row; from 0 is to fill */
static void
move_bytes(struct context* context, uint64_t to, uint64_t from, uint64_t bytes,
	uint8_t with)
{
	while (bytes > 0 && !context->stuck) {
		uint64_t part = PAGE - to % PAGE;
		char* target;

		if (from != 0 && PAGE - from % PAGE < part)
			part = PAGE - from % PAGE;
		if (part > bytes)
			part = bytes;
		target = tree_place(context, to, true);
		if (target == NULL)
			return;
		if (from != 0) {
			const char* source = tree_place(context, from, false);

			if (source == NULL)
				return;
			memmove(target, source, part);
			from += part;
		} else
			memset(target, with, part);
		to += part;
		bytes -= part;
	}
}


/* the commands of the engines that copy */
static void
copy_command(struct context* context, const uint32_t* word)
{
	uint64_t to = (uint64_t)word[5] << 32 | word[4];
	unsigned int row, rows, bytes, pitch;

	switch (word[0] >> 22 & 0x7f) {
		case 0x44:
			/* a rectangle of one colour, which is always 0 here */
			rows = (word[3] >> 16) - (word[2] >> 16);
			bytes = ((word[3] & 0xffff) - (word[2] & 0xffff)) * 4;
			pitch = (word[1] & 0x3ffff) + 1;
			for (row = 0; row < rows; row++)
				move_bytes(context, to + row * pitch, 0, bytes, 0);
			break;
		case 0x42:
		{
			uint64_t from = (uint64_t)word[9] << 32 | word[8];

			rows = (word[3] >> 16) - (word[2] >> 16);
			bytes = ((word[3] & 0xffff) - (word[2] & 0xffff)) * 4;
			pitch = word[1] & 0xffff;
			for (row = 0; row < rows; row++) {
				move_bytes(context, to + row * pitch, from + row * pitch, bytes,
					0);
			}
			break;
		}
		case 0x5a:
		{
			uint64_t from = (uint64_t)word[6] << 32 | word[5];

			to = (uint64_t)word[8] << 32 | word[7];
			bytes = word[1] + 1;
			rows = 1;
			/* counted in 256 bytes, in bytes, or as a rectangle */
			if ((word[0] & 1 << 19) != 0)
				bytes *= 256;
			else if ((word[0] & 1 << 17) != 0)
				rows = word[2] + 1;
			for (row = 0; row < rows; row++) {
				move_bytes(context, to + (uint64_t)row * (word[4] + 1),
					from + (uint64_t)row * (word[3] + 1), bytes, 0);
			}
			break;
		}
		case 0x5b:
			rows = (word[0] & 1 << 17) != 0 ? word[2] + 1 : 1;
			for (row = 0; row < rows; row++) {
				move_bytes(context, to + (uint64_t)row * (word[3] + 1), 0,
					word[1] + 1, word[6] >> 24);
			}
			break;
		case 0x48:
			/* the notes about compressed memory, which this card does not have */
			break;
		default:
			wrong("a command to copy that it does not know", word[0]);
	}
}


/* the commands for the processor of protected films */
static void
secret_command(const uint32_t* word)
{
	uint64_t from = (uint64_t)word[2] << 32 | word[1];
	uint64_t to = (uint64_t)word[5] << 32 | word[4];
	unsigned int i, client;

	if ((word[0] >> 22 & 0x7f) == 1) {
		/* its firmware is there, and it runs */
		own_load(from);
		set(SECRET_STATE, 1 << 9 | 5);
		return;
	}
	if ((word[0] >> 22 & 0x7f) != 0) {
		wrong("a command for films that it does not know", word[0]);
		return;
	}
	/*	A question with a head of 36 bytes. The answer has the same head, all is
		well, and it is as long as it may be. */
	for (i = 0; i < word[6] / 4; i++)
		own_store(to + i * 4, 0);
	for (i = 0; i < 9; i++)
		own_store(to + i * 4, own_load(from + i * 4));
	own_store(to + 24, word[6]);
	own_store(to + 28, 0);
	own_store(to + 32, 0);
	client = own_load(from + 4) & 0xff;
	if (client == 7) {
		/* which version it is: 104.1 */
		own_store(to + 40, 1 << 16 | 104);
	} else if (client == 17) {
		/* the firmware for video may help with films */
		set(SECRET_FILMS, 1 << 19);
	}
}


static unsigned int
length_of(uint32_t word)
{
	if (word >> 29 == 0) {
		if (word >> 23 < 0x10)
			return 1;
		if (word >> 23 == 0x20 || word >> 23 == 0x23)
			return (word & 0x3ff) + 2;
		if (word >> 23 == 0x26)
			return (word & 0x3f) + 2;
		return (word & 0xff) + 2;
	}
	/* some of the commands that draw are one word */
	if (word >> 27 == 0xd)
		return 1;
	if (word >> 16 == 0x7917)
		return (word & 0x1ff) + 2;
	return (word & 0xff) + 2;
}


/*	Does one command from "at" and gives how many words it had. *_jump is where to go
	on, or 0. 0 words: it waits, and is looked at again later. */
static unsigned int
do_command(struct context* context, uint32_t* word, uint64_t* _jump, bool* _end)
{
	const unsigned int count = length_of(word[0]);
	const bool own = (word[0] & 1 << 22) != 0;
	const bool ofEngine = (word[0] & 1 << 19) != 0;
	uint64_t address = (uint64_t)word[2] << 32 | word[1];
	unsigned int i;

	if (word[0] >> 29 == 2) {
		if (context->engine->class == 5)
			secret_command(word);
		else if (context->engine->class == 3)
			copy_command(context, word);
		else
			wrong("an engine that does not copy must do so", word[0]);
		return count;
	}
	if (word[0] >> 24 == 0x7a) {
		if ((word[1] & 1 << 18) != 0 && !context->inBatch)
			context->forgot = true;
		if ((word[1] >> 14 & 3) == 1) {
			store_result(context, (word[1] & 1 << 21) != 0,
				(word[1] & 1 << 24) != 0, (uint64_t)word[3] << 32 | word[2],
				word + 4, 2);
		}
		return count;
	}
	if (word[0] >> 29 != 0)
		return count;

	switch (word[0] >> 23) {
		case 0x08:
			context->mayStop = (word[0] & 1) != 0;
			break;
		case 0x00:
		case 0x05:
		case 0x0d:
		case 0x0e:
			break;
		case 0x02:
			raise_interrupt(context->engine->bank, context->engine->bit,
				context->engine->identity, 1);
			break;
		case 0x0a:
			*_end = true;
			break;
		case 0x1a:
			calculate(context, word + 1, count - 1);
			break;
		case 0x1c:
			address = (uint64_t)word[3] << 32 | word[2];
			if ((word[0] & 1 << 16) != 0) {
				/* a register, and what it waits for is done at once */
				if (!compare(word[0] >> 12 & 7, register_read(word[2]), word[1]))
					wrong("it waits for a register", word[2]);
				break;
			}
			if (!compare(word[0] >> 12 & 7, load(context, address & ~3ull, own),
					word[1])) {
#ifdef I915_CARD
				/* the small processor lets it go, a turn later */
				if (context->held != 0 && context->held == (address & ~3ull)) {
					store(context, context->held, own, 0);
					context->held = 0;
				}
#endif
				return 0;
			}
			break;
		case 0x20:
			for (i = 3; i < count; i++)
				store(context, address + (i - 3) * 4, own, word[i]);
			break;
		case 0x22:
			for (i = 1; i + 1 < count; i += 2)
				set_command_register(context, word[i], word[i + 1]);
			break;
#ifdef I915_CARD
		case 0x23:
			for (i = 2; i + 1 < count; i += 2) {
				table_written(word[1] / PAGE + (i - 2) / 2,
					(uint64_t)word[i + 1] << 32 | word[i]);
			}
			break;
#endif
		case 0x24:
		{
			uint32_t value = command_register(context, word[1], ofEngine);

			store_result(context, false, own, (uint64_t)word[3] << 32 | word[2],
				&value, 1);
			break;
		}
		case 0x26:
			if ((word[0] >> 14 & 3) == 1) {
				store_result(context, (word[0] & 1 << 21) != 0,
					(word[1] & 4) != 0, address & ~4ull, word + 3,
					count > 4 ? 2 : 1);
			}
			break;
		case 0x29:
			set_command_register(context, word[1], load(context,
				((uint64_t)word[3] << 32 | word[2]) & ~3ull, own));
			break;
		case 0x2a:
			set_command_register(context, word[2],
				command_register(context, word[1], (word[0] & 1 << 18) != 0));
			break;
		case 0x2e:
			store(context, address & ~3ull, (word[0] & 1 << 21) != 0,
				load(context, ((uint64_t)word[4] << 32 | word[3]) & ~3ull, own));
			break;
#ifdef I915_CARD
		case 0x2f:
			/* only "put 1 there", with which a job of 3D holds its engine */
			if ((word[0] >> 8 & 0xff) != 4 || (word[0] & 1 << 18) == 0
					|| word[3] != 1) {
				wrong("another sum in memory than it knows", word[0]);
				break;
			}
			store(context, address & ~3ull, own, word[3]);
			context->held = address & ~3ull;
			break;
#endif
		case 0x31:
			*_jump = address & ~3ull;
			break;
		default:
			wrong("a command it does not know", word[0]);
	}
	return count;
}


/* the commands that the driver wants done each time that a context starts */
static void
do_each_time(struct context* context, uint64_t at, unsigned int words)
{
	uint32_t word[WORDS];
	uint64_t jump = 0;
	bool end = false;
	unsigned int done, i;

	for (done = 0; done < words && !end; done += i) {
		word[0] = own_load(at + done * 4);
		for (i = 1; i < length_of(word[0]) && i < WORDS; i++)
			word[i] = own_load(at + (done + i) * 4);
		if (length_of(word[0]) == 1)
			i = 1;
#ifndef I915_CARD
		if (word[0] >> 22 == (2 << 7 | 0x44)) {
			/* it writes at the end of its own page and nowhere else */
			if (tree_place(context, (uint64_t)word[5] << 32 | word[4], true)
					!= own_place((at & ~(PAGE - 1)) + PAGE - 256))
				wrong("a small copy goes astray", word[4]);
			sSmallCopies++;
		} else if (word[0] >> 23 == 0x22 && word[1] == REPAIR_WATER
				&& word[2] == 0x3ff)
			sWaterMarks++;
		else if (word[0] >> 23 == 0x29 && word[1] == ENGINE_OWN_TIME) {
			/* its own clock, as it was when it left the engine */
			if (own_place((uint64_t)word[3] << 32 | word[2])
					!= own_place(context->place + PAGE + CONTEXT_TIME * 4))
				wrong("the clock of another context", word[2]);
			if (context->ran && own_load(word[2]) != context->saved)
				wrong("another time than its clock had", own_load(word[2]));
			context->clockReads++;
		}
#endif
		do_command(context, word, &jump, &end);
		if (jump != 0) {
			wrong("a jump where none is allowed", at + done * 4);
			return;
		}
	}
}


/* gives a context its turn; true when it did something */
static bool
do_turn(struct small* small, int number)
{
	struct context* context = &small->contexts[number];
	const uint64_t words = context->place + PAGE;
	uint32_t head, tail, ring, size, each;
	uint32_t word[WORDS];
	uint64_t now;
	int turn;
	bool any = false;

	/*	Nobody looks at a context without work: the driver may take the memory of one
		that is done, without a letter (free_resources() in xe_gsc.c). */
	if (sBroken == XE_CARD_NO_ENGINE || context->stuck || !context->rung)
		return false;
	head = own_load(words + CONTEXT_HEAD * 4) & 0x1ffffc;
	tail = own_load(words + CONTEXT_TAIL * 4) & 0x1ffff8;
	if (head == tail && !context->inBatch) {
		context->busy = false;
		context->rung = false;
		return false;
	}
	ring = own_load(words + CONTEXT_START * 4);
	size = (own_load(words + CONTEXT_RING * 4) & 0x1ff000) + PAGE;
	context->tree = (uint64_t)own_load(words + CONTEXT_TREE_HIGH * 4) << 32
		| own_load(words + CONTEXT_TREE * 4);
	/* a job that waits has the engine, too */
	now = clock_ticks();
	context->time += context->busy ? now - context->seen : 1;
	context->seen = now;
	context->busy = true;

	context->clockReads = 0;
	each = own_load(words + CONTEXT_EXTRA * 4);
	if ((each & 0x3f) != 0)
		do_each_time(context, each & ~0x3fu, (each & 0x3f) * 16);
	each = own_load(words + CONTEXT_EACH * 4);
	if ((each & 1) != 0)
		do_each_time(context, each & ~0xfffu, PAGE / 2 / 4);
#ifndef I915_CARD
	/* every engine but the one for protected films */
	if (context->engine->class != 5) {
		if (context->clockReads != 3)
			wrong("the clock is not read again", number);
		sClocksRead++;
	}
#endif

	context->keeps = false;
	for (turn = 0; turn < TURN && !context->stuck; turn++) {
		uint64_t jump = 0;
		bool end = false;
		unsigned int count, i;

		if (!context->inBatch && head == tail)
			break;
#define NEXT_WORD(n) \
	(context->inBatch \
		? load(context, context->batch + (n) * 4, !context->batchHasTree) \
		: own_load(ring + (head + (n) * 4) % size))
		word[0] = NEXT_WORD(0);
		if (context->stuck)
			break;
		count = length_of(word[0]);
		for (i = 1; i < count; i++)
			word[i] = NEXT_WORD(i);
		for (; i < 16; i++)
			word[i] = 0;
#undef NEXT_WORD
		count = do_command(context, word, &jump, &end);
		if (count == 0)
			break;
		any = true;
		if (!context->inBatch)
			head = (head + count * 4) % size;
		else
			context->batch += count * 4;
		if (end) {
			if (!context->inBatch)
				wrong("the end of a batch in the ring", head);
			context->inBatch = false;
			sCounts.batches++;
		} else if (jump != 0) {
			if (!context->inBatch) {
				context->batchHasTree = (word[0] & 1 << 8) != 0;
#ifndef I915_CARD
				/* the jobs of programs are the only ones on this engine with a tree */
				if (IS_SAFE_WAY && context->batchHasTree
						&& context->engine->class == 0) {
					if (!context->forgot)
						wrong("a job starts with old addresses", number);
					sForgetsFirst++;
				}
#endif
				context->forgot = false;
			}
			context->inBatch = true;
			context->batch = jump;
		}
	}

#ifndef I915_CARD
	context->keeps = sKeepsEngines && turn == TURN && context->inBatch
		&& !context->stuck;
#endif

	/* the driver looks here how long a job ran */
	now = clock_ticks();
	context->time += now - context->seen;
	context->seen = now;
	set(context->engine->base + ENGINE_OWN_TIME, context->time);
	own_store(words + CONTEXT_TIME * 4, context->time);
	own_store(words + (CONTEXT_TIME + 2) * 4, 0);
	own_store(words + CONTEXT_HEAD * 4, head);
	context->saved = context->time;
	context->ran = true;
#ifndef I915_CARD
	if (context->leaving && (context->stuck || !context->inBatch)) {
		context->leaving = context->enabled = false;
		send_event(small, LETTER_MODE_DONE, number, 0, 2);
	}
#endif
	if (context->stuck) {
		/* the program did what it may not: its context goes, and the driver hears */
		context->inBatch = false;
		send_event(small, LETTER_FAULT, number, 0, 1);
		send_event(small, LETTER_RESET, number, 0, 1);
	}
	return any;
}


#ifdef I915_CARD
#include "xe_card_i915.c"
#else
/*	Whether a context can have its engine. One that keeps it is thrown off after so long
	as xe says without being asked, 640 ms, when the small processor may do that. */
static bool
gets_engine(struct small* small, int number)
{
	struct context* context = &small->contexts[number];
	int i;

	for (i = 0; i < small->count; i++) {
		struct context* other = &small->contexts[i];

		if (i == number || !other->known || !other->enabled || other->stuck
				|| !other->keeps || other->engine != context->engine)
			continue;
		if (!context->rung)
			return false;
		if (context->waits == 0)
			context->waits = clock_ticks();
		if (small->keepsEngines
				|| clock_ticks() - context->waits < 640 * 19200ull)
			return false;
		other->stuck = true;
		other->inBatch = other->keeps = false;
		send_event(small, LETTER_RESET, i, 0, 1);
	}
	context->waits = 0;
	return true;
}
#endif


static void
wait_a_little(int microseconds)
{
	struct timespec until;

	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_nsec += microseconds * 1000l;
	if (until.tv_nsec >= 1000000000) {
		until.tv_nsec -= 1000000000;
		until.tv_sec++;
	}
	pthread_cond_timedwait(&sChanged, &sLock, &until);
}


static void*
small_main(void* _small)
{
	struct small* small = _small;

	pthread_mutex_lock(&sLock);
	while (!sQuit) {
		bool any = false, runs = false;
		int i;

		if (small->asked) {
			/* or it was one in the registers, which has its answer */
			small->asked = false;
			any = small->on;
			if (small->on)
				read_letters(small);
		}
#ifdef I915_CARD
		for (i = 0; small->on && i < (int)ENGINES; i++) {
			if (kEngines[i].half == small->half)
				any |= engine_turn(small, i, &runs);
		}
#else
		for (i = 0; small->on && i < small->count; i++) {
			if (small->contexts[i].known && small->contexts[i].enabled) {
				runs = true;
				if (gets_engine(small, i))
					any |= do_turn(small, i);
			}
		}
#endif
		/* the driver gets a turn, also when a batch never ends */
		if (any)
			wait_a_little(5);
		else if (runs)
			wait_a_little(200);
		else
			pthread_cond_wait(&sChanged, &sLock);
	}
	pthread_mutex_unlock(&sLock);
	return NULL;
}


#ifndef I915_CARD
static void*
interrupt_main(void* unused)
{
	pthread_mutex_lock(&sLock);
	while (!sQuit) {
		void (*hook)(void*) = sHook;
		void* data = sHookData;

		if (!sRings || hook == NULL || (get(ALL_IRQ) & 1u << 31) == 0) {
			pthread_cond_wait(&sChanged, &sLock);
			continue;
		}
		sRings = false;
		sCounts.interrupts++;
		sHookRuns = true;
		pthread_mutex_unlock(&sLock);
		gHostInterrupt = 1;
		hook(data);
		gHostInterrupt = 0;
		pthread_mutex_lock(&sLock);
		sHookRuns = false;
		pthread_cond_broadcast(&sChanged);
	}
	pthread_mutex_unlock(&sLock);
	return NULL;
}


#endif


/* #pragma mark - for the test */


/* a page of the card's own memory, as a program sees it */
static char*
seen_by_programs(unsigned long long physical)
{
	return physical >= WINDOW && physical < WINDOW + sSeenSize
		? sWindow + (physical - WINDOW) : NULL;
}


static int
read_firmware(const char* path, void** data, unsigned long* size)
{
	const char* name = strrchr(path, '/');
	char own[512];
	FILE* file;

	snprintf(own, sizeof(own), "%s%s", getenv("FIRMWARE"), name);
	file = fopen(own, "rb");
	if (file == NULL) {
		/* the files of an Arc A are in the folder of i915 */
		snprintf(own, sizeof(own), "%s/../i915%s", getenv("FIRMWARE"), name);
		file = fopen(own, "rb");
	}
	fprintf(stderr, "card: firmware%s: %s\n", name, file != NULL ? "yes" : "no");
	if (file == NULL)
		return -ENOENT;
	fseek(file, 0, SEEK_END);
	*size = ftell(file);
	rewind(file);
	*data = lx_haiku_malloc(*size + 1, 1);
	if (*data == NULL || fread(*data, 1, *size, file) != *size)
		abort();
	fclose(file);
	return 0;
}


static int
from_environment(const char* name)
{
	const char* value = getenv(name);

	return value != NULL ? atoi(value) : 0;
}


int
xe_card_has_memory(void)
{
	const char* card = getenv("CARD");

	return card != NULL && (card[0] == 'a' || card[0] == 'b');
}


int
xe_card_is_arc_a(void)
{
	const char* card = getenv("CARD");

	return card != NULL && card[0] == 'a';
}


int
xe_card_is_safe_way(void)
{
	return !xe_card_is_arc_a();
}


static const struct model*
wanted(void)
{
	return xe_card_is_arc_a() ? &kArcA : xe_card_has_memory() ? &kArcB
		: &kLunarLake;
}


unsigned int
xe_card_device(void)
{
	return wanted()->device;
}


int
xe_card_broken(void)
{
	return from_environment("BROKEN");
}


int
xe_card_only_rests(void)
{
	return from_environment("REST");
}


int
xe_card_only_programs(void)
{
	return from_environment("PROGRAMS");
}


unsigned long long
xe_card_picture(unsigned long* _bytes)
{
	*_bytes = PICTURE_BYTES;
	return WINDOW + (sHasMemory ? 0 : SMALL_PICTURE);
}


/* writes the picture and its entries, or looks whether they are still there */
static bool
use_picture(bool write)
{
	const uint64_t memory = sHasMemory ? 0 : SMALL_PICTURE;
	const uint64_t place = sHasMemory ? LARGE_PICTURE_PLACE : SMALL_PICTURE_PLACE;
	uint64_t at;

	for (at = 0; at < PICTURE_BYTES; at += PAGE) {
		uint64_t* entry = (uint64_t*)(sRegisters + TABLE + (place + at) / PAGE
			* 8);
		uint32_t* word = (uint32_t*)(sWindow + memory + at);

		if (write) {
			*entry = (memory + at) | PRESENT | OWN_DEVICE;
			word[0] = word[PAGE / 4 - 1] = 0x336698 + at;
		} else if ((*entry & (ADDRESS_BITS | PRESENT | OWN_DEVICE))
					!= ((memory + at) | PRESENT | OWN_DEVICE)
				|| word[0] != 0x336698 + at
				|| word[PAGE / 4 - 1] != 0x336698 + at) {
			return false;
		}
	}
	return true;
}


static void
set_up_registers(void)
{
	const unsigned int video = VIDEO_HALF;
	unsigned int i;

	for (i = 0; i < ENGINES; i++) {
		set(kEngines[i].base + ENGINE_NUMBER, (kEngines[i].identity >> 16 & 7)
			| kEngines[i].identity >> 20 << 4);
		/* so long without work, 64 us, and it goes to sleep */
		set(kEngines[i].base + ENGINE_PATIENCE, 100);
	}
	/* 20.04 with video 20.00, or 20.01 with 13.01, and which try of it */
	set(VERSION, sModel->version);
	set(video + VERSION, sModel->videoVersion);
	/* one clock of 38.4 MHz, halved */
	set(CLOCK_MODE, 2 << 3 | 2 << 1);
	set(video + CLOCK_MODE, 2 << 3 | 2 << 1);
	/* eight parts with eight units each, two banks of cache, one engine for video */
	/* a card from the shop, not one of the first tries */
	set(FUSES_SOLD, 1 << 2);
	set(video + FUSES_SOLD, 1 << 2);
	set(FUSES_COUNT, 0x1 << 16);
	set(FUSES_DRAW, 0xff);
	set(FUSES_COMPUTE, 0xff);
	set(FUSES_UNITS, 0xff);
	set(FUSES_CACHE, 0x1 << 16 | 0xf);
	set((sModel->hasTwoHalves ? video : 0) + FUSES_VIDEO, 0x1 << 16 | 0x1);
	if (sModel == &kArcA) {
		/* 32 parts with sixteen units each; a bit is two of them */
		set(FUSES_DRAW, 0xffffffff);
		set(FUSES_COMPUTE, 0xffffffff);
	}
	set(CONTROL, 1 << 7);
	small_stops(&sSmall[0]);
	small_stops(&sSmall[1]);
	/* 400 to 2050 MHz, best at 800 */
	set(0x138000, 24 << 16 | 123);
	set(0x138008, 48);
	set(0x13800c, 48);
	set(0x138020, 24 << 16 | 123);
	set(0x138028, 48);
	set(0x13802c, 48);
	if (sHasMemory) {
		/* 1 GB of memory: for the driver, for compression, and set apart */
		set(0x1083a0, (LARGE_WINDOW >> 30) << 8);
		if (sModel == &kArcA)
			set(COMPRESSION_OLD, COMPRESSION >> 16 << 8);
		else
			set(COMPRESSION_LOW, COMPRESSION | 1);
		set(0x108100, ENTRIES);
		set(0x1080c0, STOLEN);
		set(0x1082c0, 3 << 7);
	} else {
		/* 64 MB set apart, 8 MB of it for firmware */
		set(0x108040, 2 << 8 | 3 << 6);
		set(0x1082c0, 3 << 7);
	}
}


static void
plug(const struct model* model)
{
	unsigned int i;

	sModel = model;
	sHasMemory = model->hasMemory;
	sBroken = xe_card_broken();
	sWindowSize = sHasMemory ? LARGE_WINDOW : SMALL_WINDOW;
	sSeenSize = sHasMemory && xe_card_only_programs() == 4 ? LARGE_WINDOW / 4
		: sWindowSize;
	sRegisters = mmap(NULL, REGISTERS_SIZE, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	sWindow = mmap(NULL, sWindowSize, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (sRegisters == MAP_FAILED || sWindow == MAP_FAILED)
		abort();
	/* as after power came on; the one before may have been left in any state */
	memset(sConfig, 0, sizeof(sConfig));
	memset(sSmall, 0, sizeof(sSmall));
	memset(&sCounts, 0, sizeof(sCounts));
	memset(sWaiting, 0, sizeof(sWaiting));
	memset(sReasons, 0, sizeof(sReasons));
#ifndef I915_CARD
	sRanges = sForgetsAll = sClocksRead = sForgetsFirst = 0;
#endif
	sRings = false;
	*(uint32_t*)&sConfig[BRIDGE][0x00] = (uint32_t)model->bridge << 16 | 0x8086;
	*(uint32_t*)&sConfig[BRIDGE][0x08] = 0x06000000;
	*(uint32_t*)&sConfig[CARD][0x00] = (uint32_t)model->device << 16 | 0x8086;
	*(uint32_t*)&sConfig[CARD][0x04] = 0x00100006;
	/* the chip of an Arc A that was sold is C0 */
	*(uint32_t*)&sConfig[CARD][0x08] = model == &kArcA ? 0x03000008 : 0x03000004;
	*(uint32_t*)&sConfig[CARD][0x10] = (uint32_t)REGISTERS | 0x4;
	*(uint32_t*)&sConfig[CARD][0x14] = REGISTERS >> 32;
	*(uint32_t*)&sConfig[CARD][0x18] = (uint32_t)WINDOW | 0xc;
	*(uint32_t*)&sConfig[CARD][0x1c] = WINDOW >> 32;
	*(uint32_t*)&sConfig[CARD][0x2c] = 0x11008086;
	sConfig[CARD][0x34] = 0xac;
	*(uint32_t*)&sConfig[CARD][0xac] = 0x00800005;
	for (i = 0; i < 2; i++) {
		sSmall[i].half = i;
		sSmall[i].contexts = calloc(CONTEXTS, sizeof(struct context));
	}
	set_up_registers();
#ifdef I915_CARD
	set_up_i915();
#else
	use_picture(true);
	gHostReadFile = read_firmware;
	gHostCardMemory = seen_by_programs;
#endif
	sQuit = false;
	for (i = 0; i < 2; i++)
		pthread_create(&sSmall[i].thread, NULL, small_main, &sSmall[i]);
	pthread_create(&sInterrupts, NULL, interrupt_main, NULL);
}


void
xe_card_plug(void)
{
	plug(wanted());
}


void
xe_card_unplug(void)
{
	char* registers = sRegisters;
	int i;

	pthread_mutex_lock(&sLock);
	sQuit = true;
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
	for (i = 0; i < 2; i++) {
		pthread_join(sSmall[i].thread, NULL);
		free(sSmall[i].contexts);
	}
	pthread_join(sInterrupts, NULL);
	if (sHook != NULL)
		host_fail("the driver kept the interrupt");
	if (sMaps != 0)
		host_fail("the driver kept registers of the card");
	if (sTables != 0)
		host_fail("the driver kept its place in the IOMMU");
	__atomic_store_n(&sRegisters, NULL, __ATOMIC_RELEASE);
	/* who only looks (intel_card_show()) has the lock */
	pthread_mutex_lock(&sLock);
	munmap(registers, REGISTERS_SIZE);
	munmap(sWindow, sWindowSize);
	pthread_mutex_unlock(&sLock);
#ifndef I915_CARD
	gHostReadFile = NULL;
	gHostCardMemory = NULL;
#endif
}


void
xe_card_lose(void)
{
	pthread_mutex_lock(&sLock);
	sBroken = XE_CARD_NO_ANSWER;
	pthread_mutex_unlock(&sLock);
}


void
xe_card_expect_faults(int yes)
{
	pthread_mutex_lock(&sLock);
	sFaultsExpected = yes != 0;
	pthread_mutex_unlock(&sLock);
}


#ifndef I915_CARD
void
xe_card_keep_engines(int yes)
{
	pthread_mutex_lock(&sLock);
	sKeepsEngines = yes != 0;
	pthread_mutex_unlock(&sLock);
}


#endif
void
xe_card_count(struct xe_card_counts* counts)
{
	pthread_mutex_lock(&sLock);
	*counts = sCounts;
	pthread_mutex_unlock(&sLock);
}


void
xe_card_show(void)
{
	int i, known = 0;

	pthread_mutex_lock(&sLock);
	if (!use_picture(false))
		host_fail("the picture of the firmware is gone");
#ifndef I915_CARD
	if (sModel == &kArcA && sCounts.batches > 0) {
		if ((get(REPAIR_CACHE) & 1 << 19) == 0)
			host_fail("the repair of the cache is not there");
		if ((get(REPAIR_COPY) & (3 << 27 | 3 << 11)) != (3 << 27 | 1 << 11))
			host_fail("the repair of the engine that copies is not there");
		if (sWaterMarks == 0)
			host_fail("the repair of the water mark is not there");
		/* the start of xe copies nothing, the jobs of programs do */
		if (sCounts.own > 0 && sCounts.batches >= 40 && sSmallCopies == 0)
			host_fail("the repair before each copy is not there");
	}
	for (i = 0; i < (sModel->hasTwoHalves ? 2 : 1); i++) {
		/* it hears about sleep at the end of a start; one that is off heard nothing */
		if (sCounts.batches == 0 || !sSmall[i].on)
			continue;
		if (IS_SAFE_WAY ? !sSmall[i].isAwake : !sSmall[i].sleeps)
			host_fail("the driver said nothing about sleep");
		if (!IS_SAFE_WAY && get(half_base(i) + SLEEP_IN_PARTS) == 0)
			host_fail("an Arc A does not sleep in parts");
	}
	/* an Arc A keeps what it has */
	if (!IS_SAFE_WAY && sForgetsAll > 0)
		host_fail("an Arc A forgets all addresses");
	fprintf(stderr, "card: forgot all addresses %u times and a range %u times, "
		"%u jobs that forgot first, %u clocks read again, %u full resets\n",
		sForgetsAll, sRanges, sForgetsFirst, sClocksRead, sCounts.full_resets);
#endif
	for (i = 0; i < CONTEXTS; i++) {
		known += (sSmall[0].contexts[i].known ? 1 : 0)
			+ (sSmall[1].contexts[i].known ? 1 : 0);
	}
	fprintf(stderr, "card: %u letters, %u contexts (%d now), %u batches, "
		"%u interrupts, %u faults, %u resets\n", sCounts.letters,
		sCounts.contexts, known, sCounts.batches, sCounts.interrupts,
		sCounts.faults, sCounts.resets);
	pthread_mutex_unlock(&sLock);
}


/* #pragma mark - the bus */


static int
find(int bus, int device, int function)
{
	if (function != 0)
		return -1;
	if (bus == 0 && device == 0)
		return BRIDGE;
	/* one is a part of the processor, the other is in a slot */
	return bus == (sHasMemory ? 3 : 0) && device == (sHasMemory ? 0 : 2)
		? CARD : -1;
}


int
lx_haiku_pci_get_nth(int index, struct lx_haiku_pci_info* info)
{
	const unsigned char* config;

	if (index >= DEVICES)
		return -ENOENT;
	config = sConfig[index];
	memset(info, 0, sizeof(*info));
	info->vendor_id = *(const uint16_t*)&config[0x00];
	info->device_id = *(const uint16_t*)&config[0x02];
	info->subsystem_vendor_id = *(const uint16_t*)&config[0x2c];
	info->subsystem_id = *(const uint16_t*)&config[0x2e];
	info->revision = config[0x08];
	info->class_api = config[0x09];
	info->class_sub = config[0x0a];
	info->class_base = config[0x0b];
	if (index == CARD) {
		info->bus = sHasMemory ? 3 : 0;
		info->device = sHasMemory ? 0 : 2;
		info->bar_address[0] = REGISTERS;
		info->bar_size[0] = REGISTERS_SIZE;
		info->bar_flags[0] = 2;
		info->bar_address[2] = WINDOW;
		info->bar_size[2] = sSeenSize;
		info->bar_flags[2] = 2 | 4;
	}
	return 0;
}


unsigned int
lx_haiku_pci_read(int bus, int device, int function, int offset, int size)
{
	int which = find(bus, device, function);
	unsigned int value = 0;

	if (which < 0)
		return ~0u;
	memcpy(&value, &sConfig[which][offset], size);
	return value;
}


void
lx_haiku_pci_write(int bus, int device, int function, int offset, int size,
	unsigned int value)
{
	int which = find(bus, device, function);

#ifdef I915_CARD
	if (which != CARD || offset != 0x04 || (value & 0x6) != 0x6)
		wrong("the driver sets up the card on the bus", offset);
#else
	fprintf(stderr, "card: configuration %d:%d.%d %#x = %#x\n", bus, device,
		function, offset, value);
#endif
	if (which >= 0)
		memcpy(&sConfig[which][offset], &value, size);
}


#ifndef I915_CARD
int
lx_haiku_pci_enable_msi(int bus, int device, int function)
{
	return 77;
}


void
lx_haiku_pci_disable_msi(int bus, int device, int function)
{
}


void*
lx_haiku_install_interrupt(unsigned int vector, void (*hook)(void*), void* data)
{
	pthread_mutex_lock(&sLock);
	sHookData = data;
	sHook = hook;
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
	return &sHook;
}


void
lx_haiku_remove_interrupt(void* handle)
{
	pthread_mutex_lock(&sLock);
	sHook = NULL;
	while (sHookRuns)
		pthread_cond_wait(&sChanged, &sLock);
	pthread_mutex_unlock(&sLock);
}


#endif


void*
lx_haiku_map_physical(unsigned long long physical, unsigned long size, int type)
{
	char* place = NULL;

	if (physical >= REGISTERS && physical + size <= REGISTERS + REGISTERS_SIZE)
		place = sRegisters + (physical - REGISTERS);
#ifdef I915_CARD
	else if (sModel->hasTwoHalves && physical >= WINDOW
			&& physical + size <= WINDOW + sSeenSize)
#else
	else if (physical >= WINDOW && physical + size <= WINDOW + sSeenSize)
#endif
		place = sWindow + (physical - WINDOW);
	else {
		wrong("the driver maps what is not its own", physical);
		return NULL;
	}
	__atomic_add_fetch(&sMaps, 1, __ATOMIC_SEQ_CST);
#ifdef I915_CARD
	__atomic_add_fetch(&sMapped, 1, __ATOMIC_SEQ_CST);
#endif
	return place;
}


void
lx_haiku_unmap_physical(void* address)
{
	__atomic_sub_fetch(&sMaps, 1, __ATOMIC_SEQ_CST);
}


/* there is no IOMMU: the card sees memory where it is */

int
lx_haiku_dma_open(int bus, int device, int function, void** _handle, int* _mode)
{
	*_handle = &sTables;
	*_mode = LX_HAIKU_DMA_NO_IOMMU;
	__atomic_add_fetch(&sTables, 1, __ATOMIC_SEQ_CST);
	return 0;
}


void
lx_haiku_dma_close(void* handle)
{
	__atomic_sub_fetch(&sTables, 1, __ATOMIC_SEQ_CST);
}


int
lx_haiku_dma_map(void* handle, unsigned long long physical, unsigned long size,
	int device_writes, unsigned long long* _address)
{
	host_fail("mapped without an IOMMU that translates");
	return -ENODEV;
}


void
lx_haiku_dma_unmap(void* handle, unsigned long long address, unsigned long size)
{
	host_fail("unmapped without an IOMMU that translates");
}
