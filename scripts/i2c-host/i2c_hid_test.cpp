/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of a touchpad on I2C around a sleep: the real HIDDevice.cpp,
 * parser and reports, on a device that is played. It has one thread, so what
 * two threads do at once is not tested.
 */


#define private public
#include "Driver.h"
#include "HIDParser.cpp"
#include "HIDCollection.cpp"
#include "HIDReportItem.cpp"
#include "HIDReport.cpp"
#include "HIDWriter.cpp"
// the copy of the report descriptor in /tmp
#define open(path, ...) (-1)
#include "HIDDevice.cpp"
#undef open
#undef private


bigtime_t gNow = 1000000;
int gLogLines;
bigtime_t gSignalTime = INT64_MAX;

static int sFailures;

static const uint16 kCommandRegister = 0x22;
static const uint16 kDataRegister = 0x23;
static const uint16 kReportRegister = 0x21;
static const uint16 kDescriptorRegister = 0x20;
static const uint16 kInputRegister = 0x24;
static const uint8 kModeReport = 3;

// one button, and a feature report with the input mode
static const uint8 kReportDescriptor[] = {
	0x05, 0x0d, 0x09, 0x05, 0xa1, 0x01,
	0x85, 0x01, 0x05, 0x09, 0x19, 0x01, 0x29, 0x01, 0x15, 0x00, 0x25, 0x01,
	0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
	0x85, kModeReport, 0x05, 0x0d, 0x09, 0x52, 0x15, 0x00, 0x25, 0x0a,
	0x75, 0x08, 0x95, 0x01, 0xb1, 0x02,
	0xc0
};


// What the device is, and what it was told.
struct played_device {
	uint16		vendor = 0x06cb;
	bool		answers = true;
	bool		refusesMode = false;
		// until the next reset
	bool		on = false;
	bool		ack = false;
	bool		lineStuck = false;
	int			mode = 0;
	int			resets = 0;
	int			commands = 0;
	std::string	log;
};

static played_device* sDevice;
static int sLineSuspends;
static int sLineResumes;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static status_t
exec_command(i2c_device, i2c_op op, const void* _command, size_t commandLength,
	void* data, size_t length)
{
	played_device& device = *sDevice;
	const uint8* command = (const uint8*)_command;
	device.commands++;
	if (!device.answers)
		return B_IO_ERROR;

	if (IS_READ_OP(op)) {
		memset(data, 0, length);
		if (commandLength == 0) {
			device.ack = false;
			return B_OK;
		}
		const uint16 address = command[0] | command[1] << 8;
		if (address == kDescriptorRegister) {
			i2c_hid_descriptor descriptor = { sizeof(descriptor), 0x100,
				sizeof(kReportDescriptor), kReportRegister, kInputRegister, 4, 0,
				0, kCommandRegister, kDataRegister, device.vendor, 0x1234, 1, 0 };
			memcpy(data, &descriptor, min_c(length, sizeof(descriptor)));
		} else if (address == kReportRegister)
			memcpy(data, kReportDescriptor, min_c(length,
				sizeof(kReportDescriptor)));
		return B_OK;
	}

	switch (command[3]) {
		case I2C_HID_CMD_SET_POWER:
			device.on = command[2] == I2C_HID_POWER_ON;
			device.log += device.on ? "on " : "off ";
			break;
		case I2C_HID_CMD_RESET:
			device.resets++;
			device.mode = 0;
			device.ack = true;
			device.refusesMode = false;
			device.log += "reset ";
			break;
		case I2C_HID_CMD_SET_REPORT:
		{
			if (!device.on || device.refusesMode)
				return B_IO_ERROR;
			const uint8* report = (const uint8*)data;
			check(command[2] == (kModeReport | 3 << 4)
					&& command[4] == kDataRegister && length == 4
					&& report[0] == 4 && report[1] == 0
					&& report[2] == kModeReport,
				"the report is packed as the specification says");
			device.mode = report[3];
			device.log += "mode ";
			break;
		}
	}
	return B_OK;
}


