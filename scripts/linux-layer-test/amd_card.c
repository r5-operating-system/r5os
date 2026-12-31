/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up card of AMD, for AMD's own driver. Which kind of card it is, KIND= in
 * the environment says (amd_kind.h); without it it is the one in a processor with
 * graphics 9.3. A register keeps what was written to it. Behind that are the
 * parts without which a start does not go on: the table of the parts in video
 * memory, the security processor's ring, the power firmware's messages, and the
 * rings that draw, calculate and copy, as far as a start uses them.
 *
 * What the card reads or writes in the computer's memory has to be memory that
 * the driver has; anything else is an error of the driver or of the layer.
 */


#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "amd_card.h"
#include "amd_kind.h"
#include "test.h"


#define PAGE			4096ul
#define REGISTERS		0xd0500000ull
#define DOORBELLS		0xfcf0000000ull
#define DOORBELLS_SIZE	0x200000ul
#define WINDOW			0xfce0000000ull
/* where the processor sees video memory of its own, and where any card does. Memory
   of the card itself is behind the window, and starts at 0 in the card's tables */
#define VIDEO			(sKind->own_memory ? 0 : 0x830000000ull)
#define VIDEO_SIZE		sKind->memory_size
#define VIDEO_CARD		(sKind->own_memory ? 0x8000000000ull : 0xf400000000ull)
/* the table of the parts, that far from the end */
#define TABLE			(64ul << 10)

/* registers, in words from the start */
#define MM_INDEX		0x0
#define MM_DATA			0x1
#define MM_INDEX_HI		0x6
#define PCIE_INDEX2		0xe
#define PCIE_DATA2		0xf
#define MEMSIZE			0xde3
#define C2P(n)			(sKind->security + (n))
#define SMU(n)			(sKind->power + (n))
#define SMUIO_GFX		(0x16800 + 0xc8)
#define OLD_POWER		0x94		/* SMC_MESSAGE_0, its answer behind it */
#define HQD_WORDS		0x60
#define ENGINES			18		/* who can ask for a flush of addresses */

enum { BRIDGE, CARD, DEVICES };

struct queue {
	const char* name;
	uint32_t write;				/* a register in place of a doorbell */
	bool active;
	uint64_t base;
	uint32_t words;
	uint64_t at;				/* in words, never back to 0 */
	uint32_t doorbell;			/* words in the doorbells */
	uint64_t report;
	uint32_t number;			/* what its interrupts say */
	bool copies;
};

/* the rings for video: where their registers are, and how a job is written */
#define VIDEO0			0x7800
#define VIDEO1			0x7e00
enum { DECODE, PHOTO, ENCODE };
static const struct video_ring {
	int kind;
	uint32_t low, high, size, at, doorbell;
} kVideo[] = {
	{ DECODE, VIDEO1 + 0x629, VIDEO1 + 0x628, VIDEO1 + 0x269, VIDEO1 + 0x264, 0x1f0 },
	{ PHOTO, VIDEO0 + 0x166, VIDEO0 + 0x167, VIDEO0 + 0x113, VIDEO0 + 0x10a, 0x1f1 },
	{ ENCODE, VIDEO1 + 0x5e6, VIDEO1 + 0x5e7, VIDEO1 + 0x5e8, VIDEO1 + 0x5e9, 0x1f2 },
	{ ENCODE, VIDEO1 + 0x5e1, VIDEO1 + 0x5e2, VIDEO1 + 0x5e3, VIDEO1 + 0x5e4, 0x1f3 }
};

#define QUEUES		32

static struct amd_kind* sKind;
static unsigned char sConfig[DEVICES][4096];
static uint32_t* sRegisters;
static char* sVideo;
static char* sDoorbells;
static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t sThread;
static bool sQuit;
static struct queue sQueues[QUEUES];
/* the queues that the kernel made, and the rings that copy */
static struct queue* sKernel[4][4][8];
static struct queue* sCopies[4];
static uint32_t sBank[4][8][8][HQD_WORDS];
static int sMaps, sTables;
static void (*sHook)(void*);
static void* sHookData;
static struct {
	uint32_t index, value;
} sFar[4096];
static int sFarCount;
static uint32_t sSmuHigh, sSmuLow;
static int sStarting;
static uint64_t sPspRing;
static uint32_t sPspWords;
/* where the driver is with each ring for video */
static uint32_t sVideoEnd[4];
/* what the registers of the engine that decodes hold */
static struct {
	uint32_t low, high, third, value, table, piece_low, piece_high;
} sDecode;
static struct {
	int security, power, packets, copies, tables, screen, jobs, films;
} sCounts;

/* host.c, host_user.c */
extern const void* (*gHostAcpiTable)(const char* name, unsigned int number);
extern int (*gHostReadFile)(const char* path, void** data, unsigned long* size);
extern bool gHostIsNoGuest;
int host_frame_is_used(unsigned long frame);


static void
wrong(const char* what, unsigned long long value)
{
	fprintf(stderr, "card: %s: %#llx\n", what, value);
	host_fail(what);
}


/* #pragma mark - memory as the card sees it */


static void*
system_memory(uint64_t address)
{
	if (!host_frame_is_used(address / PAGE)) {
		wrong("the card is sent to memory that nobody has", address);
		return NULL;
	}
	return (char*)lx_haiku_physical_map() + address;
}


/* the table of the computer's memory for the card (VMID 0) */
static void*
through_table(uint64_t address)
{
	/* the screens start before the graphics: then only the other hub has it */
	const struct amd_hub* hub = sRegisters[sKind->graphics.end] != 0
		? &sKind->graphics : &sKind->memory;
	uint64_t start = ((uint64_t)sRegisters[hub->start + 1] << 32
		| sRegisters[hub->start]) << 12;
	uint64_t end = ((uint64_t)sRegisters[hub->end + 1] << 32
		| sRegisters[hub->end]) << 12;
	uint64_t table = (uint64_t)sRegisters[hub->base + 1] << 32
		| sRegisters[hub->base];
	uint64_t entry;

	if (sKind->old) {
		start = (uint64_t)sRegisters[hub->start] << 12;
		end = (uint64_t)sRegisters[hub->end] << 12;
		table = ((uint64_t)sRegisters[hub->base] << 12) - VIDEO_CARD;
	}
	if (address < start || address > end + PAGE - 1)
		return NULL;
	table = (table & 0xfffffffff000ull) - VIDEO + (address - start) / PAGE * 8;
	if (table >= VIDEO_SIZE) {
		wrong("the table of the memory is not in video memory", table);
		return NULL;
	}
	entry = *(uint64_t*)(sVideo + table);
	if ((entry & 1) == 0) {
		wrong("the card is sent to an address that is not there", address);
		return NULL;
	}
	entry = (entry & 0xfffffffff000ull) | (address & (PAGE - 1))
		| (entry & 2) << 62;
	if (entry >> 63)
		return system_memory(entry & ~(1ull << 63));
	return entry - VIDEO < VIDEO_SIZE ? sVideo + (entry - VIDEO) : NULL;
}


static void*
card_memory(uint64_t address)
{
	/* the registers of the hub: base, top, and those of the AGP window */
	const uint32_t* window = &sRegisters[sKind->graphics.memory];
	uint64_t bottom = (uint64_t)window[3] << 24;
	uint64_t top = ((uint64_t)window[2] + 1) << 24;
	void* place;

	if (address >= VIDEO_CARD && address < VIDEO_CARD + VIDEO_SIZE)
		return sVideo + (address - VIDEO_CARD);
	if (address >= bottom && address < top) {
		return system_memory(address - bottom
			+ ((uint64_t)window[4] << 24));
	}
	place = through_table(address);
	if (place == NULL)
		wrong("an address that the card does not know", address);
	return place;
}


static void
put(uint64_t address, uint32_t value)
{
	uint32_t* place = card_memory(address);

	if (place != NULL)
		__atomic_store_n(place, value, __ATOMIC_RELEASE);
}


static uint32_t
get(uint64_t address)
{
	uint32_t* place = card_memory(address);

	return place != NULL ? __atomic_load_n(place, __ATOMIC_ACQUIRE) : 0;
}


/* a table of a program is in video memory or in the computer's */
static void*
entry_memory(uint64_t entry)
{
	const uint64_t address = entry & 0xffffffffffc0ull;

	if ((entry & 2) != 0)
		return system_memory(address);
	if (address - VIDEO < VIDEO_SIZE)
		return sVideo + (address - VIDEO);
	wrong("a program's table is in no memory", entry);
	return NULL;
}


