// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The parts of the AMD Sensor Fusion Hub driver that need no hardware.
// The expected numbers are the ones in docs/specs/AMD-SFH-SPEC.md.
// Start: scripts/test-amd-sfh.sh

#include <stdio.h>
#include <vector>

#include "AmdSfhHub.h"
#include "r5_accelerometer.h"

static int sFailures = 0;

static const bigtime_t kLimit = 1000000;
static const bigtime_t kStopLimit = 250000;
static const uint32 kV2 = 0x00aad2b2;	// facts, 1.1
static const uint32 kV1 = 0x00000010;
static const uint64 kPage = 0xfffff000;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


// A hub that takes some time for each command.
class PlayedHub {
public:
	struct Write32 {
		uint32	offset;
		uint64	value;
	};

	uint32				capabilities = kV2;
	uint32				answer = 0;
	uint32				discovery = 0x10065d9b;
	uint32				pending = 0;
	bool				answersEnable = true;
	bool				answersDisable = true;
	bigtime_t			latency = 1700;
	std::vector<uint32>	onTheWay;		// answers for other sensors, first
	int					interruptAfter = -1;	// waits
	int					goneAfter = -1;			// waits

	bigtime_t			now = 1000;
	bool				memory = false;
	int					memoryChanges = 0;
	uint64				address = 0;	// where it writes, 0: nowhere
	bool				wroteWithoutMemory = false;
	std::vector<Write32> writes;

	uint32 Read(uint32 offset)
	{
		if (capabilities == 0xffffffff)
			return 0xffffffff;
		_Run();
		switch (offset) {
			case kSfhCapabilities:
				return capabilities;
			case kSfhAnswer:
				return answer;
			case kSfhDiscovery:
				return discovery;
			case kSfhInterruptStatus:
				return pending;
		}
		check(false, "a register that may be read");
		return 0;
	}

	void Write(uint32 offset, uint32 value)
	{
		writes.push_back({ offset, value });
		if (offset == kSfhInterruptStatus)
			pending = value;
		if (offset != kSfhCommand)
			return;
		if (!memory)
			wroteWithoutMemory = true;
		fCommand = value;
		fDone = now + latency;
	}

	void WriteAddress(uint32 offset, uint64 value)
	{
		writes.push_back({ offset, value });
		fNextAddress = value;
	}

	void AllowMemory(bool allow)
	{
		memory = allow;
		memoryChanges++;
	}

	status_t Wait(bigtime_t time, bool canInterrupt)
	{
		if (interruptAfter == 0 && canInterrupt)
			return B_INTERRUPTED;
		if (interruptAfter > 0)
			interruptAfter--;
		if (goneAfter == 0)
			capabilities = 0xffffffff;
		if (goneAfter >= 0)
			goneAfter--;
		now += time;
		return B_OK;
	}

	bigtime_t Now()
	{
		return now;
	}

	bool IsWriting() const
	{
		return address != 0;
	}

	std::vector<uint64> Commands() const
	{
		std::vector<uint64> commands;
		for (const Write32& write : writes) {
			if (write.offset == kSfhCommand)
				commands.push_back(write.value);
		}
		return commands;
	}

private:
	void _Run()
	{
		if (fCommand == 0)
			return;
		if (now < fDone) {
			if (!onTheWay.empty() && now + 1000 >= fDone)
				answer = onTheWay.front();
			return;
		}
		uint32 id = fCommand & 0xf;
		if (id == kSfhEnableSensor && answersEnable) {
			address = fNextAddress;
			answer = 0x340;
		} else if (id == kSfhDisableSensor && answersDisable) {
			address = 0;
			answer = 0x350;
		} else if (id == kSfhStopAll && answersDisable)
			address = 0;
		fCommand = 0;
	}

	uint32				fCommand = 0;
	bigtime_t			fDone = 0;
	uint64				fNextAddress = 0;
};


static void
test_commands()
{
	check(sfh_is_v2(kV2) && !sfh_is_v2(kV1), "protocol");
	check(sfh_sensors(kV2) == 0x0aad2b, "sensors");
	check(sfh_enable_command(true, 0, 200) == 0xc8001011, "enable, V2");
	check(sfh_disable_command(true, 0) == 0x00001012, "disable, V2");
	check(sfh_disable_command(true, 19) == 0x00131012,
		"disable another sensor, V2");
	check(sfh_stop_all_command(true) == 0x18, "stop all, V2");
	check(sfh_enable_command(false, 0, 200) == 0x00c80001, "enable, V1");
	check(sfh_disable_command(false, 19) == 0x1302, "disable, V1");
	check(sfh_stop_all_command(false) == 0x8, "stop all, V1");
	check(sfh_v1_parameter() == 0x41, "parameter, V1");
}