static status_t acquire_bus(i2c_device) { return B_OK; }
static void release_bus(i2c_device) {}

static i2c_device_interface sBus = { {}, exec_command, acquire_bus, release_bus,
	NULL };


// #pragma mark - the ready line and the handlers


InputReadyLine::InputReadyLine() {}
InputReadyLine::~InputReadyLine() {}
bool InputReadyLine::IsAsserted() const
	{ return sDevice->ack || sDevice->lineStuck; }
void InputReadyLine::Suspend() { sLineSuspends++; }
void InputReadyLine::Resume() { sLineResumes++; }


void
ProtocolHandler::AddHandlers(HIDDevice&, ProtocolHandler*& list, uint32& count)
{
	list = NULL;
	count = 0;
}


ProtocolHandler::~ProtocolHandler() {}
status_t ProtocolHandler::Open(uint32, uint32*) { return B_OK; }
status_t ProtocolHandler::Close(uint32*) { return B_OK; }
status_t ProtocolHandler::Read(uint32*, off_t, void*, size_t*)
	{ return B_ERROR; }
status_t ProtocolHandler::Write(uint32*, off_t, const void*, size_t*)
	{ return B_ERROR; }
status_t ProtocolHandler::Control(uint32*, uint32, void*, size_t)
	{ return B_ERROR; }


// #pragma mark - tests


//!	What the handler of a touchpad does when it is opened.
static status_t
set_mode(HIDDevice& device, uint32 mode)
{
	HIDReport* report = device.Parser().FindReport(HID_REPORT_TYPE_FEATURE,
		kModeReport);
	if (report == NULL)
		return B_ERROR;
	HIDReportItem* item = report->ItemAt(0);
	if (item == NULL || item->SetData(mode) != B_OK)
		return B_ERROR;
	return report->SendReport();
}


static void
sleep_and_wake(HIDDevice& device, played_device& played, bool losesPower)
{
	played.log.clear();
	device.Suspend();
	check(played.log == "off ", "it is told to sleep");
	if (losesPower) {
		played.on = false;
		played.mode = 0;
	}
	played.log.clear();
	const int commands = played.commands;
	const bigtime_t start = gNow;
	device.Resume();
	check(played.commands == commands && gNow == start,
		"the wake does not wait for the device");
}


static void
test_touchpad(bool losesPower)
{
	played_device played;
	sDevice = &played;
	HIDDevice device(kDescriptorRegister, &sBus, NULL, new InputReadyLine);
	check(device.InitCheck() == B_OK, "the device starts");
	check(set_mode(device, 3) == B_OK && played.mode == 3, "it gets its mode");

	sleep_and_wake(device, played, losesPower);
	check(device._IsInputReady() == false, "who reads next looks at the line");
	check(played.log == "on mode " && played.mode == 3,
		"that switches it on and gives it its mode, without a reset");
	check(played.resets == 1, "the only reset is the one of the start");
	played.log.clear();
	device._IsInputReady();
	check(played.log.empty(), "once");

	// another mode: the last one counts
	check(set_mode(device, 0) == B_OK, "another mode");
	sleep_and_wake(device, played, losesPower);
	device._IsInputReady();
	check(played.log == "on mode " && played.mode == 0,
		"only the last value is sent again");

	// one that goes wrong is reset
	check(set_mode(device, 3) == B_OK, "the mode again");
	sleep_and_wake(device, played, losesPower);
	played.refusesMode = true;
	device._IsInputReady();
	check(played.log == "on on reset on mode " && played.mode == 3,
		"a device that does not take it is reset, and told again");

	// who writes first sets it up, too
	sleep_and_wake(device, played, losesPower);
	check(set_mode(device, 2) == B_OK && played.log == "on mode mode "
			&& played.mode == 2,
		"a report that is sent first waits for the set-up");
}


