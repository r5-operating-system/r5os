/*
 * Copyright 2003-2008, Marcus Overhagen. All rights reserved.
 * Copyright 2005-2008, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 */


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * The R5 change in this file is the SPDX snippet. Copyright 2026 R5OS
 * Contributors. The Haiku copyright and the license above still cover the
 * original work. The snippet is MIT. Segment 0 still uses
 * virtual bus numbers equal to the firmware bus numbers.
 */
// SPDX-SnippetEnd


#include <debug.h>
#include <string.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdio.h>
// SPDX-SnippetEnd
#include <KernelExport.h>
#include <util/kernel_cpp.h>
#include <util/AutoLock.h>

#define __HAIKU_PCI_BUS_MANAGER_TESTING 1
#include <PCI.h>
#include <arch/generic/msi.h>
#if defined(__i386__) || defined(__x86_64__)
#include <arch/x86/msi.h>
#include "../../busses/pci/x86/PCI_x86.h"
#endif

#include "pci_fixup.h"
#include "pci_info.h"
#include "pci_private.h"
#include "pci.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ACPI.h>
#include <r5_sleep.h>
#include <r5_sleep_power.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <r5_pci_bus_walk.h>


// The buses one walk of _FixupDevices() and of _DiscoverBus() has been on,
// so an unassigned bridge cannot start the walk over (#5261,
// <r5_pci_bus_walk.h>). The walks run one at a time, at start.
static r5_pci_bus_set sFixupBuses;
static r5_pci_bus_set sDiscoverBuses;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
#include <stdarg.h>

#include <r5_pci_bus_number.h>


// Bus numbers for the bridges the firmware left unassigned (#5274,
// <r5_pci_bus_number.h>), and windows for the bridges in front of them
// (r5_assign_new_windows() below). sNewBuses holds the secondary buses that
// got numbers on this start, for one domain at a time.
static r5_pci_bus_set sNewBuses;
static uint32 sNewBridges;


struct r5_bus_number_cookie {
	PCI*	pci;
	uint8	domain;
};


static uint32
r5_bus_number_read(void* _cookie, uint8 bus, uint8 device, uint8 function,
	uint16 offset, uint8 size)
{
	r5_bus_number_cookie* cookie = (r5_bus_number_cookie*)_cookie;
	uint32 value = cookie->pci->ReadConfig(cookie->domain, bus, device,
		function, offset, size);
	if (size == 1)
		return value & 0xff;
	if (size == 2)
		return value & 0xffff;
	return value;
}


/*!	Straight to the controller. PCI::WriteConfig(domain, bus, ...) looks the
	device up in the PCI tree first, and this runs before _DiscoverBus() has
	built it: every write failed with B_DEVICE_NOT_FOUND, without a word,
	on the 13 Dec 2026 boot (#5274).
*/
static void
r5_bus_number_write(void* _cookie, uint8 bus, uint8 device, uint8 function,
	uint16 offset, uint8 size, uint32 value)
{
	r5_bus_number_cookie* cookie = (r5_bus_number_cookie*)_cookie;
	domain_data* data = cookie->pci->_GetDomainData(cookie->domain);
	status_t status = B_ERROR;
	if (data != NULL && data->controller != NULL
		&& data->controller->write_pci_config != NULL) {
		status = data->controller->write_pci_config(data->controller_cookie,
			bus, device, function, offset, size, value);
	}
	if (status != B_OK) {
		dprintf("PCI: bus numbers: writing %#x (%u bytes) at %#x of "
			"%02x:%02x.%x failed: %s\n", value, size, offset, bus, device,
			function, strerror(status));
	}
}


/*!	A PCIe root port, downstream port or PCIe-to-PCI bridge with a slot
	that can hot plug (Linux set_pcie_hotplug_bridge() and
	pcie_cap_has_sltctl()).
*/
static bool
r5_is_hotplug_bridge(PCI* pci, uint8 domain, uint8 bus, uint8 device,
	uint8 function)
{
	uint8 capability;
	if (pci->FindCapability(domain, bus, device, function, PCI_cap_id_pcie,
			&capability) != B_OK) {
		return false;
	}
	uint16 flags = pci->ReadConfig(domain, bus, device, function,
		capability + 0x02, 2);
	uint8 type = (flags >> 4) & 0xf;
	if (type != 0x4 && type != 0x6 && type != 0x8)
		return false;
	if ((flags & (1 << 8)) == 0)
		return false;
	uint32 slot = pci->ReadConfig(domain, bus, device, function,
		capability + 0x14, 4);
	return (slot & (1 << 6)) != 0;
}


static bool
r5_bus_number_is_hotplug(void* _cookie, uint8 bus, uint8 device,
	uint8 function)
{
	r5_bus_number_cookie* cookie = (r5_bus_number_cookie*)_cookie;
	return r5_is_hotplug_bridge(cookie->pci, cookie->domain, bus, device,
		function);
}


/*!	Linux brings up a hot plug slot's link before it scans behind the port
	(pciehp_check_link_status(), pcie_wait_for_link_delay(): up to 1 s for
	Data Link Layer Link Active, then 100 ms, PCIe r6.0 6.6.1). R5 has no hot
	plug driver that would find the device later, so a downstream or root
	port that got numbers from R5 gets the same wait here. A slot that says
	nothing is plugged in, or a port that cannot report its link, is not
	waited for.
*/
static void
r5_bus_number_wait_for_link(void* _cookie, uint8 bus, uint8 device,
	uint8 function)
{
	r5_bus_number_cookie* cookie = (r5_bus_number_cookie*)_cookie;
	PCI* pci = cookie->pci;
	uint8 domain = cookie->domain;

	uint8 capability;
	if (pci->FindCapability(domain, bus, device, function, PCI_cap_id_pcie,
			&capability) != B_OK) {
		return;
	}
	uint16 flags = pci->ReadConfig(domain, bus, device, function,
		capability + 0x02, 2);
	uint8 type = (flags >> 4) & 0xf;
	if (type != 0x4 && type != 0x6)
		return;

	uint32 linkCapabilities = pci->ReadConfig(domain, bus, device, function,
		capability + 0x0c, 4);
	uint16 linkStatus = pci->ReadConfig(domain, bus, device, function,
		capability + 0x12, 2);
	bool slot = (flags & (1 << 8)) != 0;
	uint16 slotStatus = slot ? pci->ReadConfig(domain, bus, device, function,
		capability + 0x1a, 2) : 0;
	bool reporting = (linkCapabilities & (1 << 20)) != 0;
	bool active = (linkStatus & (1 << 13)) != 0;
	bool present = !slot || (slotStatus & (1 << 6)) != 0;

	dprintf("PCI: bus numbers: %02x:%02x.%x: link status %#06x, link "
		"active reporting %d, slot %d, presence %d\n", bus, device, function,
		linkStatus, reporting, slot, (slotStatus >> 6) & 1);
	if (!reporting || active || !present)
		return;

	bigtime_t start = system_time();
	while (system_time() - start < 1000000) {
		snooze(10000);
		linkStatus = pci->ReadConfig(domain, bus, device, function,
			capability + 0x12, 2);
		if ((linkStatus & (1 << 13)) != 0)
			break;
	}
	if ((linkStatus & (1 << 13)) == 0) {
		dprintf("PCI: bus numbers: %02x:%02x.%x: link not up after 1 s\n",
			bus, device, function);
		return;
	}
	snooze(100000);
	dprintf("PCI: bus numbers: %02x:%02x.%x: link up after %" B_PRId64
		" ms\n", bus, device, function, (system_time() - start) / 1000);
}


static void
r5_bus_number_log(void* /*cookie*/, const char* format, ...)
{
	va_list args;
	va_start(args, format);
	dvprintf(format, args);
	va_end(args);
}


//!	Runs before the first walk of the domain's tree.
static void
r5_number_bridges(PCI* pci, uint8 domain)
{
	r5_pci_bus_set_clear(&sNewBuses);
	sNewBridges = 0;

	domain_data* data = pci->_GetDomainData(domain);
	if (data == NULL || data->max_bus_devices <= 0)
		return;

	r5_bus_number_cookie cookie = { pci, domain };
	r5_pci_bus_number_ops ops = {};
	ops.cookie = &cookie;
	ops.max_devices = data->max_bus_devices;
	ops.hotplug_bus_size = 1;
		// Linux's default (pci=hpbussize=); see the #5274 notes
	ops.read = r5_bus_number_read;
	ops.write = r5_bus_number_write;
	ops.is_hotplug_bridge = r5_bus_number_is_hotplug;
	ops.log = r5_bus_number_log;
	ops.wait_for_link = r5_bus_number_wait_for_link;

	sNewBridges = r5_pci_number_buses(&ops, 0);
	sNewBuses = ops.assigned;
	if (sNewBridges > 0 || ops.left > 0) {
		dprintf("PCI: dom %u: %" B_PRIu32 " bridges got bus numbers, %"
			B_PRIu32 " are left without\n", domain, sNewBridges, ops.left);
	}
}
#endif	// x86
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
/*
 * Windows and BARs below the bridges that got bus numbers above. The
 * firmware never reached those buses, so it set up nothing there. Taken from
 * air/OS pci_hotplug.cpp by jmgasper (e029b90633 and c12e6f6975):
 * _HotplugSizeBus(), program_bridge_window() and _HotplugAssignBus(). Every
 * bridge window is a power of two, so allocated largest first, the items
 * of a bus pack without gaps.
 *
 * R5 changes: plain functions instead of PCI members, so pci.h stays
 * Haiku's, and the window sizes are worked out again where they are needed
 * instead of kept in PCIDev. The topmost new bridge takes its windows from
 * its parent's (the firmware-numbered root port); when they do not fit with
 * the room kept for hot plug, they are tried once more without it, as Linux
 * leaves out the optional hot plug sizes when they do not fit. The room is
 * Linux's default (pci_hotplug_mmio_size and pci_hotplug_mmio_pref_size, 2
 * MB, air/OS's HOTPLUG_MEMORY_SLACK; pci_hotplug_io_size, 256 bytes). A
 * prefetchable window is 64-bit only when the bridge says it can be.
 */

#define R5_WINDOW_MB				((uint64)1024 * 1024)
#define R5_HOTPLUG_MEMORY_SLACK		(2 * R5_WINDOW_MB)
#define R5_HOTPLUG_IO_SLACK			((uint64)256)


struct r5_bus_needs {
	uint64	memory;
	uint64	prefetchable;
	uint64	io;
};


static uint64
r5_round_up_power_of_two(uint64 value)
{
	if (value == 0)
		return 0;
	if (value > ((uint64)1 << 63)) {
		// no power of two holds it; 0 is "no window" to the callers
		dprintf("PCI: new bridge: %#" B_PRIx64 " bytes is more than any "
			"window can hold\n", value);
		return 0;
	}
	uint64 result = 1;
	while (result < value)
		result <<= 1;
	return result;
}


static uint64
r5_round_up(uint64 value, uint64 alignment)
{
	return (value + alignment - 1) / alignment * alignment;
}


static bool
r5_is_pci_bridge(PCIDev* dev)
{
	return dev->info.class_base == PCI_bridge
		&& dev->info.class_sub == PCI_pci
		&& (dev->info.header_type & PCI_header_type_mask)
			== PCI_header_type_PCI_to_PCI_bridge;
}


static void r5_size_bus(PCI* pci, PCIBus* bus, r5_bus_needs& needs,
	bool slack);


//!	The three windows (memory, prefetchable, I/O) \a bridge needs.
static void
r5_bridge_window_sizes(PCI* pci, PCIDev* bridge, bool slack, uint64 sizes[3])
{
	r5_bus_needs child;
	r5_size_bus(pci, bridge->child, child, slack);
	if (slack && r5_is_hotplug_bridge(pci, bridge->domain, bridge->bus,
			bridge->device, bridge->function)) {
		child.memory = max_c(child.memory, R5_HOTPLUG_MEMORY_SLACK);
		child.prefetchable = max_c(child.prefetchable,
			R5_HOTPLUG_MEMORY_SLACK);
		child.io = max_c(child.io, R5_HOTPLUG_IO_SLACK);
	}
	sizes[0] = child.memory != 0
		? r5_round_up_power_of_two(r5_round_up(child.memory, R5_WINDOW_MB))
		: 0;
	sizes[1] = child.prefetchable != 0
		? r5_round_up_power_of_two(
			r5_round_up(child.prefetchable, R5_WINDOW_MB))
		: 0;
	sizes[2] = child.io != 0
		? r5_round_up_power_of_two(r5_round_up(child.io, 4096)) : 0;
}


//!	What the devices on \a bus need of each kind of address space.
static void
r5_size_bus(PCI* pci, PCIBus* bus, r5_bus_needs& needs, bool slack)
{
	needs.memory = needs.prefetchable = needs.io = 0;

	for (PCIDev* dev = bus->child; dev != NULL; dev = dev->next) {
		if (dev->child != NULL) {
			uint64 sizes[3];
			r5_bridge_window_sizes(pci, dev, slack, sizes);
			needs.memory += sizes[0];
			needs.prefetchable += sizes[1];
			needs.io += sizes[2];
			continue;
		}

		for (int i = 0, next = 1; i < 6; i = next, next++) {
			uint32 flags = dev->info.u.h0.base_register_flags[i];
			uint64 size = dev->info.u.h0.base_register_sizes[i];
			// a 64-bit memory BAR uses the next one too; BAR 5 has none
			if (i < 5 && (flags & PCI_address_space) == 0
				&& (flags & PCI_address_type) == PCI_address_type_64) {
				size |= (uint64)dev->info.u.h0.base_register_sizes[i + 1] << 32;
				next++;
			}
			if (size == 0)
				continue;
			if ((flags & PCI_address_space) != 0)
				needs.io += size;
			else if ((flags & PCI_address_prefetchable) != 0)
				needs.prefetchable += size;
			else
				needs.memory += size;
		}
	}
}


//!	The flags to allocate window \a index of \a bridge with.
static uint8
r5_window_flags(PCI* pci, PCIDev* bridge, int index)
{
	switch (index) {
		case 0:
			return 0;
		case 1:
		{
			// the low four bits of the base: 1 means 64-bit addresses
			uint16 base = pci->ReadConfig(bridge,
				PCI_prefetchable_memory_base, 2);
			return PCI_address_prefetchable
				| ((base & 0xf) == 1 ? PCI_address_type_64 : 0);
		}
		default:
			return PCI_address_space;
	}
}


static void
r5_program_bridge_window(PCI* pci, PCIDev* dev, int index,
	const pci_resource_range* range)
{
	switch (index) {
		case 0:
			if (range == NULL) {
				pci->WriteConfig(dev, PCI_memory_base, 2, 0xfff0);
				pci->WriteConfig(dev, PCI_memory_limit, 2, 0);
			} else {
				uint64 end = range->pci_address + range->size - 1;
				pci->WriteConfig(dev, PCI_memory_base, 2,
					(range->pci_address >> 16) & 0xfff0);
				pci->WriteConfig(dev, PCI_memory_limit, 2,
					(end >> 16) & 0xfff0);
			}
			break;
		case 1:
			if (range == NULL) {
				pci->WriteConfig(dev, PCI_prefetchable_memory_base, 2, 0xfff0);
				pci->WriteConfig(dev, PCI_prefetchable_memory_limit, 2, 0);
				pci->WriteConfig(dev, PCI_prefetchable_memory_base_upper32, 4,
					0);
				pci->WriteConfig(dev, PCI_prefetchable_memory_limit_upper32, 4,
					0);
			} else {
				uint64 end = range->pci_address + range->size - 1;
				pci->WriteConfig(dev, PCI_prefetchable_memory_base_upper32, 4,
					range->pci_address >> 32);
				pci->WriteConfig(dev, PCI_prefetchable_memory_limit_upper32, 4,
					end >> 32);
				pci->WriteConfig(dev, PCI_prefetchable_memory_base, 2,
					(range->pci_address >> 16) & 0xfff0);
				pci->WriteConfig(dev, PCI_prefetchable_memory_limit, 2,
					(end >> 16) & 0xfff0);
			}
			break;
		case 2:
			if (range == NULL) {
				pci->WriteConfig(dev, PCI_io_base, 1, 0xf0);
				pci->WriteConfig(dev, PCI_io_limit, 1, 0);
				pci->WriteConfig(dev, PCI_io_base_upper16, 2, 0);
				pci->WriteConfig(dev, PCI_io_limit_upper16, 2, 0);
			} else {
				uint64 end = range->pci_address + range->size - 1;
				pci->WriteConfig(dev, PCI_io_base_upper16, 2,
					range->pci_address >> 16);
				pci->WriteConfig(dev, PCI_io_limit_upper16, 2, end >> 16);
				pci->WriteConfig(dev, PCI_io_base, 1,
					(range->pci_address >> 8) & 0xf0);
				pci->WriteConfig(dev, PCI_io_limit, 1, (end >> 8) & 0xf0);
			}
			break;
	}
}


/*!	Window \a index of \a dev is \a range from now on: program it and hand
	the range to the bus behind it.
*/
static void
r5_use_bridge_window(PCI* pci, PCIDev* dev, int index,
	const pci_resource_range& range)
{
	r5_program_bridge_window(pci, dev, index, &range);
	PCIResourceWindow& childWindow = index == 2 ? dev->child->io_window
		: dev->child->memory_window;
	// keep the prefetchable window apart from the other one, so that the
	// devices below get the kind of memory they asked for
	pci_resource_range childRange = range;
	if (index == 1) {
		childRange.address_type
			|= PCI_address_prefetchable | PCI_address_type_64;
	} else if (index == 0)
		childRange.address_type &= ~PCI_address_prefetchable;
	childWindow.FreeResource(childRange);
	dprintf("PCI: new bridge %02x:%02x.%x: window %d at %#" B_PRIx64 ", %#"
		B_PRIx64 " bytes\n", dev->bus, dev->device, dev->function, index,
		(uint64)range.pci_address, (uint64)range.size);
}


struct r5_window_item {
	PCIDev*	dev;
	int		index;
		// BAR, or for bridges 0 memory, 1 prefetchable, 2 I/O window
	bool	window;
	uint64	size;
	uint8	flags;
};


