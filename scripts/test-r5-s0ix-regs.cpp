/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for what radeon_hd turns off around a sleep in S0ix
 * (r5_s0ix_regs.h), on registers in memory. Run from the repository root:
 *
 *   g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
 *     -Idistro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd \
 *     scripts/test-r5-s0ix-regs.cpp -o /tmp/test-r5-s0ix \
 *     && /tmp/test-r5-s0ix
 *
 * Pass line: ok s0ix registers <n> checks. With the name of a file as the
 * argument, of lines "R|W <hex offset> <hex value>", it starts with the first
 * value of each register there and writes every write to the output, to compare
 * with a register trace of another system.
 */

#include "r5_s0ix_regs.h"

#include <stdio.h>

#include <map>
#include <vector>


struct access {
	uint32_t	offset;
	uint32_t	value;
};

struct chip {
	std::map<uint32_t, uint32_t>	registers;
	std::vector<access>				writes;
	bool							gone = false;
};

static int sChecks = 0;
static int sFailed = 0;


static uint32_t
chip_read(void* cookie, uint32_t offset)
{
	chip* self = (chip*)cookie;
	if (self->gone)
		return kS0ixGone;
	auto found = self->registers.find(offset);
	return found != self->registers.end() ? found->second : 0;
}


static void
chip_write(void* cookie, uint32_t offset, uint32_t value)
{
	chip* self = (chip*)cookie;
	self->writes.push_back({ offset, value });
	if (offset == kS0ixHubL2Cntl2)
		value &= ~kS0ixHubL2Invalidate;
	if (offset == kS0ixIhRbCntl)
		value &= ~kS0ixIhOverflowClear;
	self->registers[offset] = value;
}


static void
check(bool condition, const char* what)
{
	sChecks++;
	if (!condition) {
		sFailed++;
		fprintf(stderr, "fail s0ix registers: %s\n", what);
	}
}


/*!	Where in the writes \a offset gets \a value, from \a start; -1 when it does
	not.
*/
static int
find(const chip& chip, uint32_t offset, uint32_t value, size_t start = 0)
{
	for (size_t i = start; i < chip.writes.size(); i++) {
		if (chip.writes[i].offset == offset && chip.writes[i].value == value)
			return (int)i;
	}
	return -1;
}


/*!	Each register that is kept gets a value of its own, with the bits set that
	turn something on.
*/
static void
fill(chip& chip, const r5_s0ix_io& io)
{
	r5_s0ix_saved all;
	r5_s0ix_save(&io, &all);
	for (uint32_t i = 0; i < all.count; i++)
		chip.registers[all.offset[i]] = 0x01000000 + (i << 8);
	chip.registers[kS0ixSdmaCntl] = 0x10040003;
	chip.registers[kS0ixSdmaRbCntl] = 0x41017;
	chip.registers[kS0ixSdmaIbCntl] = 0x101;
	chip.registers[kS0ixIhRbCntl] = 0x103301a1;
	chip.registers[kS0ixHubL1] = 0x3d59;
	chip.registers[kS0ixHubL2] = 0x80603;
	chip.registers[kS0ixHubL2Cntl2] = 0;
	chip.registers[kS0ixHubL2Cntl3] = 0x80130009;
	chip.registers[kS0ixDoorbellAperture] = 1;
}


