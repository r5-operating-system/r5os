// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Which PCI devices go to D3hot in S0ix, the firmware's part of that, and which
// USB devices may wake the computer: r5_sleep_power.h and r5_device_power.h.
// What the PCI bus manager sets up again of the extended configuration
// (r5_pci_extended.h), and in which order an NVMe disk goes to sleep
// (r5_nvme_sleep.h), both with devices that are played.
// scripts/test-sleep-order.sh runs it. Not here: registers of real devices.

#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <thread>
#include <vector>

#include <SupportDefs.h>

#include <r5_device_power.h>
#include <r5_nvme_sleep.h>
#include <r5_pci_extended.h>
#include <r5_sleep_gate.h>
#include <r5_sleep_power.h>


static int sFailures;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


//	#pragma mark - the tree


struct bus;

struct node {
	std::string	name;
	bool		canPowerDown;
	bool		wakes;
	bus*		below;
	node*		next;
};

struct bus {
	node*	child;
};

struct played_tree {
	typedef node Node;

	std::string	log;

	node* First(bus* of) { return of->child; }
	node* Next(node* of) { return of->next; }
	bus* Below(node* of) { return of->below; }
	bool Wakes(node* of) { return of->wakes; }

	bool PowerDown(node* of)
	{
		if (of->canPowerDown)
			log += of->name;
		return of->canPowerDown;
	}
};


static void
test_tree()
{
	// a: a port with a disk; b: a port with a bridge b1 (b2 below it) and b3
	node disk = { "d", true, false, NULL, NULL };
	bus behindA = { &disk };
	node b2 = { "2", true, false, NULL, NULL };
	bus behindB1 = { &b2 };
	node b3 = { "3", true, false, NULL, NULL };
	node b1 = { "1", true, false, &behindB1, &b3 };
	bus behindB = { &b1 };
	bus empty = { NULL };
	node c = { "c", true, false, &empty, NULL };
	node b = { "b", true, false, &behindB, &c };
	node a = { "a", true, false, &behindA, &b };
	bus root = { &a };

	played_tree tree;
	check(r5_sleep_power_down(tree, &root) && tree.log == "da213bc",
		"tree: what is behind a bridge goes before the bridge");

	b2.wakes = true;
	tree.log = "";
	check(!r5_sleep_power_down(tree, &root) && tree.log == "da23c",
		"tree: every bridge above a device that may wake stays on");
	b2.wakes = false;

	disk.canPowerDown = false;
	tree.log = "";
	check(!r5_sleep_power_down(tree, &root) && tree.log == "213bc",
		"tree: a bridge stays on with a device behind it, the others go");
}


static void
test_classes()
{
	check(r5_sleep_class_may_power_down(0x01, 0x08, true)
			&& r5_sleep_class_may_power_down(0x01, 0x06, false)
			&& r5_sleep_class_may_power_down(0x0c, 0x03, false)
			&& r5_sleep_class_may_power_down(0x02, 0x80, true),
		"class: disks, USB and network go");
	check(!r5_sleep_class_may_power_down(0x03, 0x00, true)
			&& !r5_sleep_class_may_power_down(0x05, 0x80, false)
			&& !r5_sleep_class_may_power_down(0x08, 0x06, false),
		"class: the display, memory and the system stay");
	check(r5_sleep_class_may_power_down(0x06, 0x04, true)
			&& !r5_sleep_class_may_power_down(0x06, 0x04, false)
			&& !r5_sleep_class_may_power_down(0x06, 0x00, true)
			&& !r5_sleep_class_may_power_down(0x06, 0x01, true),
		"class: of the bridges only the ports of PCI Express go");
}


static void
test_usb()
{
	check(r5_usb_wake_source(3, 1, 1) == R5_WAKE_KEYBOARD
			&& r5_usb_wake_source(3, 1, 2) == R5_WAKE_POINTER,
		"usb: a keyboard and a mouse");
	check(r5_usb_wake_source(3, 0, 0) == 0 && r5_usb_wake_source(3, 0, 1) == 0
			&& r5_usb_wake_source(3, 1, 0) == 0
			&& r5_usb_wake_source(8, 1, 1) == 0,
		"usb: nothing else, such as a volume knob or a disk");
}


//	#pragma mark - the firmware's part


static void*
handle(int id)
{
	return (void*)(uintptr_t)id;
}