//!	Windows of the bridges and BARs of the devices on \a bus, and below.
static status_t
r5_assign_bus(PCI* pci, PCIBus* bus, bool slack)
{
	r5_window_item items[64];
	int count = 0;
	status_t result = B_OK;

	for (PCIDev* dev = bus->child; dev != NULL; dev = dev->next) {
		if (dev->child != NULL) {
			uint64 sizes[3];
			r5_bridge_window_sizes(pci, dev, slack, sizes);
			for (int i = 0; i < 3; i++) {
				r5_program_bridge_window(pci, dev, i, NULL);
				if (sizes[i] == 0)
					continue;
				if (count == 64) {
					result = B_NO_MEMORY;
					break;
				}
				items[count++] = { dev, i, true, sizes[i],
					r5_window_flags(pci, dev, i) };
			}
			continue;
		}

		for (int i = 0, next = 1; i < 6; i = next, next++) {
			uint32 flags = dev->info.u.h0.base_register_flags[i];
			uint64 size = dev->info.u.h0.base_register_sizes[i];
			// a 64-bit memory BAR uses the next one too; BAR 5 has none
			if (i < 5 && (flags & PCI_address_space) == 0
				&& (flags & PCI_address_type) == PCI_address_type_64) {
				size |= (uint64)dev->info.u.h0.base_register_sizes[i + 1] << 32;
				next++;
			}
			if (size == 0 || dev->bar[i].type != 0)
				continue;
			if (count == 64) {
				result = B_NO_MEMORY;
				break;
			}
			items[count++] = { dev, i, false, size, (uint8)(flags
				& (PCI_address_prefetchable | PCI_address_type_64
					| PCI_address_space)) };
		}
	}

	// largest first
	for (int i = 1; i < count; i++) {
		r5_window_item item = items[i];
		int j = i - 1;
		while (j >= 0 && items[j].size < item.size) {
			items[j + 1] = items[j];
			j--;
		}
		items[j + 1] = item;
	}

	for (int i = 0; i < count; i++) {
		r5_window_item& item = items[i];
		bool io = (item.flags & PCI_address_space) != 0;
		PCIResourceWindow& window = io ? bus->io_window : bus->memory_window;
		uint64 alignment = item.window ? (io ? (uint64)4096 : R5_WINDOW_MB)
			: item.size;
		alignment = max_c(alignment, item.size);

		pci_resource_range range = {};
		if (window.AllocateResource(item.size, alignment, range, item.flags)
				!= B_OK) {
			dprintf("PCI: new bridge: no room for %s %d of %02x:%02x.%x (%#"
				B_PRIx64 " bytes)\n", item.window ? "window" : "BAR",
				item.index, item.dev->bus, item.dev->device,
				item.dev->function, item.size);
			result = B_NO_MEMORY;
			continue;
		}

		PCIDev* dev = item.dev;
		if (item.window) {
			r5_use_bridge_window(pci, dev, item.index, range);
		} else {
			dev->bar[item.index] = range;
			pci->WriteConfig(dev, PCI_base_registers + item.index * 4, 4,
				(uint32)range.pci_address);
			if ((item.flags & PCI_address_type) == PCI_address_type_64) {
				pci->WriteConfig(dev, PCI_base_registers
					+ (item.index + 1) * 4, 4,
					(uint32)((uint64)range.pci_address >> 32));
			}
			dprintf("PCI: Assigned BAR %d of %02x:%02x.%u address %#"
				B_PRIx64 ", %#" B_PRIx64 " bytes\n", item.index, dev->bus,
				dev->device, dev->function, (uint64)range.pci_address,
				item.size);
		}
	}

	// the bridges decode their windows; the devices below wait for their
	// drivers
	for (PCIDev* dev = bus->child; dev != NULL; dev = dev->next) {
		if (dev->child == NULL)
			continue;
		uint16 command = pci->ReadConfig(dev, PCI_command, 2);
		command |= PCI_command_memory | PCI_command_master;
		uint64 sizes[3];
		r5_bridge_window_sizes(pci, dev, slack, sizes);
		if (sizes[2] != 0)
			command |= PCI_command_io;
		pci->WriteConfig(dev, PCI_command, 2, command);
		if (r5_assign_bus(pci, dev->child, slack) != B_OK)
			result = B_NO_MEMORY;
	}

	return result;
}


/*!	Whether window \a index of \a bridge was left by the firmware. A base
	of 0 is the value after reset, never a real window.
*/
static bool
r5_firmware_window(PCIDev* bridge, int index)
{
	pci_info& info = bridge->info;
	switch (index) {
		case 0:
			return (info.u.h1.memory_base & 0xfff0) != 0
				&& (info.u.h1.memory_limit & 0xfff0)
					>= (info.u.h1.memory_base & 0xfff0);
		case 1:
		{
			uint64 base = ((uint64)info.u.h1.prefetchable_memory_base & 0xfff0)
				<< 16
				| (uint64)info.u.h1.prefetchable_memory_base_upper32 << 32;
			uint64 limit = ((uint64)info.u.h1.prefetchable_memory_limit
					& 0xfff0) << 16
				| (uint64)info.u.h1.prefetchable_memory_limit_upper32 << 32;
			return base != 0 && limit >= base;
		}
		default:
		{
			uint32 base = ((uint32)info.u.h1.io_base & 0xf0) << 8
				| (uint32)info.u.h1.io_base_upper16 << 16;
			uint32 limit = ((uint32)info.u.h1.io_limit & 0xf0) << 8
				| (uint32)info.u.h1.io_limit_upper16 << 16;
			return base != 0 && limit >= base;
		}
	}
}


/*!	\a bridge is the topmost bridge that got new bus numbers: its windows
	come from its parent's, then everything below gets its share.
*/
static void
r5_assign_new_bridge(PCI* pci, PCIDev* bridge)
{
	PCIBus* parent = bridge->parent;
	for (int attempt = 0; attempt < 2; attempt++) {
		bool slack = attempt == 0;
		uint64 sizes[3];
		r5_bridge_window_sizes(pci, bridge, slack, sizes);

		pci_resource_range ranges[3] = {};
		bool fits = true;
		for (int i = 0; i < 3; i++) {
			if (sizes[i] == 0 || r5_firmware_window(bridge, i))
				continue;
			PCIResourceWindow& window = i == 2 ? parent->io_window
				: parent->memory_window;
			uint64 alignment = max_c(i == 2 ? (uint64)4096 : R5_WINDOW_MB,
				sizes[i]);
			if (window.AllocateResource(sizes[i], alignment, ranges[i],
					r5_window_flags(pci, bridge, i)) != B_OK) {
				dprintf("PCI: new bridge %02x:%02x.%x: no room for window %d "
					"(%#" B_PRIx64 " bytes%s) in the windows of the bridge "
					"in front of it\n", bridge->bus, bridge->device,
					bridge->function, i, sizes[i],
					slack ? ", with room for hot plug" : "");
				fits = false;
			}
		}

		if (!fits && slack) {
			// give back what fit, and try again without the room
			for (int i = 0; i < 3; i++) {
				if (ranges[i].size == 0)
					continue;
				PCIResourceWindow& window = i == 2 ? parent->io_window
					: parent->memory_window;
				window.FreeResource(ranges[i]);
			}
			continue;
		}

		for (int i = 0; i < 3; i++) {
			if (r5_firmware_window(bridge, i)) {
				dprintf("PCI: new bridge %02x:%02x.%x: window %d as the "
					"firmware left it\n", bridge->bus, bridge->device,
					bridge->function, i);
				continue;
			}
			if (ranges[i].size == 0)
				r5_program_bridge_window(pci, bridge, i, NULL);
			else
				r5_use_bridge_window(pci, bridge, i, ranges[i]);
		}

		uint16 command = pci->ReadConfig(bridge, PCI_command, 2);
		command |= PCI_command_memory | PCI_command_master;
		if (sizes[2] != 0)
			command |= PCI_command_io;
		pci->WriteConfig(bridge, PCI_command, 2, command);

		if (r5_assign_bus(pci, bridge->child, slack) != B_OK) {
			dprintf("PCI: new bridge %02x:%02x.%x: some devices behind it got "
				"no address space\n", bridge->bus, bridge->device,
				bridge->function);
		}
		return;
	}
}


//!	Runs after _ReserveBARs(), before _AssignBARs().
static void
r5_assign_new_windows(PCI* pci, PCIBus* bus)
{
	if (sNewBridges == 0)
		return;

	for (PCIDev* dev = bus->child; dev != NULL; dev = dev->next) {
		if (dev->child == NULL)
			continue;
		if (r5_is_pci_bridge(dev)
			&& r5_pci_bus_set_contains(&sNewBuses, dev->child->bus)) {
			// dev->child->bus is the number this start gave it; the
			// bridges below are handled with it
			r5_assign_new_bridge(pci, dev);
			continue;
		}
		r5_assign_new_windows(pci, dev->child);
	}
}
#endif	// x86
// SPDX-SnippetEnd


#define TRACE_CAP(x...) dprintf(x)
#define FLOW(x...)
//#define FLOW(x...) dprintf(x)


PCI *gPCI;

#if defined(__i386__) || defined(__x86_64__)
static spinlock sEarlyConfigAccessLock = B_SPINLOCK_INITIALIZER;
#endif


// #pragma mark bus manager exports


long
pci_get_nth_pci_info(long index, pci_info *outInfo)
{
	return gPCI->GetNthInfo(index, outInfo);
}


uint32
pci_read_config(uint8 virtualBus, uint8 device, uint8 function, uint16 offset,
	uint8 size)
{
#if defined(__i386__) || defined(__x86_64__)
	// On some x86 machines, ACPI initialization accesses PCI configuration space,
	// but PCI won't be initialized then, as ECAM depends on ACPI being initialized.
	// To break the circular dependency, access config space directly.
	if (gPCI->_GetDomainData(0) == NULL) {
		if (offset > 0xff)
			return (uint32)-1;

		InterruptsSpinLocker _(sEarlyConfigAccessLock);
		pci_write_io_32(PCI_MECH1_REQ_PORT,
			PCI_MECH1_REQ_DATA(virtualBus, device, function, offset));
		switch (size) {
			case 1:
				return pci_read_io_8(PCI_MECH1_DATA_PORT + (offset & 3));
			case 2:
				return pci_read_io_16(PCI_MECH1_DATA_PORT + (offset & 3));
			case 4:
				return pci_read_io_32(PCI_MECH1_DATA_PORT);
		}
		return (uint32)-1;
	}
#endif

	uint8 bus;
	uint8 domain;
	uint32 value;
	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return (uint32)-1;

	if (gPCI->ReadConfig(domain, bus, device, function, offset, size,
			&value) != B_OK)
		return (uint32)-1;

	return value;
}


void
pci_write_config(uint8 virtualBus, uint8 device, uint8 function, uint16 offset,
	uint8 size, uint32 value)
{
#if defined(__i386__) || defined(__x86_64__)
	if (gPCI->_GetDomainData(0) == NULL) {
		if (offset > 0xff)
			return;

		InterruptsSpinLocker _(sEarlyConfigAccessLock);
		pci_write_io_32(PCI_MECH1_REQ_PORT,
			PCI_MECH1_REQ_DATA(virtualBus, device, function, offset));
		switch (size) {
			case 1:
				pci_write_io_8(PCI_MECH1_DATA_PORT + (offset & 3), value);
				break;
			case 2:
				pci_write_io_16(PCI_MECH1_DATA_PORT + (offset & 3), value);
				break;
			case 4:
				pci_write_io_32(PCI_MECH1_DATA_PORT, value);
				break;
		}
		return;
	}
#endif

	uint8 bus;
	uint8 domain;
	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (offset == PCI_command)
		gPCI->NoteOldModuleUse(domain, bus, device, function);
	// SPDX-SnippetEnd
	gPCI->WriteConfig(domain, bus, device, function, offset, size, value);
}


phys_addr_t
pci_ram_address(phys_addr_t childAdr)
{
	phys_addr_t hostAdr = 0;
#if defined(__i386__) || defined(__x86_64__)
	hostAdr = childAdr;
#else
	uint8 domain;
	pci_resource_range range;
	if (gPCI->LookupRange(B_IO_MEMORY, childAdr, domain, range) >= B_OK)
		hostAdr = childAdr - range.pci_address + range.host_address;
#endif
	//dprintf("pci_ram_address(%#" B_PRIx64 ") -> %#" B_PRIx64 "\n", childAdr, hostAdr);
	return hostAdr;
}


status_t
pci_find_capability(uint8 virtualBus, uint8 device, uint8 function,
	uint8 capID, uint8 *offset)
{
	uint8 bus;
	uint8 domain;
	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return B_ERROR;

	return gPCI->FindCapability(domain, bus, device, function, capID, offset);
}


status_t
pci_find_extended_capability(uint8 virtualBus, uint8 device, uint8 function,
	uint16 capID, uint16 *offset)
{
	uint8 bus;
	uint8 domain;
	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return B_ERROR;

	return gPCI->FindExtendedCapability(domain, bus, device, function, capID,
		offset);
}


status_t
pci_reserve_device(uchar virtualBus, uchar device, uchar function,
	const char *driverName, void *nodeCookie)
{
	status_t status;
	uint8 bus;
	uint8 domain;
	TRACE(("pci_reserve_device(%d, %d, %d, %s)\n", virtualBus, device, function,
		driverName));

	/*
	 * we add 2 nodes to the PCI devices, one with constant attributes,
	 * so adding for another driver fails, and a subnode with the
	 * driver-provided informations.
	 */

	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return B_ERROR;

	//TRACE(("%s(%d [%d:%d], %d, %d, %s, %p)\n", __FUNCTION__, virtualBus,
	//	domain, bus, device, function, driverName, nodeCookie));

	device_attr matchThis[] = {
		// info about device
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "pci"}},

		// location on PCI bus
		{B_PCI_DEVICE_DOMAIN, B_UINT8_TYPE, {.ui8 = domain}},
		{B_PCI_DEVICE_BUS, B_UINT8_TYPE, {.ui8 = bus}},
		{B_PCI_DEVICE_DEVICE, B_UINT8_TYPE, {.ui8 = device}},
		{B_PCI_DEVICE_FUNCTION, B_UINT8_TYPE, {.ui8 = function}},
		{NULL}
	};
	device_attr legacyAttrs[] = {
		// info about device
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "legacy_driver"}},
		{B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = "Legacy Driver Reservation"}},
		{NULL}
	};
	device_attr drvAttrs[] = {
		// info about device
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "legacy_driver"}},
		{B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = driverName}},
		{"legacy_driver", B_STRING_TYPE, {.string = driverName}},
		{"legacy_driver_cookie", B_UINT64_TYPE, {.ui64 = (uint64)nodeCookie}},
		{NULL}
	};
	device_node *node, *legacy;

	status = B_DEVICE_NOT_FOUND;
	device_node *root_pci_node = gPCI->_GetDomainData(domain)->root_node;

	node = NULL;
	if (gDeviceManager->get_next_child_node(root_pci_node,
		matchThis, &node) < B_OK) {
		goto err1;
	}

	// common API for all legacy modules ?
	//status = legacy_driver_register(node, driverName, nodeCookie, PCI_LEGACY_DRIVER_MODULE_NAME);

	status = gDeviceManager->register_node(node, PCI_LEGACY_DRIVER_MODULE_NAME,
		legacyAttrs, NULL, &legacy);
	if (status < B_OK)
		goto err2;

	status = gDeviceManager->register_node(legacy, PCI_LEGACY_DRIVER_MODULE_NAME,
		drvAttrs, NULL, NULL);
	if (status < B_OK)
		goto err3;

	gDeviceManager->put_node(node);

	return B_OK;

err3:
	gDeviceManager->unregister_node(legacy);
err2:
	gDeviceManager->put_node(node);
err1:
	TRACE(("pci_reserve_device for driver %s failed: %s\n", driverName,
		strerror(status)));
	return status;
}


status_t
pci_unreserve_device(uchar virtualBus, uchar device, uchar function,
	const char *driverName, void *nodeCookie)
{
	status_t status;
	uint8 bus;
	uint8 domain;
	TRACE(("pci_unreserve_device(%d, %d, %d, %s)\n", virtualBus, device,
		function, driverName));

	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return B_ERROR;

	//TRACE(("%s(%d [%d:%d], %d, %d, %s, %p)\n", __FUNCTION__, virtualBus,
	//	domain, bus, device, function, driverName, nodeCookie));

	device_attr matchThis[] = {
		// info about device
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "pci"}},

		// location on PCI bus
		{B_PCI_DEVICE_DOMAIN, B_UINT8_TYPE, {.ui8 = domain}},
		{B_PCI_DEVICE_BUS, B_UINT8_TYPE, {.ui8 = bus}},
		{B_PCI_DEVICE_DEVICE, B_UINT8_TYPE, {.ui8 = device}},
		{B_PCI_DEVICE_FUNCTION, B_UINT8_TYPE, {.ui8 = function}},
		{NULL}
	};
	device_attr legacyAttrs[] = {
		// info about device
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "legacy_driver"}},
		{B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = "Legacy Driver Reservation"}},
		{NULL}
	};
	device_attr drvAttrs[] = {
		// info about device
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "legacy_driver"}},
		{"legacy_driver", B_STRING_TYPE, {.string = driverName}},
		{"legacy_driver_cookie", B_UINT64_TYPE, {.ui64 = (uint64)nodeCookie}},
		{NULL}
	};
	device_node *pci, *node, *legacy, *drv;

	status = B_DEVICE_NOT_FOUND;

	pci = gPCI->_GetDomainData(domain)->root_node;

	node = NULL;
	if (gDeviceManager->get_next_child_node(pci, matchThis, &node) < B_OK)
		goto err1;

	// common API for all legacy modules ?
	//status = legacy_driver_unregister(node, driverName, nodeCookie);

	legacy = NULL;
	if (gDeviceManager->get_next_child_node(node, legacyAttrs, &legacy) < B_OK)
		goto err2;

	drv = NULL;
	if (gDeviceManager->get_next_child_node(legacy, drvAttrs, &drv) < B_OK)
		goto err3;

	gDeviceManager->put_node(drv);
	status = gDeviceManager->unregister_node(drv);
	//dprintf("unreg:drv:%s\n", strerror(status));

	gDeviceManager->put_node(legacy);
	status = gDeviceManager->unregister_node(legacy);
	//dprintf("unreg:legacy:%s\n", strerror(status));
	// we'll get EBUSY here anyway...

	gDeviceManager->put_node(node);
	return B_OK;

err3:
	gDeviceManager->put_node(legacy);
err2:
	gDeviceManager->put_node(node);
err1:
	TRACE(("pci_unreserve_device for driver %s failed: %s\n", driverName,
		strerror(status)));
	return status;
}


status_t
pci_update_interrupt_line(uchar virtualBus, uchar device, uchar function,
	uchar newInterruptLineValue)
{
	uint8 bus;
	uint8 domain;
	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return B_ERROR;

	return gPCI->UpdateInterruptLine(domain, bus, device, function,
		newInterruptLineValue);
}


status_t
pci_get_powerstate(uchar virtualBus, uint8 device, uint8 function, uint8* state)
{
	uint8 bus;
	uint8 domain;
	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return B_ERROR;

	return gPCI->GetPowerstate(domain, bus, device, function, state);
}


status_t
pci_set_powerstate(uchar virtualBus, uint8 device, uint8 function, uint8 newState)
{
	uint8 bus;
	uint8 domain;
	if (gPCI->ResolveVirtualBus(virtualBus, &domain, &bus) != B_OK)
		return B_ERROR;

	return gPCI->SetPowerstate(domain, bus, device, function, newState);
}


// used by pci_info.cpp print_info_basic()
void
__pci_resolve_virtual_bus(uint8 virtualBus, uint8 *domain, uint8 *bus)
{
	if (gPCI->ResolveVirtualBus(virtualBus, domain, bus) < B_OK)
		panic("ResolveVirtualBus failed");
}


// #pragma mark kernel debugger commands