/*	Memory of the program with that number, through its own tables: four of them,
	nine bits each. "rights" are those the entry must have, and no others of the
	two for reading and writing when "only" says so. */
static uint32_t*
program_memory(uint32_t number, uint64_t address, uint32_t rights, bool only)
{
	uint64_t entry;
	uint64_t* table;
	int shift;

	if (number == 0)
		return card_memory(address);
	entry = (uint64_t)sRegisters[sKind->memory.base + 1 + number * 2] << 32
		| sRegisters[sKind->memory.base + number * 2];
	for (shift = 39; shift >= 12; shift -= 9) {
		table = entry_memory(entry);
		if (table == NULL)
			return NULL;
		entry = table[address >> shift & 0x1ff];
		if ((entry & 1) == 0) {
			wrong("a program has nothing at that address", address);
			return NULL;
		}
		if (shift == 12 || (entry >> 54 & 1) != 0)
			break;
	}
	if ((entry & rights) != rights || (only && (entry & 0x60) != rights)) {
		wrong("a program has other rights there", entry);
		return NULL;
	}
	table = entry_memory(entry & ~0xffcull);
	return table == NULL ? NULL
		: (uint32_t*)((char*)table + (address & ((1ull << shift) - 1)));
}


/* #pragma mark - the security processor and the power firmware */


/* "at" is where the driver is with the ring, in words */
static void
security_ring(uint32_t at)
{
	/* psp_gfx_if.h: a frame of 16 words, the last one that was written */
	uint32_t last = (at + sPspWords - 16) % sPspWords;
	uint64_t frame = sPspRing + last * 4;
	uint64_t command = (uint64_t)get(frame + 4) << 32 | get(frame);
	uint64_t fence = (uint64_t)get(frame + 16) << 32 | get(frame + 12);

	sCounts.security++;
	if (getenv("LOOK") != NULL)
		fprintf(stderr, "card: security processor, command %#x\n", get(command + 8));
	put(command + 864, 0);
	put(command + 868, sCounts.security);
	put(fence, get(frame + 20));
}


/* the card's own table of clocks and limits: AMD's firmware file has some */
static void
power_table(void)
{
	uint64_t address = (uint64_t)sSmuHigh << 32 | sSmuLow;
	char path[512];
	FILE* file;
	uint32_t word, i;

	snprintf(path, sizeof(path), "%s/%s", getenv("FIRMWARE"), sKind->power_file);
	file = fopen(path, "rb");
	if (file == NULL || fseek(file, sKind->power_place, SEEK_SET) != 0)
		wrong("no power table", sKind->power_place);
	else {
		for (i = 0; i < sKind->power_size && fread(&word, 4, 1, file) == 1; i += 4)
			put(address + i, word);
	}
	if (file != NULL)
		fclose(file);
}


/* of a card with memory of its own: smu_v11_0_7_ppsmc.h, smu_v13_0_0_ppsmc.h and
   smu_v14_0_2_ppsmc.h have the same numbers for these */
static uint32_t
power_answer(uint32_t message, uint32_t value)
{
	static uint32_t sFeatures[2];

	if (message > 0x1c)
		message -= sKind->power_clocks;
	switch (message) {
		case 0x4: case 0x5:
			sFeatures[message - 0x4] = value;
			break;
		case 0xc: case 0xd:
			return sFeatures[message - 0xc];
		case 0xe:
			sSmuHigh = value;
			break;
		case 0xf:
			sSmuLow = value;
			break;
		case 0x12: case 0x13:
			/* the driver's own place has to be there */
			get((uint64_t)sSmuHigh << 32 | sSmuLow);
			if (message == 0x12 && (value & 0xffff) == 1 && sKind->power_file != NULL)
				power_table();
			break;
		case 0x1d:
			return 500;
		case 0x1e:
			return 2000;
		case 0x1f:
			/* how many steps of a clock there are, or one of them */
			if ((value & 0xffff) == 0xff)
				return 2;
			return (value & 0xffff) == 0 ? 500 : 2000;
	}
	return value;
}


/* of a newer processor: smu_v14_0_0_ppsmc.h */
static uint32_t
new_power_answer(uint32_t message, uint32_t value)
{
	switch (message) {
		case 0xd:
			sSmuHigh = value;
			break;
		case 0xe:
			sSmuLow = value;
			break;
		case 0xf: case 0x10:
			/* the driver's own place has to be there */
			get((uint64_t)sSmuHigh << 32 | sSmuLow);
			break;
		case 0x19: case 0x1a:
			sRegisters[SMUIO_GFX] = message == 0x19 ? 0 : 2 << 1;
			break;
	}
	return value;
}


/* the clocks for the screens: DpmClocks_t_dcn35 of dcn35_smu.h, in words */
static void
screens_clocks(uint64_t address)
{
	uint32_t i;

	for (i = 0; i < 8; i++) {
		put(address + i * 4, 400 + i * 100);			/* DcfClocks */
		put(address + (8 + i) * 4, 400 + i * 100);		/* DispClocks */
		put(address + (16 + i) * 4, 400 + i * 100);		/* DppClocks */
		put(address + (24 + i) * 4, 400 + i * 100);		/* SocClocks */
		put(address + (56 + i) * 4, 800 + i * 100);		/* FclkClocks_Freq */
		put(address + (64 + i) * 4, 2800);			/* FclkClocks_Voltage */
		put(address + (72 + i) * 4, 2800);			/* SocVoltage */
	}
	for (i = 0; i < 4; i++) {
		put(address + (80 + i * 4) * 4, 1000 + i * 250);	/* UClk */
		put(address + (81 + i * 4) * 4, 1000 + i * 250);	/* MemClk */
		put(address + (82 + i * 4) * 4, 2800);
		put(address + (83 + i * 4) * 4, 1);			/* WCK_RATIO_1_2 */
	}
	/* how many of each: Dcf, Disp, Soc, Vcn; Vpe, memory, Fclk */
	put(address + 96 * 4, 0x00080808);
	put(address + 97 * 4, 0x00080400);
	put(address + 99 * 4, 400);
	put(address + 100 * 4, 2900);
}


/* what the screens ask the power firmware by themselves (dcn35_smu.c) */
static void
screens_message(uint32_t message)
{
	static uint32_t high, low;
	uint32_t* value = &sRegisters[SMU(83)];

	switch (message) {
		case 0x2:
			*value = 0x005d3000;
			break;
		case 0xe:
			high = *value;
			break;
		case 0xf:
			low = *value;
			break;
		case 0x10:
			screens_clocks((uint64_t)high << 32 | low);
			break;
		case 0x13: case 0x14:
			*value = 600;
			break;
	}
	sRegisters[SMU(91)] = 1;
}


static void
power_message(uint32_t message)
{
	uint32_t value = sRegisters[SMU(82)];
	uint32_t answer = value;
	const bool other = (sKind->own_memory || sKind->new_power) && message > 0x3;

	sCounts.power++;
	if (getenv("LOOK") != NULL)
		fprintf(stderr, "card: power firmware, message %#x (%#x)\n", message, value);
	if (other) {
		answer = sKind->new_power ? new_power_answer(message, value)
			: power_answer(message, value);
	}
	switch (other ? 0 : message) {
		case 0x2:
			answer = 0x00374f00;
			break;
		case 0x3:
			answer = sKind->power_version;
			break;
		case 0x7: case 0x8:
			sRegisters[SMUIO_GFX] = message == 0x7 ? 0 : 2 << 1;
			break;
		case 0x1a:
			sSmuHigh = value;
			break;
		case 0x1b:
			sSmuLow = value;
			break;
		case 0x1c: case 0x1d:
			/* the driver's own place has to be there */
			get((uint64_t)sSmuHigh << 32 | sSmuLow);
			break;
		case 0x2a: case 0x2d:
			answer = 1800;
			break;
		case 0x2b:
			answer = 1200;
			break;
		case 0x2c:
			answer = 200;
			break;
	}
	sRegisters[SMU(82)] = answer;
	sRegisters[SMU(90)] = 1;
}


/* #pragma mark - registers */


static uint32_t*
far_register(uint32_t index)
{
	static uint32_t sLast;
	int i;

	for (i = 0; i < sFarCount; i++) {
		if (sFar[i].index == index)
			return &sFar[i].value;
	}
	if (sFarCount == sizeof(sFar) / sizeof(sFar[0]))
		return &sLast;
	sFar[sFarCount].index = index;
	return &sFar[sFarCount++].value;
}


