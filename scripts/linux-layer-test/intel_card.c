/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up card for i915 itself: enough of a Comet Lake (graphics version 9)
 * that Intel's own driver starts on it, unchanged. It has the registers that
 * the driver waits for, a table of addresses, four engines and an interrupt.
 *
 * An engine is a thread that does what the card does with the two contexts it is
 * given: it loads the one, reads commands from its ring and from the buffers of
 * programs, through the page tables that the driver wrote, saves it when another
 * must run, and writes down what it did where the driver looks for it. It knows
 * the commands that move numbers and wait. A command that draws is read over.
 *
 * It says nothing about what a real card does differently: its caches, its table
 * of recent addresses, its power, its speed and the faults in its design are not
 * here. The numbers of registers, bits and commands are those of i915's own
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

#define PAGE			4096ul
#define REGISTERS		0x6000000000ull
#define REGISTERS_SIZE	0x1000000ul
#define TABLE			0x800000ul		/* in the registers: 2 MB of entries */
#define TABLE_SIZE		0x200000ul
#define WINDOW			0x4000000000ull
#define WINDOW_SIZE		0x10000000ul

#define PRESENT			0x1ull
#define ADDRESS_BITS	0x7ffffff000ull

/* registers of the card */
#define FUSE_CONTROL	0x9120
#define CLOCK_MODE		0xa26c
#define DOMAIN_RESET	0x941c
#define MASTER_IRQ		0x44200
#define MASTER_ENABLE	0x80000000u
#define BANKS			0x44300
#define SMALL_STATUS	0xc000		/* of the card's own small processor */
#define SMALL_IN_RESET	0x1
#define MAILBOX			0x138124
#define MAILBOX_READY	0x80000000u
#define SCREEN_START	0x40000		/* the engines have nothing in between */
#define SCREEN_END		0x80000

/* registers of an engine, from its base */
#define RING_TAIL		0x30
#define RING_HEAD		0x34
#define RING_START		0x38
#define RING_CONTROL	0x3c
#define RING_STATUS_PAGE	0x80
#define RING_MODE		0x9c
#define RING_MASK		0xa8
#define RING_RESET		0xd0
#define RING_SUBMIT		0x230
#define RING_CONTEXT	0x238		/* the number of the context that runs */
#define RING_RUN_LIST	0x29c
#define RING_TIME		0x358
#define RING_EVENTS		0x3a0
#define RING_NUMBERS	0x600		/* 16 registers of 64 bits to count with */
#define ENGINE_SPACE	0x800

#define STOP_RING		0x100
#define MODE_IDLE		0x200
#define RESET_ASKED		0x1
#define RESET_READY		0x2

/* bits of an engine's interrupts */
#define IRQ_USER		0x001
#define IRQ_SWITCH		0x100

/* an event for the driver */
#define EVENT_FROM_IDLE	0x0001
#define EVENT_PREEMPTED	0x0002
#define EVENT_NEXT		0x0004
#define EVENT_TO_IDLE	0x0008
#define EVENT_COMPLETE	0x0010
#define EVENT_SAME		0x8000
#define EVENTS			6

/* words of a context, in the second page of it */
#define CONTEXT_CONTROL	3
#define CONTEXT_HEAD	5
#define CONTEXT_TAIL	7
#define CONTEXT_START	9
#define CONTEXT_RING	11
#define CONTEXT_BATCH_HIGH	13
#define CONTEXT_BATCH	15
#define CONTEXT_CLOCK	0x23		/* how long this context ran, in ticks */
#define CONTEXT_TREE_HIGH	0x31
#define CONTEXT_TREE	0x33
#define CONTEXT_NUMBERS	0x380		/* where a real card keeps other things */

/* words of the page with an engine's status */
#define STATUS_EVENTS	0x10
#define STATUS_LAST		0x1f

struct engine {
	const char* name;
	unsigned int base;
	int bank, shift;
	unsigned int master;
	unsigned int domain;
	pthread_t thread;

	uint32_t given[4];
	int givenCount;
	bool waiting;				/* two contexts that it has not looked at yet */
	uint32_t next[2][2];

	bool running;
	uint32_t port[2][2];		/* what it has; the first one runs */
	uint64_t tree;
	bool inBatch, batchHasTree;
	uint64_t batch;
	bool mayStop;				/* between commands, for another context */
	uint64_t number[16];
	uint64_t countedFrom;		/* ticks; when this context came, or was saved */
	unsigned int lastEvent;
};

static struct engine sEngines[INTEL_ENGINES] = {
	{ "render", 0x02000, 0, 0, 0x01, 0x02 },
	{ "copy", 0x22000, 0, 16, 0x02, 0x08 },
	{ "video", 0x12000, 1, 0, 0x04, 0x04 },
	{ "enhance", 0x1a000, 3, 0, 0x40, 0x10 },
};

#ifdef R5_I915_SCREEN
enum { BRIDGE, CARD, CHIPSET, DEVICES };
#else
enum { BRIDGE, CARD, DEVICES };
#endif

static unsigned char sConfig[DEVICES][4096];
static char* sRegisters;
static int sMaps;
/* how often a driver asked for its registers since it was plugged in */
static int sMapped;
static int sTables;
static unsigned long sScreen, sScreenEnd;
static bool sQuit, sIgnoreResets;
static bool sAway;
static bool sOwnerRuns;
static struct intel_card_counts sCounts;
static void (*sOwner)(unsigned int master);
static pthread_t sInterrupts;

/* one lock for all of the card; who has it calls nobody else */
static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sChanged = PTHREAD_COND_INITIALIZER;


static void
wrong(const char* what, const struct engine* engine, uint64_t value)
{
	char text[200];

	snprintf(text, sizeof(text), "the card: %s (%s, 0x%llx)", what,
		engine != NULL ? engine->name : "-", (unsigned long long)value);
	host_fail(text);
}