static int
display_io(int argc, char **argv)
{
	int32 displayWidth;
	int32 itemSize;
	int32 num = 1;
	int address;
	int i = 1, j;

	switch (argc) {
	case 3:
		num = atoi(argv[2]);
	case 2:
		address = strtoul(argv[1], NULL, 0);
		break;
	default:
		kprintf("usage: %s <address> [num]\n", argv[0]);
		return 0;
	}

	// build the format string
	if (strcmp(argv[0], "inb") == 0 || strcmp(argv[0], "in8") == 0) {
		itemSize = 1;
		displayWidth = 16;
	} else if (strcmp(argv[0], "ins") == 0 || strcmp(argv[0], "in16") == 0) {
		itemSize = 2;
		displayWidth = 8;
	} else if (strcmp(argv[0], "inw") == 0 || strcmp(argv[0], "in32") == 0) {
		itemSize = 4;
		displayWidth = 4;
	} else {
		kprintf("display_io called in an invalid way!\n");
		return 0;
	}

	for (i = 0; i < num; i++) {
		if ((i % displayWidth) == 0) {
			int32 displayed = min_c(displayWidth, (num-i)) * itemSize;
			if (i != 0)
				kprintf("\n");

			kprintf("[0x%" B_PRIx32 "]  ", address + i * itemSize);

			if (num > displayWidth) {
				// make sure the spacing in the last line is correct
				for (j = displayed; j < displayWidth * itemSize; j++)
					kprintf(" ");
			}
			kprintf("  ");
		}

		switch (itemSize) {
			case 1:
				kprintf(" %02" B_PRIx8, pci_read_io_8(address + i * itemSize));
				break;
			case 2:
				kprintf(" %04" B_PRIx16, pci_read_io_16(address + i * itemSize));
				break;
			case 4:
				kprintf(" %08" B_PRIx32, pci_read_io_32(address + i * itemSize));
				break;
		}
	}

	kprintf("\n");
	return 0;
}


static int
write_io(int argc, char **argv)
{
	int32 itemSize;
	uint32 value;
	int address;
	int i = 1;

	if (argc < 3) {
		kprintf("usage: %s <address> <value> [value [...]]\n", argv[0]);
		return 0;
	}

	address = strtoul(argv[1], NULL, 0);

	if (strcmp(argv[0], "outb") == 0 || strcmp(argv[0], "out8") == 0) {
		itemSize = 1;
	} else if (strcmp(argv[0], "outs") == 0 || strcmp(argv[0], "out16") == 0) {
		itemSize = 2;
	} else if (strcmp(argv[0], "outw") == 0 || strcmp(argv[0], "out32") == 0) {
		itemSize = 4;
	} else {
		kprintf("write_io called in an invalid way!\n");
		return 0;
	}

	// skip cmd name and address
	argv += 2;
	argc -= 2;

	for (i = 0; i < argc; i++) {
		value = strtoul(argv[i], NULL, 0);
		switch (itemSize) {
			case 1:
				pci_write_io_8(address + i * itemSize, value);
				break;
			case 2:
				pci_write_io_16(address + i * itemSize, value);
				break;
			case 4:
				pci_write_io_32(address + i * itemSize, value);
				break;
		}
	}

	return 0;
}


static int
pcistatus(int argc, char **argv)
{
	for (uint32 domain = 0; ; domain++) {
		domain_data *data = gPCI->_GetDomainData(domain);
		if (data == NULL)
			break;

		gPCI->ClearDeviceStatus(data->bus, true);
	}

	return 0;
}


static int
pcirefresh(int argc, char **argv)
{
	gPCI->RefreshDeviceInfo();
	pci_print_info();
	return 0;
}


// #pragma mark bus manager init/uninit


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
pci_sleep_check(void* /*cookie*/, char* reason, size_t size)
{
	return gPCI->CheckSleep(reason, size);
}
// SPDX-SnippetEnd

status_t
pci_init(void)
{
	gPCI = new PCI;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	r5_register_sleep_check(&pci_sleep_check, NULL);
	// SPDX-SnippetEnd

	add_debugger_command("inw", &display_io, "dump io words (32-bit)");
	add_debugger_command("in32", &display_io, "dump io words (32-bit)");
	add_debugger_command("ins", &display_io, "dump io shorts (16-bit)");
	add_debugger_command("in16", &display_io, "dump io shorts (16-bit)");
	add_debugger_command("inb", &display_io, "dump io bytes (8-bit)");
	add_debugger_command("in8", &display_io, "dump io bytes (8-bit)");

	add_debugger_command("outw", &write_io, "write io words (32-bit)");
	add_debugger_command("out32", &write_io, "write io words (32-bit)");
	add_debugger_command("outs", &write_io, "write io shorts (16-bit)");
	add_debugger_command("out16", &write_io, "write io shorts (16-bit)");
	add_debugger_command("outb", &write_io, "write io bytes (8-bit)");
	add_debugger_command("out8", &write_io, "write io bytes (8-bit)");

	add_debugger_command("pcistatus", &pcistatus, "dump and clear pci device status registers");
	add_debugger_command("pcirefresh", &pcirefresh, "refresh and print all pci_info");

	return B_OK;
}


void
pci_uninit(void)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	r5_unregister_sleep_check(&pci_sleep_check, NULL);
	// SPDX-SnippetEnd
	delete gPCI;

	remove_debugger_command("outw", &write_io);
	remove_debugger_command("out32", &write_io);
	remove_debugger_command("outs", &write_io);
	remove_debugger_command("out16", &write_io);
	remove_debugger_command("outb", &write_io);
	remove_debugger_command("out8", &write_io);

	remove_debugger_command("inw", &display_io);
	remove_debugger_command("in32", &display_io);
	remove_debugger_command("ins", &display_io);
	remove_debugger_command("in16", &display_io);
	remove_debugger_command("inb", &display_io);
	remove_debugger_command("in8", &display_io);

	remove_debugger_command("pcistatus", &pcistatus);
	remove_debugger_command("pcirefresh", &pcirefresh);
}


// #pragma mark PCI class


PCI::PCI()
	:
	fDomainCount(0),
	fBusEnumeration(false),
	fVirtualBusMap(),
	fNextVirtualBus(0)
{
	#if defined(__POWERPC__) || defined(__M68K__)
		fBusEnumeration = true;
	#endif
}


void
PCI::InitBus(PCIBus *bus)
{
	if (fBusEnumeration) {
		_EnumerateBus(bus->domain, 0);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Before the first walk, so the walks, the BARs and the IRQ routing
	// (the controller's finalize, after this) see the new buses (#5274).
#if defined(__i386__) || defined(__x86_64__)
	if (!fBusEnumeration)
		r5_number_bridges(this, bus->domain);
#endif
	// SPDX-SnippetEnd

	if (1) {
		_FixupDevices(bus->domain, 0);
	}

	_DiscoverBus(bus);
	_ConfigureBridges(bus);
	ClearDeviceStatus(bus, false);
	_RefreshDeviceInfo(bus);
	_ReserveBARs(bus);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
	r5_assign_new_windows(this, bus);
#endif
	// SPDX-SnippetEnd
	_AssignBARs(bus);
	_RefreshDeviceInfo(bus);
}


PCI::~PCI()
{
}


status_t
PCI::_CreateVirtualBus(uint8 domain, uint8 bus, uint8 *virtualBus)
{
#if defined(__i386__) || defined(__x86_64__)

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Segment 0 keeps the bus number the firmware gave it.
	if (domain == 0) {
		*virtualBus = bus;
		return B_OK;
	}

	bool used[256] = {};
	struct Marker {
		static void Mark(PCIBus* bus, bool* usedNumbers)
		{
			if (bus == NULL)
				return;
			usedNumbers[bus->bus] = true;
			for (PCIDev* dev = bus->child; dev != NULL; dev = dev->next) {
				if (dev->child != NULL)
					Mark(dev->child, usedNumbers);
			}
		}
	};
	Marker::Mark(fDomainData[0].bus, used);

	uint16 value = (uint16)domain << 8 | bus;
	for (VirtualBusMap::Iterator it = fVirtualBusMap.Begin();
		it != fVirtualBusMap.End(); ++it) {
		if (it->Value() == value) {
			*virtualBus = it->Key();
			return B_OK;
		}
		used[it->Key()] = true;
	}

	for (int candidate = 255; candidate >= 0; candidate--) {
		if (used[candidate])
			continue;
		*virtualBus = (uint8)candidate;
		return fVirtualBusMap.Insert(*virtualBus, value);
	}
	return B_ERROR;
	// SPDX-SnippetEnd

#else

	if (fNextVirtualBus > 0xff)
		panic("PCI::CreateVirtualBus: virtual bus number space exhausted");

	uint16 value = domain << 8 | bus;

	for (VirtualBusMap::Iterator it = fVirtualBusMap.Begin();
		it != fVirtualBusMap.End(); ++it) {
		if (it->Value() == value) {
			*virtualBus = it->Key();
			FLOW("PCI::CreateVirtualBus: domain %d, bus %d already in map => "
				"virtualBus %d\n", domain, bus, *virtualBus);
			return B_OK;
		}
	}

	*virtualBus = fNextVirtualBus++;

	FLOW("PCI::CreateVirtualBus: domain %d, bus %d => virtualBus %d\n", domain,
		bus, *virtualBus);

	return fVirtualBusMap.Insert(*virtualBus, value);

#endif
}


status_t
PCI::ResolveVirtualBus(uint8 virtualBus, uint8 *domain, uint8 *bus)
{
#if defined(__i386__) || defined(__x86_64__)

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	VirtualBusMap::Iterator found = fVirtualBusMap.Find(virtualBus);
	if (found != fVirtualBusMap.End()) {
		uint16 value = found->Value();
		*domain = value >> 8;
		*bus = value & 0xff;
		return B_OK;
	}

	// A number segment 0 owns is still that bus on domain 0.
	// SPDX-SnippetEnd
	*bus = virtualBus;
	*domain = 0;
	return B_OK;

#else

	if (virtualBus >= fNextVirtualBus)
		return B_ERROR;

	uint16 value = fVirtualBusMap.Get(virtualBus);
	*domain = value >> 8;
	*bus = value & 0xff;
	return B_OK;

#endif
}


status_t
PCI::AddController(pci_controller_module_info *controller,
	void *controllerCookie, device_node *rootNode, domain_data **domainData)
{
	if (fDomainCount == MAX_PCI_DOMAINS)
		return B_ERROR;

	uint8 domain = fDomainCount;
	domain_data& data = fDomainData[domain];

	data.controller = controller;
	data.controller_cookie = controllerCookie;
	data.root_node = rootNode;

	data.bus = new(std::nothrow) PCIBus {
		.domain = domain,
		.io_window = PCIResourceWindow(),
		.memory_window = PCIResourceWindow(),
	};
	if (data.bus == NULL)
		return B_NO_MEMORY;

	// initialized later to avoid call back into controller at this point
	data.max_bus_devices = -1;

	fDomainCount++;

	InitDomainData(data);

	// Add resource ranges provided by the PCI controller
	// to bus 0. These ranges will later be split up and given to
	// devices in _ReserveBARs and _AssignBARs.
	for (int32 i = 0; i < data.ranges.Count(); i++) {
		const pci_resource_range curResource = data.ranges[i];

		PCIResourceWindow* window;
		if (curResource.type == B_IO_PORT)
			window = &data.bus->io_window;
		else
			window = &data.bus->memory_window;

		window->FreeResource(curResource);
	}

	InitBus(data.bus);
	if (data.controller->finalize != NULL)
		data.controller->finalize(data.controller_cookie);
	_RefreshDeviceInfo(data.bus);

	pci_print_info();

	*domainData = &data;
	return B_OK;
}


status_t
PCI::LookupRange(uint32 type, phys_addr_t pciAddr,
	uint8 &domain, pci_resource_range &range, uint8 **mappedAdr)
{
	for (uint8 curDomain = 0; curDomain < fDomainCount; curDomain++) {
		const auto &ranges = fDomainData[curDomain].ranges;

		for (int32 i = 0; i < ranges.Count(); i++) {
			const pci_resource_range curRange = ranges[i];
			if (curRange.type != type)
				continue;

			if (pciAddr >= curRange.pci_address
					&& pciAddr < (curRange.pci_address + curRange.size)) {
				domain = curDomain;
				range = curRange;
#if !(defined(__i386__) || defined(__x86_64__))
				if (type == B_IO_PORT && mappedAdr != NULL)
					*mappedAdr = fDomainData[curDomain].io_port_adr;
#endif
				return B_OK;
			}
		}
	}

	return B_ENTRY_NOT_FOUND;
}


void
PCI::InitDomainData(domain_data &data)
{
	int32 count;
	status_t status;

	pci_controller_module_info *ctrl = data.controller;
	void *ctrlCookie = data.controller_cookie;

	status = ctrl->get_max_bus_devices(ctrlCookie, &count);
	data.max_bus_devices = (status == B_OK) ? count : 0;

	pci_resource_range range;
	for (uint32 j = 0; ctrl->get_range(ctrlCookie, j, &range) >= B_OK; j++)
		data.ranges.Add(range);

#if !(defined(__i386__) || defined(__x86_64__))
	for (int32 i = 0; i < data.ranges.Count(); i++) {
		pci_resource_range &ioPortRange = data.ranges[i];
		if (ioPortRange.type != B_IO_PORT)
			continue;

		if (ioPortRange.size > 0) {
			data.io_port_area = map_physical_memory("PCI IO Ports",
				ioPortRange.host_address, ioPortRange.size, B_ANY_KERNEL_ADDRESS,
				B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, (void **)&data.io_port_adr);

			if (data.io_port_area < B_OK)
				data.io_port_adr = NULL;

			// TODO: Map other IO ports (if any.)
			break;
		}
	}
#endif
}


domain_data *
PCI::_GetDomainData(uint8 domain)
{
	if (domain >= fDomainCount)
		return NULL;

	return &fDomainData[domain];
}


inline int
PCI::_NumFunctions(domain_data *domain, uint8 bus, uint8 device)
{
	uint32 value;
	if (_ReadConfig(domain, bus, device, 0, PCI_header_type, 1, &value) != B_OK)
		return 0;
	return (value & PCI_multifunction) != 0 ? 8 : 1;
}


status_t
PCI::GetNthInfo(long index, pci_info *outInfo)
{
	long currentIndex = 0;

	for (uint32 domain = 0; domain < fDomainCount; domain++) {
		if (_GetNthInfo(fDomainData[domain].bus, &currentIndex, index, outInfo) >= B_OK)
			return B_OK;
	}

	return B_ERROR;
}


status_t
PCI::_GetNthInfo(PCIBus *bus, long *currentIndex, long wantIndex,
	pci_info *outInfo)
{
	// maps tree structure to linear indexed view
	PCIDev *dev = bus->child;
	while (dev) {
		if (*currentIndex == wantIndex) {
			*outInfo = dev->info;
			return B_OK;
		}
		*currentIndex += 1;
		if (dev->child && B_OK == _GetNthInfo(dev->child, currentIndex,
				wantIndex, outInfo))
			return B_OK;
		dev = dev->next;
	}

	return B_ERROR;
}


void
PCI::_EnumerateBus(uint8 domain, uint8 bus, uint8 *subordinateBus)
{
	TRACE(("PCI: EnumerateBus: domain %u, bus %u\n", domain, bus));

	domain_data *info = _GetDomainData(domain);
	const int maxBusDevices = info->max_bus_devices;

	// step 1: disable all bridges on this bus
	for (int dev = 0; dev < maxBusDevices; dev++) {
		uint32 vendorId = 0xffff;
		_ReadConfig(info, bus, dev, 0, PCI_vendor_id, 2, &vendorId);
		if (vendorId == 0xffff)
			continue;

		int numFunctions = _NumFunctions(info, bus, dev);
		for (int function = 0; function < numFunctions; function++) {
			uint32 deviceID = 0xffff;
			_ReadConfig(info, bus, dev, function, PCI_device_id, 2, &deviceID);
			if (deviceID == 0xffff)
				continue;

			uint32 baseClass = 0, subClass = 0;
			_ReadConfig(info, bus, dev, function, PCI_class_base, 1, &baseClass);
			_ReadConfig(info, bus, dev, function, PCI_class_sub, 1, &subClass);
			if (baseClass != PCI_bridge || subClass != PCI_pci)
				continue;

			// skip incorrectly configured devices
			uint32 headerType = 0;
			_ReadConfig(info, bus, dev, function, PCI_header_type, 1, &headerType);
			headerType &= PCI_header_type_mask;
			if (headerType != PCI_header_type_PCI_to_PCI_bridge)
				continue;

			TRACE(("PCI: found PCI-PCI bridge: domain %u, bus %u, dev %u, func %u\n",
				domain, bus, dev, function));
#ifdef TRACE_PCI
			uint32 cfgCommand, cfgPrimary, cfgSecondary, cfgSubordinate;
			_ReadConfig(info, bus, dev, function, PCI_command, 2, &cfgCommand);
			_ReadConfig(info, bus, dev, function, PCI_primary_bus, 1, &cfgPrimary);
			_ReadConfig(info, bus, dev, function, PCI_secondary_bus, 1, &cfgSecondary);
			_ReadConfig(info, bus, dev, function, PCI_subordinate_bus, 1, &cfgSubordinate);

			TRACE(("PCI: original settings: pcicmd %04" B_PRIx32 ", primary-bus "
				"%" B_PRIu32 ", secondary-bus %" B_PRIu32 ", subordinate-bus "
				"%" B_PRIu32 "\n",
				cfgCommand, cfgPrimary, cfgSecondary, cfgSubordinate));
#endif

			// disable decoding
			uint32 pcicmd = 0;
			_ReadConfig(info, bus, dev, function, PCI_command, 2, &pcicmd);
			pcicmd &= ~(PCI_command_io | PCI_command_memory | PCI_command_master);
			_WriteConfig(info, bus, dev, function, PCI_command, 2, pcicmd);

			// disable busses
			_WriteConfig(info, bus, dev, function, PCI_primary_bus, 1, 0);
			_WriteConfig(info, bus, dev, function, PCI_secondary_bus, 1, 0);
			_WriteConfig(info, bus, dev, function, PCI_subordinate_bus, 1, 0);

#ifdef TRACE_PCI
			_ReadConfig(info, bus, dev, function, PCI_command, 2, &cfgCommand);
			_ReadConfig(info, bus, dev, function, PCI_primary_bus, 1, &cfgPrimary);
			_ReadConfig(info, bus, dev, function, PCI_secondary_bus, 1, &cfgSecondary);
			_ReadConfig(info, bus, dev, function, PCI_subordinate_bus, 1, &cfgSubordinate);

			TRACE(("PCI: disabled settings: pcicmd %04" B_PRIx32 ", primary-bus "
				"%" B_PRIu32 ", secondary-bus %" B_PRIu32 ", subordinate-bus "
				"%" B_PRIu32 "\n",
				cfgCommand, cfgPrimary, cfgSecondary, cfgSubordinate));
#endif
		}
	}

	uint8 lastUsedBusNumber = bus;

	// step 2: assign busses to all bridges, and enable them again
	for (int dev = 0; dev < maxBusDevices; dev++) {
		uint32 vendorID = 0xffff;
		_ReadConfig(info, bus, dev, 0, PCI_vendor_id, 2, &vendorID);
		if (vendorID == 0xffff)
			continue;

		int numFunctions = _NumFunctions(info, bus, dev);
		for (int function = 0; function < numFunctions; function++) {
			uint32 deviceID = 0xffff;
			_ReadConfig(info, bus, dev, function, PCI_device_id, 2, &deviceID);
			if (deviceID == 0xffff)
				continue;

			uint32 baseClass = 0, subClass = 0;
			_ReadConfig(info, bus, dev, function, PCI_class_base, 1, &baseClass);
			_ReadConfig(info, bus, dev, function, PCI_class_sub, 1, &subClass);
			if (baseClass != PCI_bridge || subClass != PCI_pci)
				continue;

			// skip incorrectly configured devices
			uint32 headerType = 0;
			_ReadConfig(info, bus, dev, function, PCI_header_type, 1, &headerType);
			headerType &= PCI_header_type_mask;
			if (headerType != PCI_header_type_PCI_to_PCI_bridge)
				continue;

			TRACE(("PCI: configuring PCI-PCI bridge: domain %u, bus %u, dev %u, func %u\n",
				domain, bus, dev, function));

			// open Scheunentor for enumerating the bus behind the bridge
			_WriteConfig(info, bus, dev, function, PCI_primary_bus, 1, bus);
			_WriteConfig(info, bus, dev, function, PCI_secondary_bus, 1,
				lastUsedBusNumber + 1);
			_WriteConfig(info, bus, dev, function, PCI_subordinate_bus, 1, 255);

			// enable decoding (too early here?)
			uint32 pcicmd = 0;
			pcicmd = _ReadConfig(info, bus, dev, function, PCI_command, 2, &pcicmd);
			pcicmd |= PCI_command_io | PCI_command_memory | PCI_command_master;
			_WriteConfig(info, bus, dev, function, PCI_command, 2, pcicmd);

#ifdef TRACE_PCI
			uint32 cfgCommand, cfgPrimary, cfgSecondary, cfgSubordinate;
			_ReadConfig(info, bus, dev, function, PCI_command, 2, &cfgCommand);
			_ReadConfig(info, bus, dev, function, PCI_primary_bus, 1, &cfgPrimary);
			_ReadConfig(info, bus, dev, function, PCI_secondary_bus, 1, &cfgSecondary);
			_ReadConfig(info, bus, dev, function, PCI_subordinate_bus, 1, &cfgSubordinate);

			TRACE(("PCI: probing settings: pcicmd %04" B_PRIx32 ", primary-bus "
				"%" B_PRIu32 ", secondary-bus %" B_PRIu32 ", subordinate-bus "
				"%" B_PRIu32 "\n",
				cfgCommand, cfgPrimary, cfgSecondary, cfgSubordinate));
#endif

			// enumerate bus
			_EnumerateBus(domain, lastUsedBusNumber + 1, &lastUsedBusNumber);

			// close Scheunentor
			_WriteConfig(info, bus, dev, function, PCI_subordinate_bus, 1, lastUsedBusNumber);

#ifdef TRACE_PCI
			_ReadConfig(info, bus, dev, function, PCI_command, 2, &cfgCommand);
			_ReadConfig(info, bus, dev, function, PCI_primary_bus, 1, &cfgPrimary);
			_ReadConfig(info, bus, dev, function, PCI_secondary_bus, 1, &cfgSecondary);
			_ReadConfig(info, bus, dev, function, PCI_subordinate_bus, 1, &cfgSubordinate);

			TRACE(("PCI: configured settings: pcicmd %04" B_PRIx32 ", primary-bus "
				"%" B_PRIu32 ", secondary-bus %" B_PRIu32 ", subordinate-bus "
				"%" B_PRIu32 "\n",
				cfgCommand, cfgPrimary, cfgSecondary, cfgSubordinate));
#endif
		}
	}
	if (subordinateBus)
		*subordinateBus = lastUsedBusNumber;

	TRACE(("PCI: EnumerateBus done: domain %u, bus %u, last used bus number %u\n", domain, bus, lastUsedBusNumber));
}


void
PCI::_FixupDevices(uint8 domain, uint8 bus)
{
	FLOW("PCI: FixupDevices domain %u, bus %u\n", domain, bus);

	domain_data *info = _GetDomainData(domain);
	const int maxBusDevices = info->max_bus_devices;
	static int recursed = 0;

	if (recursed++ > 10) {
		// guard against buggy chipsets
		// XXX: is there any official limit ?
		dprintf("PCI: FixupDevices: too many recursions (buggy chipset?)\n");
		recursed--;
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (recursed == 1)
		r5_pci_bus_set_clear(&sFixupBuses);
	r5_pci_bus_set_add(&sFixupBuses, bus);
	// SPDX-SnippetEnd

	for (int dev = 0; dev < maxBusDevices; dev++) {
		uint32 vendorId = 0xffff;
		_ReadConfig(info, bus, dev, 0, PCI_vendor_id, 2, &vendorId);
		if (vendorId == 0xffff)
			continue;

		int numFunctions = _NumFunctions(info, bus, dev);
		for (int function = 0; function < numFunctions; function++) {
			uint32 deviceID = 0xffff;
			_ReadConfig(info, bus, dev, function, PCI_device_id, 2, &deviceID);
			if (deviceID == 0xffff)
				continue;

			pci_fixup_device(this, domain, bus, dev, function);

			uint32 baseClass = 0, subClass = 0;
			_ReadConfig(info, bus, dev, function, PCI_class_base, 1, &baseClass);
			_ReadConfig(info, bus, dev, function, PCI_class_sub, 1, &subClass);
			if (baseClass != PCI_bridge || subClass != PCI_pci)
				continue;

			// some FIC motherboards have a buggy BIOS...
			// make sure the header type is correct for a bridge,
			uint32 headerType = 0;
			_ReadConfig(info, bus, dev, function, PCI_header_type, 1, &headerType);
			headerType &= PCI_header_type_mask;
			if (headerType != PCI_header_type_PCI_to_PCI_bridge) {
				dprintf("PCI: dom %u, bus %u, dev %2u, func %u, PCI bridge"
					" class but wrong header type 0x%02x, ignoring.\n",
					domain, bus, dev, function, headerType);
				continue;
			}


			uint32 busBehindBridge = 0;
			_ReadConfig(info, bus, dev, function, PCI_secondary_bus, 1, &busBehindBridge);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const char* problem = r5_pci_secondary_bus_problem(bus,
				(uint8)busBehindBridge, &sFixupBuses);
			if (problem != NULL) {
				dprintf("PCI: dom %u, bus %u, dev %2u, func %u: not fixing up "
					"below this bridge: %s (%" B_PRIu32 ")\n", domain, bus,
					dev, function, problem, busBehindBridge);
				continue;
			}
			// SPDX-SnippetEnd

			TRACE(("PCI: FixupDevices: checking bus %d behind %04x:%04x\n",
				busBehindBridge, vendorId, deviceID));
			_FixupDevices(domain, busBehindBridge);
		}
	}
	recursed--;
}


void
PCI::_ConfigureBridges(PCIBus *bus)
{
	for (PCIDev *dev = bus->child; dev; dev = dev->next) {
		if (dev->info.class_base == PCI_bridge
			&& dev->info.class_sub == PCI_pci
			&& (dev->info.header_type & PCI_header_type_mask)
			== PCI_header_type_PCI_to_PCI_bridge) {
			uint16 bridgeControlOld = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_bridge_control, 2);
			uint16 bridgeControlNew = bridgeControlOld;
			// Enable: Parity Error Response, SERR, Master Abort Mode, Discard
			// Timer SERR
			// Clear: Discard Timer Status
			bridgeControlNew |= PCI_bridge_parity_error_response
				| PCI_bridge_serr | PCI_bridge_master_abort
				| PCI_bridge_discard_timer_status
				| PCI_bridge_discard_timer_serr;
			// Set discard timer to 2^15 PCI clocks
			bridgeControlNew &= ~(PCI_bridge_primary_discard_timeout
				| PCI_bridge_secondary_discard_timeout);
			WriteConfig(dev, PCI_bridge_control, 2, bridgeControlNew);
			bridgeControlNew = ReadConfig(dev, PCI_bridge_control, 2);
			dprintf("PCI: dom %u, bus %u, dev %2u, func %u, changed PCI bridge"
				" control from 0x%04x to 0x%04x\n", dev->domain, dev->bus,
				dev->device, dev->function, bridgeControlOld,
				bridgeControlNew);
		}

		if (dev->child)
			_ConfigureBridges(dev->child);
	}
}


void
PCI::ClearDeviceStatus(PCIBus *bus, bool dumpStatus)
{
	const uint16 errorBits = 0
		| PCI_status_parity_error_detected
		| PCI_status_serr_signalled
		| PCI_status_master_abort_received
		| PCI_status_target_abort_received
		| PCI_status_target_abort_signalled
		| PCI_status_parity_signalled;

	for (PCIDev *dev = bus->child; dev; dev = dev->next) {
		// Clear and dump PCI device status
		const uint16 status = ReadConfig(dev, PCI_status, 2);
		const uint16 statusErrors = status & errorBits;
		if (statusErrors != 0)
			WriteConfig(dev, PCI_status, 2, statusErrors);

		if (dumpStatus) {
			kprintf("domain %u, bus %u, dev %2u, func %u, PCI device status "
				"0x%04x\n", dev->domain, dev->bus, dev->device, dev->function,
				status);
			if (status & PCI_status_parity_error_detected)
				kprintf("  Detected Parity Error\n");
			if (status & PCI_status_serr_signalled)
				kprintf("  Signalled System Error\n");
			if (status & PCI_status_master_abort_received)
				kprintf("  Received Master-Abort\n");
			if (status & PCI_status_target_abort_received)
				kprintf("  Received Target-Abort\n");
			if (status & PCI_status_target_abort_signalled)
				kprintf("  Signalled Target-Abort\n");
			if (status & PCI_status_parity_signalled)
				kprintf("  Master Data Parity Error\n");
		}

		if (dev->info.class_base == PCI_bridge
				&& dev->info.class_sub == PCI_pci) {
			// Clear and dump PCI bridge secondary status
			const uint16 secondaryStatus = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_secondary_status, 2);
			const uint16 secondaryStatusErrors = secondaryStatus & errorBits;
			if (secondaryStatusErrors != 0)
				WriteConfig(dev, PCI_secondary_status, 2, secondaryStatusErrors);

			if (dumpStatus) {
				kprintf("domain %u, bus %u, dev %2u, func %u, PCI bridge "
					"secondary status 0x%04x\n", dev->domain, dev->bus,
					dev->device, dev->function, secondaryStatus);
				if (secondaryStatus & PCI_status_parity_error_detected)
					kprintf("  Detected Parity Error\n");
				if (secondaryStatus & PCI_status_serr_signalled)
					kprintf("  Received System Error\n");
				if (secondaryStatus & PCI_status_master_abort_received)
					kprintf("  Received Master-Abort\n");
				if (secondaryStatus & PCI_status_target_abort_received)
					kprintf("  Received Target-Abort\n");
				if (secondaryStatus & PCI_status_target_abort_signalled)
					kprintf("  Signalled Target-Abort\n");
				if (secondaryStatus & PCI_status_parity_signalled)
					kprintf("  Data Parity Reported\n");
			}

			// Clear and dump the discard-timer error bit located in bridge-control register
			const uint16 bridgeControl = ReadConfig(dev, PCI_bridge_control, 2);
			const uint16 bridgeControlErrors = bridgeControl & PCI_bridge_discard_timer_status;
			if (bridgeControlErrors != 0)
				WriteConfig(dev, PCI_bridge_control, 2, bridgeControlErrors);

			if (dumpStatus) {
				kprintf("domain %u, bus %u, dev %2u, func %u, PCI bridge "
					"control 0x%04x\n", dev->domain, dev->bus, dev->device,
					dev->function, bridgeControl);
				if (bridgeControl & PCI_bridge_discard_timer_status) {
					kprintf("  bridge-control: Discard Timer Error\n");
				}
			}
		}

		if (dev->child)
			ClearDeviceStatus(dev->child, dumpStatus);
	}
}