static uint32_t*
banked(uint32_t index)
{
	uint32_t select = sRegisters[sKind->select];

	if (index < sKind->queue || index >= sKind->queue + HQD_WORDS)
		return NULL;
	return &sBank[select >> 2 & 3][select & 3][select >> 8 & 7][index - sKind->queue];
}


static uint32_t
read_register(uint32_t index)
{
	uint32_t* bank = banked(index);
	struct timespec time;
	uint64_t place;
	unsigned int i;

	if (bank != NULL)
		return *bank;
	/* a hub is always free for a flush */
	if (index - sKind->memory.free < ENGINES || index - sKind->graphics.free < ENGINES)
		return 1;
	for (i = 0; i < sizeof(sKind->always) / sizeof(sKind->always[0]); i++) {
		if (sKind->always[i].place == index && index != 0)
			return sKind->always[i].value;
	}
	for (i = 0; i < sizeof(sKind->readers) / sizeof(sKind->readers[0]); i++) {
		/* HUBP_NO_OUTSTANDING_REQ, HUBP_IN_BLANK */
		if (sKind->readers[i] == index && index != 0)
			return sRegisters[index] | 1 << 3 | 1 << 1;
	}
	/* the driver waits until this one changes */
	if (index == C2P(81) && sStarting > 0) {
		sStarting--;
		return 0;
	}
	/* registers far away, by a second way */
	if (sKind->old && index == sKind->far_window + 1
		&& sRegisters[sKind->far_window] == sKind->power_runs)
		return 1;						/* the older power firmware runs */
	if (index == sKind->far_window + 1 && index != 1)
		return *far_register(sRegisters[sKind->far_window]);
	if (index == sKind->clock && index != 0) {
		clock_gettime(CLOCK_MONOTONIC, &time);
		return time.tv_sec * 100000000ull + time.tv_nsec / 10;
	}
	switch (index) {
		case MM_DATA:
			place = (uint64_t)sRegisters[MM_INDEX_HI] << 31
				| (sRegisters[MM_INDEX] & 0x7fffffff);
			if ((sRegisters[MM_INDEX] >> 31) == 0)
				return read_register(sRegisters[MM_INDEX] / 4);
			if (place >= VIDEO_SIZE) {
				wrong("read behind the video memory", place);
				return ~0u;
			}
			return *(uint32_t*)(sVideo + place);
		case PCIE_DATA2:
			return *far_register(sRegisters[PCIE_INDEX2]);
	}
	switch (sKind->video ? index : 0) {
		case VIDEO1 + 4:
			/* the video engine is on while the driver keeps it awake */
			return (sRegisters[index] & ~3u)
				| ((sRegisters[VIDEO1 + 0x14] & 4) != 0 ? 2 : 1);
		case VIDEO1 + 0x26f:
			return 1;
	}
	return sRegisters[index];
}


/* the processor of the screens */
static void
write_screen(uint32_t index, uint32_t value)
{
	if (index == sKind->screen_control) {
		/* it starts, and is ready at once; bit 7: with its power, for DCN 3.5 */
		if ((value >> 16 & 3) == 1)
			sRegisters[sKind->screen_state] = 1 << 7 | 3;
	} else if (index == sKind->screen_write) {
		/* its commands are read */
		sRegisters[sKind->screen_read] = value;
		sCounts.screen++;
	} else if (index == sKind->screen_word) {
		/* a word to it: seen, and for "stop" an answer */
		sRegisters[index] = value & 0xfffffff;
		sRegisters[sKind->screen_answer] = 0xdeaddead;
	}
}


static void interrupt(uint32_t client, uint32_t source, uint32_t ring);



static void
write_register(uint32_t index, uint32_t value)
{
	uint32_t* bank = banked(index);
	uint64_t place;
	int i;

	if (bank != NULL) {
		*bank = value;
		if (index == sKind->queue + 7 && getenv("LOOK") != NULL) {
			fprintf(stderr, "card: queue of the registers %#x: %#x, doorbell %#x\n",
				sRegisters[sKind->select], value, bank[0x14 - 7]);
		}
		return;
	}
	if (index >= sKind->registers_size / 4) {
		wrong("a register behind the registers", index);
		return;
	}
	sRegisters[index] = value;
	if (sKind->old && index == OLD_POWER) {
		/* smu7_ppsmc.h: "load the firmware" is ready at once (UcodeLoadStatus) */
		sCounts.power++;
		if (value == 0x254)
			*far_register(27 * 4) = sRegisters[OLD_POWER + 0x10];
		sRegisters[OLD_POWER + 1] = 1;
	}
	if (index == sKind->queue_calls && index != 0 && value == 1 << 29)
		interrupt(0x14, 178, 0);
	switch (index) {
		case MM_DATA:
			place = (uint64_t)sRegisters[MM_INDEX_HI] << 31
				| (sRegisters[MM_INDEX] & 0x7fffffff);
			if ((sRegisters[MM_INDEX] >> 31) == 0)
				write_register(sRegisters[MM_INDEX] / 4, value);
			else if (place < VIDEO_SIZE)
				*(uint32_t*)(sVideo + place) = value;
			else
				wrong("written behind the video memory", place);
			break;
		case PCIE_DATA2:
			*far_register(sRegisters[PCIE_INDEX2]) = value;
			break;
	}
	if (index == sKind->far_window + 1 && index != 1)
		*far_register(sRegisters[sKind->far_window]) = value;
	if (index == C2P(35) && sKind->own_memory) {
		/* the first part of its firmware takes the rest, and starts the last one */
		sRegisters[index] = 0x80000000;
		if (value == 0x20000) {
			sRegisters[C2P(81)] = 0x12345678;
			sStarting = 3;
		}
	} else if (index == C2P(64)) {
		if (value >> 16 == 2) {
			sPspRing = (uint64_t)sRegisters[C2P(70)] << 32 | sRegisters[C2P(69)];
			sPspWords = sRegisters[C2P(71)] / 4;
		}
		sRegisters[index] = 0x80000000;
		sRegisters[C2P(67)] = 0;
	} else if (index == C2P(67)) {
		if (sPspWords != 0)
			security_ring(value);
	} else if (index == SMU(66))
		power_message(value);
	else if (index == SMU(67) && sKind->new_power)
		screens_message(value);
	else if (index == sKind->safe_mode) {
		/* the driver asks for the safe mode, and the card has done it */
		sRegisters[index] = value & ~1u;
	}
	if (sKind->screen_control != 0)
		write_screen(index, value);
	switch (sKind->video ? index : 0) {
		case VIDEO1:
			/* parts of the video engine that go on (1) and off (2) */
			for (i = 0; i < 32; i += 2) {
				if ((value >> i & 3) != 0) {
					sRegisters[VIDEO1 + 1] &= ~(3u << i);
					sRegisters[VIDEO1 + 1] |= (value >> i & 2) << i;
				}
			}
			break;
		case VIDEO1 + 0x14:
			/* it stays awake when the driver asks, and says so */
			sRegisters[index] = (value & ~8u) | (value & 4) << 1;
			break;
	}
	/* a part of the screens goes on or off */
	for (i = 0; i < 32 && sKind->power_gates[i] != 0; i++) {
		if (sKind->power_gates[i] == index)
			sRegisters[index + 1] = (value >> 8 & 1) << 31;
	}
	/* the driver sets the end of a ring for video in a register too */
	for (i = 0; i < 4 && sKind->video; i++) {
		if (kVideo[i].kind != PHOTO && index == kVideo[i].at + 1)
			sVideoEnd[i] = value;
	}
	/* a flush of addresses is done at once */
	if (index - sKind->graphics.ask < ENGINES) {
		sRegisters[index - sKind->graphics.ask + sKind->graphics.answer]
			= value & 0xffff;
	}
	if (index - sKind->memory.ask < ENGINES)
		sRegisters[index - sKind->memory.ask + sKind->memory.answer] = value & 0xffff;
}


/* the driver's register, or -1 for memory that is not registers */
static long
index_of(const volatile void* address)
{
	unsigned long offset = (const volatile char*)address - (char*)sRegisters;

	return sRegisters != NULL && offset < sKind->registers_size ? (long)offset / 4 : -1;
}