static void
test_other_devices()
{
	{
		played_device played;
		played.vendor = 0x044e;
		sDevice = &played;
		HIDDevice device(kDescriptorRegister, &sBus, NULL, new InputReadyLine);
		set_mode(device, 3);
		sleep_and_wake(device, played, true);
		device._IsInputReady();
		check(played.log == "on reset on mode ", "ALPS: with a reset at once");
	}
	{
		played_device played;
		sDevice = &played;
		HIDDevice device(kDescriptorRegister, &sBus, NULL, new InputReadyLine);
		set_mode(device, 3);
		played.answers = false;
		device.Suspend();
		device.Resume();
		const bigtime_t start = gNow;
		device._IsInputReady();
		check(gNow - start < 2000000, "a dead device holds nobody for long");
		const int commands = played.commands;
		device._IsInputReady();
		check(played.commands == commands, "and is not asked again at once");
	}
}


/*!	Reads as a handler does, which takes every answer but a signal for "try
	again". A signal comes after \a time. Returns the number of tries.
*/
static int
read_for(HIDDevice& device, bigtime_t time)
{
	HIDReport* report = device.Parser().FindReport(HID_REPORT_TYPE_INPUT, 1);
	gSignalTime = gNow + time;
	int tries = 0;
	while (device.MaybeScheduleTransfer(report) != B_INTERRUPTED) {
		if (++tries == 100000)
			break;
	}
	gSignalTime = INT64_MAX;
	return tries;
}


static void
test_dead_after_wake(bool withLine)
{
	played_device played;
	sDevice = &played;
	HIDDevice device(kDescriptorRegister, &sBus, NULL,
		withLine ? new InputReadyLine : NULL);
	device.fOpenCount = 1;
	set_mode(device, 3);
	device.Suspend();
	played.answers = false;
	played.on = false;
	played.lineStuck = true;
		// without power the line is low, which means "ready"
	device.Resume();

	gLogLines = 0;
	const bigtime_t start = gNow;
	int tries = read_for(device, 60000000);
	check(tries < 400, "dead: a reader makes a few tries in each second");
	check(gNow - start < 63000000, "dead: a signal ends it");
	check(gLogLines < 60, "dead: the syslog is not flooded");
	check(!device.fWakeSetUp.IsNeeded(), "dead: the set-up is given up");
	gLogLines = 0;
	const int commands = played.commands;
	tries = read_for(device, 60000000);
	check(gLogLines == 0, "dead: and nothing is written after that");
	check(played.commands - commands <= tries + 1,
		"dead: only the reads go on");

	// the next sleep is a new chance
	played.answers = true;
	played.lineStuck = false;
	device.Suspend();
	device.Resume();
	read_for(device, 1000000);
	check(played.mode == 3 && !device.fWakeSetUp.IsNeeded(),
		"dead: it works again after the next sleep");
}


static void
test_slow_after_wake()
{
	played_device played;
	sDevice = &played;
	HIDDevice device(kDescriptorRegister, &sBus, NULL, new InputReadyLine);
	device.fOpenCount = 1;
	set_mode(device, 3);
	device.Suspend();
	played.answers = false;
	played.mode = 0;
	device.Resume();
	read_for(device, 500000);
	check(device.fWakeSetUp.IsNeeded(), "slow: not set up yet");
	played.answers = true;
	read_for(device, 5000000);
	check(played.mode == 3 && !device.fWakeSetUp.IsNeeded(),
		"slow: a later try sets it up");

	// a line that stays on without a report
	played.lineStuck = true;
	const int tries = read_for(device, 10000000);
	check(tries < 1000, "a ready line that stays on does not keep the "
		"processor busy");
}


int
main()
{
	test_touchpad(false);
	test_touchpad(true);
	test_other_devices();
	test_dead_after_wake(true);
	test_dead_after_wake(false);
	test_slow_after_wake();
	check(sLineSuspends == sLineResumes && sLineSuspends > 0,
		"the ready line sleeps and wakes with it");
	return sFailures == 0 ? 0 : 1;
}
