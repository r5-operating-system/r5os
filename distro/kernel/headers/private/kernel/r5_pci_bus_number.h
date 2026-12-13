/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Bus numbers for PCI-to-PCI bridges the firmware left unassigned
 * (issue #5274). With "Thunderbolt BIOS Assist Mode" on, the firmware of a
 * ThinkPad X1 Carbon Gen 8 leaves the Thunderbolt upstream port (5:0:0)
 * with secondary bus 0, so nothing behind it can be reached, the
 * Thunderbolt xHCI included. <r5_pci_bus_walk.h> keeps the walks from
 * following such a bridge; this gives it numbers, the way Linux does at
 * boot (drivers/pci/probe.c, v6.12: pci_scan_child_bus_extend() and
 * pci_scan_bridge_extend()):
 *
 * - Every bus is scanned in two passes. Pass 0 walks the bridges the
 *   firmware numbered and keeps their numbers. Pass 1 gives each bridge
 *   that is left the next free number above everything seen so far on that
 *   bus, writes primary, secondary and a temporary subordinate (the end of
 *   the parent's range) in one dword, scans below it, then writes the real
 *   subordinate.
 * - The extra numbers of the parent's range are shared out as Linux does:
 *   a lone bridge on a bus (an upstream port) gets them all, otherwise the
 *   hot plug bridges split them, and a hot plug bridge gets at least
 *   hotplug_bus_size - 1 extra buses (Linux pci_hotplug_bus_size,
 *   "pci=hpbussize=", default 1).
 *
 * Where R5 deliberately does less than Linux (so that a machine whose
 * firmware numbered every bridge sees no write at all):
 * - Only bridges whose numbers forward nothing get new numbers: the ones
 *   <r5_pci_bus_walk.h> already refuses to walk (secondary bus 0, or a
 *   secondary bus not above the bridge's own bus), and, as Linux, a
 *   secondary above the subordinate. Linux also renumbers a bridge whose
 *   primary bus is wrong.
 * - Bridges on the root bus are left as they are; R5 does not know the host
 *   bridge's bus range (ACPI _CRS). Below a bridge the range is the
 *   bridge's own secondary..subordinate.
 * - A number is never given twice: one that some bridge already uses, or
 *   one past the end of the parent's range, leaves the bridge as it is
 *   (Linux re-scans an existing bus, and warns "devices behind bridge are
 *   unusable" past the end).
 * - Bridge control and the secondary status are only written on bridges
 *   that get new numbers (Linux clears master abort mode and the
 *   secondary status on every bridge it scans).
 * - No SR-IOV bus reservation, no Enhanced Allocation fixed numbers, no
 *   CardBus.
 * - Bus 0xff is never given out: other code reads a secondary bus 0xff as
 *   an inactive bridge, so a range ends at 0xfe at the latest.
 *
 * Where R5 does more: every number written is read back, and a bridge whose
 * registers do not hold what was written is counted as left without numbers
 * and not looked below (#5274: the first try wrote through a call that
 * dropped every write before the PCI tree existed, and logged success).
 * Before looking below a new downstream port, \c wait_for_link (if set)
 * waits for its link, as Linux's hot plug drivers do when they bring a slot
 * up; R5 has no hot plug driver that would find the device later.
 *
 * The logic reads and writes configuration space only through \c ops, so
 * the same code builds on a host for distro/tests/kernel/
 * pci_bus_number_test.cpp (define R5_PCI_BUS_WALK_HOST_TEST).
 */
#ifndef _R5_PCI_BUS_NUMBER_H
#define _R5_PCI_BUS_NUMBER_H


#include <r5_pci_bus_walk.h>

#ifdef R5_PCI_BUS_WALK_HOST_TEST
typedef uint16_t uint16;
#endif


// Configuration space of a type 1 header; the same numbers as <PCI.h>,
// repeated so that the host test builds without it.
#define R5_PCI_CFG_VENDOR_ID		0x00
#define R5_PCI_CFG_STATUS			0x06
#define R5_PCI_CFG_CLASS_SUB		0x0a
#define R5_PCI_CFG_CLASS_BASE		0x0b
#define R5_PCI_CFG_HEADER_TYPE		0x0e
#define R5_PCI_CFG_PRIMARY_BUS		0x18
#define R5_PCI_CFG_SUBORDINATE_BUS	0x1a
#define R5_PCI_CFG_SECONDARY_STATUS	0x1e
#define R5_PCI_CFG_BRIDGE_CONTROL	0x3e
#define R5_PCI_BRIDGE_MASTER_ABORT	0x0020

// Deeper than any real tree; keeps a broken one from using up the stack.
#define R5_PCI_BUS_NUMBER_MAX_DEPTH	16


typedef struct r5_pci_bus_number_ops {
	void*		cookie;
	int			max_devices;
		// devices per bus (32)
	unsigned	hotplug_bus_size;
		// Linux pci_hotplug_bus_size; Linux's default is 1

	uint32		(*read)(void* cookie, uint8 bus, uint8 device,
					uint8 function, uint16 offset, uint8 size);
	void		(*write)(void* cookie, uint8 bus, uint8 device,
					uint8 function, uint16 offset, uint8 size, uint32 value);
	bool		(*is_hotplug_bridge)(void* cookie, uint8 bus, uint8 device,
					uint8 function);
		// PCIe slot capabilities: Hot-Plug Capable (Linux
		// set_pcie_hotplug_bridge())
	void		(*log)(void* cookie, const char* format, ...);
	void		(*wait_for_link)(void* cookie, uint8 bus, uint8 device,
					uint8 function);
		// optional: called on a bridge that just got numbers, before the
		// bus behind it is scanned

	// Filled in by r5_pci_number_buses():
	r5_pci_bus_set	walked;
		// every bus scanned
	r5_pci_bus_set	assigned;
		// the secondary buses given out
	uint32		numbered;
		// how many bridges got numbers
	uint32		left;
		// bridges that needed numbers and did not get them
} r5_pci_bus_number_ops;


/*!	Whether the bridge on \a bus needs numbers from R5: the cases
	<r5_pci_bus_walk.h> does not walk, apart from "already walked".
*/
static inline const char*
r5_pci_bridge_needs_numbers(uint8 bus, uint8 secondary, uint8 subordinate)
{
	const char* problem = r5_pci_secondary_bus_problem(bus, secondary, NULL);
	if (problem != NULL)
		return problem;
	if (secondary != 0xff && subordinate < secondary)
		return "subordinate bus below the secondary bus";
	return NULL;
}


//!	Primary, secondary and subordinate bus, as config space holds them now.
static inline uint32
r5_pci_read_buses(r5_pci_bus_number_ops* ops, uint8 bus, uint8 device,
	uint8 function)
{
	return ops->read(ops->cookie, bus, device, function,
		R5_PCI_CFG_PRIMARY_BUS, 4) & 0xffffff;
}


//!	One line per bridge: its numbers before and as read back after.
static inline void
r5_pci_log_buses(r5_pci_bus_number_ops* ops, uint8 bus, uint8 device,
	uint8 function, uint32 before, const char* what)
{
	uint32 after = r5_pci_read_buses(ops, bus, device, function);
	ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: before %02x/%02x/"
		"%02x, read back %02x/%02x/%02x (primary/secondary/subordinate): "
		"%s\n", bus, device, function, before & 0xff, (before >> 8) & 0xff,
		(before >> 16) & 0xff, after & 0xff, (after >> 8) & 0xff,
		(after >> 16) & 0xff, what);
}


static inline unsigned r5_pci_number_child_bus(r5_pci_bus_number_ops* ops,
	uint8 bus, unsigned end, unsigned available, bool selfHotplug,
	bool rootBus, int depth);


//!	Linux pci_scan_bridge_extend(), with the limits named at the top.
static inline unsigned
r5_pci_number_bridge(r5_pci_bus_number_ops* ops, uint8 bus, uint8 device,
	uint8 function, unsigned max, unsigned available, int pass,
	unsigned end, bool rootBus, int depth)
{
	uint32 buses = ops->read(ops->cookie, bus, device, function,
		R5_PCI_CFG_PRIMARY_BUS, 4);
	uint8 secondary = (buses >> 8) & 0xff;
	uint8 subordinate = (buses >> 16) & 0xff;

	const char* problem = r5_pci_bridge_needs_numbers(bus, secondary,
		subordinate);
	if (problem == NULL) {
		// numbered by the firmware: pass 0 walks it, pass 1 leaves it
		if (pass != 0)
			return max;
		if (secondary == 0xff) {
			// inactive; the other walks leave it alone too
			r5_pci_log_buses(ops, bus, device, function, buses,
				"inactive, left as it is");
			return max;
		}
		r5_pci_log_buses(ops, bus, device, function, buses,
			"numbered by the firmware, kept");
		if (r5_pci_bus_set_contains(&ops->walked, secondary)) {
			ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: secondary "
				"bus %02x already walked, not walking it again\n", bus, device,
				function, secondary);
			return max;
		}
		unsigned childAvailable = subordinate > secondary
			? (unsigned)(subordinate - secondary) : 0;
		unsigned childEnd = subordinate >= secondary ? subordinate : secondary;
		unsigned childMax = r5_pci_number_child_bus(ops, secondary, childEnd,
			childAvailable, ops->is_hotplug_bridge(ops->cookie, bus, device,
				function), false, depth + 1);
		if (childMax > subordinate) {
			ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: subordinate "
				"%02x, but buses up to %02x below it\n", bus, device, function,
				subordinate, childMax);
		}
		if (subordinate > max)
			max = subordinate;
		return max;
	}

	if (rootBus) {
		if (pass == 0) {
			ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: %s, on the "
				"root bus: left as it is\n", bus, device, function, problem);
			r5_pci_log_buses(ops, bus, device, function, buses,
				"on the root bus, left as it is");
			ops->left++;
		}
		return max;
	}

	if (pass == 0) {
		// Linux: a bridge with numbers that make no sense forwards nothing
		// while the second pass hands out numbers
		if (secondary != 0 || subordinate != 0) {
			ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: %s "
				"(buses %02x-%02x), cleared until it gets new numbers\n", bus,
				device, function, problem, secondary, subordinate);
			ops->write(ops->cookie, bus, device, function,
				R5_PCI_CFG_PRIMARY_BUS, 4, buses & ~(uint32)0xffffff);
			r5_pci_log_buses(ops, bus, device, function, buses,
				"cleared until pass 1");
		}
		return max;
	}

	uint16 bridgeControl = ops->read(ops->cookie, bus, device, function,
		R5_PCI_CFG_BRIDGE_CONTROL, 2);
	ops->write(ops->cookie, bus, device, function, R5_PCI_CFG_BRIDGE_CONTROL,
		2, bridgeControl & ~R5_PCI_BRIDGE_MASTER_ABORT);
	ops->write(ops->cookie, bus, device, function, R5_PCI_CFG_STATUS, 2,
		0xffff);

	// as pass 0 left them; a bridge pass 0 cleared logged its old numbers
	uint32 before = buses & 0xffffff;
	if (end > 0xfe)
		end = 0xfe;
	unsigned next = max + 1;
	if (next > end || next >= 0xff
		|| r5_pci_bus_set_contains(&ops->walked, next)) {
		ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: %s, and no "
			"free bus number for it (next %02x, range ends at %02x)\n", bus,
			device, function, problem, next, end);
		r5_pci_log_buses(ops, bus, device, function, before,
			"no free bus number");
		ops->left++;
	} else if (depth >= R5_PCI_BUS_NUMBER_MAX_DEPTH) {
		ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: %s, and the "
			"tree is too deep\n", bus, device, function, problem);
		ops->left++;
	} else {
		// primary, secondary and the parent's end as the temporary
		// subordinate, in one write; the latency timer byte stays
		uint32 newBuses = (buses & 0xff000000) | (uint32)bus
			| ((uint32)next << 8) | ((uint32)end << 16);
		ops->write(ops->cookie, bus, device, function, R5_PCI_CFG_PRIMARY_BUS,
			4, newBuses);
		uint32 readBack = r5_pci_read_buses(ops, bus, device, function);
		if (readBack != (newBuses & 0xffffff)) {
			// the bridge does not forward what we think it does: looking
			// below it would read some other bus, or nothing
			ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: %s, wrote "
				"%02x/%02x/%02x, but the write did not take\n", bus, device,
				function, problem, bus, next, end);
			r5_pci_log_buses(ops, bus, device, function, before,
				"write did not take, left without numbers");
			ops->left++;
		} else {
			max++;
			if (available > 0)
				available--;
			r5_pci_bus_set_add(&ops->assigned, (uint8)next);

			if (ops->wait_for_link != NULL)
				ops->wait_for_link(ops->cookie, bus, device, function);

			max = r5_pci_number_child_bus(ops, (uint8)next, end, available,
				ops->is_hotplug_bridge(ops->cookie, bus, device, function),
				false, depth + 1);

			ops->write(ops->cookie, bus, device, function,
				R5_PCI_CFG_SUBORDINATE_BUS, 1, max);
			ops->numbered++;
			ops->log(ops->cookie, "PCI: bus numbers: %02x:%02x.%x: %s, now "
				"buses %02x-%02x\n", bus, device, function, problem, next,
				max);
			uint32 after = r5_pci_read_buses(ops, bus, device, function);
			r5_pci_log_buses(ops, bus, device, function, before,
				((after >> 16) & 0xff) == max ? "numbered by R5"
					: "numbered by R5, but the subordinate did not take");
		}
	}

	ops->write(ops->cookie, bus, device, function,
		R5_PCI_CFG_SECONDARY_STATUS, 2, 0xffff);
	ops->write(ops->cookie, bus, device, function, R5_PCI_CFG_BRIDGE_CONTROL,
		2, bridgeControl);
	return max;
}