unsigned long long
host_register_read(const volatile void* address, unsigned int size)
{
	long index = index_of(address);
	unsigned long long value;

	if (index < 0) {
		switch (size) {
			case 1:
				return *(const volatile uint8_t*)address;
			case 2:
				return *(const volatile uint16_t*)address;
			case 4:
				return *(const volatile uint32_t*)address;
			default:
				return *(const volatile uint64_t*)address;
		}
	}
	pthread_mutex_lock(&sLock);
	value = read_register(index);
	if (size == 8)
		value |= (unsigned long long)read_register(index + 1) << 32;
	pthread_mutex_unlock(&sLock);
	return value >> ((unsigned long)address % 4 * 8);
}


void
host_register_write(volatile void* address, unsigned long long value,
	unsigned int size)
{
	long index = index_of(address);
	unsigned long doorbell = (volatile char*)address - sDoorbells;
	int i;

	for (i = 0; i < 4; i++) {
		if (index < 0 && doorbell == kVideo[i].doorbell * 4) {
			pthread_mutex_lock(&sLock);
			sVideoEnd[i] = value;
			pthread_mutex_unlock(&sLock);
		}
	}
	if (index < 0) {
		switch (size) {
			case 1:
				*(volatile uint8_t*)address = value;
				break;
			case 2:
				*(volatile uint16_t*)address = value;
				break;
			case 4:
				*(volatile uint32_t*)address = value;
				break;
			default:
				*(volatile uint64_t*)address = value;
		}
		return;
	}
	if (size < 4) {
		wrong("a part of a register is written", index * 4);
		return;
	}
	pthread_mutex_lock(&sLock);
	write_register(index, value);
	if (size == 8)
		write_register(index + 1, value >> 32);
	pthread_mutex_unlock(&sLock);
}


/* #pragma mark - rings */


static void run(struct queue* queue, uint64_t base, uint32_t size, uint64_t at,
	uint64_t end);


/* "number" is the pipe, the engine and the queue, as an interrupt names them */
static void
map_queue(uint32_t number, uint32_t doorbell, uint64_t description)
{
	struct queue* queue = NULL;
	uint32_t control;
	int i;

	for (i = 2; i < QUEUES; i++) {
		if (!sQueues[i].active) {
			queue = &sQueues[i];
			break;
		}
	}
	if (queue == NULL) {
		wrong("too many queues", number);
		return;
	}
	/* v9_structs.h to v12_structs.h: the registers of the queue start at word 128 */
	control = get(description + (128 + 0x1256 - 0x1245) * 4);
	queue->name = "queue";
	queue->base = ((uint64_t)get(description + 137 * 4) << 32
		| get(description + 136 * 4)) << 8;
	queue->words = 2u << (get(description + 145 * 4) & 0x3f);
	queue->report = (uint64_t)get(description + 140 * 4) << 32
		| get(description + 139 * 4);
	queue->doorbell = doorbell;
	queue->number = number;
	queue->at = 0;
	queue->copies = false;
	__atomic_store_n(&queue->active, true, __ATOMIC_RELEASE);
	if (getenv("LOOK") != NULL) {
		fprintf(stderr, "card: queue at %#llx, %u words, doorbell %#x (%#x)\n",
			(unsigned long long)queue->base, queue->words, doorbell, control);
	}
}


/* the ring of the interrupts is in memory of the computer, outside the card's tables */
static void
interrupt(uint32_t client, uint32_t source, uint32_t ring)
{
	uint64_t base = (uint64_t)sRegisters[sKind->ih_base_high] << 40
		| (uint64_t)sRegisters[sKind->ih_base] << 8;
	uint32_t control = sRegisters[sKind->ih_control];
	uint32_t size = 4u << (control >> 1 & 0x1f);
	uint32_t at = sRegisters[sKind->ih_write];
	uint64_t report = (uint64_t)sRegisters[sKind->ih_report_high] << 32
		| sRegisters[sKind->ih_report_low];
	bool computer = sKind->old
		? !sKind->calls_inside : (control >> 28 & 7) == 1;
	uint32_t* place;
	uint32_t* end;

	if ((control & 1) == 0 || base == 0)
		return;
	place = computer ? system_memory(base + at) : card_memory(base + at);
	end = computer ? system_memory(report) : card_memory(report);
	if (place == NULL || end == NULL)
		return;
	memset(place, 0, sKind->old ? 16 : 32);
	if (sKind->old) {
		place[0] = source;
		place[2] = ring;
	} else
		place[0] = client | source << 8 | ring << 16;
	at = (at + (sKind->old ? 16 : 32)) % size;
	sRegisters[sKind->ih_write] = at;
	__atomic_store_n(end, at, __ATOMIC_RELEASE);
}


/* a command for MES, of 64 words */
static void
schedule(uint64_t base, uint32_t size, uint64_t at)
{
	struct amd_mes_command command;
	uint32_t frame[64], i;

	for (i = 0; i < 64; i++)
		frame[i] = get(base + (at + i) % size * 4);
	if (!sKind->mes(frame, &command)) {
		wrong("a command that MES does not know", frame[0]);
		return;
	}
	if (getenv("LOOK") != NULL) {
		fprintf(stderr, "card: MES, command %u, answer %#llx at %#llx\n",
			command.number, (unsigned long long)command.value,
			(unsigned long long)command.report);
	}
	if (command.adds) {
		map_queue(command.pipe | (command.draws ? 0 : 1) << 2 | command.queue << 4,
			command.doorbell, command.description);
	}
	if (command.report != 0) {
		put(command.report + 4, command.value >> 32);
		put(command.report, command.value);
	}
}


/* one packet of the rings that draw and calculate; how many words it has */
static uint32_t
packet(struct queue* queue, uint64_t base, uint32_t size, uint64_t at)
{
	#define WORD(n) get(base + (at + (n)) % size * 4)
	uint32_t header = WORD(0);
	uint32_t count = (header >> 16 & 0x3fff) + 2;
	uint32_t i, select;
	uint64_t address;

	/* mes_v11_api_def.h: type 1, and 64 words */
	if (sKind->mes != NULL && (header & 0xf) == 1 && (header >> 12) == 64) {
		schedule(base, size, at);
		return 64;
	}
	if (header >> 30 == 2)
		return 1;
	if (header >> 30 != 3) {
		wrong("no packet", header);
		return 1;
	}
	if ((header >> 16 & 0x3fff) == 0x3fff)
		return 1;
	sCounts.packets++;
	if (getenv("PACKETS") != NULL) {
		fprintf(stderr, "card: packet of %s:", queue->name);
		for (i = 0; i < count && i < 9; i++)
			fprintf(stderr, " %#x", WORD(i));
		fprintf(stderr, "\n");
	}
	switch (header >> 8 & 0xff) {
		case 0x68:
			/* before GCN 2 */
			for (i = 2; i < count; i++)
				write_register(0x2000 + (WORD(1) & 0xffff) + i - 2, WORD(i));
			break;
		case 0x79:
			for (i = 2; i < count; i++)
				write_register(0xc000 + (WORD(1) & 0xffff) + i - 2, WORD(i));
			break;
		case 0x37:
			address = (uint64_t)WORD(3) << 32 | WORD(2);
			for (i = 4; i < count; i++) {
				if ((WORD(1) >> 8 & 0xf) == 0)
					write_register(WORD(2) + i - 4, WORD(i));
				/* the place for a job that is put aside is in the program's own table */
				else if (address >> 48 == 0)
					put(address + (i - 4) * 4, WORD(i));
			}
			break;
		case 0x40:
			if ((WORD(1) & 0xf) == 0 && (WORD(1) >> 8 & 0xf) == 5) {
				put((uint64_t)WORD(5) << 32 | WORD(4), read_register(WORD(2)));
			}
			break;
		case 0x47:
			/* the end of a job, before Vega */
			address = (uint64_t)(WORD(3) & 0xffff) << 32 | WORD(2);
			if (WORD(3) >> 29 == 1 || WORD(3) >> 29 == 2)
				put(address, WORD(4));
			if (WORD(3) >> 29 == 2)
				put(address + 4, WORD(5));
			if ((WORD(3) >> 24 & 3) != 0)
				interrupt(0, 181, queue->number);
			break;
		case 0x49:
			address = (uint64_t)WORD(4) << 32 | WORD(3);
			if (WORD(2) >> 29 == 1 || WORD(2) >> 29 == 2)
				put(address, WORD(5));
			if (WORD(2) >> 29 == 2)
				put(address + 4, WORD(6));
			if ((WORD(2) >> 24 & 7) != 0)
				interrupt(0x14, 181, queue->number);
			break;
		case 0x33: case 0x3f:
			if ((WORD(3) >> 24 & 0xf) != 0)
				sCounts.jobs++;
			else {
				run(queue, (uint64_t)WORD(2) << 32 | (WORD(1) & ~3u),
					WORD(3) & 0xfffff, 0, WORD(3) & 0xfffff);
			}
			break;
		case 0xa2:
			select = WORD(1);
			if (sKind->old) {
				select = WORD(2);
				map_queue((select >> 29 & 3) | (select >> 31 != 0 ? 2 : 1) << 2
					| (select >> 26 & 7) << 4, select >> 2 & 0x1fffff,
					(uint64_t)WORD(4) << 32 | WORD(3));
				break;
			}
			map_queue((select >> 16 & 3) | (select >> 13 & 7) << 4
				| ((select >> 26 & 7) == 4 ? 0 : (select >> 18 & 1) != 0 ? 2 : 1) << 2,
				WORD(2) >> 2 & 0x3ffffff, (uint64_t)WORD(4) << 32 | WORD(3));
			break;
	}
	return count;
	#undef WORD
}


