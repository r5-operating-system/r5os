// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Which PCI devices go to D3hot in S0ix, the firmware's part of that, and which
// USB devices may wake the computer: r5_sleep_power.h and r5_device_power.h.
// scripts/test-sleep-order.sh runs it. Not here: the registers themselves.

#include <map>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>

#include <SupportDefs.h>

#include <r5_device_power.h>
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


int
main()
{
	test_tree();
	test_classes();
	test_usb();
	test_firmware();
	return sFailures == 0 ? 0 : 1;
}