static void
test_off_and_on(bool lost)
{
	chip chip;
	r5_s0ix_io io = { chip_read, chip_write, &chip };
	fill(chip, io);
	chip.registers[kS0ixIhRptr] = 0x120;
	chip.registers[kS0ixIhWptr] = 0x120;
	std::map<uint32_t, uint32_t> before = chip.registers;

	r5_s0ix_saved saved;
	r5_s0ix_save(&io, &saved);
	check(chip.writes.empty(), "keeping the values writes nothing");
	check(saved.count < kS0ixMaxSaved, "there is room for every register");
	std::map<uint32_t, int> seen;
	for (uint32_t i = 0; i < saved.count; i++)
		seen[saved.offset[i]]++;
	check(seen.size() == saved.count, "every register is kept once");

	r5_s0ix_off(&io, &saved);
	check(chip.registers[kS0ixSdmaCntl] == 0x10040002, "SDMA trap off");
	check(chip.registers[kS0ixSdmaRbCntl] == 0x41016, "SDMA ring off");
	check(chip.registers[kS0ixSdmaIbCntl] == 0x100, "SDMA buffers off");
	check(chip.registers[kS0ixIhRbCntl] == 0x103101a0, "interrupt ring off");
	check(chip.registers[kS0ixIhRptr] == 0 && chip.registers[kS0ixIhWptr] == 0,
		"interrupt pointers at 0");
	check(chip.registers[kS0ixHubL1] == 0x3d18, "MMHUB L1 off");
	check(chip.registers[kS0ixHubL2] == 0x80602, "MMHUB L2 off");
	check(chip.registers[kS0ixHubL2Cntl3] == 0, "MMHUB L2 control 3");
	bool contexts = true;
	for (uint32_t i = 0; i < kS0ixHubContexts; i++)
		contexts &= chip.registers[kS0ixHubContextCntl + i * 4] == 0;
	check(contexts, "every context of the MMHUB off");
	check(chip.writes.back().offset == kS0ixDoorbellAperture
		&& chip.writes.back().value == 0, "the doorbells last");
	check(find(chip, kS0ixIhRbCntl, 0x103101a0)
		< find(chip, kS0ixHubContextCntl, 0),
		"the interrupt ring before the MMHUB that it writes through");

	if (lost)
		chip.registers.clear();
	chip.writes.clear();
	r5_s0ix_on(&io, &saved);
	uint32_t first = 0;
	check(r5_s0ix_differs(&io, &saved, &first) == 0, "every value is back");
	before[kS0ixIhRptr] = 0;
	before[kS0ixIhWptr] = 0;
	check(chip.registers == before, "nothing else changed");
	int enabled = find(chip, kS0ixIhRbCntl, 0x103301a1);
	check(enabled > find(chip, kS0ixIhBase, before[kS0ixIhBase])
		&& enabled > find(chip, kS0ixIhWptrAddressLow,
			before[kS0ixIhWptrAddressLow])
		&& enabled > find(chip, kS0ixHubL2, 0x80603),
		"the interrupt ring goes on after its addresses and the MMHUB");
	check(find(chip, kS0ixIhRptr, 0, enabled) < 0
		&& find(chip, kS0ixIhWptr, 0, enabled) < 0,
		"its pointers are not touched after that");
	check(find(chip, kS0ixHubL2Cntl2, 3) >= 0, "the MMHUB forgets its cache");

	chip.registers[kS0ixIhBase] ^= 0x10;
	check(r5_s0ix_differs(&io, &saved, &first) == 1 && first == kS0ixIhBase,
		"a value that is not back is found");
}


/*!	What was off stays off. */
static void
test_unused()
{
	chip chip;
	r5_s0ix_io io = { chip_read, chip_write, &chip };
	fill(chip, io);
	chip.registers[kS0ixSdmaRbCntl] = 0;
	chip.registers[kS0ixSdmaIbCntl] = 0;
	chip.registers[kS0ixIhRbCntl] = 0;
	r5_s0ix_saved saved;
	r5_s0ix_save(&io, &saved);
	r5_s0ix_off(&io, &saved);
	r5_s0ix_on(&io, &saved);
	check(chip.registers[kS0ixSdmaRbCntl] == 0
		&& chip.registers[kS0ixSdmaIbCntl] == 0
		&& chip.registers[kS0ixIhRbCntl] == 0, "what was off stays off");
}