/* a page at a time: a program clears hundreds of megabytes */
static void
fill(uint64_t to, uint32_t value, uint64_t bytes)
{
	while (bytes >= 4) {
		uint64_t now = PAGE - to % PAGE;
		uint32_t* place = card_memory(to);
		uint64_t i;

		if (now > bytes)
			now = bytes;
		for (i = 0; place != NULL && i < now / 4; i++) {
			/* memory that nobody used stays unused */
			if (place[i] != value)
				__atomic_store_n(place + i, value, __ATOMIC_RELEASE);
		}
		to += now;
		bytes -= now;
	}
}


static uint32_t
copy_packet(struct queue* queue, uint64_t base, uint32_t size, uint64_t at)
{
	#define WORD(n) get(base + (at + (n)) % size * 4)
	uint32_t header = WORD(0);
	uint64_t address = (uint64_t)WORD(2) << 32 | WORD(1);
	uint64_t value;
	/* since Vega a size is written as one less */
	uint32_t less = sKind->old ? 0 : 1;
	uint32_t i, count;

	sCounts.copies++;
	if (getenv("PACKETS") != NULL) {
		fprintf(stderr, "card: packet of %s %u at %#llx:", queue->name, queue->number,
			(unsigned long long)at);
		for (i = 0; i < 10; i++)
			fprintf(stderr, " %#x", WORD(i));
		fprintf(stderr, "\n");
	}
	switch (header & 0xff) {
		case 0:
			return 1 + (header >> 16 & 0x3fff);
		case 1:
		{
			uint64_t from = (uint64_t)WORD(4) << 32 | WORD(3);
			uint64_t to = (uint64_t)WORD(6) << 32 | WORD(5);
			for (i = 0; i < (WORD(1) & 0x3fffff) + less; i += 4)
				put(to + i, get(from + i));
			/* the newest kind says in the header that there is a word more */
			return (header >> 19 & 1) != 0 ? 8 : 7;
		}
		case 2:
			count = (WORD(3) & 0xfffff) + less;
			for (i = 0; i < count; i++)
				put(address + i * 4, WORD(4 + i));
			return 4 + count;
		case 4:
			/* the test does not read the tables of a program */
			if ((header >> 16 & 0xf) != 0)
				sCounts.jobs++;
			else if (!amd_card_has_no_copies())
				run(queue, address & ~31ull, WORD(3), 0, WORD(3));
			return sKind->short_copies ? 4 : 6;
		case 5:
			put(address, WORD(3));
			return 4;
		case 6:
			interrupt(sKind->copy_clients[queue->number], sKind->copy_source,
				/* the same sender for all of them, or each its own */
				queue->number >= 2 && sKind->copy_pages != 0 ? sKind->copy_pages
					: sKind->old ? queue->number
					: sKind->copy_clients[1] == sKind->copy_clients[0]
					? queue->number << 4 : 0);
			return sKind->short_copies ? 1 : 2;
		case 8:
			/* a flush of addresses, or a wait */
			return (header >> 8 & 0xff) == 4 ? 4 : 6;
		case 9:
			/* the next words only when that word is not 0 */
			return get(address) != 0 ? 5 : 5 + (WORD(4) & 0x3fff);
		case 17:
			return 5;
		case 11:
			fill(address, WORD(3), (WORD(4) & 0x3fffff) + less);
			return 5;
		case 12:
			value = (uint64_t)WORD(6) << 32 | WORD(5);
			for (i = 0; i < WORD(9) + less; i++) {
				put(address + i * 8, value | WORD(3));
				put(address + i * 8 + 4, value >> 32 | WORD(4));
				value += (uint64_t)WORD(8) << 32 | WORD(7);
			}
			return 10;
		case 14:
			write_register(WORD(1) & 0x3ffff, WORD(2));
			return 3;
	}
	wrong("no packet of the copy engine", header);
	return 1;
	#undef WORD
}


/* the first kind of copy engine, that of GCN 1 (sid.h and si_dma.c of amdgpu) */
static uint32_t
first_copy_packet(struct queue* queue, uint64_t base, uint32_t size, uint64_t at)
{
	#define WORD(n) get(base + (at + (n)) % size * 4)
	uint32_t header = WORD(0);
	uint32_t count = header & 0xfffff;
	uint64_t address = (uint64_t)(WORD(2) & 0xff) << 32 | WORD(1);
	uint64_t value;
	uint32_t i;

	sCounts.copies++;
	if (getenv("PACKETS") != NULL) {
		fprintf(stderr, "card: packet of %s %u at %#llx:", queue->name, queue->number,
			(unsigned long long)at);
		for (i = 0; i < 10; i++)
			fprintf(stderr, " %#x", WORD(i));
		fprintf(stderr, "\n");
	}
	switch (header >> 28) {
		case 2:
			if ((header >> 26 & 3) == 0) {
				for (i = 0; i < count; i++)
					put(address + i * 4, WORD(3 + i));
				return 3 + count;
			}
			/* entries of a table: rights, the first value, and how much more each is */
			value = (uint64_t)WORD(6) << 32 | WORD(5);
			for (i = 0; i < count; i += 2) {
				put(address + i * 4, value | WORD(3));
				put(address + i * 4 + 4, value >> 32 | WORD(4));
				value += WORD(7);
			}
			return 9;
		case 3:
		{
			uint64_t to = (uint64_t)(WORD(3) & 0xff) << 32 | WORD(1);
			uint64_t from = (uint64_t)(WORD(4) & 0xff) << 32 | WORD(2);

			/* bytes, or words without that bit */
			if ((header >> 26 & 1) == 0)
				count *= 4;
			for (i = 0; i < count; i += 4)
				put(to + i, get(from + i));
			return 5;
		}
		case 4:
			/* it has to end at eight words */
			if ((at + 3) % 8 != 0)
				wrong("a job for the copy engine at a wrong place", at);
			if ((header >> 20 & 0xf) != 0)
				sCounts.jobs++;
			else if (!amd_card_has_no_copies()) {
				run(queue, address & ~31ull, WORD(2) >> 12, 0, WORD(2) >> 12);
			}
			return 3;
		case 6:
			put(address, WORD(3));
			return 4;
		case 7:
			interrupt(0, queue->number == 0 ? sKind->copy_source : sKind->copy_source_2,
				0);
			return 1;
		case 9:
			write_register(WORD(1) & 0xffff, WORD(2));
			return 3;
		case 13:
			fill((uint64_t)(WORD(3) >> 16 & 0xff) << 32 | WORD(1), WORD(2),
				(uint64_t)count * 4);
			return 4;
		case 14:
			return 6;
		case 15:
			return 1;
	}
	wrong("no packet of the first copy engine", header);
	return 1;
	#undef WORD
}


static void
run(struct queue* queue, uint64_t base, uint32_t size, uint64_t at, uint64_t end)
{
	while (at < end) {
		at += queue->copies && sKind->first_copies
			? first_copy_packet(queue, base, size, at)
			: queue->copies ? copy_packet(queue, base, size, at)
			: packet(queue, base, size, at);
	}
}


/*	A job for the engine that decodes. It makes no picture: a message with
	AMD_CARD_WAITS in it keeps the engine until another word is there, and "write a
	word" does that. False: the engine waits. */