struct played_firmware {
	std::map<int, bool>	on;
	std::map<int, int>	users;
	int					broken = 0;
	int					brokenDevice = 0;
	std::string			log;

	static int Id(void* of) { return (int)(uintptr_t)of; }

	bool GetState(void* resource, bool* _on)
	{
		*_on = on[Id(resource)];
		return true;
	}

	bool SetState(void* resource, bool state)
	{
		if (Id(resource) == broken)
			return false;
		on[Id(resource)] = state;
		log += (state ? "+" : "-") + std::to_string(Id(resource));
		return true;
	}

	int32 CountUsers(void* resource) { return users[Id(resource)]; }

	bool Call(void* device, bool state)
	{
		log += (state ? "U" : "D") + std::to_string(Id(device));
		return state || Id(device) != brokenDevice;
	}
};


static r5_device_resources_list
list_of(std::vector<int> d0, std::vector<int> d3)
{
	r5_device_resources_list list = {};
	for (int id : d0)
		list.d0[list.d0_count++] = handle(id);
	for (int id : d3)
		list.d3[list.d3_count++] = handle(id);
	return list;
}


static void
test_firmware()
{
	{
		played_firmware firmware;
		R5DevicePower<played_firmware> power(firmware);
		firmware.on[1] = true;
		firmware.users[1] = 1;
		const r5_device_resources_list list = list_of({ 1 }, {});
		check(power.Down(handle(7), list) && power.Up(handle(7), list)
				&& firmware.log == "D7U7",
			"firmware: without _PR3 nothing is switched off, that is D3cold");
	}
	{
		// 1 is shared by two devices, 2 is what the first needs in D3
		played_firmware firmware;
		R5DevicePower<played_firmware> power(firmware);
		firmware.on[1] = true;
		firmware.users[1] = 2;
		const r5_device_resources_list first = list_of({ 1 }, { 2 });
		const r5_device_resources_list second = list_of({ 1 }, { 3 });
		firmware.on[3] = true;
		check(power.Down(handle(7), first) && firmware.log == "+2D7",
			"firmware: what another device still needs stays on");
		check(power.Down(handle(8), second) && firmware.log == "+2D7D8-1",
			"firmware: with the last device it goes off");
		firmware.log = "";
		check(power.Up(handle(7), first) && firmware.log == "+1U7-2",
			"firmware: the way back, with only what was changed");
		firmware.log = "";
		check(power.Up(handle(8), second) && firmware.log == "U8"
				&& firmware.on[1] && firmware.on[3] && !firmware.on[2],
			"firmware: everything is as before");
		firmware.log = "";
		check(power.Down(handle(7), first) && power.Down(handle(8), second)
				&& power.Up(handle(8), second) && power.Up(handle(7), first)
				&& firmware.log == "+2D7D8-1+1U8U7-2",
			"firmware: the second sleep is as the first");
	}
	{
		// the same resource for both states, as many computers have it
		played_firmware firmware;
		R5DevicePower<played_firmware> power(firmware);
		firmware.on[1] = true;
		firmware.users[1] = 1;
		const r5_device_resources_list list = list_of({ 1 }, { 1 });
		check(power.Down(handle(7), list) && power.Up(handle(7), list)
				&& firmware.log == "D7U7" && firmware.on[1],
			"firmware: one that D3 needs, too, stays on");
	}
	{
		played_firmware firmware;
		R5DevicePower<played_firmware> power(firmware);
		firmware.on[1] = true;
		firmware.users[1] = 1;
		firmware.broken = 3;
		check(!power.Down(handle(7), list_of({ 1 }, { 2, 3 }))
				&& firmware.log == "+2-2",
			"firmware: power that does not come on: the device stays as it was");
		firmware.broken = 0;
		firmware.brokenDevice = 7;
		firmware.log = "";
		check(!power.Down(handle(7), list_of({ 1 }, { 2 }))
				&& firmware.log == "+2D7U7-2" && firmware.on[1],
			"firmware: _PS3 that fails is taken back");
	}
}


//	#pragma mark - the extended configuration


struct link_bus;

struct function {
	std::string				name;
	std::map<int, uint32>	config;
		// by the offset of each register, whatever its size
	r5_pci_extended_state	state;
	uint16					savedLink;
	link_bus*				below;
	function*				next;
};

struct link_bus {
	function*	child;
};

struct played_config {
	std::string	log;
	std::string	reports;