void
PCI::_ReserveBARs(PCIBus *bus)
{
	for (PCIDev* dev = bus->child; dev; dev = dev->next) {
		// Find ranges pre-allocated by system firmware and
		// reserve them so we won't try to assign them
		// again later in _AssignBARs.
		int nbars = (dev->child != NULL) ? 2 : 6;
		for (int i = 0, next = 1; i < nbars; i = next, next++) {
			uint32 flags;
			uint64 addr, size;
			if (dev->child == NULL) {
				flags = dev->info.u.h0.base_register_flags[i];
				addr = dev->info.u.h0.base_registers_pci[i];
				size = dev->info.u.h0.base_register_sizes[i];

				if ((flags & PCI_address_type) == PCI_address_type_64) {
					addr |= (uint64)dev->info.u.h0.base_registers_pci[i + 1] << 32;
					size |= (uint64)dev->info.u.h0.base_register_sizes[i + 1] << 32;
					next++;
				}
			} else {
				flags = dev->info.u.h1.base_register_flags[i];
				addr = dev->info.u.h1.base_registers_pci[i];
				size = dev->info.u.h1.base_register_sizes[i];

				if ((flags & PCI_address_type) == PCI_address_type_64) {
					addr |= (uint64)dev->info.u.h1.base_registers_pci[i + 1] << 32;
					size |= (uint64)dev->info.u.h1.base_register_sizes[i + 1] << 32;
					next++;
				}
			}

			if (size == 0)
				continue;

			PCIResourceWindow* window;
			if ((flags & PCI_address_space) == 1)
				window = &bus->io_window;
			else
				window = &bus->memory_window;

			window->ReserveResource(addr, size, dev->bar[i]);
		}

		if (dev->child != NULL) {
			// PCI-to-PCI bridges each have three ranges of address space
			// (I/O ports, memory, prefetchable memory) which determine
			// when memory accesses will be forwarded to a bridge's children.
			//
			// For each of these ranges, we reserve the range in the bridge's
			// parent's PCIResourceWindow (as we do with BARs above), then
			// add the range to the bridge's PCIResourceWindows. These ranges
			// can then be reserved or allocated for the bridge's children.
			uint32 ioBase = (((uint32)(dev->info.u.h1.io_base & 0xf0)) << 8)
				| (((uint32)dev->info.u.h1.io_base_upper16) << 16);
			uint32 ioLimit = (((((uint32)(dev->info.u.h1.io_limit & 0xf0)) << 8)
				| (((uint32)dev->info.u.h1.io_limit_upper16) << 16)))
				+ 0xfff;
			uint32 ioSize = ioLimit + 1 - ioBase;
			// base > limit means the register was not programmed (no memory
			// was assigned by system firmware), so there is nothing to reserve.
			// Same for memory and prefetchable memory below.
			if (ioLimit > ioBase) {
				pci_resource_range range = {};
				if (dev->parent->io_window.ReserveResource(ioBase, ioSize, range) == B_OK)
					dev->child->io_window.FreeResource(range);
			}

			uint32 memBase = (((uint32)(dev->info.u.h1.memory_base & 0xfff0)) << 16);
			uint32 memLimit = (((uint32)(dev->info.u.h1.memory_limit & 0xfff0)) << 16)
				+ 0xfffff;
			uint32 memSize = memLimit + 1 - memBase;
			if (memLimit > memBase) {
				pci_resource_range range = {};
				if (dev->parent->memory_window.ReserveResource(
						memBase, memSize, range) == B_OK)
					dev->child->memory_window.FreeResource(range);
			}

			uint64 prefetchBase = (((uint64)dev->info.u.h1.prefetchable_memory_base & 0xfff0) << 16)
				| (((uint64)dev->info.u.h1.prefetchable_memory_base_upper32) << 32);
			uint64 prefetchLimit =
				((((uint64)dev->info.u.h1.prefetchable_memory_limit & 0xfff0) << 16)
				| ((uint64)dev->info.u.h1.prefetchable_memory_limit_upper32 << 32))
				+ 0xfffff;
			uint64 prefetchSize = prefetchLimit + 1 - prefetchBase;
			if (prefetchLimit > prefetchBase) {
				pci_resource_range range = {};
				if (dev->parent->memory_window.ReserveResource(
						prefetchBase, prefetchSize, range) == B_OK)
					dev->child->memory_window.FreeResource(range);
			}

			_ReserveBARs(dev->child);
		}
	}
}


void
PCI::_AssignBARs(PCIBus *bus)
{
	for (PCIDev* dev = bus->child; dev; dev = dev->next) {
		if (dev->child != NULL) {
			// This is a bridge. We don't currently try to allocate
			// resources for the bridge itself, so continue on
			// to the bridge's children.
			_AssignBARs(dev->child);
			continue;
		}

		for (int i = 0, next = 1; i < 6; i = next, next++) {
			uint32 flags = dev->info.u.h0.base_register_flags[i];
			uint64 size = dev->info.u.h0.base_register_sizes[i];
			pci_resource_range& resource = dev->bar[i];

			if ((flags & PCI_address_type) == PCI_address_type_64) {
				size |= (uint64)dev->info.u.h0.base_register_sizes[i + 1] << 32;
				next++;
			}

			// BAR was already assigned or does not need any space allocated
			if (resource.type != 0 || size == 0)
				continue;

			PCIResourceWindow* window;
			if ((flags & PCI_address_space) == 1)
				window = &bus->io_window;
			else
				window = &bus->memory_window;

			// Size (which is a power of two) is also used for alignment
			// per PCI Local Bus Specification Revision 3.0, p. 226:
			// "all address spaces used are a power of
			// two in size and are naturally aligned"
			if (window->AllocateResource(size, size, resource, flags) == B_OK) {
				dprintf("PCI: Assigned BAR %d of %02x:%02x.%u address 0x%" B_PRIxPHYSADDR"\n",
					i, dev->bus, dev->device, dev->function, resource.pci_address);
				WriteConfig(dev, i * 4 + PCI_base_registers, 4, resource.pci_address);
				if ((flags & PCI_address_type) == PCI_address_type_64) {
					WriteConfig(dev, (i + 1) * 4 + PCI_base_registers, 4, resource.pci_address >> 32);
				}
			}
		}
	}
}