static bool
run_film(uint32_t count)
{
	const uint32_t table = sDecode.table;
	const uint64_t start = (uint64_t)sDecode.piece_high << 32 | sDecode.piece_low;
	uint32_t* place;
	uint32_t i, what, value;

	for (i = 0; i < count; i += 2) {
		/* no program can write what the card runs */
		place = program_memory(table, start + i * 4, 0x20, true);
		if (place == NULL)
			return true;
		what = __atomic_load_n(place, __ATOMIC_ACQUIRE);
		value = __atomic_load_n(place + 1, __ATOMIC_ACQUIRE);
		switch (what) {
			case 0x504:
				sDecode.low = value;
				continue;
			case 0x505:
				sDecode.high = value;
				continue;
			case 0x54c:
				sDecode.third = value;
				continue;
			case 0x506: case 0x53f: case 0x81ff:
				continue;
			case 0x503:
				break;
			default:
				wrong("a job for video writes to that register", what);
				return true;
		}
		if (value >> 31 != 0 || (value & 1) != 0) {
			wrong("a job for video has a command of the kernel", value);
			return true;
		}
		if (value >> 1 != 0 && value >> 1 != 0x800)
			continue;
		place = program_memory(table, (uint64_t)sDecode.high << 32 | sDecode.low,
			value == 0 ? 0x20 : 0x40, false);
		if (place == NULL)
			continue;
		if (value != 0)
			__atomic_store_n(place, sDecode.third, __ATOMIC_RELEASE);
		else if (__atomic_load_n(place, __ATOMIC_ACQUIRE) == AMD_CARD_WAITS)
			return false;
	}
	if (table != 0)
		sCounts.films++;
	return true;
}


/*	The register that the video engine itself calls "index". False: the engine is
	not done with that. */
static bool
video_register(uint32_t index, uint32_t value)
{
	uint64_t address;
	uint32_t i;

	if (index >= 0xc000) {
		write_register(VIDEO1 + index - 0xc000, value);
		return true;
	}
	if (index >= 0x4000) {
		uint32_t* photo = sRegisters + VIDEO0 + 0x80;
		index -= 0x4000;
		write_register(VIDEO0 + 0x80 + index, value);
		if (index == 0x29 && value == 8)
			put((uint64_t)photo[0xeb] << 32 | photo[0xea], photo[0x2a]);
		if (index == 0x82) {
			/* a job of its own, of "value" words */
			address = (uint64_t)photo[0xe9] << 32 | photo[0xe8];
			for (i = 0; i < value; i += 2) {
				if (get(address + i * 4) >> 28 == 0) {
					video_register(get(address + i * 4) & 0x3ffff,
						get(address + i * 4 + 4));
				}
			}
		}
		return true;
	}
	switch (index) {
		case 0x1fd:
			sDecode.value = value;
			break;
		case 0x504:
			sDecode.low = value;
			break;
		case 0x505:
			sDecode.high = value;
			break;
		case 0x503:
			if ((value & 0xfffffff) == 0)
				put((uint64_t)sDecode.high << 32 | sDecode.low, sDecode.value);
			if ((value & 0xfffffff) == 2)
				interrupt(0x10, 124, 0);
			if ((value & 0xfffffff) == 8)
				write_register(sDecode.low >> 2, sDecode.high);
			break;
		case 0x1e1:
			sDecode.table = value & 0xf;
			break;
		case 0x5a7:
			sDecode.piece_low = value;
			break;
		case 0x5a6:
			sDecode.piece_high = value;
			break;
		case 0x1e2:
			return run_film(value);
	}
	return true;
}


static void
look_at_video(const struct video_ring* ring)
{
	uint64_t base = (uint64_t)sRegisters[ring->high] << 32 | sRegisters[ring->low];
	uint32_t size = sRegisters[ring->size];
	uint32_t at = sRegisters[ring->at];
	uint32_t end = sVideoEnd[ring - kVideo];

	#define WORD(n) get(base + (at + (n)) % size * 4)
	if (ring->kind == DECODE)
		size = (1u << (size & 0x1f)) / 4;
	if (base == 0 || size < 16)
		return;
	end %= size;
	if (at == end)
		return;
	if (getenv("LOOK") != NULL) {
		fprintf(stderr, "card: ring %d for video, %#x to %#x\n", ring->kind, at,
			end);
	}
	while (at != end) {
		uint32_t word = WORD(0), length = 2;
		if (ring->kind == ENCODE) {
			static const uint8_t kLength[16] = { 1, 1, 5, 4, 1, [11] = 3, 4 };
			length = word < 16 && kLength[word] != 0 ? kLength[word] : 1;
			if (word == 3)
				put((uint64_t)WORD(2) << 32 | WORD(1), WORD(3));
			if (word == 4)
				interrupt(0x10, ring->doorbell == 0x1f2 ? 119 : 120, 0);
		} else if (word >> 28 == 0) {
			if (!video_register(word & 0x3ffff, WORD(1)))
				break;
		} else if (ring->kind == PHOTO && word >> 28 == 7)
			interrupt(0x10, 153, 0);
		at = (at + length) % size;
	}
	sRegisters[ring->at] = at;
	#undef WORD
}


/* KIQ and what is like it: the driver writes the registers of the queue itself */
static void
look_for_queues(void)
{
	uint32_t* bank;
	int me, pipe, queue, i;
	struct queue* place;

	for (me = 1; me < 4; me++) {
		for (pipe = 0; pipe < 4; pipe++) {
			for (queue = 0; queue < 8; queue++) {
				bank = sBank[me][pipe][queue];
				if ((bank[7] & 1) == 0 || sKernel[me][pipe][queue] != NULL)
					continue;
				for (i = 1; i < QUEUES && sQueues[i].active; i++)
					;
				if (i == QUEUES) {
					wrong("too many queues", me);
					return;
				}
				place = sKernel[me][pipe][queue] = &sQueues[i];
				place->name = "queue of the kernel";
				place->base = ((uint64_t)bank[0xe] << 32 | bank[0xd]) << 8;
				place->words = 2u << (bank[0x16] & 0x3f);
				place->report = (uint64_t)bank[0x11] << 32 | bank[0x10];
				place->doorbell = bank[0x14] >> 2 & 0x3ffffff;
				place->number = pipe | me << 2 | queue << 4;
				place->at = 0;
				place->active = true;
			}
		}
	}
}


static void
look_at_queue(struct queue* queue)
{
	uint64_t end;

	if (!queue->active || queue->words == 0)
		return;
	end = __atomic_load_n((uint64_t*)(sDoorbells + queue->doorbell * 4),
		__ATOMIC_ACQUIRE);
	if (sKind->old)
		end &= 0xffffffff;
	if (queue->write != 0)
		end = sRegisters[queue->write];
	if (queue->copies)
		end /= 4;
	/* before Vega the driver's place in the ring goes back to 0 */
	if (sKind->old)
		end = queue->at + (end - queue->at) % queue->words;
	if (end <= queue->at)
		return;
	if (getenv("LOOK") != NULL) {
		fprintf(stderr, "card: %s, %#llx to %#llx\n", queue->name,
			(unsigned long long)queue->at, (unsigned long long)end);
	}
	run(queue, queue->base, queue->words, queue->at, end);
	queue->at = end;
	if (queue->report != 0)
		put(queue->report, sKind->old && queue->copies ? end % queue->words * 4
			: queue->copies ? end * 4 : end % queue->words);
}


static void
look_at_rings(void)
{
	uint32_t control;
	struct queue* draw = &sQueues[0];
	struct queue* copy;
	const struct amd_copier* copier;
	int i;

	if (sKind->draw_control != 0 && !draw->active
		&& (sKind->draw_write != 0 ? sRegisters[sKind->draw_base] != 0
			: (sRegisters[sKind->draw_doorbell] >> 30 & 1) != 0)) {
		control = sRegisters[sKind->draw_control];
		draw->name = "ring that draws";
		draw->base = ((uint64_t)sRegisters[sKind->draw_base_high] << 32
			| sRegisters[sKind->draw_base]) << 8;
		draw->words = 2u << (control & 0x3f);
		draw->doorbell = sRegisters[sKind->draw_doorbell] >> 2 & 0x3ffffff;
		draw->write = sKind->draw_write;
		draw->at = 0;
		draw->active = draw->base != 0;
	}
	for (i = 0; i < 2 && sKind->more_draws[i].control != 0; i++) {
		draw = &sQueues[1 + i];
		if (draw->active || sRegisters[sKind->more_draws[i].base] == 0)
			continue;
		draw->name = "ring that calculates";
		draw->base = (uint64_t)sRegisters[sKind->more_draws[i].base] << 8;
		draw->words = 2u << (sRegisters[sKind->more_draws[i].control] & 0x3f);
		draw->write = sKind->more_draws[i].write;
		draw->number = 1 + i;
		draw->at = 0;
		draw->active = true;
	}
	for (i = 0; i < 4; i++) {
		copier = &sKind->copiers[i];
		control = copier->control != 0 ? sRegisters[copier->control] : 0;
		if ((control & 1) == 0 || sCopies[i] != NULL)
			continue;
		copy = sCopies[i] = &sQueues[QUEUES - 1 - i];
		copy->name = "ring that copies";
		copy->copies = true;
		copy->write = copier->write;
		copy->number = i;
		copy->base = ((uint64_t)sRegisters[copier->base + 1] << 32
			| sRegisters[copier->base]) << 8;
		copy->words = 1u << (control >> 1 & 0x1f);
		copy->doorbell = sRegisters[copier->doorbell] >> (sKind->old ? 0 : 2)
			& 0x3ffffff;
		copy->report = (uint64_t)sRegisters[copier->report_high] << 32
			| sRegisters[copier->report_low];
		copy->at = 0;
		copy->active = true;
	}
	look_for_queues();
}