	uint32 Read(function* of, uint16 offset, uint8 /*size*/)
	{
		return of->config.count(offset) != 0 ? of->config[offset] : 0;
	}

	void Write(function* of, uint16 offset, uint8 /*size*/, uint32 value)
	{
		of->config[offset] = value;
		char text[32];
		snprintf(text, sizeof(text), "%s%x=%x ", of->name.c_str(), offset,
			(unsigned)value);
		log += text;
	}

	r5_pci_extended_state& State(function* of) { return of->state; }
	uint16 LinkControl(function* of) { return of->savedLink != 0 ? 0x50 : 0; }
	uint16 SavedLinkControl(function* of) { return of->savedLink; }
	function* First(link_bus* bus) { return bus->child; }
	function* Next(function* of) { return of->next; }

	void Report(function* of, const char* name, uint32, uint32, bool isBack)
	{
		reports += of->name + " " + name + (isBack ? "; " : " (lost); ");
	}
};


/*!	AER at 0x100, L1 substates at 0x200, LTR at 0x300, ACS at 0x320, resizable
	BAR at 0x340.
*/
static function
make_function(const char* name, uint32 l1)
{
	function result = {};
	result.name = name;
	result.savedLink = 0x42;
	result.config = {
		{ 0x50, 0x42 },
		{ 0x100, 0x20020001 }, { 0x108, 0x400000 }, { 0x10c, 0x62030 },
		{ 0x114, 0x2000 }, { 0x118, 0x0 }, { 0x12c, 0x7 },
		{ 0x200, 0x3001001e }, { 0x208, l1 }, { 0x20c, 0x28 },
		{ 0x300, 0x32010018 }, { 0x304, 0x10031003 },
		{ 0x320, 0x3401000d }, { 0x326, 0x1f },
		{ 0x340, 0x00010015 }, { 0x348, 0x821 }
	};
	return result;
}


static void
test_extended()
{
	{
		function port = make_function("p", 0x40a0000f);
		played_config access;
		r5_pci_save_extended(access, &port, false);
		const std::map<int, uint32> before = port.config;
		port.config[0x12c] = 0;
		port.config[0x118] = 0x14;
			// (the number of the first error is not a setting)
		r5_pci_restore_extended(access, &port);
		check(access.log == "" && access.reports == "",
			"extended: nothing was lost, so nothing is written");

		// It resets: all settings are gone.
		for (int offset : { 0x108, 0x10c, 0x114, 0x304, 0x326, 0x348 })
			port.config[offset] = 0;
		port.config[0x118] = 0;
		r5_pci_restore_extended(access, &port);
		port.config[0x12c] = 7;
		port.config[0x348] = 0x821;
		check(port.config == before
				&& access.log.find("348=") == std::string::npos,
			"extended: LTR, ACS and the masks of AER come back");
		check(access.reports == "p LTR; p ACS; p AER, mask; p AER, severity; "
				"p AER, corrected mask; p resizable BAR (lost); ",
			"extended: what was lost is reported, also what stays lost");
	}
	{
		function port = make_function("p", 0);
		played_config access;
		r5_pci_save_extended(access, &port, true);
		port.config[0x12c] = 0;
		r5_pci_restore_extended(access, &port);
		check(access.log == "p12c=7 ", "extended: a root port also has more");

		function loop = make_function("l", 0);
		loop.config[0x340] = 0x10010015;
		r5_pci_save_extended(access, &loop, true);
		function none = {};
		r5_pci_save_extended(access, &none, true);
		none.config[0x100] = 0xffffffff;
		r5_pci_save_extended(access, &none, true);
		check(loop.state.offsets[2] == 0x304 && none.state.saved
				&& none.state.offsets[0] == 0,
			"extended: a list without an end, and none at all");
	}
}


