/*
 * Copyright 2026, R5 Operating System Contributors.
 * Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 */


//!	Intel LPSS I2C functions on PCI: the clock of each family, the ACPI
//	device of the function, and the power-up before the registers are used.


#include "pch_i2c_r5.h"

#include <string.h>

#include <PCI.h>


// The PCI power management control and status register, after the
// capability header.
static const uint8 kPowerControlOffset = 4;
static const uint16 kPowerStateMask = 0x3;
// Set: the function keeps its configuration across D3hot to D0.
static const uint16 kPowerNoSoftReset = 1 << 3;
// Write 1 to clear; written as 0 so a pending PME is not lost.
static const uint16 kPowerPMEStatus = 1 << 15;
// The two base address registers a 64-bit BAR0 uses.
static const uint16 kBaseRegisters[] = { 0x10, 0x14 };
static const bigtime_t kD3HotDelay = 10000;
static const bigtime_t kD2Delay = 200;

// 64-byte cache lines, written in dwords.
static const uint8 kCacheLineDwords = 16;


// #pragma mark - clock table


struct clock_family {
	pch_i2c_clock_info	clock;
	const uint16*		ids;
	size_t				count;
};


// 120 MHz input clock
static const uint16 kFamily120MHz[] = {
	0x9d60, 0x9d61, 0x9d62, 0x9d63, 0x9d64, 0x9d65, 0xa0c5, 0xa0c6, 0xa0d8,
	0xa0d9, 0xa0e8, 0xa0e9, 0xa0ea, 0xa0eb, 0xa160, 0xa161, 0xa162, 0xa2e0,
	0xa2e1, 0xa2e2, 0xa2e3, 0xa3e0, 0xa3e1, 0xa3e2, 0xa3e3,
};

// 216 MHz input clock (the touchpad bus of the X1 Carbon Gen 8 is 0x02e9)
static const uint16 kFamily216MHz[] = {
	0x02c5, 0x02c6, 0x02e8, 0x02e9, 0x02ea, 0x02eb, 0x06e8, 0x06e9, 0x06ea,
	0x06eb, 0x9dc5, 0x9dc6, 0x9de8, 0x9de9, 0x9dea, 0x9deb, 0xa368, 0xa369,
	0xa36a, 0xa36b,
};

// 133 MHz input clock, short SDA hold
static const uint16 kFamily133MHz[] = {
	0x0aac, 0x0aae, 0x0ab0, 0x0ab2, 0x0ab4, 0x0ab6, 0x0ab8, 0x0aba, 0x1aac,
	0x1aae, 0x1ab0, 0x1ab2, 0x1ab4, 0x1ab6, 0x1ab8, 0x1aba, 0x34c5, 0x34c6,
	0x34e8, 0x34e9, 0x34ea, 0x34eb, 0x43ad, 0x43ae, 0x43d8, 0x43e8, 0x43e9,
	0x43ea, 0x43eb, 0x4dc5, 0x4dc6, 0x4de8, 0x4de9, 0x4dea, 0x4deb, 0x51c5,
	0x51c6, 0x51d8, 0x51d9, 0x51e8, 0x51e9, 0x51ea, 0x51eb, 0x54c5, 0x54c6,
	0x54e8, 0x54e9, 0x54ea, 0x54eb, 0x7750, 0x7751, 0x7778, 0x7779, 0x777a,
	0x777b, 0x7a4c, 0x7a4d, 0x7a4e, 0x7a4f, 0x7a7c, 0x7a7d, 0x7acc, 0x7acd,
	0x7ace, 0x7acf, 0x7afc, 0x7afd, 0x7e50, 0x7e51, 0x7e78, 0x7e79, 0x7e7a,
	0x7e7b, 0x7f4c, 0x7f4d, 0x7f4e, 0x7f4f, 0x7f7a, 0x7f7b, 0x98c5, 0x98c6,
	0x98e8, 0x98e9, 0x98ea, 0x98eb,
};

// 133 MHz input clock, medium SDA hold
static const uint16 kFamilyApolloLake[] = {
	0x5aac, 0x5aae, 0x5ab0, 0x5ab2, 0x5ab4, 0x5ab6, 0x5ab8, 0x5aba,
};