static void*
card_main(void* unused)
{
	void (*hook)(void*);
	uint32_t seen = 0;
	int i;

	for (;;) {
		pthread_mutex_lock(&sLock);
		if (sQuit)
			break;
		look_at_rings();
		for (i = 0; i < QUEUES; i++)
			look_at_queue(&sQueues[i]);
		for (i = 0; i < 4 && sKind->video && !amd_card_is_broken(); i++)
			look_at_video(&kVideo[i]);
		hook = seen != sRegisters[sKind->ih_write] ? sHook : NULL;
		seen = sRegisters[sKind->ih_write];
		pthread_mutex_unlock(&sLock);
		if (hook != NULL)
			hook(sHookData);
		usleep(50);
	}
	pthread_mutex_unlock(&sLock);
	return NULL;
}


/* #pragma mark - what the firmware leaves behind */


static uint16_t
sum(const uint8_t* bytes, uint32_t count)
{
	uint16_t all = 0;

	while (count-- > 0)
		all += *bytes++;
	return all;
}


/* discovery.h of amdgpu: which parts the chip has, and where their registers are */
static void
write_table(void)
{
	uint8_t* table = (uint8_t*)sVideo + VIDEO_SIZE - TABLE;
	uint8_t* parts = table + 0x100;
	uint8_t* at = parts + 80;
	uint8_t* start;
	const struct amd_part* part;
	uint16_t count = 0;

	at += 4;
	for (part = sKind->parts; part->part != 0; part++, count++) {
		int places = 6;
		while (places > 1 && part->place[places - 1] == 0)
			places--;
		*(uint16_t*)at = part->part;
		at[2] = part->number;
		at[3] = places;
		memcpy(at + 4, part->version, 3);
		memcpy(at + 8, part->place, places * 4);
		at += 8 + places * 4;
	}
	*(uint16_t*)(parts + 80) = 0;
	*(uint16_t*)(parts + 82) = count;
	memcpy(parts, "IPDS", 4);
	/* from 3 on, amdgpu reads the list of what is turned off */
	*(uint16_t*)(parts + 4) = amd_card_video() == AMD_CARD_NO_ENGINE ? 3 : 1;
	*(uint16_t*)(parts + 6) = at - parts;
	*(uint16_t*)(parts + 12) = 1;
	*(uint16_t*)(parts + 16) = 0x100 + 80;
	*(uint16_t*)(table + 12) = 0x100;
	*(uint16_t*)(table + 14) = sum(parts, at - parts);
	*(uint16_t*)(table + 16) = at - parts;

	if (sKind->engines != 0) {
		/* gc_info_v1_0: how much of what draws there is, and its size */
		const uint32_t numbers[] = { 0x4347, 1, 23 * 4, sKind->engines, 3, 2, 4, 16,
			1024, 32, 32, 1792, 1024, 1, 32, 16, 32, 128, 2, 2, 4, 4 };
		start = at = table + ((at - table + 7) & ~7);
		memcpy(at, numbers, sizeof(numbers));
		at += 23 * 4;
		*(uint16_t*)(table + 20) = start - table;
		*(uint16_t*)(table + 22) = sum(start, at - start);
		*(uint16_t*)(table + 24) = at - start;
	}
	if (!sKind->video || amd_card_video() == AMD_CARD_NO_ENGINE) {
		/* the parts that were switched off in the factory: the video engine */
		start = at;
		memcpy(at, "HARV", 4);
		*(uint16_t*)(at + 8) = PART_VCN;
		at += 8 + 32 * 4;
		*(uint16_t*)(table + 28) = start - table;
		*(uint16_t*)(table + 30) = sum(start, at - start);
		*(uint16_t*)(table + 32) = at - start;
	}

	*(uint32_t*)table = 0x28211407;
	*(uint16_t*)(table + 4) = 1;
	*(uint16_t*)(table + 10) = at - table;
	*(uint16_t*)(table + 8) = sum(table + 10, at - table - 10);
}


static void*
whole_file(const char* path, unsigned long* size)
{
	FILE* file = fopen(path, "rb");
	void* data = NULL;

	if (file == NULL)
		return NULL;
	fseek(file, 0, SEEK_END);
	*size = ftell(file);
	rewind(file);
	data = lx_haiku_malloc(*size + 1, 1);
	if (data != NULL && fread(data, 1, *size, file) != *size)
		abort();
	fclose(file);
	return data;
}


static int
read_firmware(const char* path, void** data, unsigned long* size)
{
	const char* name = strrchr(path, '/');
	char own[512];

	snprintf(own, sizeof(own), "%s%s", getenv("FIRMWARE"), name);
	*data = amd_card_video() == AMD_CARD_NO_FILE && strstr(name, "_vcn") != NULL ? NULL
		: whole_file(own, size);
	fprintf(stderr, "card: firmware%s: %s\n", name, *data != NULL ? "yes" : "no");
	return *data != NULL ? 0 : -ENOENT;
}


static const void*
bios_table(const char* name, unsigned int number)
{
	static void* sTable;
	unsigned long size;

	if (strcmp(name, "VFCT") != 0 || number != 0)
		return NULL;
	if (sTable == NULL) {
		sTable = calloc(1, 1 << 20);
		FILE* file = fopen(getenv("VFCT"), "rb");
		if (file == NULL)
			return NULL;
		size = fread(sTable, 1, 1 << 20, file);
		fclose(file);
		if (size == 0)
			return NULL;
		if (sKind != &kAmdRenoir)
			amd_bios_fit(sTable, size, 1 << 20, sKind);
	}
	return sTable;
}


/* #pragma mark - for the test */


static void
first_registers(void)
{
	unsigned int i;

	sRegisters[MEMSIZE] = VIDEO_SIZE >> 20;
	sRegisters[C2P(33)] = 0x80000000;
	sRegisters[C2P(35)] = 0x80000000;
	sRegisters[C2P(64)] = 0x80000000;
	/* in a processor the firmware runs already; a card has it from the driver */
	sRegisters[C2P(81)] = sKind->own_memory ? 0 : 0x12345678;
	/* the video BIOS ran already: its scratch register 7 */
	sRegisters[0x4c + 7] = 0x200;
	for (i = 0; i < sizeof(sKind->first) / sizeof(sKind->first[0]); i++) {
		if (sKind->first[i].place != 0)
			sRegisters[sKind->first[i].place] = sKind->first[i].value;
	}
	sRegisters[SMU(90)] = 1;
	if (sKind->new_power)
		sRegisters[SMU(91)] = 1;
	sRegisters[SMUIO_GFX] = 2 << 1;
	sRegisters[sKind->graphics.memory] = sRegisters[sKind->memory.memory]
		= VIDEO_CARD >> 24;
	sRegisters[sKind->graphics.memory + 1] = sRegisters[sKind->memory.memory + 1]
		= (VIDEO_CARD + VIDEO_SIZE - 1) >> 24;
	sRegisters[sKind->graphics.offset] = sRegisters[sKind->memory.offset]
		= VIDEO >> 24;
	/* the power firmware runs; which of the two depends on the kind */
	*far_register(0x3b10024) = 1;
	*far_register(0x3b10028) = 1;
	if (sKind->old)
		*far_register(0xc0000004) = 0x10080;	/* RCU_UC_EVENTS: it can be loaded */
}


