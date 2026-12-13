/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for <r5_pci_bus_number.h> (issue #5274). A made-up PCI
 * configuration space routes each access the way bridges do (a bridge
 * passes on bus numbers from its secondary to its subordinate bus), so a
 * device behind an unnumbered bridge cannot be reached until the bridge
 * gets numbers. The X1 Carbon Gen 8 tree with "Thunderbolt BIOS Assist"
 * on is the case from the issue: the Thunderbolt upstream port 5:0:0
 * reads secondary bus 0, and the xHCI is two bridges below it.
 *
 * The numbers expected below are the ones Linux v6.12 gives the same tree
 * (pci_scan_child_bus_extend(), pci_hotplug_bus_size 1), worked out by
 * hand in the #5274 notes.
 *
 * Builds and runs on a Linux host, without Haiku:
 *   g++ -std=c++17 -Wall -Wextra -DR5_PCI_BUS_WALK_HOST_TEST \
 *       -Idistro/kernel/headers/private/kernel \
 *       distro/tests/kernel/pci_bus_number_test.cpp -o /tmp/pci_bus_number_test
 *   /tmp/pci_bus_number_test
 */


#include <r5_pci_bus_number.h>

#include <stdarg.h>
#include <stdio.h>

#include <vector>


struct Node {
	const char*	name;
	int			parent;
		// index of the bridge it sits behind, -1 for the root bus
	uint8		device;
	uint8		function;
	bool		bridge;
	bool		hotplug;
	uint8		primary;
	uint8		secondary;
	uint8		subordinate;
	uint32		bridgeControl;
	int			busWrites;
		// writes to the bus number registers
};


struct Space {
	std::vector<Node>	nodes;
	int					otherWrites;
	bool				verbose;
};


static int sFailures;


static int
add(Space& space, const char* name, int parent, uint8 device, bool bridge,
	bool hotplug = false, uint8 secondary = 0, uint8 subordinate = 0)
{
	Node node = { name, parent, device, 0, bridge, hotplug, 0, secondary,
		subordinate, 0x0003, 0 };
	if (parent >= 0)
		node.primary = space.nodes[parent].secondary;
	space.nodes.push_back(node);
	return (int)space.nodes.size() - 1;
}


//!	The bus \a bridge sits on.
static int
own_bus(const Space& space, int bridge)
{
	int parent = space.nodes[bridge].parent;
	return parent < 0 ? 0 : space.nodes[parent].secondary;
}


//!	Whether a configuration access to \a bus gets through \a bridge and
//	every bridge above it.
static bool
forwards(const Space& space, int bridge, int bus)
{
	const Node& node = space.nodes[bridge];
	if (node.secondary == 0 || node.secondary <= own_bus(space, bridge))
		return false;
	if (bus < node.secondary || bus > node.subordinate)
		return false;
	return node.parent < 0 || forwards(space, node.parent, bus);
}


static int
find(const Space& space, uint8 bus, uint8 device, uint8 function)
{
	for (size_t i = 0; i < space.nodes.size(); i++) {
		const Node& node = space.nodes[i];
		if (node.device != device || node.function != function)
			continue;
		if (node.parent < 0) {
			if (bus == 0)
				return (int)i;
			continue;
		}
		if (forwards(space, node.parent, bus)
			&& space.nodes[node.parent].secondary == bus)
			return (int)i;
	}
	return -1;
}


static uint32
read_config(void* cookie, uint8 bus, uint8 device, uint8 function,
	uint16 offset, uint8 size)
{
	Space& space = *(Space*)cookie;
	int index = find(space, bus, device, function);
	if (index < 0)
		return size == 1 ? 0xff : size == 2 ? 0xffff : 0xffffffff;
	const Node& node = space.nodes[index];
	switch (offset) {
		case R5_PCI_CFG_VENDOR_ID:
			return 0x8086;
		case R5_PCI_CFG_CLASS_BASE:
			return node.bridge ? 0x06 : 0x0c;
		case R5_PCI_CFG_CLASS_SUB:
			return node.bridge ? 0x04 : 0x03;
		case R5_PCI_CFG_HEADER_TYPE:
			return node.bridge ? 1 : 0;
		case R5_PCI_CFG_PRIMARY_BUS:
			if (size == 4) {
				return node.primary | (uint32)node.secondary << 8
					| (uint32)node.subordinate << 16 | 0x40u << 24;
			}
			return node.primary;
		case R5_PCI_CFG_BRIDGE_CONTROL:
			return node.bridgeControl;
	}
	return 0;
}


static void
write_config(void* cookie, uint8 bus, uint8 device, uint8 function,
	uint16 offset, uint8 size, uint32 value)
{
	Space& space = *(Space*)cookie;
	int index = find(space, bus, device, function);
	if (index < 0) {
		printf("  FAIL: write to %02x:%02x.%x, which is not reachable\n", bus,
			device, function);
		sFailures++;
		return;
	}
	Node& node = space.nodes[index];
	if (offset == R5_PCI_CFG_PRIMARY_BUS && size == 4) {
		if ((value >> 24) != 0x40) {
			printf("  FAIL: %s: latency timer byte changed\n", node.name);
			sFailures++;
		}
		node.primary = value & 0xff;
		node.secondary = (value >> 8) & 0xff;
		node.subordinate = (value >> 16) & 0xff;
		node.busWrites++;
	} else if (offset == R5_PCI_CFG_SUBORDINATE_BUS && size == 1) {
		node.subordinate = value;
		node.busWrites++;
	} else if (offset == R5_PCI_CFG_BRIDGE_CONTROL) {
		node.bridgeControl = value;
		space.otherWrites++;
	} else
		space.otherWrites++;
}


//!	What the first try did on the X1 (13 Dec 2026): every write dropped.
static void
drop_write(void* cookie, uint8 /*bus*/, uint8 /*device*/,
	uint8 /*function*/, uint16 /*offset*/, uint8 /*size*/, uint32 /*value*/)
{
	((Space*)cookie)->otherWrites++;
}


static bool
is_hotplug(void* cookie, uint8 bus, uint8 device, uint8 function)
{
	Space& space = *(Space*)cookie;
	int index = find(space, bus, device, function);
	return index >= 0 && space.nodes[index].hotplug;
}


static void
log_line(void* cookie, const char* format, ...)
{
	if (!((Space*)cookie)->verbose)
		return;
	va_list args;
	va_start(args, format);
	printf("    ");
	vprintf(format, args);
	va_end(args);
}


static r5_pci_bus_number_ops
make_ops(Space& space)
{
	r5_pci_bus_number_ops ops = {};
	ops.cookie = &space;
	ops.max_devices = 32;
	ops.hotplug_bus_size = 1;
	ops.read = read_config;
	ops.write = write_config;
	ops.is_hotplug_bridge = is_hotplug;
	ops.log = log_line;
	return ops;
}


static void
check(bool ok, const char* what)
{
	printf("  %s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static void
check_buses(const Space& space, int index, int secondary, int subordinate)
{
	const Node& node = space.nodes[index];
	char what[160];
	snprintf(what, sizeof(what), "%s: buses %02x-%02x (want %02x-%02x)",
		node.name, node.secondary, node.subordinate, secondary, subordinate);
	check(node.secondary == secondary && node.subordinate == subordinate,
		what);
}


//!	Whether \a index answers at \a bus, as the PCI bus manager will look.
static void
check_reachable(const Space& space, int index, uint8 bus)
{
	const Node& node = space.nodes[index];
	char what[160];
	snprintf(what, sizeof(what), "%s answers at %02x:%02x.%x", node.name, bus,
		node.device, node.function);
	check(find(space, bus, node.device, node.function) == index, what);
}


struct X1 {
	Space	space;
	int		rootPort;
	int		upstream;
	int		nhiPort;
	int		hotplugPort1;
	int		xhciPort;
	int		hotplugPort4;
	int		nhi;
	int		xhci;
	int		nvme;
};


/*!	The tree of #5261/#5274 as far as the logs show it: a root port with
	buses 5-52 leads to the Alpine Ridge upstream port 5:0:0, whose bus has
	four downstream ports (0: NHI, 1 and 4: hot plug ports, 2: xHCI).
	\a assist leaves every bridge from 5:0:0 down without numbers.
*/
static void
make_x1(X1& x1, bool assist, uint8 rootPortSubordinate = 0x52)
{
	Space& space = x1.space;
	space.otherWrites = 0;
	space.verbose = true;
	add(space, "00:00.0 host bridge", -1, 0, false);
	x1.rootPort = add(space, "00:1d.0 root port", -1, 0x1d, true, false, 5,
		rootPortSubordinate);
	int nvmePort = add(space, "00:1d.4 root port", -1, 0x1c, true, false, 0x53,
		0x53);
	x1.nvme = add(space, "53:00.0 NVMe", nvmePort, 0, false);
	x1.upstream = add(space, "5:0:0 upstream port", x1.rootPort, 0, true,
		false, assist ? 0 : 6, assist ? 0 : 0x52);
	x1.nhiPort = add(space, "6:0:0 NHI port", x1.upstream, 0, true, false,
		assist ? 0 : 7, assist ? 0 : 7);
	x1.hotplugPort1 = add(space, "6:1:0 hot plug port", x1.upstream, 1, true,
		true, assist ? 0 : 8, assist ? 0 : 0x2c);
	x1.xhciPort = add(space, "6:2:0 xHCI port", x1.upstream, 2, true, false,
		assist ? 0 : 0x2d, assist ? 0 : 0x2d);
	x1.hotplugPort4 = add(space, "6:4:0 hot plug port", x1.upstream, 4, true,
		true, assist ? 0 : 0x2e, assist ? 0 : 0x52);
	x1.nhi = add(space, "NHI 15d2", x1.nhiPort, 0, false);
	x1.xhci = add(space, "xHCI 15d4", x1.xhciPort, 0, false);
}


static int
bus_writes(const Space& space)
{
	int writes = 0;
	for (const Node& node : space.nodes)
		writes += node.busWrites;
	return writes;
}


int
main()
{
	{
		printf("X1, Assist off: the firmware numbered everything\n");
		X1 x1;
		make_x1(x1, false);
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		check(r5_pci_number_buses(&ops, 0) == 0, "no bridge numbered");
		check(bus_writes(x1.space) == 0 && x1.space.otherWrites == 0,
			"nothing written");
		check(ops.left == 0, "nothing left over");
		check_reachable(x1.space, x1.xhci, 0x2d);
	}

	{
		printf("X1, Assist on: 5:0:0 reads secondary bus 0 (#5274)\n");
		X1 x1;
		make_x1(x1, true);
		check(find(x1.space, 0x2d, 0, 0) < 0, "before: no xHCI anywhere");
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		check(r5_pci_number_buses(&ops, 0) == 5, "five bridges numbered");
		check(ops.left == 0, "nothing left over");
		// what Linux v6.12 gives the same tree
		check_buses(x1.space, x1.upstream, 0x06, 0x52);
		check_buses(x1.space, x1.nhiPort, 0x07, 0x07);
		check_buses(x1.space, x1.hotplugPort1, 0x08, 0x2d);
		check_buses(x1.space, x1.xhciPort, 0x2e, 0x2e);
		check_buses(x1.space, x1.hotplugPort4, 0x2f, 0x52);
		check(x1.space.nodes[x1.upstream].primary == 5
			&& x1.space.nodes[x1.xhciPort].primary == 6, "primary buses");
		check_reachable(x1.space, x1.xhci, 0x2e);
		check_reachable(x1.space, x1.nhi, 0x07);
		check_reachable(x1.space, x1.nvme, 0x53);
		check(x1.space.nodes[x1.rootPort].busWrites == 0,
			"the root port keeps its numbers");
		check(x1.space.nodes[x1.upstream].bridgeControl == 0x0003,
			"bridge control put back");
		check(r5_pci_bus_set_contains(&ops.assigned, 0x2e)
			&& !r5_pci_bus_set_contains(&ops.assigned, 0x53),
			"assigned set");

		printf("  run again: the numbers are now sensible\n");
		r5_pci_bus_number_ops again = make_ops(x1.space);
		int before = bus_writes(x1.space);
		check(r5_pci_number_buses(&again, 0) == 0
			&& bus_writes(x1.space) == before, "second run writes nothing");
	}

	{
		printf("X1, Assist on, hpbussize 64: the hot plug ports cannot get "
			"more than the range\n");
		X1 x1;
		make_x1(x1, true);
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		ops.hotplug_bus_size = 64;
		r5_pci_number_buses(&ops, 0);
		check(x1.space.nodes[x1.hotplugPort4].subordinate <= 0x52
			&& x1.space.nodes[x1.upstream].subordinate == 0x52,
			"nothing past the root port's subordinate bus");
		check_reachable(x1.space, x1.xhci,
			x1.space.nodes[x1.xhciPort].secondary);
	}

	{
		printf("Root port with no room (buses 5-5)\n");
		X1 x1;
		make_x1(x1, true, 5);
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		check(r5_pci_number_buses(&ops, 0) == 0, "no bridge numbered");
		check(ops.left == 1, "5:0:0 reported as left over");
		check(bus_writes(x1.space) == 0, "no bus number written");
		check(x1.space.nodes[x1.upstream].bridgeControl == 0x0003,
			"bridge control put back");
	}

	{
		printf("Root port with room for three buses (5-8)\n");
		X1 x1;
		make_x1(x1, true, 8);
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		r5_pci_number_buses(&ops, 0);
		check(ops.numbered == 3 && ops.left == 2,
			"5:0:0, 6:0:0, 6:1:0 numbered, 6:2:0 and 6:4:0 left over");
		check_buses(x1.space, x1.upstream, 0x06, 0x08);
		check(x1.space.nodes[x1.xhciPort].secondary == 0,
			"the xHCI port keeps bus 0");
	}

	{
		printf("Unnumbered bridge on the root bus: left as it is\n");
		Space space;
		space.otherWrites = 0;
		space.verbose = true;
		int bridge = add(space, "00:1c.0 root port", -1, 0x1c, true);
		add(space, "endpoint", bridge, 0, false);
		r5_pci_bus_number_ops ops = make_ops(space);
		check(r5_pci_number_buses(&ops, 0) == 0 && ops.left == 1,
			"not numbered, reported");
		check(bus_writes(space) == 0 && space.otherWrites == 0,
			"nothing written");
	}

	{
		printf("Bridge that reads its own bus (5:0:0 secondary 5): cleared, "
			"then numbered\n");
		X1 x1;
		make_x1(x1, true);
		x1.space.nodes[x1.upstream].secondary = 5;
		x1.space.nodes[x1.upstream].subordinate = 5;
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		r5_pci_number_buses(&ops, 0);
		check_buses(x1.space, x1.upstream, 0x06, 0x52);
		check_reachable(x1.space, x1.xhci, 0x2e);
	}

	{
		printf("Two firmware bridges claim the same bus: walked once\n");
		Space space;
		space.otherWrites = 0;
		space.verbose = true;
		int a = add(space, "00:1c.0 root port", -1, 0x1c, true, false, 1, 1);
		add(space, "00:1c.1 root port", -1, 0x1c, true, false, 1, 1);
		space.nodes[a + 1].function = 1;
		add(space, "endpoint", a, 0, false);
		r5_pci_bus_number_ops ops = make_ops(space);
		check(r5_pci_number_buses(&ops, 0) == 0 && bus_writes(space) == 0,
			"nothing numbered, nothing written");
	}

	{
		printf("X1, Assist on, writes that do not take (the 13 Dec boot)\n");
		X1 x1;
		make_x1(x1, true);
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		ops.write = drop_write;
		check(r5_pci_number_buses(&ops, 0) == 0, "no bridge counted as "
			"numbered");
		check(ops.left == 1, "5:0:0 reported as left over");
		check(!r5_pci_bus_set_contains(&ops.assigned, 0x06), "no bus handed out");
	}

	{
		printf("Bridge with its subordinate below its secondary (5:0:0 "
			"10-08): cleared, then numbered\n");
		X1 x1;
		make_x1(x1, true);
		x1.space.nodes[x1.upstream].secondary = 0x10;
		x1.space.nodes[x1.upstream].subordinate = 0x08;
		r5_pci_bus_number_ops ops = make_ops(x1.space);
		r5_pci_number_buses(&ops, 0);
		check_buses(x1.space, x1.upstream, 0x06, 0x52);
		check_reachable(x1.space, x1.xhci, 0x2e);
	}

	{
		printf("Root port range up to ff: bus ff is never handed out\n");
		Space space;
		space.otherWrites = 0;
		space.verbose = true;
		int root = add(space, "00:1c.0 root port", -1, 0x1c, true, false,
			0xfe, 0xff);
		int up = add(space, "fe:00.0 upstream port", root, 0, true);
		int down = add(space, "ff:00.0 downstream port", up, 0, true);
		add(space, "endpoint", down, 0, false);
		r5_pci_bus_number_ops ops = make_ops(space);
		r5_pci_number_buses(&ops, 0);
		check(!r5_pci_bus_set_contains(&ops.assigned, 0xff), "ff not handed "
			"out");
		check(ops.left == 1, "fe:00.0 reported as left over");
	}

	if (sFailures != 0) {
		printf("%d FAILED\n", sFailures);
		return 1;
	}
	printf("ALL PASS\n");
	return 0;
}