// 133 MHz input clock, long SDA hold and SCL fall
static const uint16 kFamilyGeminiLake[] = {
	0x31ac, 0x31ae, 0x31b0, 0x31b2, 0x31b4, 0x31b6, 0x31b8, 0x31ba,
};

// 100 MHz input clock
static const uint16 kFamily100MHz[] = {
	0x4b44, 0x4b45, 0x4b4b, 0x4b4c, 0x4b78, 0x4b79, 0x4b7a, 0x4b7b, 0x4d50,
	0x4d51, 0x4d78, 0x4d79, 0x4d7a, 0x4d7b, 0x6e4c, 0x6e4d, 0x6e4e, 0x6e4f,
	0x6e7a, 0x6e7b, 0xa850, 0xa851, 0xa878, 0xa879, 0xa87a, 0xa87b, 0xd350,
	0xd351, 0xd378, 0xd379, 0xd37a, 0xd37b, 0xe350, 0xe351, 0xe378, 0xe379,
	0xe37a, 0xe37b, 0xe450, 0xe451, 0xe478, 0xe479, 0xe47a, 0xe47b,
};

// Clock in Hz, SDA hold, SDA fall and SCL fall in ns.
static const clock_family kClockFamilies[] = {
	{ { 120000000, 230, 300, 300 }, kFamily120MHz,
		B_COUNT_OF(kFamily120MHz) },
	{ { 216000000, 230, 300, 300 }, kFamily216MHz,
		B_COUNT_OF(kFamily216MHz) },
	{ { 133000000, 42, 171, 208 }, kFamily133MHz,
		B_COUNT_OF(kFamily133MHz) },
	{ { 133000000, 207, 171, 208 }, kFamilyApolloLake,
		B_COUNT_OF(kFamilyApolloLake) },
	{ { 133000000, 313, 171, 290 }, kFamilyGeminiLake,
		B_COUNT_OF(kFamilyGeminiLake) },
	{ { 100000000, 42, 171, 208 }, kFamily100MHz,
		B_COUNT_OF(kFamily100MHz) },
};


// ACPI controllers that need the interrupt mask written again before an
// interrupt that is still pending is raised.
static const char* const kMaskRetriggerIDs[] = {
	"AMD0010",
	"AMDI0010",
	"AMDI0019",
	"HJMC3001",
	"HYGO0010",
};


// PCI host bridges.
static const char* const kHostBridgeIDs[] = {
	"PNP0A08",
	"PNP0A03",
};


bool
pch_i2c_lpss_clock(uint16 deviceID, pch_i2c_clock_info* clock)
{
	for (size_t family = 0; family < B_COUNT_OF(kClockFamilies); family++) {
		const clock_family& entry = kClockFamilies[family];
		for (size_t i = 0; i < entry.count; i++) {
			if (entry.ids[i] == deviceID) {
				*clock = entry.clock;
				return true;
			}
		}
	}
	return false;
}


bool
pch_i2c_acpi_retriggers_mask(const char* hid)
{
	if (hid == NULL)
		return false;
	for (size_t i = 0; i < B_COUNT_OF(kMaskRetriggerIDs); i++) {
		if (strcmp(hid, kMaskRetriggerIDs[i]) == 0)
			return true;
	}
	return false;
}


// #pragma mark - ACPI device of a PCI function