void
PCI::_DiscoverBus(PCIBus *bus)
{
	FLOW("PCI: DiscoverBus, domain %u, bus %u\n", bus->domain, bus->bus);

	domain_data *info = _GetDomainData(bus->domain);
	const int maxBusDevices = info->max_bus_devices;
	static int recursed = 0;

	if (recursed++ > 10) {
		// guard against buggy chipsets
		// XXX: is there any official limit ?
		dprintf("PCI: DiscoverBus: too many recursions (buggy chipset?)\n");
		recursed--;
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (recursed == 1)
		r5_pci_bus_set_clear(&sDiscoverBuses);
	r5_pci_bus_set_add(&sDiscoverBuses, bus->bus);
	// SPDX-SnippetEnd

	for (int dev = 0; dev < maxBusDevices; dev++) {
		uint32 vendorID = 0xffff;
		_ReadConfig(info, bus->bus, dev, 0, PCI_vendor_id, 2, &vendorID);
		if (vendorID == 0xffff)
			continue;

		int numFunctions = _NumFunctions(info, bus->bus, dev);
		for (int function = 0; function < numFunctions; function++)
			_DiscoverDevice(bus, dev, function);
	}

	recursed--;
}


void
PCI::_DiscoverDevice(PCIBus *bus, uint8 dev, uint8 function)
{
	FLOW("PCI: DiscoverDevice, domain %u, bus %u, dev %u, func %u\n", bus->domain, bus->bus, dev, function);

	uint16 deviceID = ReadConfig(bus->domain, bus->bus, dev, function,
		PCI_device_id, 2);
	if (deviceID == 0xffff)
		return;

	PCIDev *newDev = _CreateDevice(bus, dev, function);

	uint8 baseClass = ReadConfig(bus->domain, bus->bus, dev, function,
		PCI_class_base, 1);
	uint8 subClass = ReadConfig(bus->domain, bus->bus, dev, function,
		PCI_class_sub, 1);
	uint8 headerType = ReadConfig(bus->domain, bus->bus, dev, function,
		PCI_header_type, 1) & PCI_header_type_mask;
	if (baseClass == PCI_bridge && subClass == PCI_pci
		&& headerType == PCI_header_type_PCI_to_PCI_bridge) {
		uint8 secondaryBus = ReadConfig(bus->domain, bus->bus, dev, function,
			PCI_secondary_bus, 1);
		PCIBus *newBus = _CreateBus(newDev, bus->domain, secondaryBus);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The bridge keeps its (empty) bus, so it is still handled as a
		// bridge: without one, its bus number registers would be taken for
		// BARs. What it reads as its secondary bus is not walked again.
		const char* problem = r5_pci_secondary_bus_problem(bus->bus,
			secondaryBus, &sDiscoverBuses);
		if (problem != NULL) {
			dprintf("PCI: dom %u, bus %u, dev %2u, func %u: not walking "
				"below this bridge: %s (%u)\n", bus->domain, bus->bus, dev,
				function, problem, secondaryBus);
			return;
		}
		// SPDX-SnippetEnd
		_DiscoverBus(newBus);
	}
}


PCIBus *
PCI::_CreateBus(PCIDev *parent, uint8 domain, uint8 bus)
{
	PCIBus *newBus = new(std::nothrow) PCIBus {
		.parent = parent,
		.child = NULL,
		.domain = domain,
		.bus = bus,
		.io_window = PCIResourceWindow(),
		.memory_window = PCIResourceWindow(),
	};
	if (newBus == NULL)
		return NULL;

	// append
	parent->child = newBus;

	return newBus;
}


PCIDev *
PCI::_CreateDevice(PCIBus *parent, uint8 device, uint8 function)
{
	FLOW("PCI: CreateDevice, domain %u, bus %u, dev %u, func %u:\n", parent->domain,
		parent->bus, device, function);

	PCIDev *newDev = new(std::nothrow) PCIDev();
	if (newDev == NULL)
		return NULL;

	newDev->next = NULL;
	newDev->parent = parent;
	newDev->child = NULL;
	newDev->domain = parent->domain;
	newDev->bus = parent->bus;
	newDev->device = device;
	newDev->function = function;
	memset(&newDev->info, 0, sizeof(newDev->info));

	_ReadBasicInfo(newDev);

	FLOW("PCI: CreateDevice, vendor 0x%04x, device 0x%04x, class_base 0x%02x, "
		"class_sub 0x%02x\n", newDev->info.vendor_id, newDev->info.device_id,
		newDev->info.class_base, newDev->info.class_sub);

	// append
	if (parent->child == NULL) {
		parent->child = newDev;
	} else {
		PCIDev *sub = parent->child;
		while (sub->next)
			sub = sub->next;
		sub->next = newDev;
	}

	return newDev;
}


status_t
PCI::_ReadConfig(domain_data *domain, uint8 bus, uint8 device,
	uint8 function, uint16 offset, uint8 size, uint32 *value)
{
	if (device > (domain->max_bus_devices - 1)
		|| function > 7
		|| (size != 1 && size != 2 && size != 4)
		|| (size == 2 && (offset & 3) == 3)
		|| (size == 4 && (offset & 3) != 0)) {
		dprintf("PCI: can't read config for domain %p, %u:%u:%u, offset %u, size %u\n",
			 domain, bus, device, function, offset, size);
		return B_ERROR;
	}

	status_t status = (*domain->controller->read_pci_config)(domain->controller_cookie,
		bus, device, function, offset, size, value);
	if (status != B_OK) {
		dprintf("PCI: failed to read config for domain %p, %u:%u:%u, offset %u, size %u\n",
			domain, bus, device, function, offset, size);
	}
	return status;
}


status_t
PCI::_WriteConfig(domain_data *domain, uint8 bus, uint8 device,
	uint8 function, uint16 offset, uint8 size, uint32 value)
{
	if ((size != 1 && size != 2 && size != 4)
		|| (size == 2 && (offset & 3) == 3)
		|| (size == 4 && (offset & 3) != 0)) {
		dprintf("PCI: can't write config for %p %u:%u:%u (%u, %u)\n",
			 domain, bus, device, function, offset, size);
		return B_ERROR;
	}

	return (*domain->controller->write_pci_config)(domain->controller_cookie,
		bus, device, function, offset, size, value);
}


uint64
PCI::_BarSize(uint64 bits)
{
	if (!bits)
		return 0;

	uint64 size = 1;
	while ((bits & size) == 0)
		size <<= 1;

	return size;
}


size_t
PCI::_GetBarInfo(PCIDev *dev, uint8 offset, uint32 &_ramAddress,
	uint32 &_pciAddress, uint32 &_size, uint8 &flags, uint32 *_highRAMAddress,
	uint32 *_highPCIAddress, uint32 *_highSize)
{
	uint64 pciAddress = ReadConfig(dev, offset, 4);
	WriteConfig(dev, offset, 4, 0xffffffff);
	uint64 size = ReadConfig(dev, offset, 4);
	WriteConfig(dev, offset, 4, pciAddress);

	uint32 mask = PCI_address_memory_32_mask;
	bool is64bit = false;
	if ((pciAddress & PCI_address_space) != 0)
		mask = PCI_address_io_mask;
	else {
		is64bit = (pciAddress & PCI_address_type) == PCI_address_type_64;

		if (is64bit && _highRAMAddress != NULL) {
			uint64 highPCIAddress = ReadConfig(dev, offset + 4, 4);
			WriteConfig(dev, offset + 4, 4, 0xffffffff);
			uint64 highSize = ReadConfig(dev, offset + 4, 4);
			WriteConfig(dev, offset + 4, 4, highPCIAddress);

			pciAddress |= highPCIAddress << 32;
			size |= highSize << 32;
		}
	}

	flags = (uint32)pciAddress & ~mask;
	pciAddress &= ((uint64)0xffffffff << 32) | mask;
	size &= ((uint64)0xffffffff << 32) | mask;

	size = _BarSize(size);
	uint64 ramAddress = pci_ram_address(pciAddress);

	_ramAddress = ramAddress;
	_pciAddress = pciAddress;
	_size = size;
	if (!is64bit)
		return 1;

	if (_highRAMAddress == NULL || _highPCIAddress == NULL || _highSize == NULL)
		panic("64 bit PCI BAR but no space to store high values\n");
	else {
		*_highRAMAddress = ramAddress >> 32;
		*_highPCIAddress = pciAddress >> 32;
		*_highSize = size >> 32;
	}

	return 2;
}


void
PCI::_GetRomBarInfo(PCIDev *dev, uint8 offset, uint32 &_address, uint32 *_size,
	uint8 *_flags)
{
	uint32 oldValue = ReadConfig(dev, offset, 4);
	WriteConfig(dev, offset, 4, 0xfffffffe); // LSB must be 0
	uint32 newValue = ReadConfig(dev, offset, 4);
	WriteConfig(dev, offset, 4, oldValue);

	_address = oldValue & PCI_rom_address_mask;
	if (_size != NULL)
		*_size = _BarSize(newValue & PCI_rom_address_mask);
	if (_flags != NULL)
		*_flags = newValue & 0xf;
}


void
PCI::_ReadBasicInfo(PCIDev *dev)
{
	uint8 virtualBus;

	if (_CreateVirtualBus(dev->domain, dev->bus, &virtualBus) != B_OK) {
		dprintf("PCI: CreateVirtualBus failed, domain %u, bus %u\n", dev->domain, dev->bus);
		return;
	}

	dev->info.vendor_id = ReadConfig(dev, PCI_vendor_id, 2);
	dev->info.device_id = ReadConfig(dev, PCI_device_id, 2);
	dev->info.bus = virtualBus;
	dev->info.device = dev->device;
	dev->info.function = dev->function;
	dev->info.revision = ReadConfig(dev, PCI_revision, 1);
	dev->info.class_api = ReadConfig(dev, PCI_class_api, 1);
	dev->info.class_sub = ReadConfig(dev, PCI_class_sub, 1);
	dev->info.class_base = ReadConfig(dev, PCI_class_base, 1);
	dev->info.line_size = ReadConfig(dev, PCI_line_size, 1);
	dev->info.latency = ReadConfig(dev, PCI_latency, 1);
	// BeOS does not mask off the multifunction bit, developer must use
	// (header_type & PCI_header_type_mask)
	dev->info.header_type = ReadConfig(dev, PCI_header_type, 1);
	dev->info.bist = ReadConfig(dev, PCI_bist, 1);
	dev->info.reserved = 0;
}


void
PCI::_ReadHeaderInfo(PCIDev *dev)
{
	switch (dev->info.header_type & PCI_header_type_mask) {
		case PCI_header_type_generic:
		{
			// disable PCI device address decoding (io and memory) while BARs
			// are modified
			uint16 pcicmd = ReadConfig(dev, PCI_command, 2);
			WriteConfig(dev, PCI_command, 2,
				pcicmd & ~(PCI_command_io | PCI_command_memory));

			// get BAR size infos
			_GetRomBarInfo(dev, PCI_rom_base, dev->info.u.h0.rom_base_pci,
				&dev->info.u.h0.rom_size);
			for (int i = 0; i < 6;) {
				i += _GetBarInfo(dev, PCI_base_registers + 4 * i,
					dev->info.u.h0.base_registers[i],
					dev->info.u.h0.base_registers_pci[i],
					dev->info.u.h0.base_register_sizes[i],
					dev->info.u.h0.base_register_flags[i],
					i < 5 ? &dev->info.u.h0.base_registers[i + 1] : NULL,
					i < 5 ? &dev->info.u.h0.base_registers_pci[i + 1] : NULL,
					i < 5 ? &dev->info.u.h0.base_register_sizes[i + 1] : NULL);
			}

			// restore PCI device address decoding
			WriteConfig(dev, PCI_command, 2, pcicmd);

			dev->info.u.h0.rom_base = (uint32)pci_ram_address(
				dev->info.u.h0.rom_base_pci);

			dev->info.u.h0.cardbus_cis = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_cardbus_cis, 4);
			dev->info.u.h0.subsystem_id = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_subsystem_id, 2);
			dev->info.u.h0.subsystem_vendor_id = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_subsystem_vendor_id,
				2);
			dev->info.u.h0.interrupt_line = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_interrupt_line, 1);
			dev->info.u.h0.interrupt_pin = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_interrupt_pin, 1);
			dev->info.u.h0.min_grant = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_min_grant, 1);
			dev->info.u.h0.max_latency = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_max_latency, 1);
			break;
		}

		case PCI_header_type_PCI_to_PCI_bridge:
		{
			// disable PCI device address decoding (io and memory) while BARs
			// are modified
			uint16 pcicmd = ReadConfig(dev, PCI_command, 2);
			WriteConfig(dev, PCI_command, 2,
				pcicmd & ~(PCI_command_io | PCI_command_memory));

			_GetRomBarInfo(dev, PCI_bridge_rom_base,
				dev->info.u.h1.rom_base_pci);
			for (int i = 0; i < 2;) {
				i += _GetBarInfo(dev, PCI_base_registers + 4 * i,
					dev->info.u.h1.base_registers[i],
					dev->info.u.h1.base_registers_pci[i],
					dev->info.u.h1.base_register_sizes[i],
					dev->info.u.h1.base_register_flags[i],
					i < 1 ? &dev->info.u.h1.base_registers[i + 1] : NULL,
					i < 1 ? &dev->info.u.h1.base_registers_pci[i + 1] : NULL,
					i < 1 ? &dev->info.u.h1.base_register_sizes[i + 1] : NULL);
			}

			// restore PCI device address decoding
			WriteConfig(dev, PCI_command, 2, pcicmd);

			dev->info.u.h1.rom_base = (uint32)pci_ram_address(
				dev->info.u.h1.rom_base_pci);

			dev->info.u.h1.primary_bus = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_primary_bus, 1);
			dev->info.u.h1.secondary_bus = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_secondary_bus, 1);
			dev->info.u.h1.subordinate_bus = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_subordinate_bus, 1);
			dev->info.u.h1.secondary_latency = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_secondary_latency, 1);
			dev->info.u.h1.io_base = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_io_base, 1);
			dev->info.u.h1.io_limit = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_io_limit, 1);
			dev->info.u.h1.secondary_status = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_secondary_status, 2);
			dev->info.u.h1.memory_base = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_memory_base, 2);
			dev->info.u.h1.memory_limit = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_memory_limit, 2);
			dev->info.u.h1.prefetchable_memory_base = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function,
				PCI_prefetchable_memory_base, 2);
			dev->info.u.h1.prefetchable_memory_limit = ReadConfig(
				dev->domain, dev->bus, dev->device, dev->function,
				PCI_prefetchable_memory_limit, 2);
			dev->info.u.h1.prefetchable_memory_base_upper32 = ReadConfig(
				dev->domain, dev->bus, dev->device, dev->function,
				PCI_prefetchable_memory_base_upper32, 4);
			dev->info.u.h1.prefetchable_memory_limit_upper32 = ReadConfig(
				dev->domain, dev->bus, dev->device, dev->function,
				PCI_prefetchable_memory_limit_upper32, 4);
			dev->info.u.h1.io_base_upper16 = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_io_base_upper16, 2);
			dev->info.u.h1.io_limit_upper16 = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_io_limit_upper16, 2);
			dev->info.u.h1.interrupt_line = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_interrupt_line, 1);
			dev->info.u.h1.interrupt_pin = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_interrupt_pin, 1);
			dev->info.u.h1.bridge_control = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_bridge_control, 2);
			dev->info.u.h1.subsystem_id = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_sub_device_id_1, 2);
			dev->info.u.h1.subsystem_vendor_id = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_sub_vendor_id_1, 2);
			break;
		}

		case PCI_header_type_cardbus:
		{
			// for testing only, not final:
			dev->info.u.h2.subsystem_id = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_sub_device_id_2, 2);
			dev->info.u.h2.subsystem_vendor_id = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_sub_vendor_id_2, 2);
			dev->info.u.h2.primary_bus = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_primary_bus_2, 1);
			dev->info.u.h2.secondary_bus = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_secondary_bus_2, 1);
			dev->info.u.h2.subordinate_bus = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_subordinate_bus_2, 1);
			dev->info.u.h2.secondary_latency = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_secondary_latency_2, 1);
			dev->info.u.h2.reserved = 0;
			dev->info.u.h2.memory_base = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_memory_base0_2, 4);
			dev->info.u.h2.memory_limit = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_memory_limit0_2, 4);
			dev->info.u.h2.memory_base_upper32 = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_memory_base1_2, 4);
			dev->info.u.h2.memory_limit_upper32 = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_memory_limit1_2, 4);
			dev->info.u.h2.io_base = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_io_base0_2, 4);
			dev->info.u.h2.io_limit = ReadConfig(dev->domain, dev->bus,
				dev->device, dev->function, PCI_io_limit0_2, 4);
			dev->info.u.h2.io_base_upper32 = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_io_base1_2, 4);
			dev->info.u.h2.io_limit_upper32 = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_io_limit1_2, 4);
			dev->info.u.h2.secondary_status = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_secondary_status_2, 2);
			dev->info.u.h2.bridge_control = ReadConfig(dev->domain,
				dev->bus, dev->device, dev->function, PCI_bridge_control_2, 2);
			break;
		}

		default:
			TRACE(("PCI: Header type unknown (0x%02x)\n", dev->info.header_type));
			break;
	}
}


void
PCI::RefreshDeviceInfo()
{
	for (uint32 domain = 0; domain < fDomainCount; domain++)
		_RefreshDeviceInfo(fDomainData[domain].bus);
}


void
PCI::_RefreshDeviceInfo(PCIBus *bus)
{
	for (PCIDev *dev = bus->child; dev; dev = dev->next) {
		_ReadBasicInfo(dev);
		_ReadHeaderInfo(dev);
		_ReadMSIInfo(dev);
		_ReadMSIXInfo(dev);
		_ReadHtMappingInfo(dev);
		if (dev->child)
			_RefreshDeviceInfo(dev->child);
	}
}


status_t
PCI::ReadConfig(uint8 domain, uint8 bus, uint8 device, uint8 function,
	uint16 offset, uint8 size, uint32 *value)
{
	domain_data *info = _GetDomainData(domain);
	if (info == NULL) {
		KDEBUG_ONLY(panic("PCI: can't read config: domain %d does not exist!",
			 domain));
		return B_ERROR;
	}

	return _ReadConfig(info, bus, device, function, offset, size, value);
}


uint32
PCI::ReadConfig(uint8 domain, uint8 bus, uint8 device, uint8 function,
	uint16 offset, uint8 size)
{
	uint32 value;
	if (ReadConfig(domain, bus, device, function, offset, size, &value)
			!= B_OK)
		return 0xffffffff;

	return value;
}


uint32
PCI::ReadConfig(PCIDev *device, uint16 offset, uint8 size)
{
	uint32 value;
	if (ReadConfig(device->domain, device->bus, device->device,
			device->function, offset, size, &value) != B_OK)
		return 0xffffffff;

	return value;
}


status_t
PCI::WriteConfig(uint8 domain, uint8 bus, uint8 _device, uint8 function,
	uint16 offset, uint8 size, uint32 value)
{
	PCIDev *device = FindDevice(domain, bus, _device, function);
	if (device == NULL) {
		KDEBUG_ONLY(panic("PCI: can't write config: can't find device!"));
		return B_DEVICE_NOT_FOUND;
	}

	return WriteConfig(device, offset, size, value);
}


status_t
PCI::WriteConfig(PCIDev *device, uint16 offset, uint8 size, uint32 value)
{
	domain_data *info = _GetDomainData(device->domain);
	ASSERT(info != NULL);

	status_t status = _WriteConfig(info, device->bus, device->device, device->function,
		offset, size, value);
	if (status != B_OK)
		return status;

	if (offset == PCI_command && size == 2 && (value & PCI_command_master) != 0) {
		// Make sure PCI_command_master is also enabled on all PCI-to-PCI bridges
		// above this device. (Linux does the same when enabling PCI_command_master.)
		for (PCIBus* bus = device->parent; bus != NULL && bus->parent != NULL;
				bus = bus->parent->parent) {
			PCIDev* parent = bus->parent;
			if (parent->info.class_base != PCI_bridge
				|| parent->info.class_sub != PCI_pci
				|| (parent->info.header_type & PCI_header_type_mask)
					!= PCI_header_type_PCI_to_PCI_bridge)
				continue;

			uint16 command = ReadConfig(parent, PCI_command, 2);
			if ((command & PCI_command_master) != 0)
				continue;

			status_t status = _WriteConfig(info,
				parent->bus, parent->device, parent->function,
				PCI_command, 2, command | PCI_command_master);
			if (status != B_OK)
				return status;
			dprintf("PCI: enabled bus-mastering for bridge %d %u:%u:%u",
				parent->domain, parent->bus, parent->device, parent->function);
		}
	}

	return status;
}