static char* own_place(const struct engine* engine, uint64_t address);
static uint32_t load(const struct engine* engine, uint64_t address, bool own);
static void store(const struct engine* engine, uint64_t address, bool own,
	uint32_t value);


/* #pragma mark - registers; the caller has the lock */


static uint32_t
get(unsigned int offset)
{
	return __atomic_load_n((uint32_t*)(sRegisters + offset), __ATOMIC_RELAXED);
}


static void
set(unsigned int offset, uint32_t value)
{
	__atomic_store_n((uint32_t*)(sRegisters + offset), value, __ATOMIC_RELAXED);
}


/* the high half of the value says which bits of the low half count */
static void
set_masked(unsigned int offset, uint32_t value)
{
	uint32_t mask = value >> 16;

	set(offset, (get(offset) & ~mask) | (value & mask));
}


#include "intel_card_small.c"
#include "intel_card_screen.c"


static uint32_t
master_level(void)
{
	uint32_t level = 0;
	int i;

	for (i = 0; i < INTEL_ENGINES; i++) {
		unsigned int bank = BANKS + sEngines[i].bank * 0x10;

		if ((get(bank + 8) & get(bank + 12) & 0xffffu << sEngines[i].shift)
				!= 0)
			level |= sEngines[i].master;
	}
	i = BANKS + SMALL_BANK * 0x10;
	if ((get(i + 8) & get(i + 12) & SMALL_IRQ) != 0)
		level |= SMALL_MASTER;
#ifdef R5_I915_SCREEN
	level |= screen_level();
#endif
	return level;
}


static void
raise_interrupt(struct engine* engine, uint32_t bits)
{
	unsigned int bank = BANKS + engine->bank * 0x10;

	/* both masks have the bits where the bank has them */
	bits = bits << engine->shift & ~get(engine->base + RING_MASK)
		& ~get(bank + 4);
	if (bits == 0)
		return;
	/*	A second one before the driver has cleared the first is lost. A card may
		keep it; the driver must not need that. */
	set(bank + 8, get(bank + 8) | bits);
	pthread_cond_broadcast(&sChanged);
}


static uint64_t
clock_ticks(void)
{
	struct timespec time;

	/* 12 million in a second, as this card has */
	clock_gettime(CLOCK_MONOTONIC, &time);
	return time.tv_sec * 12000000ull + time.tv_nsec * 12 / 1000;
}


static void
reset_engine(struct engine* engine)
{
	memset(engine->given, 0, sizeof(engine->given));
	engine->givenCount = 0;
	engine->waiting = engine->running = engine->inBatch = false;
	engine->lastEvent = EVENTS - 1;
	memset(sRegisters + engine->base, 0, ENGINE_SPACE);
	set(engine->base + RING_MASK, ~0u);
	set(engine->base + RING_MODE, MODE_IDLE);
}


static void
submit(struct engine* engine, uint32_t value)
{
	engine->given[engine->givenCount++] = value;
	if (engine->givenCount < 4)
		return;
	engine->givenCount = 0;
	if ((get(engine->base + RING_RUN_LIST) & 0x8000) == 0)
		wrong("contexts for an engine that does not take them", engine, 0);
	if (engine->waiting)
		wrong("contexts before it saw the last ones", engine, 0);
	/* the second one comes first, and of each the high half */
	engine->next[1][1] = engine->given[0];
	engine->next[1][0] = engine->given[1];
	engine->next[0][1] = engine->given[2];
	engine->next[0][0] = engine->given[3];
	if ((engine->next[0][0] & PRESENT) == 0)
		wrong("no first context", engine, engine->next[0][0]);
	engine->waiting = true;
}


static void
engine_written(struct engine* engine, unsigned int offset, uint32_t value)
{
	switch (offset) {
		case RING_SUBMIT:
			submit(engine, value);
			break;
		case RING_MODE:
			set_masked(engine->base + offset, value);
			break;
		case RING_RUN_LIST:
			set_masked(engine->base + offset, value);
			break;
		case RING_RESET:
			set_masked(engine->base + offset, value);
			set_masked(engine->base + offset, RESET_READY << 16
				| ((get(engine->base + offset) & RESET_ASKED) != 0
					? RESET_READY : 0));
			break;
		case RING_EVENTS:
			set_masked(engine->base + offset, value);
			engine->lastEvent = get(engine->base + offset) & 0xf;
			break;
		case 0xb0:
			/* errors: a 1 takes one away */
			set(engine->base + offset, get(engine->base + offset) & ~value);
			break;
		default:
			set(engine->base + offset, value);
	}
}


static void
register_written(unsigned int offset, uint32_t value)
{
	/* where to ask for power, and where the answer comes */
	static const unsigned int kPower[][2] = {
		{ 0xa278, 0xd84 }, { 0xa270, 0xd88 }, { 0xa188, 0x130044 } };
	int i;

	for (i = 0; i < INTEL_ENGINES; i++) {
		if (offset - sEngines[i].base < ENGINE_SPACE) {
			engine_written(&sEngines[i], offset - sEngines[i].base, value);
			return;
		}
	}
	for (i = 0; i < 3; i++) {
		if (offset == kPower[i][0]) {
			set_masked(offset, value);
			set(kPower[i][1], get(offset));
			return;
		}
	}
	if (offset >= BANKS && offset < BANKS + 0x40 && offset % 0x10 == 8) {
		set(offset, get(offset) & ~value);
		return;
	}
	if (offset >= 0x4260 && offset <= 0x4274) {
		/* "forget the addresses": done at once */
		set(offset, 0);
		return;
	}
	if (small_written(offset, value))
		return;
#ifdef R5_I915_SCREEN
	if (screen_written(offset, value))
		return;
#endif
	switch (offset) {
		case MASTER_IRQ:
			set(offset, value & MASTER_ENABLE);
			return;
		case MAILBOX:
			/* the processor's firmware answers "done" and 0 */
			set(offset, value & MAILBOX_READY ? 0 : value);
			return;
		case DOMAIN_RESET:
			set(offset, value);
			if (sIgnoreResets)
				return;
			if ((value & 1) != 0)
				sCounts.fullResets++;
			if ((value & (1 | SMALL_DOMAIN)) != 0)
				small_reset();
			for (i = 0; i < INTEL_ENGINES; i++) {
				if ((value & (1 | sEngines[i].domain)) == 0)
					continue;
				if ((value & 1) == 0)
					sCounts.resets++;
				reset_engine(&sEngines[i]);
			}
			set(offset, 0);
			return;
	}
	set(offset, value);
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

	if (offset >= 0 && __atomic_load_n(&sAway, __ATOMIC_ACQUIRE))
		wrong("read while it sleeps", NULL, offset);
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
	if (offset == MASTER_IRQ)
		value = get(offset) | master_level();
	else if (offset % ENGINE_SPACE == RING_TIME
			&& (offset < SCREEN_START || offset >= SCREEN_END))
		value = (uint32_t)clock_ticks();
#ifdef R5_I915_SCREEN
	else if (size == 4 && screen_read(offset, (uint32_t*)&value))
		;
#endif
	else
		memcpy(&value, sRegisters + offset, size);
	pthread_mutex_unlock(&sLock);
	return value;
}