static void
test_link()
{
	function second = make_function("e", 0);
	second.config.erase(0x200);
	function device = make_function("d", 0x40a0000f);
	device.next = &second;
	link_bus bus = { &device };
	function port = make_function("p", 0x40a0000f);
	port.below = &bus;
	played_config access;
	for (function* of : { &port, &device, &second })
		r5_pci_save_extended(access, of, of == &port);
	const std::map<int, uint32> before = device.config;

	r5_pci_restore_link(access, &port, &bus);
	check(access.log == "" && access.reports == "",
		"link: nothing was lost, so nothing is written");

	// the device resets, its port does not
	device.config[0x50] = 0x40;
	second.config[0x50] = 0x40;
	device.config[0x208] = 0;
	device.config[0x20c] = 0;
	r5_pci_restore_link(access, &port, &bus);
	check(access.log == "p50=40 d208=0 p208=40a00000 "
			"p20c=28 p208=40a00000 d20c=28 d208=40a00000 "
			"p208=40a0000f d208=40a0000f p50=42 d50=42 e50=42 ",
		"link: all off at both ends, the values, on from the port, ASPM last");
	check(device.config == before
			&& access.reports == "d L1 substates; d L1 substates (time); ",
		"link: everything is as before, and it is reported");

	// only the link control register: the other end is left alone
	access.log = "";
	device.config[0x50] = 0x40;
	r5_pci_restore_link(access, &port, &bus);
	check(access.log == "d50=42 ", "link: ASPM alone");

	// a device without the substates, and an empty slot
	access.log = "";
	port.config[0x50] = 0x40;
	bus.child = NULL;
	r5_pci_restore_link(access, &port, &bus);
	check(access.log == "p50=42 ", "link: nothing in the slot");

	check(r5_pci_is_above_link(4) && r5_pci_is_above_link(6)
			&& !r5_pci_is_above_link(5) && !r5_pci_is_above_link(0),
		"link: the upstream port of a switch is not above one");
}


//	#pragma mark - an NVMe disk


/*!	The real gate, and a disk whose writes stay in its cache. */
struct played_disk {
	R5SleepGate			gate;
	std::mutex			lock;
	std::string			log;
	int					cached = 0;
	std::atomic<bool>	inside { false };
	bool				flushes = true;
	bool				rests = true;
	bool				shutsDown = true;

	played_disk() { gate.Init("disk"); }

	void Log(const char* what)
	{
		std::lock_guard<std::mutex> _(lock);
		log += what;
	}

	void Write(int milliseconds)
	{
		R5SleepGateLocker _(gate);
		inside = true;
		std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
		std::lock_guard<std::mutex> locker(lock);
		cached++;
		log += "W";
	}

	void CloseGate() { gate.Close(); Log("c"); }

	bool Flush()
	{
		std::lock_guard<std::mutex> _(lock);
		log += "F";
		if (flushes)
			cached = 0;
		return flushes;
	}

	bool Rest() { Log("R"); return rests; }

	bool Shutdown()
	{
		std::lock_guard<std::mutex> _(lock);
		log += "S";
		if (shutsDown)
			cached = 0;
		return shutsDown;
	}
};


static void
test_nvme()
{
	{
		// One write is on its way when the disk goes to sleep, one comes after.
		played_disk disk;
		std::thread first([&] { disk.Write(50); });
		while (!disk.inside)
			std::this_thread::yield();
		bool slept = false;
		std::thread sleep([&] { slept = r5_nvme_put_to_sleep(disk, false); });
		sleep.join();
		std::thread second([&] { disk.Write(0); });
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		int cached;
		std::string log;
		{
			std::lock_guard<std::mutex> _(disk.lock);
			cached = disk.cached;
			log = disk.log;
		}
		check(slept && log == "WcFR" && cached == 0,
			"nvme: the last write, the flush, the power state");
		disk.gate.Open();
		first.join();
		second.join();
		check(disk.log == "WcFRW", "nvme: what came later waits for the wake");
	}
	{
		played_disk disk;
		check(r5_nvme_put_to_sleep(disk, true) && disk.log == "cS",
			"nvme: a disk that loses its power is shut down");
	}
	{
		played_disk disk;
		disk.flushes = false;
		check(r5_nvme_put_to_sleep(disk, false) && disk.log == "cFS",
			"nvme: a flush that fails: a shutdown");
	}
	{
		played_disk disk;
		disk.rests = false;
		check(r5_nvme_put_to_sleep(disk, false) && disk.log == "cFRS",
			"nvme: no deeper power state: a shutdown");
		disk.log = "";
		disk.shutsDown = false;
		disk.gate.Open();
		check(!r5_nvme_put_to_sleep(disk, false) && disk.log == "cFRS",
			"nvme: nothing works: no sleep");
		disk.gate.Open();
	}
}


int
main()
{
	test_tree();
	test_classes();
	test_usb();
	test_firmware();
	test_extended();
	test_link();
	test_nvme();
	return sFailures == 0 ? 0 : 1;
}