status_t
PCI::FindCapability(uint8 domain, uint8 bus, uint8 device, uint8 function,
	uint8 capID, uint8 *offset)
{
	uint16 status = ReadConfig(domain, bus, device, function, PCI_status, 2);
	if (!(status & PCI_status_capabilities)) {
		FLOW("PCI: find_pci_capability ERROR %u:%u:%u capability %#02x "
			"not supported\n", bus, device, function, capID);
		return B_ERROR;
	}

	uint8 headerType = ReadConfig(domain, bus, device, function,
		PCI_header_type, 1);
	uint8 capPointer;

	switch (headerType & PCI_header_type_mask) {
		case PCI_header_type_generic:
		case PCI_header_type_PCI_to_PCI_bridge:
			capPointer = PCI_capabilities_ptr;
			break;
		case PCI_header_type_cardbus:
			capPointer = PCI_capabilities_ptr_2;
			break;
		default:
			TRACE_CAP("PCI: find_pci_capability ERROR %u:%u:%u capability "
				"%#02x unknown header type\n", bus, device, function, capID);
			return B_ERROR;
	}

	capPointer = ReadConfig(domain, bus, device, function, capPointer, 1);
	capPointer &= ~3;
	if (capPointer == 0) {
		TRACE_CAP("PCI: find_pci_capability ERROR %u:%u:%u capability %#02x "
			"empty list\n", bus, device, function, capID);
		return B_NAME_NOT_FOUND;
	}

	for (int i = 0; i < 48; i++) {
		if (ReadConfig(domain, bus, device, function, capPointer, 1) == capID) {
			if (offset != NULL)
				*offset = capPointer;
			return B_OK;
		}

		capPointer = ReadConfig(domain, bus, device, function, capPointer + 1,
			1);
		capPointer &= ~3;

		if (capPointer == 0)
			return B_NAME_NOT_FOUND;
	}

	TRACE_CAP("PCI: find_pci_capability ERROR %u:%u:%u capability %#02x circular list\n", bus, device, function, capID);
	return B_ERROR;
}


status_t
PCI::FindCapability(PCIDev *device, uint8 capID, uint8 *offset)
{
	return FindCapability(device->domain, device->bus, device->device,
		device->function, capID, offset);
}


status_t
PCI::FindExtendedCapability(uint8 domain, uint8 bus, uint8 device,
	uint8 function, uint16 capID, uint16 *offset)
{
	if (FindCapability(domain, bus, device, function, PCI_cap_id_pcie)
		!= B_OK) {
		FLOW("PCI:FindExtendedCapability ERROR %u:%u:%u capability %#02x "
			"not supported\n", bus, device, function, capID);
		return B_ERROR;
	}
	uint16 capPointer = PCI_extended_capability;
	uint32 capability = ReadConfig(domain, bus, device, function,
		capPointer, 4);

	if (capability == 0 || capability == 0xffffffff)
			return B_NAME_NOT_FOUND;

	for (int i = 0; i < 48; i++) {
		if (PCI_extcap_id(capability) == capID) {
			if (offset != NULL)
				*offset = capPointer;
			return B_OK;
		}

		capPointer = PCI_extcap_next_ptr(capability) & ~3;
		if (capPointer < PCI_extended_capability)
			return B_NAME_NOT_FOUND;
		capability = ReadConfig(domain, bus, device, function,
			capPointer, 4);
	}

	TRACE_CAP("PCI:FindExtendedCapability ERROR %u:%u:%u capability %#04x "
		"circular list\n", bus, device, function, capID);
	return B_ERROR;
}


status_t
PCI::FindExtendedCapability(PCIDev *device, uint16 capID, uint16 *offset)
{
	return FindExtendedCapability(device->domain, device->bus, device->device,
		device->function, capID, offset);
}


status_t
PCI::FindHTCapability(uint8 domain, uint8 bus, uint8 device,
	uint8 function, uint16 capID, uint8 *offset)
{
	uint8 capPointer;
	// consider the passed offset as the current ht capability block pointer
	// when it's non zero
	if (offset != NULL && *offset != 0) {
		capPointer = ReadConfig(domain, bus, device, function, *offset + 1,
			1);
	} else if (FindCapability(domain, bus, device, function, PCI_cap_id_ht,
		&capPointer) != B_OK) {
		FLOW("PCI:FindHTCapability ERROR %u:%u:%u capability %#02x "
			"not supported\n", bus, device, function, capID);
		return B_NAME_NOT_FOUND;
	}

	uint16 mask = PCI_ht_command_cap_mask_5_bits;
	if (capID == PCI_ht_command_cap_slave || capID == PCI_ht_command_cap_host)
		mask = PCI_ht_command_cap_mask_3_bits;
	for (int i = 0; i < 48; i++) {
		capPointer &= ~3;
		if (capPointer == 0)
			return B_NAME_NOT_FOUND;

		uint8 capability = ReadConfig(domain, bus, device, function,
			capPointer, 1);
		if (capability == PCI_cap_id_ht) {
			if ((ReadConfig(domain, bus, device, function,
					capPointer + PCI_ht_command, 2) & mask) == capID) {
				if (offset != NULL)
					*offset = capPointer;
				return B_OK;
			}
		}

		capPointer = ReadConfig(domain, bus, device, function, capPointer + 1,
			1);
	}

	TRACE_CAP("PCI:FindHTCapability ERROR %u:%u:%u capability %#04x "
		"circular list\n", bus, device, function, capID);
	return B_ERROR;
}


status_t
PCI::FindHTCapability(PCIDev *device, uint16 capID, uint8 *offset)
{
	return FindHTCapability(device->domain, device->bus, device->device,
		device->function, capID, offset);
}


PCIDev *
PCI::FindDevice(uint8 domain, uint8 bus, uint8 device, uint8 function)
{
	if (domain >= fDomainCount)
		return NULL;

	return _FindDevice(fDomainData[domain].bus, domain, bus, device, function);
}


PCIDev *
PCI::_FindDevice(PCIBus *current, uint8 domain, uint8 bus, uint8 device,
	uint8 function)
{
	if (current->domain == domain) {
		// search device on this bus

		for (PCIDev *child = current->child; child != NULL;
				child = child->next) {
			if (child->bus == bus && child->device == device
				&& child->function == function)
				return child;

			if (child->child != NULL) {
				// search child busses
				PCIDev *found = _FindDevice(child->child, domain, bus, device,
					function);
				if (found != NULL)
					return found;
			}
		}
	}

	return NULL;
}


status_t
PCI::UpdateInterruptLine(uint8 domain, uint8 bus, uint8 _device, uint8 function,
	uint8 newInterruptLineValue)
{
	PCIDev *device = FindDevice(domain, bus, _device, function);
	if (device == NULL)
		return B_ERROR;

	pci_info &info = device->info;
	switch (info.header_type & PCI_header_type_mask) {
		case PCI_header_type_generic:
			info.u.h0.interrupt_line = newInterruptLineValue;
			break;

		case PCI_header_type_PCI_to_PCI_bridge:
			info.u.h1.interrupt_line = newInterruptLineValue;
			break;

		default:
			return B_ERROR;
	}

	return WriteConfig(device, PCI_interrupt_line, 1, newInterruptLineValue);
}


uint8
PCI::GetPowerstate(PCIDev *device)
{
	uint8 capabilityOffset;
	status_t res = FindCapability(device, PCI_cap_id_pm, &capabilityOffset);
	if (res == B_OK) {
		uint32 state = ReadConfig(device, capabilityOffset + PCI_pm_status, 2);
		return (state & PCI_pm_mask);
	}
	return PCI_pm_state_d0;
}


void
PCI::SetPowerstate(PCIDev *device, uint8 newState)
{
	uint8 capabilityOffset;
	status_t res = FindCapability(device, PCI_cap_id_pm, &capabilityOffset);
	if (res == B_OK) {
		uint32 state = ReadConfig(device, capabilityOffset + PCI_pm_status, 2);
		if ((state & PCI_pm_mask) != newState) {
			WriteConfig(device, capabilityOffset + PCI_pm_status, 2,
				(state & ~PCI_pm_mask) | newState);
			if ((state & PCI_pm_mask) == PCI_pm_state_d3)
				snooze(10);
		}
	}
}


status_t
PCI::GetPowerstate(uint8 domain, uint8 bus, uint8 _device, uint8 function,
	uint8* state)
{
	PCIDev *device = FindDevice(domain, bus, _device, function);
	if (device == NULL)
		return B_ERROR;

	*state = GetPowerstate(device);
	return B_OK;
}


