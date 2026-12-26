// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The rules of S0ix that belong to one vendor (docs/POWER.md, section 6): what
// AMD's firmware and power controller hear, with a controller that is played,
// where its log may be, what Intel's counters say, and what the line in the syslog makes
// of it. The numbers are those that were recorded under Linux
// (docs/design/SLEEP-S0IX-DIFF.md). r5_s0ix_vendor.cpp itself, with the real
// registers, is not run. Start: scripts/test-sleep-order.sh

#include <map>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include <SleepHostStubs.h>

#include <r5_amd_pmc.h>
#include <r5_sleep_idle.h>
#include <r5_sleep_tables.h>


static int sFailures = 0;


static void
check(bool ok, const char* what)
{
	printf("%s s0ix: %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


//	#pragma mark - the firmware


struct played_firmware {
	std::string	log;

	void Call(const r5_lps0_call& call)
	{
		static const char kSets[] = { 'I', 'A', 'M' };
		log += kSets[call.interface];
		log += (char)('0' + call.function);
	}
};


static void
test_firmware()
{
	check(r5_lps0_amd_functions(0x07) == 0x0f
			&& r5_lps0_amd_functions(0x0f) == 0x0f
			&& r5_lps0_amd_functions(0x3f) == 0x3f
			&& r5_lps0_amd_functions(0x1f) == 0x3f
			&& r5_lps0_amd_functions(0x03) == 0x03
			&& r5_lps0_amd_functions(0) == 0,
		"an answer that was counted without function 0");

	uint32 masks[R5_LPS0_INTERFACE_COUNT] = { 0, r5_lps0_amd_functions(0x07),
		0x1f9 };
	played_firmware firmware;
	r5_lps0_run(firmware, masks, kR5LPS0Enter);
	check(firmware.log == "M3A2M7M5", "AMD, the way in as recorded");
	firmware.log = "";
	r5_lps0_run(firmware, masks, kR5LPS0Leave);
	check(firmware.log == "A3M6M8M4", "AMD, the way out as recorded");

	masks[R5_LPS0_AMD] = 0x3f;
	masks[R5_LPS0_MICROSOFT] = 0x3f9;
	firmware.log = "";
	r5_lps0_run(firmware, masks, kR5LPS0Enter);
	r5_lps0_run(firmware, masks, kR5LPS0Leave);
	check(firmware.log == "M3A4A2M7M5A3M6M9M8M4A5",
		"AMD, a firmware with all functions");
}


//	#pragma mark - the power controller


struct played_controller {
	uint32						message_register;
	std::map<uint32, uint32>	registers;
	std::map<uint32, uint32>	answers;
	std::vector<std::string>	log;
	uint32						response = 1;
	int							delay = 0;
		// how often the answer is not there yet, -1: never
	int							left = 0;
	uint32						pending = 0;
	int							waits = 0;

	uint32 Read(uint32 offset)
	{
		if (offset == kR5PMCResponse && registers[offset] == 0 && left == 0)
			registers[offset] = pending;
		return registers[offset];
	}

	void Write(uint32 offset, uint32 value)
	{
		registers[offset] = value;
		if (offset != message_register)
			return;
		char text[32];
		snprintf(text, sizeof(text), "%u:%#x", (unsigned)value,
			(unsigned)registers[kR5PMCArgument]);
		log.push_back(text);
		if (registers[kR5PMCResponse] != 0)
			log.push_back("the answer was not cleared");
		if (answers.count(value) != 0)
			registers[kR5PMCArgument] = answers[value];
		pending = response;
		left = delay;
	}

	bool Wait(bigtime_t* _waited)
	{
		if (left > 0)
			left--;
		return ++waits < 100 && (*_waited)++ < 50;
	}
};


static void
test_controller()
{
	const r5_pmc_variant* variant = r5_find_pmc(0x1022, 0x1630);
	check(variant != NULL && variant->message == 0x538
			&& variant->idle_mask == 0x94
			&& r5_find_pmc(0x1022, 0x1122)->message == 0x938
			&& r5_find_pmc(0x1022, 0x14a4) == NULL
			&& r5_find_pmc(0x1022, 0x1507) == NULL
			&& r5_find_pmc(0x8086, 0x1630) == NULL,
		"the controller by the host bridge, and none for an unknown one");
	check(r5_pmc_base(0xfdd00001, 0) == 0xfdd10000
			&& r5_pmc_base(0xfdd00000, 0xabcd0012) == 0x12fdd10000,
		"where its registers are");

	check(r5_pmc_sleep_argument(*variant, 0x404800, 90) == 0x5a0001
			&& r5_pmc_sleep_argument(*variant, 0x404800, 0) == 1
			&& r5_pmc_sleep_argument(*variant, 0x404800, 0x10000) == 1
			&& r5_pmc_sleep_argument(*variant, 0x403f00, 90) == 1
			&& r5_pmc_sleep_argument(*r5_find_pmc(0x1022, 0x14e8), 0x4c0000,
				90) == 1,
		"the alarm goes with the message only where that was seen");

	played_controller controller;
	controller.message_register = 0x538;
	controller.registers[kR5PMCResponse] = 1;
	controller.answers[R5_PMC_VERSION] = 0x404800;
	controller.delay = 3;
	uint32 answer = 0;
	check(r5_pmc_send(controller, *variant, R5_PMC_VERSION, 0, &answer) == B_OK
			&& answer == 0x404800
			&& r5_pmc_send(controller, *variant, R5_PMC_READY_TO_SLEEP,
				0x5a0001) == B_OK
			&& controller.log
				== std::vector<std::string>({ "2:0", "3:0x5a0001" }),
		"a message, its answer, and one after the other");

	controller.response = 0xfe;
	check(r5_pmc_send(controller, *variant, 42, 0) == B_NOT_ALLOWED,
		"a message that it does not know");
	controller.response = 1;
	controller.delay = 1000;
	controller.waits = 0;
	check(r5_pmc_send(controller, *variant, R5_PMC_READY_TO_SLEEP, 1)
				== B_TIMED_OUT
			&& r5_pmc_send(controller, *variant, R5_PMC_READY_TO_SLEEP, 0)
				== B_BUSY
			&& controller.log.size() == 4,
		"one that does not answer gets no more messages");
}


static void
test_silent_controller()
{
	const r5_pmc_variant* variant = r5_find_pmc(0x1022, 0x1630);
	r5_pmc_controller<played_controller> pmc = {};
	pmc.variant = variant;
	pmc.registers.message_register = 0x538;
	pmc.registers.registers[kR5PMCResponse] = 1;
	check(pmc.Ready(1) == B_OK && pmc.TakeBack() == B_OK
			&& pmc.variant != NULL && pmc.registers.log
				== std::vector<std::string>({ "3:0x1", "3:0" }),
		"ready, and taken back after the sleep");
	check(pmc.TakeBack() == B_OK && pmc.registers.log.size() == 2,
		"nothing is taken back that was not said");

	// It heard the message, but answers after more than the limit.
	pmc.registers.log.clear();
	pmc.registers.waits = 0;
	pmc.registers.delay = 60;
	check(pmc.Ready(1) == B_TIMED_OUT
			&& pmc.Send(R5_PMC_VERSION, 0) == B_NO_INIT,
		"no more messages after one without an answer");
	pmc.registers.waits = 0;
	pmc.registers.delay = 0;
	check(pmc.TakeBack() == B_OK && pmc.variant == NULL && pmc.registers.log
				== std::vector<std::string>({ "3:0x1", "3:0" }),
		"but the ready is taken back once it answers, and then it is left alone");

	pmc = {};
	pmc.variant = variant;
	pmc.registers.message_register = 0x538;
	pmc.registers.registers[kR5PMCResponse] = 1;
	pmc.registers.delay = 1000;
	pmc.Ready(1);
	pmc.registers.waits = 0;
	check(pmc.TakeBack() == B_BUSY && pmc.variant == NULL
			&& pmc.registers.log.size() == 1,
		"one that never answers does not hold up the wake for ever");
}


static bool
played_ram(phys_addr_t page)
{
	return page < 0xc0000000 || (page >= 0x100000000 && page < 0x43e000000);
}


static void
test_addresses()
{
	check(r5_pmc_address_ok(0xcaed7a80, kR5PMCLogSize, &played_ram)
			&& r5_pmc_address_ok(0xfdd10000, B_PAGE_SIZE, &played_ram),
		"the two addresses of our recording");
	check(!r5_pmc_address_ok(r5_pmc_base(0x2d000000, 0), B_PAGE_SIZE,
				&played_ram)
			&& !r5_pmc_address_ok(0x100000000 - 8, kR5PMCLogSize, &played_ram)
			&& !r5_pmc_address_ok(0xc0000000 - 8, kR5PMCLogSize, &played_ram)
			&& !r5_pmc_address_ok(0, kR5PMCLogSize, &played_ram),
		"none in memory, also not at its end or its start");
	check(!r5_pmc_address_ok(0xcaed7a84, kR5PMCLogSize, &played_ram)
			&& !r5_pmc_address_ok(~0ULL - 7, kR5PMCLogSize, &played_ram)
			&& !r5_pmc_address_ok((1ULL << 52) - 8, kR5PMCLogSize, &played_ram),
		"nor one that is not aligned or goes past the end");
}


static void
test_log()
{
	uint32 log[kR5PMCLogSize / 4] = {};
	char text[32];
	check(r5_pmc_format_log(log, sizeof(log), 0, text, sizeof(text))
				== sizeof(log) && text[0] == '\0',
		"an empty log");
	log[0] = 3;
	log[12] = 10571746;
	log[147] = 7;
	check(r5_pmc_format_log(log, sizeof(log), 0, text, sizeof(text))
				== sizeof(log) && strcmp(text, " 0:3 48:10571746 588:7") == 0,
		"the words that are not 0, with their places");
	char small[17];
	const size_t next = r5_pmc_format_log(log, sizeof(log), 0, small,
		sizeof(small));
	check(next == 588 && strcmp(small, " 0:3 48:10571746") == 0
			&& r5_pmc_format_log(log, sizeof(log), next, small, sizeof(small))
				== sizeof(log) && strcmp(small, " 588:7") == 0,
		"a log that takes more than one line");
}


//	#pragma mark - the counters of Intel


static void
add_entry(std::vector<uint8>& table, uint32 type, uint32 flags, uint8 space,
	uint8 bits, uint64 address, uint64 frequency)
{
	uint8 entry[56] = {};
	const uint32 size = sizeof(entry);
	memcpy(entry, &type, 4);
	memcpy(entry + 4, &size, 4);
	memcpy(entry + 12, &flags, 4);
	entry[36] = space;
	entry[37] = bits;
	memcpy(entry + 40, &address, 8);
	memcpy(entry + 48, &frequency, 8);
	table.insert(table.end(), entry, entry + sizeof(entry));
}


static void
test_counters()
{
	std::vector<uint8> table(36);
	add_entry(table, 0, 0, 0x7f, 64, 0x632, 0);
	add_entry(table, 0, 0, 0, 32, 0xfe00193c, 9580);
	r5_residency_counter processor, chipset;
	r5_parse_lpit(table.data(), table.size(), processor, chipset);
	check(processor.exists && processor.address == 0x632
			&& !processor.in_memory && chipset.exists && chipset.in_memory
			&& chipset.address == 0xfe00193c && chipset.bits == 32
			&& chipset.frequency == 9580,
		"the two counters in the table of the firmware");
	check(r5_residency_time(chipset, 100, 100 + 183936, 0) == 19200000
			&& r5_residency_time(chipset, 0xffffff00, 0x100, 0) == 53444,
		"the time of the chipset, also when its counter went through 0");
	check(r5_residency_time(processor, 1000, 1000 + 2112000000ULL * 3600,
				2112000000ULL) == 3600000000LL
			&& r5_residency_time(processor, 0, 1, 0) == -1,
		"the time of the processor, an hour at the speed of the TSC");

	std::vector<uint8> odd(36);
	add_entry(odd, 0, 1, 0x7f, 64, 0x632, 0);
	add_entry(odd, 0, 2, 0, 32, 0xfe00193c, 9580);
	add_entry(odd, 1, 0, 0, 32, 0xfe00193c, 9580);
	add_entry(odd, 0, 0, 0, 32, 0, 9580);
	r5_parse_lpit(odd.data(), odd.size(), processor, chipset);
	check(!processor.exists && !chipset.exists,
		"entries that are off, without a counter or of another kind");
	odd.resize(36);
	add_entry(odd, 0, 0, 0x7f, 64, 0x632, 0);
	odd[36 + 4] = 0;
	r5_parse_lpit(odd.data(), odd.size(), processor, chipset);
	check(!processor.exists, "an entry with the length 0");
	r5_parse_lpit(table.data(), 36 + 55, processor, chipset);
	check(!processor.exists, "a table that ends too early");
}


static void
test_resources()
{
	// _CRS of AMDI0030 in the recording
	const uint8 crs[] = {
		0x89, 0x06, 0x00, 0x0d, 0x01, 0x07, 0x00, 0x00, 0x00,
		0x86, 0x09, 0x00, 0x01, 0x00, 0x15, 0xd8, 0xfe, 0x00, 0x04, 0x00, 0x00,
		0x86, 0x09, 0x00, 0x01, 0x00, 0x12, 0xd8, 0xfe, 0x00, 0x01, 0x00, 0x00,
		0x79, 0x00 };
	r5_device_resources resources;
	r5_parse_resources(crs, sizeof(crs), resources);
	check(resources.interrupt == 7 && resources.level_triggered
			&& resources.low_active && resources.memory == 0xfed81500
			&& resources.memory_size == 0x400,
		"the interrupt and the registers of the GPIO controller");
	r5_parse_resources(crs, 7, resources);
	check(resources.interrupt == -1 && resources.memory_size == 0,
		"resources that end too early");
}


//	#pragma mark - the line in the syslog


static bool
line_ends(const r5_sleep_depth& depth, const char* end)
{
	char text[512];
	r5_format_idle_sleep(text, sizeof(text), 11000000, R5_WAKE_CLOCK, 0, false,
		depth);
	const std::string line = text;
	const std::string wanted = end;
	const bool ok = line.size() > wanted.size()
		&& line.compare(line.size() - wanted.size(), wanted.size(), wanted) == 0;
	if (!ok)
		printf("  \"%s\"\n", text);
	return ok;
}


static void
test_line()
{
	check(line_ends({ "SLP_S0", 10570000, -1, "" },
			"deepest state; SLP_S0 for 10570 ms"),
		"the line of a sleep that reached it");
	check(line_ends({ "SLP_S0", 0, 9900000, "" }, "deepest state, together in "
			"it for 9900 ms; SLP_S0 not reached"),
		"the line of one where only the processors were deep");
	check(line_ends({ "SLP_S0", 0, -1, "GP17.XHC0" },
			"SLP_S0 not reached; not asleep: GP17.XHC0"),
		"the line with what kept it out");
	check(line_ends({ "SLP_S0", -1, -1, "" },
			"SLP_S0 not known, its counter did not answer"),
		"the line when the counter does not answer");

	r5_sleep_depth depth = { "SLP_S0", 0, -1, "" };
	for (int i = 0; i < 100; i++)
		r5_add_blocker(depth, "\\_SB.PCI0.GPP3.PCRD");
	const std::string blockers = depth.blockers;
	check(blockers.size() < sizeof(depth.blockers)
			&& blockers.find("...") == blockers.size() - 3,
		"more blockers than there is room for");
	char text[64];
	r5_format_idle_sleep(text, sizeof(text), 1, 0, 0, true, depth);
	check(strlen(text) < sizeof(text), "a line that is cut off");
}


int
main()
{
	test_firmware();
	test_controller();
	test_silent_controller();
	test_addresses();
	test_log();
	test_counters();
	test_resources();
	test_line();
	if (sFailures != 0)
		printf("s0ix: %d FAILED\n", sFailures);
	return sFailures != 0;
}