static status_t
evaluate_integer(acpi_handle handle, const char* name, uint64* value)
{
	acpi_object_type object;
	acpi_data buffer;
	buffer.pointer = &object;
	buffer.length = sizeof(object);
	if (gACPI->evaluate_method(handle, name, NULL, &buffer) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (object.object_type != ACPI_TYPE_INTEGER)
		return B_BAD_TYPE;
	*value = object.integer.integer;
	return B_OK;
}


static acpi_handle
find_child_with_address(acpi_handle bridge, uint64 address)
{
	acpi_handle child = NULL;
	while (gACPI->get_next_object(ACPI_TYPE_DEVICE, bridge, &child) == B_OK
		&& child != NULL) {
		uint64 childAddress;
		if (evaluate_integer(child, "_ADR", &childAddress) == B_OK
			&& childAddress == address) {
			return child;
		}
	}
	return NULL;
}


/*!	Returns the ACPI device of a PCI function. Only the direct children of
	the host bridge of that PCI bus are looked at: another bus can have a
	device with the same address.
*/
acpi_handle
pch_i2c_pci_companion(const pci_info* info)
{
	const uint64 address = ((uint64)info->device << 16) | info->function;

	for (size_t id = 0; id < B_COUNT_OF(kHostBridgeIDs); id++) {
		char path[256];
		for (uint32 index = 0; gACPI->get_device(kHostBridgeIDs[id], index,
				path, sizeof(path)) == B_OK; index++) {
			acpi_handle bridge;
			if (gACPI->get_handle(NULL, path, &bridge) != B_OK)
				continue;

			uint64 busNumber;
			if (evaluate_integer(bridge, "_BBN", &busNumber) != B_OK)
				busNumber = 0;
			if (busNumber != info->bus)
				continue;

			acpi_handle child = find_child_with_address(bridge, address);
			if (child != NULL)
				return child;
		}
	}

	return NULL;
}


// #pragma mark - power-up


/*!	Puts the function in D0: first through ACPI, then through the PCI power
	management register, with the wait the PCI specification asks for.
*/
void
pch_i2c_pci_power_up(pci_device_module_info* pci, pci_device* device,
	acpi_handle companion)
{
	if (companion != NULL) {
		acpi_handle method;
		if (gACPI->get_handle(companion, "_PS0", &method) == B_OK) {
			status_t status = gACPI->evaluate_method(companion, "_PS0", NULL,
				NULL);
			PCH_I2C_LOG("ACPI _PS0: %s\n", strerror(status));
		}
	}

	uint8 capability;
	if (pci->find_pci_capability(device, PCI_cap_id_pm, &capability)
			!= B_OK) {
		PCH_I2C_LOG("no PCI power management capability\n");
		return;
	}

	const uint16 control = capability + kPowerControlOffset;
	uint16 value = pci->read_pci_config(device, control, 2);
	uint16 state = value & kPowerStateMask;
	if (state == PCI_pm_state_d0)
		return;

	// A function without No_Soft_Reset loses its configuration on the way
	// from D3hot to D0: keep the base address registers to write back.
	bool restore = state == PCI_pm_state_d3
		&& (value & kPowerNoSoftReset) == 0;
	uint32 bars[B_COUNT_OF(kBaseRegisters)];
	for (size_t i = 0; i < B_COUNT_OF(kBaseRegisters); i++)
		bars[i] = pci->read_pci_config(device, kBaseRegisters[i], 4);

	// Only the power state changes; PME_En and the rest stay.
	pci->write_pci_config(device, control, 2,
		value & ~(kPowerStateMask | kPowerPMEStatus));
	if (state == PCI_pm_state_d3)
		snooze(kD3HotDelay);
	else if (state == PCI_pm_state_d2)
		snooze(kD2Delay);

	if (restore) {
		for (size_t i = 0; i < B_COUNT_OF(kBaseRegisters); i++)
			pci->write_pci_config(device, kBaseRegisters[i], 4, bars[i]);
	}

	uint16 now = pci->read_pci_config(device, control, 2) & kPowerStateMask;
	PCH_I2C_LOG("power state D%u -> D%u\n", state, now);
}


/*!	Sets the cache line size and memory write and invalidate. The bit stays
	off when the function does not keep it.
*/
void
pch_i2c_pci_enable_mwi(pci_device_module_info* pci, pci_device* device)
{
	pci->write_pci_config(device, PCI_line_size, 1, kCacheLineDwords);

	uint16 command = pci->read_pci_config(device, PCI_command, 2);
	pci->write_pci_config(device, PCI_command, 2,
		command | PCI_command_mwi);
	if ((pci->read_pci_config(device, PCI_command, 2) & PCI_command_mwi)
			== 0) {
		pci->write_pci_config(device, PCI_command, 2,
			command & ~PCI_command_mwi);
	}
}