status_t
PCI::SetPowerstate(uint8 domain, uint8 bus, uint8 _device, uint8 function,
	uint8 newState)
{
	PCIDev *device = FindDevice(domain, bus, _device, function);
	if (device == NULL)
		return B_ERROR;

	SetPowerstate(device, newState);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
/*!	R5: called by the kernel (msi_assign_interrupt_to_cpu()) with interrupts
	off when an MSI vector moves to another CPU. Writes the new address to the
	device. Only the address changes; the data (the vector) stays.
*/
static bool
pci_msi_retarget(void* cookie, uint32 index, uint64 address)
{
	PCIDev* device = (PCIDev*)cookie;
	msi_info* info = &device->msi;

	// All vectors of a multi-message MSI share one address; one of them
	// cannot move alone.
	if (index != 0 || info->configured_count != 1)
		return false;

	uint8 offset = info->capability_offset;
	bool is64Bit = (info->control_value & PCI_msi_control_64bit) != 0;
	bool canMask = (info->control_value & PCI_msi_control_vector) != 0;
	uint16 maskOffset = offset + (is64Bit ? PCI_msi_mask : PCI_msi_mask - 4);
	uint32 mask = 0;
	if (canMask) {
		mask = gPCI->ReadConfig(device, maskOffset, 4);
		gPCI->WriteConfig(device, maskOffset, 4, mask | 1);
	}

	// One 32-bit write: the high half of an x86 MSI address is 0.
	gPCI->WriteConfig(device, offset + PCI_msi_address, 4,
		address & 0xffffffff);
	if (is64Bit) {
		gPCI->WriteConfig(device, offset + PCI_msi_address_high, 4,
			address >> 32);
	}

	if (canMask)
		gPCI->WriteConfig(device, maskOffset, 4, mask);

	info->address_value = address;
	return true;
}


/*!	R5: as pci_msi_retarget(), for the MSI-X table entry start + \a index.
	The entry is masked while it is rewritten; an interrupt in that time is
	held in the pending bits and sent to the new CPU on unmask.
*/
static bool
pci_msix_retarget(void* cookie, uint32 index, uint64 address)
{
	PCIDev* device = (PCIDev*)cookie;
	msix_info* info = &device->msix;
	if (index >= info->configured_count || info->table_address == 0)
		return false;

	volatile uint32* entry = (uint32*)(info->table_address + 16 * index);
	uint32 control = entry[3];
	entry[3] = control | PCI_msix_vctrl_mask;
	entry[0] = address & 0xffffffff;
	entry[1] = address >> 32;
	// Read back so the writes reach the device before the unmask.
	(void)entry[0];
	entry[3] = control;
	return true;
}
#endif
// SPDX-SnippetEnd

//#pragma mark - MSI

uint32
PCI::GetMSICount(PCIDev *device)
{
	if (!msi_supported())
		return 0;

	msi_info *info = &device->msi;
	if (!info->msi_capable)
		return 0;

	return info->message_count;
}


status_t
PCI::ConfigureMSI(PCIDev *device, uint32 count, uint32 *startVector)
{
	if (!msi_supported())
		return B_UNSUPPORTED;

	if (count == 0 || startVector == NULL)
		return B_BAD_VALUE;

	msi_info *info = &device->msi;
	if (!info->msi_capable)
		return B_UNSUPPORTED;

	if (count > 32 || count > info->message_count
		|| ((count - 1) & count) != 0 /* needs to be a power of 2 */) {
		return B_BAD_VALUE;
	}

	if (info->configured_count != 0)
		return B_BUSY;

	status_t result = msi_allocate_vectors(count, &info->start_vector,
		&info->address_value, &info->data_value);
	if (result != B_OK)
		return result;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
	// R5: the address of the first vector as it is now, in case it moved
	// before the device was set up.
	info->address_value = msi_vector_address(info->start_vector);
#endif
// SPDX-SnippetEnd

	uint8 offset = info->capability_offset;
	WriteConfig(device, offset + PCI_msi_address, 4,
		info->address_value & 0xffffffff);
	if (info->control_value & PCI_msi_control_64bit) {
		WriteConfig(device, offset + PCI_msi_address_high, 4,
			info->address_value >> 32);
		WriteConfig(device, offset + PCI_msi_data_64bit, 2,
			info->data_value);
	} else
		WriteConfig(device, offset + PCI_msi_data, 2, info->data_value);

	info->control_value &= ~PCI_msi_control_mme_mask;
	info->control_value |= (ffs(count) - 1) << 4;
	WriteConfig(device, offset + PCI_msi_control, 2, info->control_value);

	info->configured_count = count;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
	// R5: a move of a vector now reaches the device.
	msi_set_retarget_hook(info->start_vector, count, &pci_msi_retarget,
		device);
#endif
// SPDX-SnippetEnd
	*startVector = info->start_vector;
	return B_OK;
}


status_t
PCI::UnconfigureMSI(PCIDev *device)
{
	if (!msi_supported())
		return B_UNSUPPORTED;

	// try MSI-X
	status_t result = _UnconfigureMSIX(device);
	if (result != B_UNSUPPORTED && result != B_NO_INIT)
		return result;

	msi_info *info =  &device->msi;
	if (!info->msi_capable)
		return B_UNSUPPORTED;

	if (info->configured_count == 0)
		return B_NO_INIT;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
	msi_set_retarget_hook(info->start_vector, info->configured_count, NULL,
		NULL);
#endif
// SPDX-SnippetEnd
	msi_free_vectors(info->configured_count, info->start_vector);

	info->control_value &= ~PCI_msi_control_mme_mask;
	WriteConfig(device, info->capability_offset + PCI_msi_control, 2,
		info->control_value);

	info->configured_count = 0;
	info->address_value = 0;
	info->data_value = 0;
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	The command register for enabling MSI or MSI-X, with bus mastering on:
	an MSI is a memory write by the device, which it can't do without.
	Upstream asserted that the driver had enabled it already, which panicked
	(KDEBUG images) for amdgpu_drm, whose Linux code enables MSI first
	(airos-works/haiku: 2026-11-02 Framework 13 boot panic). It is enabled
	here instead, the parent bridges with it (WriteConfig()).
*/
uint16
PCI::_CommandForMSI(PCIDev* device)
{
	uint16 command = ReadConfig(device, PCI_command, 2);
	if ((command & PCI_command_master) == 0) {
		dprintf("PCI: %u:%u:%u: bus mastering enabled for MSI\n",
			device->bus, device->device, device->function);
		command |= PCI_command_master;
		WriteConfig(device, PCI_command, 2, command);
	}
	return command;
}
// SPDX-SnippetEnd


status_t
PCI::EnableMSI(PCIDev *device)
{
	if (!msi_supported())
		return B_UNSUPPORTED;

	msi_info *info =  &device->msi;
	if (!info->msi_capable)
		return B_UNSUPPORTED;

	if (info->configured_count == 0)
		return B_NO_INIT;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// ensure the pinned interrupt is disabled, and bus mastering enabled
	const uint16 command = _CommandForMSI(device);
	// SPDX-SnippetEnd
	WriteConfig(device, PCI_command, 2, command | PCI_command_int_disable);

	// enable msi generation
	info->control_value |= PCI_msi_control_enable;
	WriteConfig(device, info->capability_offset + PCI_msi_control, 2,
		info->control_value);

	// enable HT msi mapping (if applicable)
	_HtMSIMap(device, info->address_value);

	dprintf("msi enabled: 0x%04" B_PRIx32 "\n",
		ReadConfig(device, info->capability_offset + PCI_msi_control, 2));
	return B_OK;
}


status_t
PCI::DisableMSI(PCIDev *device)
{
	if (!msi_supported())
		return B_UNSUPPORTED;

	// try MSI-X
	status_t result = _DisableMSIX(device);
	if (result != B_UNSUPPORTED && result != B_NO_INIT)
		return result;

	msi_info *info =  &device->msi;
	if (!info->msi_capable)
		return B_UNSUPPORTED;

	if (info->configured_count == 0)
		return B_NO_INIT;

	// disable HT msi mapping (if applicable)
	_HtMSIMap(device, 0);

	// disable msi generation
	info->control_value &= ~PCI_msi_control_enable;
	WriteConfig(device, info->capability_offset + PCI_msi_control, 2,
		info->control_value);

	return B_OK;
}


uint32
PCI::GetMSIXCount(PCIDev *device)
{
	if (!msi_supported())
		return 0;

	msix_info *info = &device->msix;
	if (!info->msix_capable)
		return 0;

	return info->message_count;
}


status_t
PCI::ConfigureMSIX(PCIDev *device, uint32 count, uint32 *startVector)
{
	if (!msi_supported())
		return B_UNSUPPORTED;

	if (count == 0 || startVector == NULL)
		return B_BAD_VALUE;

	msix_info *info = &device->msix;
	if (!info->msix_capable)
		return B_UNSUPPORTED;

	if (count > 32 || count > info->message_count) {
		return B_BAD_VALUE;
	}

	if (info->configured_count != 0)
		return B_BUSY;

	// map the table bar
	size_t tableSize = info->message_count * 16;
	addr_t address;
	phys_addr_t barAddr = device->info.u.h0.base_registers[info->table_bar];
	uchar flags = device->info.u.h0.base_register_flags[info->table_bar];
	if ((flags & PCI_address_type) == PCI_address_type_64) {
		barAddr |= (uint64)device->info.u.h0.base_registers[
			info->table_bar + 1] << 32;
	}
	area_id area = map_physical_memory("msi table map",
		barAddr, tableSize + info->table_offset,
		B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
		(void**)&address);
	if (area < 0)
		return area;
	info->table_area_id = area;
	info->table_address = address + info->table_offset;

	// and the pba bar if necessary
	if (info->table_bar != info->pba_bar) {
		barAddr = device->info.u.h0.base_registers[info->pba_bar];
		flags = device->info.u.h0.base_register_flags[info->pba_bar];
		if ((flags & PCI_address_type) == PCI_address_type_64) {
			barAddr |= (uint64)device->info.u.h0.base_registers[
				info->pba_bar + 1] << 32;
		}
		area = map_physical_memory("msi pba map",
			barAddr, tableSize + info->pba_offset,
			B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
			(void**)&address);
		if (area < 0) {
			delete_area(info->table_area_id);
			info->table_area_id = -1;
			return area;
		}
		info->pba_area_id = area;
	} else
		info->pba_area_id = -1;
	info->pba_address = address + info->pba_offset;

	status_t result = msi_allocate_vectors(count, &info->start_vector,
		&info->address_value, &info->data_value);
	if (result != B_OK) {
		delete_area(info->pba_area_id);
		delete_area(info->table_area_id);
		info->pba_area_id = -1;
		info->table_area_id = -1;
		return result;
	}

	// ensure the memory i/o is enabled
	WriteConfig(device, PCI_command, 2,
		ReadConfig(device, PCI_command, 2) | PCI_command_memory);

	uint32 data_value = info->data_value;
	for (uint32 index = 0; index < count; index++) {
		volatile uint32 *entry = (uint32*)(info->table_address + 16 * index);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: each vector its own address (D1), as it is now.
		uint64 vectorAddress = info->address_value;
#if defined(__i386__) || defined(__x86_64__)
		vectorAddress = msi_vector_address(info->start_vector + index);
#endif
		// SPDX-SnippetEnd
		*(entry + 3) |= PCI_msix_vctrl_mask;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		*entry++ = vectorAddress & 0xffffffff;
		*entry++ = vectorAddress >> 32;
		// SPDX-SnippetEnd
		*entry++ = data_value++;
		*entry &= ~PCI_msix_vctrl_mask;
	}

	info->configured_count = count;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
	// R5: a move of a vector now reaches its table entry.
	msi_set_retarget_hook(info->start_vector, count, &pci_msix_retarget,
		device);
#endif
// SPDX-SnippetEnd

	*startVector = info->start_vector;
	dprintf("msix configured for %" B_PRIu32 " vectors\n", count);
	return B_OK;
}


status_t
PCI::EnableMSIX(PCIDev *device)
{
	if (!msi_supported())
		return B_UNSUPPORTED;

	msix_info *info = &device->msix;
	if (!info->msix_capable)
		return B_UNSUPPORTED;

	if (info->configured_count == 0)
		return B_NO_INIT;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// ensure the pinned interrupt is disabled, and bus mastering enabled
	const uint16 command = _CommandForMSI(device);
	// SPDX-SnippetEnd
	WriteConfig(device, PCI_command, 2, command | PCI_command_int_disable);

	// enable msi-x generation
	info->control_value |= PCI_msix_control_enable;
	WriteConfig(device, info->capability_offset + PCI_msix_control, 2,
		info->control_value);

	// enable HT msi mapping (if applicable)
	_HtMSIMap(device, info->address_value);

	dprintf("msi-x enabled: 0x%04" B_PRIx32 "\n",
		ReadConfig(device, info->capability_offset + PCI_msix_control, 2));
	return B_OK;
}


void
PCI::_HtMSIMap(PCIDev *device, uint64 address)
{
	ht_mapping_info *info = &device->ht_mapping;
	if (!info->ht_mapping_capable)
		return;

	bool enabled = (info->control_value & PCI_ht_command_msi_enable) != 0;
	if ((address != 0) != enabled) {
		if (enabled) {
			info->control_value &= ~PCI_ht_command_msi_enable;
		} else {
			if ((address >> 20) != (info->address_value >> 20))
				return;
			dprintf("ht msi mapping enabled\n");
			info->control_value |= PCI_ht_command_msi_enable;
		}
		WriteConfig(device, info->capability_offset + PCI_ht_command, 2,
			info->control_value);
	}
}


void
PCI::_ReadMSIInfo(PCIDev *device)
{
	if (!msi_supported())
		return;

	msi_info *info = &device->msi;
	info->msi_capable = false;
	status_t result = FindCapability(device->domain, device->bus,
		device->device, device->function, PCI_cap_id_msi,
		&info->capability_offset);
	if (result != B_OK)
		return;

	info->msi_capable = true;
	info->control_value = ReadConfig(device->domain, device->bus,
		device->device, device->function,
		info->capability_offset + PCI_msi_control, 2);
	info->message_count
		= 1 << ((info->control_value & PCI_msi_control_mmc_mask) >> 1);
	info->configured_count = 0;
	info->data_value = 0;
	info->address_value = 0;
}


void
PCI::_ReadMSIXInfo(PCIDev *device)
{
	if (!msi_supported())
		return;

	msix_info *info = &device->msix;
	info->msix_capable = false;
	status_t result = FindCapability(device->domain, device->bus,
		device->device, device->function, PCI_cap_id_msix,
		&info->capability_offset);
	if (result != B_OK)
		return;

	info->msix_capable = true;
	info->control_value = ReadConfig(device->domain, device->bus,
		device->device, device->function,
		info->capability_offset + PCI_msix_control, 2);
	info->message_count
		= (info->control_value & PCI_msix_control_table_size) + 1;
	info->configured_count = 0;
	info->data_value = 0;
	info->address_value = 0;
	info->table_area_id = -1;
	info->pba_area_id = -1;
	uint32 table_value = ReadConfig(device->domain, device->bus,
		device->device, device->function,
		info->capability_offset + PCI_msix_table, 4);
	uint32 pba_value = ReadConfig(device->domain, device->bus,
		device->device, device->function,
		info->capability_offset + PCI_msix_pba, 4);

	info->table_bar = table_value & PCI_msix_bir_mask;
	info->table_offset = table_value & PCI_msix_offset_mask;
	info->pba_bar = pba_value & PCI_msix_bir_mask;
	info->pba_offset = pba_value & PCI_msix_offset_mask;
}


void
PCI::_ReadHtMappingInfo(PCIDev *device)
{
	if (!msi_supported())
		return;

	ht_mapping_info *info = &device->ht_mapping;
	info->ht_mapping_capable = false;

	uint8 offset = 0;
	if (FindHTCapability(device, PCI_ht_command_cap_msi_mapping,
		&offset) == B_OK) {
		info->control_value = ReadConfig(device, offset + PCI_ht_command,
			2);
		info->capability_offset = offset;
		info->ht_mapping_capable = true;
		if ((info->control_value & PCI_ht_command_msi_fixed) != 0) {
#if defined(__i386__) || defined(__x86_64__)
			info->address_value = MSI_ADDRESS_BASE;
#else
			// TODO: investigate what should be set here for non-x86
			dprintf("PCI_ht_command_msi_fixed flag unimplemented\n");
			info->address_value = 0;
#endif
		} else {
			info->address_value = ReadConfig(device, offset
				+ PCI_ht_msi_address_high, 4);
			info->address_value <<= 32;
			info->address_value |= ReadConfig(device, offset
				+ PCI_ht_msi_address_low, 4);
		}
		dprintf("found an ht msi mapping at %#" B_PRIx64 "\n",
			info->address_value);
	}
}


status_t
PCI::_UnconfigureMSIX(PCIDev *device)
{
	msix_info *info =  &device->msix;
	if (!info->msix_capable)
		return B_UNSUPPORTED;

	if (info->configured_count == 0)
		return B_NO_INIT;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
	// R5: no move may touch the table once it starts going away.
	msi_set_retarget_hook(info->start_vector, info->configured_count, NULL,
		NULL);
#endif
// SPDX-SnippetEnd
	// disable msi-x generation
	info->control_value &= ~PCI_msix_control_enable;
	WriteConfig(device, info->capability_offset + PCI_msix_control, 2,
		info->control_value);

	msi_free_vectors(info->configured_count, info->start_vector);
	for (uint8 index = 0; index < info->configured_count; index++) {
		volatile uint32 *entry = (uint32*)(info->table_address + 16 * index);
		if ((*(entry + 3) & PCI_msix_vctrl_mask) == 0)
			*(entry + 3) |= PCI_msix_vctrl_mask;
	}

	if (info->pba_area_id != -1)
		delete_area(info->pba_area_id);
	if (info->table_area_id != -1)
		delete_area(info->table_area_id);
	info->pba_area_id= -1;
	info->table_area_id = -1;

	info->configured_count = 0;
	info->address_value = 0;
	info->data_value = 0;
	return B_OK;
}


status_t
PCI::_DisableMSIX(PCIDev *device)
{
	msix_info *info =  &device->msix;
	if (!info->msix_capable)
		return B_UNSUPPORTED;

	if (info->configured_count == 0)
		return B_NO_INIT;

	// disable HT msi mapping (if applicable)
	_HtMSIMap(device, 0);

	// disable msi-x generation
	info->control_value &= ~PCI_msix_control_enable;
	gPCI->WriteConfig(device, info->capability_offset + PCI_msix_control, 2,
		info->control_value);

	return B_OK;
}


status_t
PCIResourceWindow::AllocateResource(uint64 size, uint64 alignment,
	pci_resource_range& newResource, uint8 flags)
{
	// Find an appropriately sized free range in this window
	// that matches the requested prefetchability and
	// is within the 32-bit address space (if required)
	for (int i = 0; i < fResources.Count(); i++) {
		uint64 resourceAddrAligned = (fResources[i].pci_address + alignment - 1)
			& ~(alignment - 1);
		uint64 resourcePaddingSize = resourceAddrAligned - fResources[i].pci_address;
		uint64 resourceUsableSize = fResources[i].size - resourcePaddingSize;
		if (fResources[i].size > resourcePaddingSize
			&& resourceUsableSize >= size
			&& ((flags & PCI_address_type_64) || fResources[i].pci_address < 0x100000000)
			&& ((flags & PCI_address_prefetchable)
				== (fResources[i].address_type & PCI_address_prefetchable)))
			return ReserveResource(resourceAddrAligned, size, newResource);
	}

	// We couldn't allocate prefetchable memory,
	// try to allocate non-prefetchable instead.
	if ((flags & PCI_address_prefetchable) != 0)
		return AllocateResource(size, alignment, newResource,
			flags & ~PCI_address_prefetchable);
	return B_NO_MEMORY;
}


void
PCIResourceWindow::FreeResource(pci_resource_range resource)
{
	// Add the given resource to the list of resources, so
	// it may be reserved or allocated later
	int i = 0;
	for (; i <= fResources.Count(); i++) {
		if (i == fResources.Count() || fResources[i].pci_address > resource.pci_address)
			break;
	}

	fResources.Insert(resource, i);

	// Try to merge the resource we just added with the
	// previous and next resource, if possible.
	if (i != 0) {
		_MergeResourcesAt(i - 1, i);
		i--;
	}
	if (i != fResources.Count() - 1)
		_MergeResourcesAt(i, i + 1);
}


status_t
PCIResourceWindow::ReserveResource(uint64 start, uint64 size, pci_resource_range& resourceOut)
{
	// Find which resource contains the given start address
	bool found = false;
	int i = 0;
	for (; i < fResources.Count(); i++) {
		auto& resource = fResources[i];
		if (resource.pci_address <= start
				&& (resource.pci_address + resource.size) > start) {
			found = true;
			break;
		}
	}
	if (!found)
		return B_ENTRY_NOT_FOUND;
	if (start + size > fResources[i].pci_address + fResources[i].size) {
		dprintf("PCI: BAR/bridge window 0x%" PRIx64 "-0x%" PRIx64
			" exceeds parent window 0x%" PRIx64 "-0x%" PRIx64 "\n",
			start, start + size,
			fResources[i].pci_address, fResources[i].pci_address + fResources[i].size);
	}

	uint64 offsetWithinResource = (start - fResources[i].pci_address);
	resourceOut.type = fResources[i].type;
	resourceOut.address_type = fResources[i].address_type;
	resourceOut.pci_address = fResources[i].pci_address + offsetWithinResource;
	resourceOut.host_address = fResources[i].host_address + offsetWithinResource;
	resourceOut.size = size;

	// If reserving this range results in a hole in the middle
	// of the range owned by this PCIResourceWindow, we need
	// to add a new range after the hole
	if (fResources[i].size - offsetWithinResource > size) {
		fResources.Insert(pci_resource_range {
			.type = fResources[i].type,
			.address_type = fResources[i].address_type,
			.host_address = (phys_addr_t)(fResources[i].host_address
				+ offsetWithinResource + size),
			.pci_address = (phys_addr_t)(fResources[i].pci_address
				+ offsetWithinResource + size),
			.size = fResources[i].size - offsetWithinResource - size
		}, i + 1);
	}

	// Shrink the range we just reserved from, and delete
	// it if we reserved the whole range
	if (offsetWithinResource == 0)
		fResources.Erase(i);
	else
		fResources[i].size = offsetWithinResource;

	return B_OK;
}


void
PCIResourceWindow::_MergeResourcesAt(int lower, int upper)
{
	// Merge two resources, with the specified indices,
	// if they're adjacent and are the same type.
	auto& resourceLower = fResources[lower];
	auto& resourceUpper = fResources[upper];
	if (resourceLower.type == resourceUpper.type
			&& resourceLower.address_type == resourceUpper.address_type
			&& resourceLower.pci_address + resourceLower.size == resourceUpper.pci_address) {
		resourceLower.size += resourceUpper.size;
		fResources.Erase(upper);
	}
}


//	#pragma mark - sleep


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint16 kPMEEnable = 0x0100;
	// PME_En in the power management status register
static const uint16 kPMEStatus = 0x8000;
	// PME_Status there: writing it clears it
static const uint16 kPMEFromD3 = 0x4000;
	// in the capabilities register: it can signal from D3hot


static inline uint8
saved_config8(PCIDev* device, uint16 offset)
{
	return device->saved_config[offset / 4] >> ((offset % 4) * 8);
}


static inline uint16
saved_config16(PCIDev* device, uint16 offset)
{
	return saved_config8(device, offset)
		| ((uint16)saved_config8(device, offset + 1) << 8);
}


static inline uint32
saved_config32(PCIDev* device, uint16 offset)
{
	return saved_config16(device, offset)
		| ((uint32)saved_config16(device, offset + 2) << 16);
}


/*!	Finds a capability in the saved configuration space. */
static uint8
saved_capability(PCIDev* device, uint8 capabilityID)
{
	if ((saved_config16(device, PCI_status) & PCI_status_capabilities) == 0)
		return 0;

	uint8 headerType = saved_config8(device, PCI_header_type)
		& PCI_header_type_mask;
	uint8 offset = saved_config8(device, headerType == PCI_header_type_cardbus
		? PCI_capabilities_ptr_2 : PCI_capabilities_ptr) & ~3;

	for (int i = 0; offset != 0 && i < 48; i++) {
		if (saved_config8(device, offset) == capabilityID)
			return offset;
		offset = saved_config8(device, offset + 1) & ~3;
	}
	return 0;
}


/*!	The type of a PCI Express function whose extended configuration was saved, 0
	(an endpoint) for all others.
*/
static uint8
saved_express_type(PCIDev* device)
{
	if (!device->extended.saved)
		return 0;
	return (saved_config16(device,
		saved_capability(device, PCI_cap_id_pcie) + 2) >> 4) & 0xf;
}


static bool
is_above_link(PCIDev* device)
{
	return r5_pci_is_above_link(saved_express_type(device));
}


/*!	Whether _RestoreLink() will come by for the link of \a device. */
static bool
is_link_restored(PCIDev* device)
{
	if (!device->extended.saved)
		return false;
	if (is_above_link(device))
		return device->child != NULL;
	PCIDev* above = device->parent->parent;
	return above != NULL && is_above_link(above);
}


// for r5_pci_extended.h
struct pci_extended_access {
	uint32 Read(PCIDev* device, uint16 offset, uint8 size)
	{
		return gPCI->ReadConfig(device, offset, size);
	}

	void Write(PCIDev* device, uint16 offset, uint8 size, uint32 value)
	{
		gPCI->WriteConfig(device, offset, size, value);
	}

	r5_pci_extended_state& State(PCIDev* device)
	{
		return device->extended;
	}

	uint16 LinkControl(PCIDev* device)
	{
		return device->extended.saved
			? saved_capability(device, PCI_cap_id_pcie) + 0x10 : 0;
	}

	uint16 SavedLinkControl(PCIDev* device)
	{
		return saved_config16(device, LinkControl(device));
	}

	PCIDev* First(PCIBus* bus) { return bus->child; }
	PCIDev* Next(PCIDev* device) { return device->next; }

	void Report(PCIDev* device, const char* name, uint32 found, uint32 saved,
		bool isBack)
	{
		dprintf("PCI: %u:%u:%u.%u lost its settings in the sleep: %s was %#"
			B_PRIx32 ", not %#" B_PRIx32 ", %s\n", device->domain,
			device->bus, device->device, device->function, name, found, saved,
			isBack ? "set again" : "and stays so");
	}
};


void
PCI::SaveConfiguration()
{
	for (uint8 i = 0; i < fDomainCount; i++) {
		if (fDomainData[i].bus != NULL)
			_SaveConfiguration(fDomainData[i].bus);
	}
}


/*!	Returns an error when one of the devices did not come back or did not take
	its configuration; the others are restored all the same.
*/
status_t
PCI::RestoreConfiguration()
{
	// One limit for all: a device that was pulled out does not answer. Longer
	// when the firmware switches power on for them first.
	bigtime_t end = system_time()
		+ (r5_sleep_powers_down() ? 10000000 : 2000000);
	status_t result = B_OK;
	for (uint8 i = 0; i < fDomainCount; i++) {
		if (fDomainData[i].bus == NULL)
			continue;
		status_t status = _RestoreConfiguration(fDomainData[i].bus, end);
		if (result == B_OK)
			result = status;
	}

	// Give the devices time to become ready again before their drivers
	// start talking to them.
	snooze(100000);
	return result;
}


void
PCI::_SaveDeviceConfiguration(PCIDev* device)
{
	if (device->powered_down)
		return;
			// saved before that, for another PCI domain
	for (uint16 i = 0; i < B_COUNT_OF(device->saved_config); i++)
		device->saved_config[i] = ReadConfig(device, i * 4, 4);
	const uint16 vendor = device->saved_config[0] & 0xffff;
	device->config_saved = vendor != 0xffff && vendor != 0;

	// In S3 the firmware sets the rest up again, as it always did here.
	memset(&device->extended, 0, sizeof(device->extended));
	const uint8 express = device->config_saved && r5_sleep_powers_down()
		? saved_capability(device, PCI_cap_id_pcie) : 0;
	if (express != 0) {
		pci_extended_access access;
		r5_pci_save_extended(access, device,
			((saved_config16(device, express + 2) >> 4) & 0xf) == 4);
	}

	// Stop the device from asserting PME while the system sleeps:
	// waking from devices is not supported yet, and a device that keeps
	// signalling wake-ups (a network card that was left in wake on LAN
	// mode, for instance) wakes the machine again right away.
	uint8 capability = saved_capability(device, PCI_cap_id_pm);
	if (capability != 0) {
		uint16 control = ReadConfig(device, capability + PCI_pm_status, 2);
		if ((control & kPMEEnable) != 0) {
			WriteConfig(device, capability + PCI_pm_status, 2,
				control & ~kPMEEnable);
		}
	}
}


void
PCI::_SaveConfiguration(PCIBus* bus)
{
	for (PCIDev* device = bus->child; device != NULL; device = device->next) {
		_SaveDeviceConfiguration(device);

		if (device->child != NULL)
			_SaveConfiguration(device->child);
	}
}


status_t
PCI::_RestoreConfiguration(PCIBus* bus, bigtime_t end)
{
	status_t result = B_OK;
	for (PCIDev* device = bus->child; device != NULL; device = device->next) {
		status_t status = B_OK;
		_PowerUp(device);
		if (device->config_saved)
			status = _RestoreDeviceConfiguration(device, end);
		_StopWake(device);
		if (result == B_OK)
			result = status;

		if (device->child != NULL) {
			status = _RestoreConfiguration(device->child, end);
			if (result == B_OK)
				result = status;
			_RestoreLink(device);
		}
	}
	return result;
}


/*!	Both ends of the link below \a port have their configuration, but for the
	power saving of the link.
*/
void
PCI::_RestoreLink(PCIDev* port)
{
	if (!is_above_link(port))
		return;
	pci_extended_access access;
	r5_pci_restore_link(access, port, port->child);
}


//	#pragma mark - the lowest power state, only for S0ix


struct pci_power_tree {
	typedef PCIDev Node;

	PCIDev* First(PCIBus* bus) { return bus->child; }
	PCIDev* Next(PCIDev* device) { return device->next; }
	PCIBus* Below(PCIDev* device) { return device->child; }
	bool PowerDown(PCIDev* device) { return gPCI->PowerDownDevice(device); }
	bool Wakes(PCIDev* device) { return device->wake_sources != 0; }
};


// While the state of a device that may wake the computer changes: the signal
// comes in a thread of ACPI.
static mutex sWakeLock = MUTEX_INITIALIZER("pci wake");


static void
pci_check_wake()
{
	gPCI->CheckWakeDevices();
}


/*!	A message that a device woke (Notify(device, 2)). From a method of the
	firmware that is a wake, also when the method has cleared the device's signal
	already. Without such a method \a wakeSources is 0, and the signal decides.
*/
static void
pci_device_woke(uint32 wakeSources)
{
	if (wakeSources != 0)
		r5_sleep_note_device_wake(wakeSources);
	gPCI->CheckWakeDevices();
}


/*!	After SaveConfiguration(): puts everything on \a bus into D3hot that can go
	there and is not needed.
*/
void
PCI::PowerDown(PCIBus* bus)
{
	r5_sleep_set_device_check(&pci_check_wake);
	pci_power_tree tree;
	if (bus != NULL)
		r5_sleep_power_down(tree, bus);
}


/*!	Returns false when the device stays in D0. */
bool
PCI::PowerDownDevice(PCIDev* device)
{
	if (device->powered_down)
		return true;
	const uint8 capability = device->config_saved
		? saved_capability(device, PCI_cap_id_pm) : 0;
	r5_sleep_pci_device address = { 0, device->device, device->function };
	if (capability == 0
		|| device->domain != 0
			// the drivers' wishes and the firmware's device do not name it
		|| !r5_sleep_class_may_power_down(device->info.class_base,
			device->info.class_sub,
			saved_capability(device, PCI_cap_id_pcie) != 0)
		|| !_GetVirtualBus(device, address.bus)) {
		return false;
	}
	bool keep;
	const uint32 sources = r5_sleep_device_power(&address, &keep);
	if (keep)
		return false;

	// The signal first: the last word of an earlier one is cleared with it.
	const uint16 status = capability + PCI_pm_status;
	uint16 state = ReadConfig(device, status, 2)
		& ~(PCI_pm_mask | kPMEEnable | kPMEStatus);
	const bool wakes = sources != 0
		&& (saved_config16(device, capability + PCI_pm_ctrl) & kPMEFromD3) != 0;
	WriteConfig(device, status, 2, state | PCI_pm_state_d3 | kPMEStatus
		| (wakes ? kPMEEnable : 0));
	snooze(10000);
	if ((ReadConfig(device, status, 2) & PCI_pm_mask) != PCI_pm_state_d3) {
		dprintf("PCI: %u:%u:%u.%u does not go to D3hot\n", device->domain,
			device->bus, device->device, device->function);
		WriteConfig(device, status, 2, state | kPMEStatus);
		snooze(10000);
		return false;
	}
	device->powered_down = true;
	device->wake_sources = wakes ? sources : 0;

	status_t result = B_ENTRY_NOT_FOUND;
	acpi_module_info* acpi = r5_sleep_acpi();
	if (acpi != NULL) {
		result = acpi->set_pci_device_power(address.bus, address.device,
			address.function, false, device->wake_sources, &pci_device_woke);
	}
	dprintf("PCI: %u:%u:%u.%u in D3hot%s, firmware: %s\n", device->domain,
		device->bus, device->device, device->function,
		wakes ? ", may wake the computer" : "",
		result == B_ENTRY_NOT_FOUND ? "nothing to do" : strerror(result));
	return true;
}


/*!	The firmware's part of the way back. The function itself goes to D0 with
	the rest of its configuration.
*/
void
PCI::_PowerUp(PCIDev* device)
{
	uint8 bus;
	if (!device->powered_down || !_GetVirtualBus(device, bus))
		return;
	mutex_lock(&sWakeLock);
	device->powered_down = false;
	mutex_unlock(&sWakeLock);
	acpi_module_info* acpi = r5_sleep_acpi();
	if (acpi == NULL)
		return;
	const status_t status = acpi->set_pci_device_power(bus, device->device,
		device->function, true, 0, NULL);
	if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
		dprintf("PCI: %u:%u:%u.%u: the firmware did not switch it on: %s\n",
			device->domain, device->bus, device->device, device->function,
			strerror(status));
	}
}


/*!	Takes back the PME that was turned on for the sleep. */
void
PCI::_StopWake(PCIDev* device)
{
	if (device->wake_sources == 0)
		return;
	device->wake_sources = 0;
	const uint8 capability = saved_capability(device, PCI_cap_id_pm);
	const uint16 enable
		= saved_config16(device, capability + PCI_pm_status) & kPMEEnable;
	const uint16 state = ReadConfig(device, capability + PCI_pm_status, 2);
	if (state != 0xffff) {
		WriteConfig(device, capability + PCI_pm_status, 2,
			(state & ~kPMEEnable) | enable | kPMEStatus);
	}
}


/*!	Something happened while the computer sleeps, or is about to. More than one
	device can share an event, so all that may wake it are asked. One signal of
	each is enough.
*/
void
PCI::CheckWakeDevices()
{
	MutexLocker _(sWakeLock);
	for (uint8 i = 0; i < fDomainCount; i++) {
		if (fDomainData[i].bus != NULL)
			_CheckWakeDevices(fDomainData[i].bus);
	}
}


void
PCI::_CheckWakeDevices(PCIBus* bus)
{
	for (PCIDev* device = bus->child; device != NULL; device = device->next) {
		const uint32 sources = device->wake_sources;
		if (sources != 0 && device->powered_down) {
			const uint16 status = saved_capability(device, PCI_cap_id_pm)
				+ PCI_pm_status;
			const uint16 state = ReadConfig(device, status, 2);
			if (state != 0xffff && (state & kPMEStatus) != 0) {
				WriteConfig(device, status, 2, state & ~kPMEEnable);
					// (this also clears the status)
				r5_sleep_note_device_wake(sources);
				dprintf("PCI: %u:%u:%u.%u signals a wake\n", device->domain,
					device->bus, device->device, device->function);
			}
		}
		if (device->child != NULL)
			_CheckWakeDevices(device->child);
	}
}


/*!	Writes a register only when it is not \a value. After a sleep that did not
	go on nothing was lost, and a device that works is left alone.
*/
bool
PCI::_RestoreConfig(PCIDev* device, uint16 offset, uint8 size, uint32 value)
{
	if (ReadConfig(device, offset, size) == value)
		return false;
	WriteConfig(device, offset, size, value);
	return true;
}


/*!	The same entries as in ConfigureMSIX(), each to the processor its vector
	belongs to now. Memory access is on again.
*/
void
PCI::_RestoreMSIX(PCIDev* device, uint8 capability)
{
	const uint16 control = saved_config16(device, capability + PCI_msix_control);
	msix_info* msix = &device->msix;
	const uint32 count = msix->table_address != 0
		&& (saved_config16(device, PCI_command) & PCI_command_memory) != 0
		? msix->configured_count : 0;
	bool masked = false;

	for (uint32 i = 0; i < count; i++) {
		volatile uint32* entry = (uint32*)(msix->table_address + 16 * i);
		uint64 address = msix->address_value;
#if defined(__i386__) || defined(__x86_64__)
		address = msi_vector_address(msix->start_vector + i);
#endif
		const uint32 low = address & 0xffffffff;
		const uint32 high = address >> 32;
		const uint32 data = msix->data_value + i;
		if (entry[0] == low && entry[1] == high && entry[2] == data
			&& (entry[3] & PCI_msix_vctrl_mask) == 0) {
			continue;
		}

		if (!masked) {
			WriteConfig(device, capability + PCI_msix_control, 2,
				control | PCI_msix_control_function_mask);
			masked = true;
		}
		entry[3] = entry[3] | PCI_msix_vctrl_mask;
		entry[0] = low;
		entry[1] = high;
		entry[2] = data;
		entry[3] = entry[3] & ~PCI_msix_vctrl_mask;
	}
	_RestoreConfig(device, capability + PCI_msix_control, 2, control);
}


status_t
PCI::_RestoreDeviceConfiguration(PCIDev* device, bigtime_t end)
{
	// Wait until the device responds again. Only its own ID is an answer:
	// where nothing answers a read gives all ones, or 0 when the window to the
	// configuration itself is gone.
	uint32 id;
	while ((id = ReadConfig(device, PCI_vendor_id, 4))
			!= device->saved_config[0]) {
		if (system_time() > end) {
			dprintf("PCI: %u:%u:%u.%u did not come back after the sleep: it "
				"is %#010" B_PRIx32 ", not %#010" B_PRIx32 "\n",
				device->domain, device->bus, device->device, device->function,
				id, device->saved_config[0]);
			return B_DEV_NOT_READY;
		}
		snooze(10000);
	}

	uint8 capability = saved_capability(device, PCI_cap_id_pm);
	if (capability != 0) {
		uint16 state = ReadConfig(device, capability + PCI_pm_status, 2);
		if ((state & PCI_pm_mask) != PCI_pm_state_d0) {
			WriteConfig(device, capability + PCI_pm_status, 2,
				state & ~(PCI_pm_mask | kPMEStatus));
			snooze(10000);
		}
	}

	// Where the device is on the bus, from the first register to the last
	struct {
		uint16	first;
		uint16	last;
		uint8	size;
	} ranges[4];
	int32 rangeCount = 0;
	switch (saved_config8(device, PCI_header_type) & PCI_header_type_mask) {
		case PCI_header_type_generic:
			ranges[rangeCount++] = { PCI_base_registers, PCI_cardbus_cis - 4, 4 };
			ranges[rangeCount++] = { PCI_rom_base, PCI_rom_base, 4 };
			break;

		case PCI_header_type_PCI_to_PCI_bridge:
			ranges[rangeCount++] = { PCI_primary_bus, PCI_primary_bus, 4 };
			ranges[rangeCount++] = { PCI_io_base, PCI_io_base, 2 };
			ranges[rangeCount++] = { PCI_memory_base, PCI_io_limit_upper16, 4 };
			ranges[rangeCount++] = { PCI_bridge_control, PCI_bridge_control, 2 };
			break;
	}
	bool stopped = false;
	for (int32 i = 0; i < rangeCount; i++) {
		const uint8 size = ranges[i].size;
		for (uint16 offset = ranges[i].first; offset <= ranges[i].last;
				offset += size) {
			const uint32 value = size == 4 ? saved_config32(device, offset)
				: saved_config16(device, offset);
			if (ReadConfig(device, offset, size) == value)
				continue;
			if (!stopped) {
				// It must not answer at an address that is half written.
				WriteConfig(device, PCI_command, 2, 0);
				stopped = true;
			}
			WriteConfig(device, offset, size, value);
		}
	}

	// Did it take that? With another address it must not answer at all: that
	// can belong to another device.
	for (int32 i = 0; i < rangeCount; i++) {
		if (ranges[i].size != 4 || ranges[i].first == PCI_rom_base)
			continue;
		for (uint16 offset = ranges[i].first; offset <= ranges[i].last;
				offset += 4) {
			const uint32 value = ReadConfig(device, offset, 4);
			if (value == saved_config32(device, offset))
				continue;
			dprintf("PCI: %u:%u:%u.%u did not take its configuration back "
				"after the sleep: register %#x is %#010" B_PRIx32 ", not %#010"
				B_PRIx32 "\n", device->domain, device->bus, device->device,
				device->function, offset, value,
				saved_config32(device, offset));
			WriteConfig(device, PCI_command, 2, 0);
			return B_IO_ERROR;
		}
	}

	_RestoreConfig(device, PCI_line_size, 1,
		saved_config8(device, PCI_line_size));
	_RestoreConfig(device, PCI_latency, 1, saved_config8(device, PCI_latency));
	_RestoreConfig(device, PCI_interrupt_line, 1,
		saved_config8(device, PCI_interrupt_line));

	if (device->extended.saved) {
		pci_extended_access access;
		r5_pci_restore_extended(access, device);
	}

	capability = saved_capability(device, PCI_cap_id_pcie);
	if (capability != 0) {
		uint16 flags = saved_config16(device, capability + 2);
		uint8 type = (flags >> 4) & 0xf;
		_RestoreConfig(device, capability + 0x08, 2,
			saved_config16(device, capability + 0x08));
		const uint16 link = saved_config16(device, capability + 0x10)
			& ~(1 << 5);
			// without the retrain link bit
		if (is_link_restored(device)
			&& ReadConfig(device, capability + 0x10, 2) != link) {
			// ASPM only when both ends of the link are ready: _RestoreLink()
			WriteConfig(device, capability + 0x10, 2, link & ~kR5PCIASPM);
		} else
			_RestoreConfig(device, capability + 0x10, 2, link);
		if ((flags & (1 << 8)) != 0) {
			_RestoreConfig(device, capability + 0x18, 2,
				saved_config16(device, capability + 0x18));
		}
		if (type == 4 /* root port */) {
			_RestoreConfig(device, capability + 0x1c, 2,
				saved_config16(device, capability + 0x1c));
		}
		if ((flags & 0xf) >= 2) {
			_RestoreConfig(device, capability + 0x28, 2,
				saved_config16(device, capability + 0x28));
			_RestoreConfig(device, capability + 0x30, 2,
				saved_config16(device, capability + 0x30));
		}
	}

	// On AMD systems MSI messages are only forwarded when the HyperTransport
	// MSI mapping is enabled, and that is lost while sleeping.
	ht_mapping_info* htMapping = &device->ht_mapping;
	if (htMapping->ht_mapping_capable) {
		_RestoreConfig(device, htMapping->capability_offset + PCI_ht_command, 2,
			htMapping->control_value);
	}

	capability = saved_capability(device, PCI_cap_id_msi);
	if (capability != 0) {
		uint16 control = saved_config16(device, capability + PCI_msi_control);
		uint8 offset = capability + PCI_msi_address;
		// A vector can have moved to another processor since the save
		// (pci_msi_retarget()).
		uint64 address = saved_config32(device, offset);
		if (device->msi.configured_count > 0)
			address = device->msi.address_value;
		_RestoreConfig(device, offset, 4, address & 0xffffffff);
		offset += 4;
		if ((control & PCI_msi_control_64bit) != 0) {
			_RestoreConfig(device, offset, 4, address >> 32);
			offset += 4;
		}
		_RestoreConfig(device, offset, 2, saved_config16(device, offset));
		offset += 4;
		if ((control & PCI_msi_control_vector) != 0)
			_RestoreConfig(device, offset, 4, saved_config32(device, offset));
		_RestoreConfig(device, capability + PCI_msi_control, 2, control);
	}

	_RestoreConfig(device, PCI_command, 2, saved_config16(device, PCI_command));
	const uint16 command = ReadConfig(device, PCI_command, 2);
	const uint16 decode = PCI_command_io | PCI_command_memory
		| PCI_command_master;
	if (((command ^ saved_config16(device, PCI_command)) & decode) != 0) {
		dprintf("PCI: %u:%u:%u.%u does not turn on again after the sleep: "
			"command %#x, not %#x\n", device->domain, device->bus,
			device->device, device->function, command,
			saved_config16(device, PCI_command));
		return B_IO_ERROR;
	}

	capability = saved_capability(device, PCI_cap_id_msix);
	if (capability != 0)
		_RestoreMSIX(device, capability);

	// _SaveDeviceConfiguration() took this away for the sleep.
	capability = saved_capability(device, PCI_cap_id_pm);
	if (capability != 0 && (saved_config16(device, capability + PCI_pm_status)
			& kPMEEnable) != 0) {
		uint16 state = ReadConfig(device, capability + PCI_pm_status, 2);
		if ((state & kPMEEnable) == 0) {
			WriteConfig(device, capability + PCI_pm_status, 2,
				(state & ~kPMEStatus) | kPMEEnable);
		}
	}

	// clear any errors reported while resuming
	uint16 errors = ReadConfig(device, PCI_status, 2) & 0xf900;
	if (errors != 0)
		WriteConfig(device, PCI_status, 2, errors);
	return B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The old-style driver that reserved \a dev (pci_reserve_device()). */
static bool
pci_get_legacy_driver(device_node* root, PCIDev* dev, char* name, size_t size)
{
	device_attr matchThis[] = {
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "pci"}},
		{B_PCI_DEVICE_DOMAIN, B_UINT8_TYPE, {.ui8 = dev->domain}},
		{B_PCI_DEVICE_BUS, B_UINT8_TYPE, {.ui8 = dev->bus}},
		{B_PCI_DEVICE_DEVICE, B_UINT8_TYPE, {.ui8 = dev->device}},
		{B_PCI_DEVICE_FUNCTION, B_UINT8_TYPE, {.ui8 = dev->function}},
		{NULL}
	};
	device_attr legacyAttrs[] = {
		{B_DEVICE_BUS, B_STRING_TYPE, {.string = "legacy_driver"}},
		{NULL}
	};

	device_node* node = NULL;
	if (gDeviceManager->get_next_child_node(root, matchThis, &node) != B_OK)
		return false;
	device_node* legacy = NULL;
	bool found = gDeviceManager->get_next_child_node(node, legacyAttrs,
		&legacy) == B_OK;
	gDeviceManager->put_node(node);
	if (!found)
		return false;

	device_node* driver = NULL;
	if (gDeviceManager->get_next_child_node(legacy, legacyAttrs, &driver)
			== B_OK) {
		const char* string;
		if (gDeviceManager->get_attr_string(driver, "legacy_driver", &string,
				false) == B_OK) {
			strlcpy(name, string, size);
		}
		gDeviceManager->put_node(driver);
	}
	gDeviceManager->put_node(legacy);
	return true;
}