/*!	No register of the graphics engine: 0x8000 to 0xffff and, in its second
	range, 0x28000 to 0x37fff. The PSP and the SMU have theirs at 0x58000.
*/
static void
test_bounds()
{
	chip chip;
	r5_s0ix_io io = { chip_read, chip_write, &chip };
	fill(chip, io);
	r5_s0ix_saved saved;
	r5_s0ix_save(&io, &saved);
	r5_s0ix_off(&io, &saved);
	r5_s0ix_on(&io, &saved);
	bool inside = true;
	for (const access& write : chip.writes) {
		inside &= (write.offset >= 0x3780 && write.offset < 0x4c00)
			|| (write.offset >= 0x69800 && write.offset < 0x6a100);
	}
	check(inside, "only NBIO, HDP, SDMA, the interrupt ring and the MMHUB");
}


static void
test_answers()
{
	chip chip;
	r5_s0ix_io io = { chip_read, chip_write, &chip };
	check(r5_s0ix_hub_answers(&io) && r5_s0ix_display_answers(&io),
		"a chip with zeros answers");
	check(r5_s0ix_screens_on(&io) == 0, "no screen");
	chip.registers[0x14004] = 0x80011301;
	chip.registers[0x14204] = 0x80000300;
	check(r5_s0ix_screens_on(&io) == 1, "one screen");
	chip.registers[0x14004] = 0x80010300;
	check(r5_s0ix_screens_on(&io) == 1, "a screen that is still stopping");
	chip.gone = true;
	check(!r5_s0ix_hub_answers(&io) && !r5_s0ix_display_answers(&io),
		"a chip that is gone does not answer");
	check(r5_s0ix_screens_on(&io) == 0, "and has no screen");
}


/*!	A chip that answers after some of the milliseconds. */
struct slow_chip {
	uint32_t	time;
	uint32_t	answers;
	uint32_t	writes;
};


static uint32_t
slow_read(void* cookie, uint32_t)
{
	slow_chip* chip = (slow_chip*)cookie;
	return chip->time >= chip->answers ? 0 : 0xffffffff;
}


static void
slow_write(void* cookie, uint32_t, uint32_t)
{
	((slow_chip*)cookie)->writes++;
}


static void
slow_pause(void* cookie)
{
	((slow_chip*)cookie)->time++;
}


static void
test_wait()
{
	static const struct {
		uint32_t	answers;
		bool		ok;
		uint32_t	waited;
	} kCases[] = {
		{ 0, true, 0 }, { 1, true, 1 }, { 150, true, 150 },
		{ 1000, true, 1000 }, { 1001, false, 1000 },
		{ 0xffffffff, false, 1000 }
	};
	for (const auto& test : kCases) {
		slow_chip chip = { 0, test.answers, 0 };
		r5_s0ix_io io = { slow_read, slow_write, &chip };
		uint32_t waited = 7;
		bool ok = r5_s0ix_wait_hub(&io, slow_pause, &waited);
		check(ok == test.ok && waited == test.waited && chip.writes == 0,
			"the wait for the hub: a second, and nothing is written");
	}
}


static int
replay(const char* path)
{
	FILE* file = fopen(path, "r");
	if (file == NULL) {
		perror(path);
		return 1;
	}
	chip chip;
	char kind;
	unsigned offset;
	unsigned value;
	while (fscanf(file, " %c %x %x", &kind, &offset, &value) == 3)
		chip.registers.insert({ offset, value });
	fclose(file);

	r5_s0ix_io io = { chip_read, chip_write, &chip };
	r5_s0ix_saved saved;
	r5_s0ix_save(&io, &saved);
	r5_s0ix_off(&io, &saved);
	size_t off = chip.writes.size();
	r5_s0ix_on(&io, &saved);
	for (size_t i = 0; i < chip.writes.size(); i++) {
		printf("%s %05x %08x\n", i < off ? "off" : "on",
			(unsigned)chip.writes[i].offset, (unsigned)chip.writes[i].value);
	}
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc > 1)
		return replay(argv[1]);
	test_off_and_on(false);
	test_off_and_on(true);
	test_unused();
	test_bounds();
	test_answers();
	test_wait();
	if (sFailed == 0)
		printf("ok s0ix registers %d checks\n", sChecks);
	return sFailed == 0 ? 0 : 1;
}