static inline bool
r5_pci_is_bridge(r5_pci_bus_number_ops* ops, uint8 bus, uint8 device,
	uint8 function)
{
	return ops->read(ops->cookie, bus, device, function,
			R5_PCI_CFG_CLASS_BASE, 1) == 0x06
		&& ops->read(ops->cookie, bus, device, function,
			R5_PCI_CFG_CLASS_SUB, 1) == 0x04
		&& (ops->read(ops->cookie, bus, device, function,
			R5_PCI_CFG_HEADER_TYPE, 1) & 0x7f) == 1;
}


//!	Linux pci_scan_child_bus_extend(), for the bridges on \a bus.
static inline unsigned
r5_pci_number_child_bus(r5_pci_bus_number_ops* ops, uint8 bus, unsigned end,
	unsigned available, bool selfHotplug, bool rootBus, int depth)
{
	unsigned start = bus;
	unsigned max = start;
	unsigned used = 0;
	if (end > 0xfe)
		end = 0xfe;
	r5_pci_bus_set_add(&ops->walked, bus);
	if (depth > R5_PCI_BUS_NUMBER_MAX_DEPTH) {
		ops->log(ops->cookie, "PCI: bus numbers: bus %02x: the tree is too "
			"deep, not looking below it\n", bus);
		return max;
	}

	// the bridges on this bus, as device << 3 | function
	uint8 bridges[256];
	int bridgeCount = 0;
	unsigned hotplugBridges = 0;
	unsigned normalBridges = 0;
	for (int device = 0; device < ops->max_devices && device < 32; device++) {
		if (ops->read(ops->cookie, bus, device, 0, R5_PCI_CFG_VENDOR_ID, 2)
				== 0xffff) {
			continue;
		}
		int functions = (ops->read(ops->cookie, bus, device, 0,
			R5_PCI_CFG_HEADER_TYPE, 1) & 0x80) != 0 ? 8 : 1;
		for (int function = 0; function < functions; function++) {
			if (ops->read(ops->cookie, bus, device, function,
					R5_PCI_CFG_VENDOR_ID, 2) == 0xffff
				|| !r5_pci_is_bridge(ops, bus, device, function)) {
				continue;
			}
			bridges[bridgeCount++] = (uint8)(device << 3 | function);
			if (ops->is_hotplug_bridge(ops->cookie, bus, device, function))
				hotplugBridges++;
			else
				normalBridges++;
		}
	}

	// pass 0: the bridges the firmware numbered; one bus is counted for
	// each bridge, so pass 1 does not hand out too many
	for (int i = 0; i < bridgeCount; i++) {
		unsigned before = max;
		max = r5_pci_number_bridge(ops, bus, bridges[i] >> 3, bridges[i] & 7,
			max, 0, 0, end, rootBus, depth);
		used++;
		if (max - before > 1)
			used += max - before - 1;
	}

	// pass 1: the bridges that need numbers
	for (int i = 0; i < bridgeCount; i++) {
		uint8 device = bridges[i] >> 3;
		uint8 function = bridges[i] & 7;
		unsigned buses = 0;
		if (hotplugBridges == 0 && normalBridges == 1) {
			// only one bridge here (an upstream port): it gets them all
			buses = available;
		} else if (ops->is_hotplug_bridge(ops->cookie, bus, device,
				function)) {
			// as Linux, unsigned: when more buses are used than are
			// available, the difference wraps and does not limit
			buses = available / hotplugBridges;
			unsigned left = available - used + 1;
			if (buses > left)
				buses = left;
		}

		unsigned before = max;
		max = r5_pci_number_bridge(ops, bus, device, function, before, buses,
			1, end, rootBus, depth);
		if (max - before > 1)
			used += max - before - 1;
	}

	// a hot plug bridge keeps room for what may be plugged in later
	if (selfHotplug) {
		unsigned want = ops->hotplug_bus_size > 0
			? ops->hotplug_bus_size - 1 : 0;
		if (available > want)
			want = available;
		if (max - start < want) {
			max = start + want;
			if (max > end)
				max = end;
		}
	}

	return max;
}


/*!	Gives numbers to the bridges below \a rootBus that the firmware left
	unassigned. Writes nothing when every bridge has sensible numbers.
	Returns how many bridges got numbers.
*/
static inline uint32
r5_pci_number_buses(r5_pci_bus_number_ops* ops, uint8 rootBus)
{
	r5_pci_bus_set_clear(&ops->walked);
	r5_pci_bus_set_clear(&ops->assigned);
	ops->numbered = 0;
	ops->left = 0;

	// Pass 0 of each bus runs before its pass 1, so a new number is above
	// the ranges of every firmware-numbered bridge on the same bus, and
	// inside the range of the parent bridge.
	r5_pci_number_child_bus(ops, rootBus, 0xff, 0, false, true, 0);
	return ops->numbered;
}


#endif	// _R5_PCI_BUS_NUMBER_H