/*!	The bus number the old PCI module, and so an old-style driver, knows
	\a device by.
*/
bool
PCI::_GetVirtualBus(PCIDev* device, uint8& virtualBus)
{
	for (int i = 0; i < 256; i++) {
		uint8 domain;
		uint8 bus;
		if (ResolveVirtualBus(i, &domain, &bus) == B_OK
			&& domain == device->domain && bus == device->bus) {
			virtualBus = i;
			return true;
		}
	}
	return false;
}


/*!	Finds the devices below \a bus that would not work after a sleep. The
	drivers in the device tree are checked by the device manager; this is
	about the ones it does not know: the old-style drivers, which reserve a
	function or program it through the old PCI module, and the display, which
	works without any driver. They need a sleep hook for that function.
*/
status_t
PCI::_CheckSleep(PCIBus* bus, device_node* root, char* reason, size_t size)
{
	status_t result = B_OK;
	for (PCIDev* device = bus->child; device != NULL; device = device->next) {
		char driver[B_OS_NAME_LENGTH] = "";
		bool needsHook = device->used_by_old_module
			|| device->info.class_base == PCI_display;
		if (pci_get_legacy_driver(root, device, driver, sizeof(driver)))
			needsHook = true;

		uint8 virtualBus;
		if (needsHook && (!_GetVirtualBus(device, virtualBus)
				|| !r5_sleep_has_hook(virtualBus, device->device,
					device->function))) {
			r5_sleep_refuse(reason, size, "the %s %04x:%04x (%u:%u.%u) has no "
				"driver that can sleep%s%s",
				device->info.class_base == PCI_display
					? "graphics card" : "device",
				device->info.vendor_id, device->info.device_id, device->bus,
				device->device, device->function,
				driver[0] != '\0' ? ": " : "", driver);
			result = B_NOT_SUPPORTED;
		}

		if (device->child != NULL) {
			status_t status = _CheckSleep(device->child, root, reason, size);
			if (result == B_OK)
				result = status;
		}
	}
	return result;
}


status_t
PCI::CheckSleep(char* reason, size_t size)
{
	status_t result = B_OK;
	for (uint8 i = 0; i < fDomainCount; i++) {
		if (fDomainData[i].bus == NULL)
			continue;
		status_t status = _CheckSleep(fDomainData[i].bus,
			fDomainData[i].root_node, reason, size);
		if (result == B_OK)
			result = status;
	}
	return result;
}


/*!	An old-style driver programs this device (pci_write_config(), MSI). */
void
PCI::NoteOldModuleUse(uint8 domain, uint8 bus, uint8 _device, uint8 function)
{
	PCIDev* device = FindDevice(domain, bus, _device, function);
	if (device != NULL)
		device->used_by_old_module = true;
}
// SPDX-SnippetEnd