void
amd_card_plug(void)
{
	sKind = amd_kind_get();
	fprintf(stderr, "card: %s (%#x)\n", sKind->name, sKind->id);
	memset(sConfig, 0, sizeof(sConfig));
	*(uint32_t*)&sConfig[BRIDGE][0x00] = 0x16351022;
	*(uint32_t*)&sConfig[BRIDGE][0x08] = 0x06040000;
	sConfig[BRIDGE][0x0e] = 1;
	sConfig[BRIDGE][0x19] = 4;
	*(uint32_t*)&sConfig[CARD][0x00] = sKind->id << 16 | 0x1002;
	*(uint32_t*)&sConfig[CARD][0x04] = 0x00100007;
	*(uint32_t*)&sConfig[CARD][0x08] = 0x03000000 | sKind->revision;
	*(uint32_t*)&sConfig[CARD][0x2c] = 0x8a31103c;
	sConfig[CARD][0x34] = 0xa0;
	*(uint32_t*)&sConfig[CARD][0xa0] = 0x00800005;
	sConfig[CARD][0x3c] = 11;

	sVideo = mmap(NULL, VIDEO_SIZE, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	sDoorbells = mmap(NULL, DOORBELLS_SIZE, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	sRegisters = mmap(NULL, sKind->registers_size, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (sVideo == MAP_FAILED || sDoorbells == MAP_FAILED || sRegisters == MAP_FAILED)
		abort();
	if (sKind->parts != NULL)
		write_table();

	first_registers();

	gHostIsNoGuest = true;
	gHostAcpiTable = bios_table;
	gHostReadFile = read_firmware;
	sQuit = false;
	pthread_create(&sThread, NULL, card_main, NULL);
}


void
amd_card_unplug(void)
{
	pthread_mutex_lock(&sLock);
	sQuit = true;
	pthread_mutex_unlock(&sLock);
	pthread_join(sThread, NULL);
	if (sMaps != 0)
		host_fail("the driver kept registers or memory of the card");
	if (sTables != 0)
		host_fail("the driver kept its place in the IOMMU");
	if (sHook != NULL)
		host_fail("the driver kept the interrupt");
}


void
amd_card_show(void)
{
	fprintf(stderr, "card: %d commands for the security processor, %d messages for "
		"the power firmware, %d packets, %d copies, %d for the screens, %d jobs of programs\n",
		sCounts.security, sCounts.power, sCounts.packets, sCounts.copies,
		sCounts.screen, sCounts.jobs);
}


int
amd_card_sleeps(void)
{
	const char* sleep = getenv("SLEEP");

	return sleep == NULL ? 0 : atoi(sleep);
}


bool
amd_card_can_sleep(bool idle)
{
	/* r5_amdgpu_stays_awake(): the Vega in a processor only in S0ix */
	return sKind->own_memory || idle;
}


bool
amd_card_is_reset(void)
{
	return sKind->own_memory;
}


void
amd_card_forgets(bool memory)
{
	pthread_mutex_lock(&sLock);
	memset(sRegisters, 0, sKind->registers_size);
	memset(sBank, 0, sizeof(sBank));
	memset(sQueues, 0, sizeof(sQueues));
	memset(sKernel, 0, sizeof(sKernel));
	memset(sCopies, 0, sizeof(sCopies));
	memset(sVideoEnd, 0, sizeof(sVideoEnd));
	memset(sDoorbells, 0, DOORBELLS_SIZE);
	memset(sFar, 0, sizeof(sFar));
	sFarCount = 0;
	sStarting = 0;
	sPspWords = 0;
	/* the memory of a processor's graphics is the computer's, and stays */
	if (sKind->own_memory && memory) {
		madvise(sVideo, VIDEO_SIZE, MADV_DONTNEED);
		if (sKind->parts != NULL)
			write_table();
	}
	first_registers();
	pthread_mutex_unlock(&sLock);
}


int
amd_card_has_screen(void)
{
	const char* screen = getenv("SCREEN");

	return screen == NULL || strcmp(screen, "0") != 0;
}


int
amd_card_video(void)
{
	const char* video = getenv("VIDEO");

	return video == NULL ? 0 : atoi(video);
}


int
amd_card_films(void)
{
	int films;

	pthread_mutex_lock(&sLock);
	films = sCounts.films;
	pthread_mutex_unlock(&sLock);
	return films;
}


int
amd_card_is_broken(void)
{
	return getenv("BROKEN") != NULL;
}


int
amd_card_has_no_copies(void)
{
	return getenv("NO_COPIES") != NULL;
}


int
amd_card_only_rests(void)
{
	return getenv("REST") != NULL;
}


/* #pragma mark - the bus */


static int
find(int bus, int device, int function)
{
	if (function != 0)
		return -1;
	return bus == 0 && device == 8 ? BRIDGE : bus == 4 && device == 0 ? CARD : -1;
}


int
lx_haiku_pci_get_nth(int index, struct lx_haiku_pci_info* info)
{
	const unsigned char* config;

	if (index >= DEVICES)
		return -ENOENT;
	config = sConfig[index];
	memset(info, 0, sizeof(*info));
	info->bus = index == CARD ? 4 : 0;
	info->device = index == CARD ? 0 : 8;
	info->vendor_id = *(const uint16_t*)&config[0x00];
	info->device_id = *(const uint16_t*)&config[0x02];
	info->subsystem_vendor_id = *(const uint16_t*)&config[0x2c];
	info->subsystem_id = *(const uint16_t*)&config[0x2e];
	info->revision = config[0x08];
	info->class_api = config[0x09];
	info->class_sub = config[0x0a];
	info->class_base = config[0x0b];
	info->header_type = config[0x0e];
	info->interrupt_line = config[0x3c];
	if (index == CARD) {
		info->bar_address[0] = WINDOW;
		info->bar_size[0] = sKind->window_size;
		info->bar_flags[0] = 2 | 4;
		if (sKind->registers_in_2) {
			info->bar_address[2] = REGISTERS;
			info->bar_size[2] = sKind->registers_size;
			info->bar_flags[2] = 4;
			return 0;
		}
		info->bar_address[2] = DOORBELLS;
		info->bar_size[2] = DOORBELLS_SIZE;
		info->bar_flags[2] = 2 | 4;
		info->bar_address[5] = REGISTERS;
		info->bar_size[5] = sKind->registers_size;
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

	fprintf(stderr, "card: configuration %d:%d.%d %#x = %#x\n", bus, device,
		function, offset, value);
	if (which >= 0)
		memcpy(&sConfig[which][offset], &value, size);
}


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
	pthread_mutex_unlock(&sLock);
	return &sHook;
}


void
lx_haiku_remove_interrupt(void* handle)
{
	pthread_mutex_lock(&sLock);
	sHook = NULL;
	pthread_mutex_unlock(&sLock);
}


void*
lx_haiku_map_physical(unsigned long long physical, unsigned long size, int type)
{
	const struct {
		unsigned long long start, size;
		char** place;
	} kPlaces[] = {
		{ REGISTERS, sKind->registers_size, (char**)&sRegisters },
		{ DOORBELLS, DOORBELLS_SIZE, &sDoorbells },
		{ WINDOW, sKind->window_size, &sVideo },
		/* of a card in a processor also where it is in the computer's memory */
		{ VIDEO, sKind->own_memory ? 0 : VIDEO_SIZE, &sVideo },
	};
	unsigned int i;

	fprintf(stderr, "card: mapped %#llx, %#lx bytes, type %d\n", physical, size,
		type);
	for (i = 0; i < sizeof(kPlaces) / sizeof(kPlaces[0]); i++) {
		if (physical >= kPlaces[i].start
			&& physical + size <= kPlaces[i].start + kPlaces[i].size) {
			__atomic_add_fetch(&sMaps, 1, __ATOMIC_SEQ_CST);
			return *kPlaces[i].place + (physical - kPlaces[i].start);
		}
	}
	wrong("the driver maps what is not its own", physical);
	return NULL;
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


int
amd_card_warnings(void)
{
	return sKind->warnings;
}


int
amd_card_leaves(void)
{
	return sKind->leaves;
}


unsigned long long
amd_card_window(void)
{
	return sKind->own_memory ? sKind->window_size : 0;
}


int
amd_card_asks_registers(void)
{
	return sKind->old;
}


int
amd_card_sets_clocks(void)
{
	return !sKind->no_clocks;
}


unsigned int
amd_card_leaves_out(void)
{
	return sKind->leave_out;
}