void
host_register_write(volatile void* address, unsigned long long value,
	unsigned int size)
{
	long offset = offset_of(address);

	if (offset >= 0 && __atomic_load_n(&sAway, __ATOMIC_ACQUIRE))
		wrong("written while it sleeps", NULL, offset);
	if (offset < 0 || offset >= (long)TABLE) {
		if (offset >= 0) {
			unsigned long place = (offset - TABLE) / 8 * PAGE;

			if (offset >= (long)(TABLE + TABLE_SIZE))
				wrong("written behind the table", NULL, offset);
			if (place >= sScreen && place < sScreenEnd) {
				wrong("the driver changes where the screen is", NULL, place);
				return;
			}
		}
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
	pthread_mutex_lock(&sLock);
	if (size == 4)
		register_written(offset, value);
	else if (size == 8) {
		register_written(offset, value);
		register_written(offset + 4, value >> 32);
	} else
		memcpy(sRegisters + offset, &value, size);
#ifdef R5_I915_SCREEN
	screen_line(master_level());
#endif
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
}


/* #pragma mark - addresses */


static char*
memory_at(const struct engine* engine, uint64_t physical)
{
	unsigned long long frames = lx_haiku_ram_frames();

	/* host.c has all of its memory at the end of it */
	if (physical / PAGE >= frames
			|| physical / PAGE < frames - lx_haiku_total_pages()) {
		wrong("it looks for memory that is not there", engine, physical);
		return NULL;
	}
	return (char*)lx_haiku_physical_map() + physical;
}


static uint64_t
entry_at(const struct engine* engine, uint64_t physical)
{
	uint64_t* place = (uint64_t*)memory_at(engine, physical);

	return place != NULL ? __atomic_load_n(place, __ATOMIC_ACQUIRE) : 0;
}


/* an address in the card's own table, which only the driver uses */
static char*
own_place(const struct engine* engine, uint64_t address)
{
	uint64_t entry;

	if (address / PAGE >= TABLE_SIZE / 8) {
		wrong("an address behind the table", engine, address);
		return NULL;
	}
	entry = __atomic_load_n(
		(uint64_t*)(sRegisters + TABLE + address / PAGE * 8), __ATOMIC_ACQUIRE);
	if ((entry & PRESENT) == 0) {
		wrong("an address that is not in the table", engine, address);
		return NULL;
	}
	return memory_at(engine, (entry & ADDRESS_BITS) + address % PAGE);
}


static char*
page_place(const struct engine* engine, uint64_t entry, uint64_t physical,
	bool writes)
{
#ifdef R5_I915_SCREEN
	/* it looks at the whole picture, so not for each word that is read */
	if (writes)
		check_caches(engine, entry, physical);
#endif
	return memory_at(engine, physical);
}


/* an address of a program, through four tables of 512 */
static char*
tree_place(const struct engine* engine, uint64_t address, bool writes)
{
	uint64_t table = engine->tree;
	int shift;

	for (shift = 39; ; shift -= 9) {
		unsigned int index = address >> shift & 511;
		uint64_t entry = entry_at(engine, table + index * 8);

		if ((entry & PRESENT) == 0) {
			wrong("an address that a program does not have", engine, address);
			return NULL;
		}
		if (shift == 21 && (entry & 0x80) != 0) {
			/* one page of 2 MB */
			return page_place(engine, entry, (entry & ADDRESS_BITS & ~0x1fffffull)
				+ address % 0x200000, writes);
		}
		if (shift == 21 && (entry & 0x800) != 0) {
			/* its table has pages of 64 KB: one entry in sixteen counts */
			index = address >> 12 & 511 & ~15;
			entry = entry_at(engine, (entry & ADDRESS_BITS) + index * 8);
			return page_place(engine, entry, (entry & ADDRESS_BITS)
				+ address % 0x10000, writes);
		}
		if (shift == 12) {
			return page_place(engine, entry, (entry & ADDRESS_BITS)
				+ address % PAGE, writes);
		}
		table = entry & ADDRESS_BITS;
	}
}


static uint32_t
load(const struct engine* engine, uint64_t address, bool own)
{
	uint32_t* place = (uint32_t*)(own ? own_place(engine, address)
		: tree_place(engine, address, false));

	return place != NULL ? __atomic_load_n(place, __ATOMIC_ACQUIRE) : 0;
}


static void
store(const struct engine* engine, uint64_t address, bool own, uint32_t value)
{
	uint32_t* place = (uint32_t*)(own ? own_place(engine, address)
		: tree_place(engine, address, true));

	if (place != NULL)
		__atomic_store_n(place, value, __ATOMIC_RELEASE);
}


/* #pragma mark - contexts */


static uint32_t*
context_words(const struct engine* engine)
{
	/* the first page is the driver's; the second has the registers */
	return (uint32_t*)own_place(engine, (engine->port[0][0] & ~0xfffu) + PAGE);
}


static void
write_event(struct engine* engine, uint32_t event, uint32_t context)
{
	uint32_t page = get(engine->base + RING_STATUS_PAGE) & ~0xfffu;
	uint64_t* events = (uint64_t*)own_place(engine, page + STATUS_EVENTS * 4);

	engine->lastEvent = (engine->lastEvent + 1) % EVENTS;
	if (events != NULL) {
		__atomic_store_n(&events[engine->lastEvent],
			(uint64_t)context << 32 | event, __ATOMIC_RELEASE);
	}
	store(engine, page + STATUS_LAST * 4, true, engine->lastEvent);
	set(engine->base + RING_EVENTS,
		(get(engine->base + RING_EVENTS) & ~0xfu) | engine->lastEvent);
	raise_interrupt(engine, IRQ_SWITCH);
}


static void
context_save(struct engine* engine)
{
	uint32_t* words = context_words(engine);
	uint64_t now = clock_ticks();
	int i;

	if (words == NULL)
		return;
	__atomic_store_n(&words[CONTEXT_CLOCK], words[CONTEXT_CLOCK]
		+ (uint32_t)(now - engine->countedFrom), __ATOMIC_RELAXED);
	engine->countedFrom = now;
	words[CONTEXT_CONTROL] &= ~1u;
	words[CONTEXT_HEAD] = get(engine->base + RING_HEAD);
	words[CONTEXT_BATCH] = engine->inBatch
		? (uint32_t)engine->batch | 1 | (engine->batchHasTree ? 2 : 0) : 0;
	words[CONTEXT_BATCH_HIGH] = engine->inBatch ? engine->batch >> 32 : 0;
	for (i = 0; i < 16; i++) {
		words[CONTEXT_NUMBERS + i * 2] = engine->number[i];
		words[CONTEXT_NUMBERS + i * 2 + 1] = engine->number[i] >> 32;
	}
}


static void
context_load(struct engine* engine)
{
	uint32_t* words = context_words(engine);
	bool fresh;
	int i;

	engine->mayStop = true;
	engine->inBatch = false;
	engine->countedFrom = clock_ticks();
	if (words == NULL)
		return;
	set(engine->base + RING_HEAD, words[CONTEXT_HEAD]);
	set(engine->base + RING_TAIL,
		__atomic_load_n(&words[CONTEXT_TAIL], __ATOMIC_ACQUIRE));
	set(engine->base + RING_START, words[CONTEXT_START]);
	set(engine->base + RING_CONTROL, words[CONTEXT_RING]);
	engine->tree = (uint64_t)words[CONTEXT_TREE_HIGH] << 32
		| words[CONTEXT_TREE];
	if ((words[CONTEXT_RING] & 1) == 0)
		wrong("a context without a ring", engine, words[CONTEXT_RING]);

	/* "do not restore": there is nothing of an earlier time in it */
	fresh = (words[CONTEXT_CONTROL] & 1) != 0;
	if (!fresh && (words[CONTEXT_BATCH] & 1) != 0) {
		engine->inBatch = true;
		engine->batchHasTree = (words[CONTEXT_BATCH] & 2) != 0;
		engine->batch = (uint64_t)words[CONTEXT_BATCH_HIGH] << 32
			| (words[CONTEXT_BATCH] & ~3u);
	}
	for (i = 0; i < 16; i++) {
		engine->number[i] = fresh ? 0
			: (uint64_t)words[CONTEXT_NUMBERS + i * 2 + 1] << 32
				| words[CONTEXT_NUMBERS + i * 2];
	}
}


static void
take_next(struct engine* engine)
{
	uint32_t event = EVENT_FROM_IDLE;
	uint32_t old = 0;

	if (engine->running) {
		old = engine->port[0][1];
		event = EVENT_PREEMPTED;
		if ((engine->port[0][0] & ~0xfffu) == (engine->next[0][0] & ~0xfffu)) {
			/* the same one, with more in its ring */
			uint32_t* words;

			event |= EVENT_SAME;
			memcpy(engine->port, engine->next, sizeof(engine->port));
			engine->waiting = false;
			set(engine->base + RING_CONTEXT, engine->port[0][1]);
			words = context_words(engine);
			if (words != NULL) {
				set(engine->base + RING_TAIL,
					__atomic_load_n(&words[CONTEXT_TAIL], __ATOMIC_ACQUIRE));
			}
			write_event(engine, event, old);
			return;
		}
		if (engine->inBatch
				|| get(engine->base + RING_HEAD) != get(engine->base + RING_TAIL))
			sCounts.switches++;
		else
			event |= EVENT_COMPLETE;
		context_save(engine);
	}
	memcpy(engine->port, engine->next, sizeof(engine->port));
	engine->waiting = false;
	engine->running = true;
	set(engine->base + RING_CONTEXT, engine->port[0][1]);
	context_load(engine);
	write_event(engine, event, old);
}


/* nothing is left in the ring of the first context */
static void
context_done(struct engine* engine)
{
	uint32_t old = engine->port[0][1];

	context_save(engine);
	if ((engine->port[1][0] & PRESENT) != 0) {
		memcpy(engine->port[0], engine->port[1], sizeof(engine->port[0]));
		memset(engine->port[1], 0, sizeof(engine->port[1]));
		set(engine->base + RING_CONTEXT, engine->port[0][1]);
		context_load(engine);
		write_event(engine, EVENT_COMPLETE | EVENT_NEXT, old);
	} else {
		engine->running = false;
		write_event(engine, EVENT_COMPLETE | EVENT_TO_IDLE, old);
	}
}


/* #pragma mark - commands */


static uint64_t*
number_at(struct engine* engine, uint32_t offset)
{
	/* a program may name the first engine's; then it means this one's */
	offset = (offset & 0x7fffff) % 0x2000;
	return offset >= RING_NUMBERS && offset < RING_NUMBERS + 16 * 8
		? &engine->number[(offset - RING_NUMBERS) / 8] : NULL;
}


static uint32_t
command_register(struct engine* engine, uint32_t offset)
{
	uint64_t* number = number_at(engine, offset);

	offset &= 0x7ffffc;
	if (number != NULL)
		return *number >> offset % 8 * 8;
	if (offset % ENGINE_SPACE == RING_TIME)
		return clock_ticks();
	return get(offset);
}


static void
set_command_register(struct engine* engine, uint32_t offset, uint32_t value)
{
	uint64_t* number = number_at(engine, offset);
	int shift = offset % 8 * 8;

	if (number != NULL) {
		*number = (*number & ~(0xffffffffull << shift))
			| (uint64_t)value << shift;
		return;
	}
	/* the rest is about drawing: kept, and nothing happens */
	set(offset & 0x7ffffc, value);
}


/* the little calculator: one operation in a word */
static void
calculate(struct engine* engine, const uint32_t* word, unsigned int count)
{
	uint64_t a = 0, b = 0, result = 0;
	unsigned int i;

	for (i = 0; i < count; i++) {
		unsigned int to = word[i] >> 10 & 0x3ff;
		unsigned int from = word[i] & 0x3ff;

		switch (word[i] >> 20) {
			case 0x080:
				if (from < 16)
					*(to == 0x20 ? &a : &b) = engine->number[from];
				break;
			case 0x100:
				result = a + b;
				break;
			case 0x180:
				if (to < 16)
					engine->number[to] = result;
				break;
			default:
				wrong("a calculation it does not know", engine, word[i]);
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


/* where a command writes: a word of the status page, or an address */
static void
store_result(struct engine* engine, bool index, bool own, uint64_t address,
	const uint32_t* value, int words)
{
	int i;

	address &= ~3ull;
	if (index) {
		address = (get(engine->base + RING_STATUS_PAGE) & ~0xfffu)
			+ address % PAGE;
		own = true;
	}
	/* the low word last: that is the one that the driver looks at */
	for (i = words - 1; i >= 0; i--)
		store(engine, address + i * 4, own, value[i]);
}


/*	Does the command at the ring's head or in the batch. False: it waits, and is
	looked at again later. */
static bool
do_command(struct engine* engine)
{
	unsigned int ring = get(engine->base + RING_START);
	unsigned int size = ((get(engine->base + RING_CONTROL) >> 12 & 0x1ff) + 1)
		* PAGE;
	unsigned int head = get(engine->base + RING_HEAD) & 0x1ffffc;
	uint32_t word[64];
	unsigned int count, i;
	bool own;
	uint64_t address;

#define NEXT_WORD(n) \
	(engine->inBatch \
		? load(engine, engine->batch + (n) * 4, !engine->batchHasTree) \
		: load(engine, ring + (head + (n) * 4) % size, true))

	word[0] = NEXT_WORD(0);
	/* bit 7 of a flush is the video engine's */
	if (word[0] >> 23 == 0x26)
		count = (word[0] & 0x3f) + 2;
	else if (word[0] >> 29 == 0)
		count = word[0] >> 23 < 0x10 ? 1 : (word[0] & 0xff) + 2;
	else if (word[0] >> 16 == 0x6904 || word[0] >> 16 == 0x680b)
		count = 1;
	else
		count = (word[0] & 0xff) + 2;
	for (i = 1; i < count && i < 64; i++)
		word[i] = NEXT_WORD(i);
	for (; i < 6; i++)
		word[i] = 0;
	own = (word[0] & 1 << 22) != 0;
	address = (uint64_t)word[2] << 32 | word[1];

	if (word[0] >> 29 == 0) switch (word[0] >> 23) {
		case 0x00:
		case 0x05:
			break;
		case 0x02:
			raise_interrupt(engine, IRQ_USER);
			break;
		case 0x08:
			engine->mayStop = (word[0] & 1) != 0;
			break;
		case 0x0a:
			if (!engine->inBatch) {
				wrong("the end of a batch in the ring", engine, head);
				break;
			}
			engine->inBatch = false;
			sCounts.batches++;
			return true;
		case 0x1a:
			calculate(engine, word + 1, count - 1);
			break;
		case 0x1c:
			address = (uint64_t)word[3] << 32 | word[2];
			if (!compare(word[0] >> 12 & 7, load(engine, address & ~3ull, own),
					word[1]))
				return false;
			break;
		case 0x20:
			store_result(engine, false, own, address, word + 3,
				(word[0] & 1 << 21) != 0 ? 2 : 1);
			break;
		case 0x22:
			for (i = 1; i + 1 < count && i + 1 < 64; i += 2)
				set_command_register(engine, word[i], word[i + 1]);
			break;
		case 0x24:
		{
			uint32_t value = command_register(engine, word[1]);

			store_result(engine, false, own, (uint64_t)word[3] << 32 | word[2],
				&value, 1);
			break;
		}
		case 0x26:
			if ((word[0] >> 14 & 3) == 1) {
				store_result(engine, (word[0] & 1 << 21) != 0,
					(word[1] & 4) != 0, address & ~4ull, word + 3, 1);
			}
			if ((word[0] & 1 << 8) != 0)
				raise_interrupt(engine, IRQ_USER);
			break;
		case 0x29:
			set_command_register(engine, word[1], load(engine,
				((uint64_t)word[3] << 32 | word[2]) & ~3ull, own));
			break;
		case 0x2a:
			set_command_register(engine, word[2],
				command_register(engine, word[1]));
			break;
		case 0x31:
			/* the ring goes on after this one when the batch ends */
			if (!engine->inBatch) {
				set(engine->base + RING_HEAD, (head + count * 4) % size);
				engine->batchHasTree = (word[0] & 1 << 8) != 0;
			}
			engine->inBatch = true;
			engine->batch = address & ~3ull;
			return true;
		default:
			wrong("a command it does not know", engine, word[0]);
	} else if (word[0] >> 24 == 0x7a) {
		if ((word[1] >> 14 & 3) == 1) {
			store_result(engine, (word[1] & 1 << 21) != 0,
				(word[1] & 1 << 24) != 0, (uint64_t)word[3] << 32 | word[2],
				word + 4, 2);
		}
		if ((word[1] & 1 << 8) != 0)
			raise_interrupt(engine, IRQ_USER);
	}

	if (engine->inBatch)
		engine->batch += count * 4;
	else
		set(engine->base + RING_HEAD, (head + count * 4) % size);
	return true;
#undef NEXT_WORD
}


static void
wait_a_little(int microseconds)
{
	struct timespec until;

	clock_gettime(CLOCK_REALTIME, &until);
	until.tv_nsec += microseconds * 1000;
	if (until.tv_nsec >= 1000000000) {
		until.tv_nsec -= 1000000000;
		until.tv_sec++;
	}
	pthread_cond_timedwait(&sChanged, &sLock, &until);
}


static void*
engine_main(void* _engine)
{
	struct engine* engine = _engine;
	unsigned int done = 0;

	pthread_mutex_lock(&sLock);
	while (!sQuit) {
		uint32_t mode = get(engine->base + RING_MODE);
		bool idle = (mode & STOP_RING) != 0
			|| (!engine->running && !engine->waiting);

		if (idle) {
			set(engine->base + RING_MODE, mode | MODE_IDLE);
			pthread_cond_wait(&sChanged, &sLock);
			continue;
		}
		set(engine->base + RING_MODE, mode & ~MODE_IDLE);
		if (engine->waiting && (!engine->running || engine->mayStop)) {
			take_next(engine);
			continue;
		}
		if (!engine->inBatch && get(engine->base + RING_HEAD)
				== get(engine->base + RING_TAIL)) {
			context_done(engine);
			continue;
		}
		if (!do_command(engine)) {
			wait_a_little(50);
			continue;
		}
		/* the driver gets a turn, also when a batch never ends */
		if (++done % 256 == 0)
			wait_a_little(10);
	}
	pthread_mutex_unlock(&sLock);
	return NULL;
}


/* the interrupt, as the driver that has it does it */
static void*
interrupt_main(void* unused)
{
	pthread_mutex_lock(&sLock);
	while (!sQuit) {
		void (*owner)(unsigned int) = sOwner;
		uint32_t level = master_level();

#ifdef R5_I915_SCREEN
		if (!screen_interrupt(level))
			pthread_cond_wait(&sChanged, &sLock);
		continue;
#endif
		if (level == 0 || owner == NULL
				|| (get(MASTER_IRQ) & MASTER_ENABLE) == 0) {
			pthread_cond_wait(&sChanged, &sLock);
			continue;
		}
		set(MASTER_IRQ, 0);
		sCounts.interrupts++;
		sOwnerRuns = true;
		pthread_mutex_unlock(&sLock);
		gHostInterrupt = 1;
		owner(level);
		gHostInterrupt = 0;
		pthread_mutex_lock(&sLock);
		sOwnerRuns = false;
		pthread_cond_broadcast(&sChanged);
	}
	pthread_mutex_unlock(&sLock);
	return NULL;
}


/* #pragma mark - for the test */


/* what the registers have after a start; the caller has the lock, or is alone */
static void
first_values(void)
{
	int i;

	for (i = 0; i < INTEL_ENGINES; i++)
		reset_engine(&sEngines[i]);
	/* one slice with three parts of eight units */
	set(FUSE_CONTROL, 1 << 25 | 1 << 23);
	small_reset();
	/* 24 MHz, halved */
	set(CLOCK_MODE, 2 << 1);
	for (i = 0; i < 4; i++)
		set(BANKS + i * 0x10 + 4, ~0u);
	set(MASTER_IRQ, MASTER_ENABLE);
}


void
intel_card_away(void)
{
	int i;

	pthread_mutex_lock(&sLock);
	for (i = 0; i < INTEL_ENGINES; i++) {
		if (sEngines[i].running || sEngines[i].waiting)
			wrong("it goes to sleep with work", &sEngines[i], 0);
	}
	for (i = 0; i < 4; i++) {
		if (~get(BANKS + i * 0x10 + 4) & get(BANKS + i * 0x10 + 12))
			wrong("it goes to sleep with interrupts", NULL, i);
	}
#ifdef R5_I915_SCREEN
	screen_away();
#endif
	__atomic_store_n(&sAway, true, __ATOMIC_RELEASE);
	pthread_mutex_unlock(&sLock);
}


void
intel_card_back(int lost)
{
	unsigned long start = TABLE + sScreen / PAGE * 8;
	unsigned long end = TABLE + sScreenEnd / PAGE * 8;

#ifdef R5_I915_SCREEN
	/* nobody else puts anything back */
	end = start;
#endif
	pthread_mutex_lock(&sLock);
	if (lost) {
		memset(sRegisters, 0, start);
		memset(sRegisters + end, 0, TABLE + TABLE_SIZE - end);
		first_values();
#ifdef R5_I915_SCREEN
		screen_first_values();
#endif
	}
	__atomic_store_n(&sAway, false, __ATOMIC_RELEASE);
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
}


const struct intel_card_kind*
intel_card_kind(void)
{
	static const struct intel_card_kind kKind
		= { "Comet Lake", 0x9b41, 12000000, 2, false, true };

	return &kKind;
}


void
intel_card_plug(unsigned long start, unsigned long bytes)
{
	char* registers = mmap(NULL, REGISTERS_SIZE, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	int i;

	if (registers == MAP_FAILED)
		abort();
	memset(sConfig, 0, sizeof(sConfig));
	memset(&sCounts, 0, sizeof(sCounts));
	sMapped = 0;
	*(uint32_t*)&sConfig[BRIDGE][0x00] = 0x9b618086;
	*(uint32_t*)&sConfig[BRIDGE][0x08] = 0x0600000c;
	*(uint32_t*)&sConfig[CARD][0x00] = 0x9b418086;
	*(uint32_t*)&sConfig[CARD][0x04] = 0x00100006;
	*(uint32_t*)&sConfig[CARD][0x08] = 0x03000002;
	*(uint32_t*)&sConfig[CARD][0x10] = (uint32_t)REGISTERS | 0x4;
	*(uint32_t*)&sConfig[CARD][0x14] = REGISTERS >> 32;
	*(uint32_t*)&sConfig[CARD][0x18] = (uint32_t)WINDOW | 0xc;
	*(uint32_t*)&sConfig[CARD][0x1c] = WINDOW >> 32;
	*(uint32_t*)&sConfig[CARD][0x2c] = 0x22928086;
	sConfig[CARD][0x34] = 0xac;
	*(uint32_t*)&sConfig[CARD][0xac] = 0x00800005;
	sConfig[CARD][0x3c] = 11;
	/* 2 MB of entries, and nothing set apart for the screen */
	*(uint16_t*)&sConfig[CARD][0x50] = 1 << 6;

	sScreen = start;
	sScreenEnd = start + bytes;
	sQuit = sIgnoreResets = false;
	sRegisters = registers;
	first_values();
	for (i = 0; i < INTEL_ENGINES; i++)
		pthread_create(&sEngines[i].thread, NULL, engine_main, &sEngines[i]);
#ifdef R5_I915_SCREEN
	/* the bridge of a Comet Lake to slow devices, by which i915 knows the rest */
	*(uint32_t*)&sConfig[CHIPSET][0x00] = 0x02848086;
	*(uint32_t*)&sConfig[CHIPSET][0x08] = 0x06010000;
	*(uint32_t*)&sConfig[CARD][0xfc] = FIRMWARE_PAGE;
	screen_plug();
#endif
	pthread_create(&sInterrupts, NULL, interrupt_main, NULL);
}


void
intel_card_set_device(unsigned short device)
{
	*(uint16_t*)&sConfig[CARD][0x02] = device;
#ifdef R5_I915_SCREEN
	screen_set_device(device);
#endif
}


int
intel_card_mapped(void)
{
	return __atomic_load_n(&sMapped, __ATOMIC_SEQ_CST);
}


void
intel_card_unplug(void)
{
	char* registers = sRegisters;
	int i;

	pthread_mutex_lock(&sLock);
	sQuit = true;
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
	for (i = 0; i < INTEL_ENGINES; i++)
		pthread_join(sEngines[i].thread, NULL);
	pthread_join(sInterrupts, NULL);
#ifdef R5_I915_SCREEN
	screen_unplug();
#endif
	if (sOwner != NULL)
		host_fail("the driver kept the interrupt");
	if (sMaps != 0)
		host_fail("the driver kept registers of the card");
	if (sTables != 0)
		host_fail("the driver kept its place in the IOMMU");
	__atomic_store_n(&sRegisters, NULL, __ATOMIC_RELEASE);
	/* who only looks (intel_card_show()) has the lock */
	pthread_mutex_lock(&sLock);
	munmap(registers, REGISTERS_SIZE);
	pthread_mutex_unlock(&sLock);
}


void
intel_card_owner(void (*hook)(unsigned int master))
{
	pthread_mutex_lock(&sLock);
	sOwner = hook;
	pthread_cond_broadcast(&sChanged);
	/* the one of before does not run any more after this */
	while (sOwnerRuns)
		pthread_cond_wait(&sChanged, &sLock);
	pthread_mutex_unlock(&sLock);
}


void
intel_card_interrupts_on(void)
{
	pthread_mutex_lock(&sLock);
	set(MASTER_IRQ, MASTER_ENABLE);
	pthread_cond_broadcast(&sChanged);
	pthread_mutex_unlock(&sLock);
}


void
intel_card_ignore_resets(int ignore)
{
	pthread_mutex_lock(&sLock);
	sIgnoreResets = ignore != 0;
	pthread_mutex_unlock(&sLock);
}


int
intel_card_idle(void)
{
	int busy = 0;
	int i;

	pthread_mutex_lock(&sLock);
	for (i = 0; i < INTEL_ENGINES; i++)
		busy += sEngines[i].running || sEngines[i].waiting;
	pthread_mutex_unlock(&sLock);
	return busy == 0;
}


void
intel_card_count(struct intel_card_counts* counts)
{
	pthread_mutex_lock(&sLock);
	*counts = sCounts;
	pthread_mutex_unlock(&sLock);
}


/* what every engine is doing, for who looks for a fault */
void
intel_card_show(void)
{
	int i;

	pthread_mutex_lock(&sLock);
	for (i = 0; i < INTEL_ENGINES && sRegisters != NULL; i++) {
		struct engine* engine = &sEngines[i];
		unsigned int bank = BANKS + engine->bank * 0x10;

		fprintf(stderr, "%s: mode %x,%s%s%s ring %x + %x to %x, batch %llx, "
			"context %x_%x then %x_%x, last event %u, interrupts %x mask %x "
			"on %x\n", engine->name, get(engine->base + RING_MODE),
			engine->running ? " runs" : "", engine->waiting ? " new" : "",
			engine->mayStop ? "" : " stays", get(engine->base + RING_START),
			get(engine->base + RING_HEAD), get(engine->base + RING_TAIL),
			engine->inBatch ? (unsigned long long)engine->batch : 0,
			engine->port[0][1], engine->port[0][0], engine->port[1][1],
			engine->port[1][0], engine->lastEvent, get(bank + 8), get(bank + 4),
			get(bank + 12));
	}
	pthread_mutex_unlock(&sLock);
}


unsigned int
intel_card_register(unsigned int offset)
{
	unsigned int value;

	pthread_mutex_lock(&sLock);
	value = get(offset);
	pthread_mutex_unlock(&sLock);
	return value;
}


/* #pragma mark - the bus */


static int
find(int bus, int device, int function)
{
	if (bus == 0 && function == 0 && (device == 0 || device == 2))
		return device == 0 ? BRIDGE : CARD;
#ifdef R5_I915_SCREEN
	if (bus == 0 && function == 0 && device == 0x1f)
		return CHIPSET;
#endif
	return -1;
}


int
lx_haiku_pci_get_nth(int index, struct lx_haiku_pci_info* info)
{
	const unsigned char* config;

	if (index >= DEVICES)
		return -ENOENT;
	config = sConfig[index];
	memset(info, 0, sizeof(*info));
	info->device = index == BRIDGE ? 0 : index == CARD ? 2 : 0x1f;
	info->vendor_id = *(const uint16_t*)&config[0x00];
	info->device_id = *(const uint16_t*)&config[0x02];
	info->subsystem_vendor_id = *(const uint16_t*)&config[0x2c];
	info->subsystem_id = *(const uint16_t*)&config[0x2e];
	info->revision = config[0x08];
	info->class_api = config[0x09];
	info->class_sub = config[0x0a];
	info->class_base = config[0x0b];
	info->interrupt_line = config[0x3c];
	if (index == CARD) {
		info->bar_address[0] = REGISTERS;
		info->bar_size[0] = REGISTERS_SIZE;
		info->bar_flags[0] = 2;
		info->bar_address[2] = WINDOW;
		info->bar_size[2] = WINDOW_SIZE;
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
	pthread_mutex_lock(&sLock);
	memcpy(&value, &sConfig[which][offset], size);
	pthread_mutex_unlock(&sLock);
	return value;
}


/*	The card is another driver's, too. What would take it away from that one is
	wrong: its memory, its place on the bus, its interrupt. */
void
lx_haiku_pci_write(int bus, int device, int function, int offset, int size,
	unsigned int value)
{
	int which = find(bus, device, function);

	if (which != CARD) {
		wrong("the driver sets up another device", NULL, offset);
		return;
	}
	pthread_mutex_lock(&sLock);
#ifdef R5_I915_SCREEN
	/* the card is all i915's */
	if (offset != 0x04)
		;
	else
#endif
	if (offset == 0x04 && (value & 0x6) != 0x6)
		wrong("the driver switches the card off", NULL, value);
	else if (offset != 0x04)
		wrong("the driver sets up the card on the bus", NULL, offset);
	memcpy(&sConfig[which][offset], &value, size);
	pthread_mutex_unlock(&sLock);
}


#ifdef R5_I915_SCREEN
static bool sHasMessage;
static void* sWindow;
static void* sFirmware;


int
lx_haiku_pci_enable_msi(int bus, int device, int function)
{
	if (find(bus, device, function) != CARD || sHasMessage)
		host_fail("the wrong device gets an interrupt");
	sHasMessage = true;
	return 24;
}


void
lx_haiku_pci_disable_msi(int bus, int device, int function)
{
	if (!sHasMessage || sHook != NULL)
		host_fail("the interrupt goes too early");
	sHasMessage = false;
}


void*
lx_haiku_install_interrupt(unsigned int vector, void (*hook)(void*), void* data)
{
	if (vector != 24 || !sHasMessage)
		host_fail("the driver wants the interrupt of something else");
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
#else
int
lx_haiku_pci_enable_msi(int bus, int device, int function)
{
	host_fail("the driver takes the interrupt that another one has");
	return -ENODEV;
}


void
lx_haiku_pci_disable_msi(int bus, int device, int function)
{
	host_fail("the driver takes away the interrupt of another one");
}


void*
lx_haiku_install_interrupt(unsigned int vector, void (*hook)(void*), void* data)
{
	host_fail("the driver wants the interrupt that another one has");
	return NULL;
}


void
lx_haiku_remove_interrupt(void* handle)
{
}
#endif


void*
lx_haiku_map_physical(unsigned long long physical, unsigned long size, int type)
{
#ifdef R5_I915_SCREEN
	/*	The window on the card's memory. i915 asks for it, and has no reason to use
		it here: who looks through it stops the test. */
	if (physical == WINDOW && size <= WINDOW_SIZE) {
		void* window = mmap(NULL, WINDOW_SIZE, PROT_NONE,
			MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

		if (window == MAP_FAILED)
			abort();
		__atomic_add_fetch(&sMaps, 1, __ATOMIC_SEQ_CST);
		sWindow = window;
		return window;
	}
#endif
#ifdef R5_I915_SCREEN
	if (physical == FIRMWARE_PAGE && size == FIRMWARE_SIZE && sFirmware == NULL) {
		__atomic_add_fetch(&sMaps, 1, __ATOMIC_SEQ_CST);
		return sFirmware = firmware_page();
	}
#endif
	if (physical < REGISTERS || physical + size > REGISTERS + REGISTERS_SIZE) {
		wrong("the driver maps what is not its own", NULL, physical);
		return NULL;
	}
	__atomic_add_fetch(&sMaps, 1, __ATOMIC_SEQ_CST);
	__atomic_add_fetch(&sMapped, 1, __ATOMIC_SEQ_CST);
	return sRegisters + (physical - REGISTERS);
}


void
lx_haiku_unmap_physical(void* address)
{
#ifdef R5_I915_SCREEN
	if (address == sWindow) {
		munmap(sWindow, WINDOW_SIZE);
		sWindow = NULL;
	} else if (address == sFirmware) {
		free(sFirmware);
		sFirmware = NULL;
	}
#endif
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