static void
test_answers()
{
	check(sfh_is_answer(0x340, 0, kSfhEnabled), "enabled");
	check(!sfh_is_answer(0x350, 0, kSfhEnabled), "still disabled");
	check(sfh_is_answer(0x350, 0, kSfhDisabled), "disabled");
	check(!sfh_is_answer(0x000a0340, 0, kSfhEnabled), "another sensor");
	check(sfh_is_answer(0x00130340, 19, kSfhEnabled), "the light sensor");
	check(!sfh_is_answer(0x341, 0, kSfhEnabled), "an error");
	check(!sfh_is_answer(0xffffffff, 0, kSfhEnabled), "all ones");
	check(sfh_found_sensors(0x10065d9b) && !sfh_found_sensors(0x3)
		&& !sfh_found_sensors(0xffffffff),
		"discovery");
}


static void
test_start_stop()
{
	PlayedHub played;
	played.answer = 0x350;
		// from an earlier run, as in the recording
	AmdSfhHub<PlayedHub> hub(played);
	check(hub.Init() == B_OK && hub.IsV2() && played.writes.empty(),
		"init only reads");
	check(hub.Stop(kStopLimit) == B_OK && played.writes.empty()
		&& played.memoryChanges == 0, "a stop without a start does nothing");

	check(hub.Start(kPage, kLimit, kStopLimit) == B_OK, "start");
	check(hub.MayWrite() && played.address == kPage && played.memory,
		"the hub has the page");
	check(played.writes.size() == 2 && played.writes[0].offset == 0x10504
		&& played.writes[0].value == kPage
		&& played.writes[1].offset == 0x10500
		&& played.writes[1].value == 0xc8001011, "the writes of a start");
	check(played.now < 10000, "a start does not wait longer than needed");

	played.writes.clear();
	check(hub.Stop(kStopLimit) == B_OK, "stop");
	check(!hub.MayWrite() && !played.IsWriting() && !played.memory,
		"the page is free");
	check(played.writes.size() == 2 && played.writes[0].offset == 0x10504
		&& played.writes[0].value == 0 && played.writes[1].offset == 0x10500
		&& played.writes[1].value == 0x1012, "the writes of a stop");
	check(hub.Start(kPage, kLimit, kStopLimit) == B_OK
		&& hub.Stop(kStopLimit) == B_OK && !hub.MayWrite(),
		"start and stop again");
	check(!played.wroteWithoutMemory, "no command without bus mastering");

	played.onTheWay = { 0x000d0340 };
	check(hub.Start(kPage, kLimit, kStopLimit) == B_OK && played.IsWriting(),
		"an answer for another sensor comes first");
	played.pending = 1;
	check(hub.Stop(kStopLimit) == B_OK && played.pending == 0
		&& played.writes.back().offset == kSfhInterruptAcknowledge
		&& played.writes.back().value == 0xf, "a pending interrupt is cleared");
}


static void
test_no_start()
{
	// It never answers.
	PlayedHub played;
	played.answersEnable = false;
	played.answersDisable = false;
	AmdSfhHub<PlayedHub> hub(played);
	hub.Init();
	bigtime_t start = played.now;
	check(hub.Start(kPage, kLimit, kStopLimit) == B_TIMED_OUT,
		"no answer to a start");
	check(played.now - start <= kLimit + kStopLimit + 2 * kSfhPollInterval,
		"and no long wait");
	check(hub.MayWrite() && !played.memory, "the page stays with the hub");
	std::vector<uint64> commands = played.Commands();
	check(commands.size() == 3 && commands[1] == 0x1012 && commands[2] == 0x18,
		"it was told to stop, and then to stop everything");

	// Later it works again. The page stays with the hub: the "disabled" can be
	// the late answer to the first stop.
	played.answersEnable = true;
	played.answersDisable = true;
	check(hub.Start(kPage, kLimit, kStopLimit) == B_OK
		&& hub.Stop(kStopLimit) == B_TIMED_OUT && hub.MayWrite()
		&& !played.memory, "it works again, and the page is kept");

	// The first start has no answer, the stop after it has.
	PlayedHub half;
	half.answersEnable = false;
	AmdSfhHub<PlayedHub> halfHub(half);
	halfHub.Init();
	check(halfHub.Start(kPage, kLimit, kStopLimit) == B_TIMED_OUT
		&& !halfHub.MayWrite(), "the stop after a failed start is answered");

	// It says "disabled" from before, and starts late.
	PlayedHub late;
	late.answer = 0x350;
	late.latency = 3000000;
	AmdSfhHub<PlayedHub> lateHub(late);
	lateHub.Init();
	check(lateHub.Start(kPage, kLimit, kStopLimit) == B_TIMED_OUT
		&& lateHub.MayWrite(),
		"the old \"disabled\" is not taken for the answer to a stop");

	// It found no sensors.
	PlayedHub empty;
	empty.discovery = 0x3;
	AmdSfhHub<PlayedHub> emptyHub(empty);
	emptyHub.Init();
	check(emptyHub.Start(kPage, kLimit, kStopLimit) == B_DEV_NOT_READY
		&& !empty.IsWriting() && !emptyHub.MayWrite(),
		"no sensors: stopped again");
}


static void
test_interrupted()
{
	PlayedHub played;
	played.answer = 0x350;
	played.interruptAfter = 1;
	AmdSfhHub<PlayedHub> hub(played);
	hub.Init();
	check(hub.Start(kPage, kLimit, kStopLimit) == B_INTERRUPTED,
		"a signal ends the start");
	check(played.Commands()[1] == 0x1012 && !played.memory,
		"and the hub is told to stop");
	check(hub.MayWrite(), "the page is kept: that \"disabled\" is an old one");
	played.interruptAfter = -1;
	check(hub.Start(kPage, kLimit, kStopLimit) == B_OK, "the next one works");

	PlayedHub stops;
	AmdSfhHub<PlayedHub> stopsHub(stops);
	stopsHub.Init();
	stopsHub.Start(kPage, kLimit, kStopLimit);
	stops.interruptAfter = 0;
	check(stopsHub.Stop(kStopLimit) == B_OK && !stopsHub.MayWrite(),
		"a signal does not end a stop");
}


static void
test_no_stop()
{
	PlayedHub played;
	AmdSfhHub<PlayedHub> hub(played);
	hub.Init();
	hub.Start(kPage, kLimit, kStopLimit);
	played.answersDisable = false;
	bigtime_t start = played.now;
	check(hub.Stop(kStopLimit) == B_TIMED_OUT
		&& played.now - start <= kStopLimit + 2 * kSfhPollInterval,
		"no answer to a stop");
	check(hub.MayWrite() && !played.memory && played.IsWriting(),
		"the page stays with the hub, which cannot reach it");
	check(hub.Start(kPage, kLimit, kStopLimit) == B_OK && played.memory,
		"a start after that uses the same page");
	played.answersDisable = true;
	check(hub.Stop(kStopLimit) == B_TIMED_OUT && hub.MayWrite(),
		"a \"disabled\" after that can be a late one and is not believed");

	// The late answer comes just after the next start was answered.
	PlayedHub late;
	AmdSfhHub<PlayedHub> lateHub(late);
	lateHub.Init();
	lateHub.Start(kPage, kLimit, kStopLimit);
	late.answersDisable = false;
	lateHub.Stop(kStopLimit);
	lateHub.Start(kPage, kLimit, kStopLimit);
	late.now += 5000;
	late.Read(kSfhAnswer);
	late.answer = 0x350;
	check(lateHub.Stop(kStopLimit) != B_OK && lateHub.MayWrite(),
		"a late \"disabled\" of an earlier stop does not free the page");
}


static void
test_gone()
{
	PlayedHub played;
	played.capabilities = 0xffffffff;
	AmdSfhHub<PlayedHub> nothing(played);
	check(nothing.Init() == B_DEV_NOT_READY, "all ones at the start");

	played.capabilities = kV2;
	AmdSfhHub<PlayedHub> hub(played);
	hub.Init();
	hub.Start(kPage, kLimit, kStopLimit);
	played.writes.clear();
	played.capabilities = 0xffffffff;
	bigtime_t start = played.now;
	check(!hub.IsThere() && hub.Stop(kStopLimit) == B_DEV_NOT_READY
		&& hub.MayWrite() && played.now == start && played.writes.empty(),
		"gone while it ran: no wait, and the page is kept");
	check(hub.Start(kPage, kLimit, kStopLimit) == B_DEV_NOT_READY
		&& played.writes.empty(), "no start without a hub");

	// It goes away in the middle of a wait.
	PlayedHub leaves;
	leaves.answersEnable = false;
	leaves.goneAfter = 2;
	AmdSfhHub<PlayedHub> leavesHub(leaves);
	leavesHub.Init();
	start = leaves.now;
	check(leavesHub.Start(kPage, kLimit, kStopLimit) == B_DEV_NOT_READY
		&& leaves.now - start < 5000 && leavesHub.MayWrite()
		&& !leaves.memory, "gone during a start: no wait to the end");

	PlayedHub leavesLater;
	AmdSfhHub<PlayedHub> leavesLaterHub(leavesLater);
	leavesLaterHub.Init();
	leavesLaterHub.Start(kPage, kLimit, kStopLimit);
	leavesLater.answersDisable = false;
	leavesLater.goneAfter = 2;
	start = leavesLater.now;
	check(leavesLaterHub.Stop(kStopLimit) == B_DEV_NOT_READY
		&& leavesLater.now - start < 5000 && leavesLaterHub.MayWrite(),
		"gone during a stop: the page is kept");

	PlayedHub other;
	AmdSfhHub<PlayedHub> otherHub(other);
	otherHub.Init();
	other.capabilities = 0;
	check(!otherHub.IsThere(), "zero after a sleep is not the hub");
}


static void
test_v1()
{
	PlayedHub played;
	played.capabilities = kV1;
	AmdSfhHub<PlayedHub> hub(played);
	hub.Init();
	bigtime_t start = played.now;
	check(!hub.IsV2() && hub.Start(kPage, kLimit, kStopLimit) == B_OK
		&& played.now == start, "V1 starts without an answer");
	check(played.writes.size() == 3 && played.writes[0].offset == 0x10508
		&& played.writes[0].value == kPage
		&& played.writes[1].offset == 0x10504 && played.writes[1].value == 0x41
		&& played.writes[2].offset == 0x10500
		&& played.writes[2].value == 0xc80001, "the writes of a start, V1");
	check(hub.Stop(kStopLimit) != B_OK && hub.MayWrite() && !played.memory,
		"nobody knows whether V1 stopped");
	std::vector<uint64> commands = played.Commands();
	check(commands.size() == 3 && commands[1] == 0x2 && commands[2] == 0x8,
		"the commands of a stop, V1");
}


static void
test_values()
{
	uint32 page[1024];
	int32 raw[3] = { 0, 0, 0 };
	sfh_clear_page(page);
	check(!sfh_read_page(page, raw), "no value yet");
	page[0] = 5;
	page[1] = (uint32)-9807;
	check(!sfh_read_page(page, raw) && raw[0] == 0, "half a value");
	page[2] = (uint32)-3000;
	check(sfh_read_page(page, raw) && raw[0] == 5 && raw[1] == -9807
		&& raw[2] == -3000, "a value");

	check(sfh_to_mg(-9807) == 1000 && sfh_to_mg(9807) == -1000
		&& sfh_to_mg(0) == 0, "1 g");
	check(sfh_to_mg(-5) == 1 && sfh_to_mg(4) == 0 && sfh_to_mg(5) == -1,
		"rounded");
	check(sfh_to_mg(INT32_MIN + 1) > 0 && sfh_to_mg(INT32_MIN) > 0
		&& sfh_to_mg(INT32_MAX) < 0, "the ends");
}


static uint32
down(int32 x, int32 y, int32 z)
{
	// the numbers of the facts (6.1), which are divided by 1000
	return r5_accelerometer_down(sfh_to_mg(x * 1000), sfh_to_mg(y * 1000),
		sfh_to_mg(z * 1000));
}


static void
test_down()
{
	check(down(0, -9, -3) == R5_DOWN_BOTTOM, "laptop");
	check(down(0, -8, -5) == R5_DOWN_BOTTOM && down(0, -5, -8)
		== R5_DOWN_BOTTOM, "stand");
	check(down(0, 9, -3) == R5_DOWN_TOP, "tent");
	check(down(0, 0, -9) == R5_DOWN_BACK, "flat");
	check(down(-9, 0, -1) == R5_DOWN_LEFT, "turned left");
	check(down(0, 9, -1) == R5_DOWN_TOP, "upside down");
	check(down(9, 0, -1) == R5_DOWN_RIGHT, "turned right");
	check(down(0, 0, 9) == R5_DOWN_FRONT, "closed");
	check(down(-7, -7, 0) == R5_DOWN_UNKNOWN, "between two edges");
	check(down(0, 0, 0) == R5_DOWN_UNKNOWN && down(0, -20, 0)
		== R5_DOWN_UNKNOWN, "falling, shaken");
	check(r5_accelerometer_down(INT32_MIN, INT32_MAX, INT32_MIN)
		== R5_DOWN_UNKNOWN, "nonsense");
}


int
main()
{
	test_commands();
	test_answers();
	test_start_stop();
	test_no_start();
	test_interrupted();
	test_no_stop();
	test_gone();
	test_v1();
	test_values();
	test_down();
	printf("%d failures\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
