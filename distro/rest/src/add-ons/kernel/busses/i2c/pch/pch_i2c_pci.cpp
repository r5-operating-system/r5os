/*
 * Copyright 2020, Jérôme Duval, jerome.duval@gmail.com.
 * Distributed under the terms of the MIT License.
 */


#include <new>
#include <stdio.h>
#include <string.h>

#include <ACPI.h>
#include <ByteOrder.h>
#include <condition_variable.h>
#include <bus/PCI.h>


#include "pch_i2c.h"


struct {
	uint16 id;
	pch_version version;
} pch_pci_devices [] = {

	/* Unknown */
	{0x0aac, PCH_NONE},
	{0x0aae, PCH_NONE},
	{0x0ab0, PCH_NONE},
	{0x0ab2, PCH_NONE},
	{0x0ab4, PCH_NONE},
	{0x0ab6, PCH_NONE},
	{0x0ab8, PCH_NONE},
	{0x0aba, PCH_NONE},

	{0x1aac, PCH_NONE},
	{0x1aae, PCH_NONE},

	{0x1ab0, PCH_NONE},
	{0x1ab2, PCH_NONE},
	{0x1ab4, PCH_NONE},
	{0x1ab6, PCH_NONE},
	{0x1ab8, PCH_NONE},
	{0x1aba, PCH_NONE},

	{0x4b44, PCH_NONE},
	{0x4b45, PCH_NONE},
	{0x4b4b, PCH_NONE},
	{0x4b4c, PCH_NONE},
	{0x4b78, PCH_NONE},
	{0x4b79, PCH_NONE},
	{0x4b7a, PCH_NONE},
	{0x4b7b, PCH_NONE},

	{0x4dc5, PCH_NONE},
	{0x4dc6, PCH_NONE},
	{0x4de8, PCH_NONE},
	{0x4de9, PCH_NONE},
	{0x4dea, PCH_NONE},
	{0x4deb, PCH_NONE},

	{0x7a4c, PCH_NONE},
	{0x7a4d, PCH_NONE},
	{0x7a4e, PCH_NONE},
	{0x7a4f, PCH_NONE},
	{0x7a7c, PCH_NONE},
	{0x7a7d, PCH_NONE},
	
	{0x98c5, PCH_NONE},
	{0x98c6, PCH_NONE},
	{0x98e8, PCH_NONE},
	{0x98e9, PCH_NONE},
	{0x98ea, PCH_NONE},
	{0x98eb, PCH_NONE},

	{0xa2e0, PCH_NONE},
	{0xa2e1, PCH_NONE},
	{0xa2e2, PCH_NONE},
	{0xa2e3, PCH_NONE},

	/* Baytrail */
	{0x0f41, PCH_ATOM},
	{0x0f42, PCH_ATOM},
	{0x0f43, PCH_ATOM},
	{0x0f44, PCH_ATOM},
	{0x0f45, PCH_ATOM},
	{0x0f46, PCH_ATOM},
	{0x0f47, PCH_ATOM},

	/* Haswell */
	{0x9c61, PCH_HASWELL},
	{0x9c62, PCH_HASWELL},

	/* Braswell */
	{0x22c1, PCH_ATOM},
	{0x22c2, PCH_ATOM},
	{0x22c3, PCH_ATOM},
	{0x22c4, PCH_ATOM},
	{0x22c5, PCH_ATOM},
	{0x22c6, PCH_ATOM},
	{0x22c7, PCH_ATOM},

	/* Skylake */
	{0x9d60, PCH_SKYLAKE},
	{0x9d61, PCH_SKYLAKE},
	{0x9d62, PCH_SKYLAKE},
	{0x9d63, PCH_SKYLAKE},
	{0x9d64, PCH_SKYLAKE},
	{0x9d65, PCH_SKYLAKE},

	/* Kaby Lake */
	{0xa160, PCH_SKYLAKE},
	{0xa161, PCH_SKYLAKE},
	{0xa162, PCH_SKYLAKE}, // ?

	/* Apolo Lake */
	{0x5aac, PCH_APL},
	{0x5aae, PCH_APL},
	{0x5ab0, PCH_APL},
	{0x5ab2, PCH_APL},
	{0x5ab4, PCH_APL},
	{0x5ab6, PCH_APL},
	{0x5ab8, PCH_APL},
	{0x5aba, PCH_APL},

	/* Cannon Lake */
	{0x9dc5, PCH_CANNONLAKE},
	{0x9dc6, PCH_CANNONLAKE},
	{0x9de8, PCH_CANNONLAKE},
	{0x9de9, PCH_CANNONLAKE},
	{0x9dea, PCH_CANNONLAKE},
	{0x9deb, PCH_CANNONLAKE},
	{0xa368, PCH_CANNONLAKE},
	{0xa369, PCH_CANNONLAKE},
	{0xa36a, PCH_CANNONLAKE},
	{0xa36b, PCH_CANNONLAKE},

	/* Comet Lake */
	{0x02e8, PCH_CANNONLAKE},
	{0x02e9, PCH_CANNONLAKE},
	{0x02ea, PCH_CANNONLAKE},
	{0x02eb, PCH_CANNONLAKE},
	{0x02c5, PCH_CANNONLAKE},
	{0x02c6, PCH_CANNONLAKE},
	{0x06e8, PCH_CANNONLAKE},
	{0x06e9, PCH_CANNONLAKE},
	{0x06ea, PCH_CANNONLAKE},
	{0x06eb, PCH_CANNONLAKE},
	{0xa3e0, PCH_CANNONLAKE},
	{0xa3e1, PCH_CANNONLAKE},
	{0xa3e2, PCH_CANNONLAKE},
	{0xa3e3, PCH_CANNONLAKE},

	/* Ice Lake */
	{0x34e8, PCH_TIGERLAKE},
	{0x34e9, PCH_TIGERLAKE},
	{0x34ea, PCH_TIGERLAKE},
	{0x34eb, PCH_TIGERLAKE},
	{0x34c5, PCH_TIGERLAKE},
	{0x34c6, PCH_TIGERLAKE},

	/* Tiger Lake */
	{0x43d8, PCH_TIGERLAKE},
	{0x43e8, PCH_TIGERLAKE},
	{0x43e9, PCH_TIGERLAKE},
	{0x43ea, PCH_TIGERLAKE},
	{0x43eb, PCH_TIGERLAKE},
	{0x43ad, PCH_TIGERLAKE},
	{0x43ae, PCH_TIGERLAKE},
	{0xa0c5, PCH_SKYLAKE},
	{0xa0c6, PCH_SKYLAKE},
	{0xa0d8, PCH_SKYLAKE},
	{0xa0d9, PCH_SKYLAKE},
	{0xa0e8, PCH_SKYLAKE},
	{0xa0e9, PCH_SKYLAKE},
	{0xa0ea, PCH_SKYLAKE},
	{0xa0eb, PCH_SKYLAKE},

	/* Gemini Lake */
	{0x31ac, PCH_GEMINILAKE},
	{0x31ae, PCH_GEMINILAKE},
	{0x31b0, PCH_GEMINILAKE},
	{0x31b2, PCH_GEMINILAKE},
	{0x31b4, PCH_GEMINILAKE},
	{0x31b6, PCH_GEMINILAKE},
	{0x31b8, PCH_GEMINILAKE},
	{0x31ba, PCH_GEMINILAKE},

	/* Alder Lake */
	{0x51e8, PCH_TIGERLAKE},
	{0x51e9, PCH_TIGERLAKE},
	{0x51ea, PCH_TIGERLAKE},
	{0x51eb, PCH_TIGERLAKE},
	{0x51c5, PCH_TIGERLAKE},
	{0x51c6, PCH_TIGERLAKE},
	{0x51d8, PCH_TIGERLAKE},
	{0x51d9, PCH_TIGERLAKE},
	{0x7acc, PCH_TIGERLAKE},
	{0x7acd, PCH_TIGERLAKE},
	{0x7ace, PCH_TIGERLAKE},
	{0x7acf, PCH_TIGERLAKE},
	{0x7afc, PCH_TIGERLAKE},
	{0x7afd, PCH_TIGERLAKE},
	{0x54e8, PCH_TIGERLAKE},
	{0x54e9, PCH_TIGERLAKE},
	{0x54ea, PCH_TIGERLAKE},
	{0x54eb, PCH_TIGERLAKE},
	{0x54c5, PCH_TIGERLAKE},
	{0x54c6, PCH_TIGERLAKE},

	/* Meteor Lake */
	{0x7e50, PCH_TIGERLAKE},
	{0x7e51, PCH_TIGERLAKE},
	{0x7e78, PCH_TIGERLAKE},
	{0x7e79, PCH_TIGERLAKE},
	{0x7e7a, PCH_TIGERLAKE},
	{0x7e7b, PCH_TIGERLAKE},

	{0, PCH_NONE}
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	The input clock and the hold and fall times of each controller, as
	drivers/mfd/intel-lpss-pci.c (Linux 7.3) gives them: the struct
	intel_lpss_platform_info named in each comment and its properties
	"i2c-sda-hold-time-ns", "i2c-sda-falling-time-ns" and
	"i2c-scl-falling-time-ns". A controller that is not in this table keeps
	the timings the firmware left (Linux drives those through acpi_lpss).
*/
struct pch_lpss_info {
	uint32	clock_khz;
	uint32	sda_hold_ns;
	uint32	sda_fall_ns;
	uint32	scl_fall_ns;
};

static const pch_lpss_info kSptI2cInfo = { 120000, 230, 0, 0 };
	// spt_i2c_info
static const pch_lpss_info kBxtI2cInfo = { 133000, 42, 171, 208 };
	// bxt_i2c_info
static const pch_lpss_info kAplI2cInfo = { 133000, 207, 171, 208 };
	// apl_i2c_info
static const pch_lpss_info kGlkI2cInfo = { 133000, 313, 171, 290 };
	// glk_i2c_info
static const pch_lpss_info kCnlI2cInfo = { 216000, 230, 0, 0 };
	// cnl_i2c_info: Cannon Lake and Comet Lake
static const pch_lpss_info kEhlI2cInfo = { 100000, 42, 171, 208 };
	// ehl_i2c_info

static const struct {
	uint16 id;
	const pch_lpss_info* info;
} kLpssI2cDevices[] = {
	{0x0aac, &kBxtI2cInfo}, {0x0aae, &kBxtI2cInfo}, {0x0ab0, &kBxtI2cInfo},
	{0x0ab2, &kBxtI2cInfo}, {0x0ab4, &kBxtI2cInfo}, {0x0ab6, &kBxtI2cInfo},
	{0x0ab8, &kBxtI2cInfo}, {0x0aba, &kBxtI2cInfo},
	{0x1aac, &kBxtI2cInfo}, {0x1aae, &kBxtI2cInfo}, {0x1ab0, &kBxtI2cInfo},
	{0x1ab2, &kBxtI2cInfo}, {0x1ab4, &kBxtI2cInfo}, {0x1ab6, &kBxtI2cInfo},
	{0x1ab8, &kBxtI2cInfo}, {0x1aba, &kBxtI2cInfo},
	{0x4b44, &kEhlI2cInfo}, {0x4b45, &kEhlI2cInfo}, {0x4b4b, &kEhlI2cInfo},
	{0x4b4c, &kEhlI2cInfo}, {0x4b78, &kEhlI2cInfo}, {0x4b79, &kEhlI2cInfo},
	{0x4b7a, &kEhlI2cInfo}, {0x4b7b, &kEhlI2cInfo},
	{0x4dc5, &kBxtI2cInfo}, {0x4dc6, &kBxtI2cInfo}, {0x4de8, &kBxtI2cInfo},
	{0x4de9, &kBxtI2cInfo}, {0x4dea, &kBxtI2cInfo}, {0x4deb, &kBxtI2cInfo},
	{0x7a4c, &kBxtI2cInfo}, {0x7a4d, &kBxtI2cInfo}, {0x7a4e, &kBxtI2cInfo},
	{0x7a4f, &kBxtI2cInfo}, {0x7a7c, &kBxtI2cInfo}, {0x7a7d, &kBxtI2cInfo},
	{0x98c5, &kBxtI2cInfo}, {0x98c6, &kBxtI2cInfo}, {0x98e8, &kBxtI2cInfo},
	{0x98e9, &kBxtI2cInfo}, {0x98ea, &kBxtI2cInfo}, {0x98eb, &kBxtI2cInfo},
	{0xa2e0, &kSptI2cInfo}, {0xa2e1, &kSptI2cInfo}, {0xa2e2, &kSptI2cInfo},
	{0xa2e3, &kSptI2cInfo},
	{0x9d60, &kSptI2cInfo}, {0x9d61, &kSptI2cInfo}, {0x9d62, &kSptI2cInfo},
	{0x9d63, &kSptI2cInfo}, {0x9d64, &kSptI2cInfo}, {0x9d65, &kSptI2cInfo},
	{0xa160, &kSptI2cInfo}, {0xa161, &kSptI2cInfo}, {0xa162, &kSptI2cInfo},
	{0x5aac, &kAplI2cInfo}, {0x5aae, &kAplI2cInfo}, {0x5ab0, &kAplI2cInfo},
	{0x5ab2, &kAplI2cInfo}, {0x5ab4, &kAplI2cInfo}, {0x5ab6, &kAplI2cInfo},
	{0x5ab8, &kAplI2cInfo}, {0x5aba, &kAplI2cInfo},
	{0x9dc5, &kCnlI2cInfo}, {0x9dc6, &kCnlI2cInfo}, {0x9de8, &kCnlI2cInfo},
	{0x9de9, &kCnlI2cInfo}, {0x9dea, &kCnlI2cInfo}, {0x9deb, &kCnlI2cInfo},
	{0xa368, &kCnlI2cInfo}, {0xa369, &kCnlI2cInfo}, {0xa36a, &kCnlI2cInfo},
	{0xa36b, &kCnlI2cInfo},
	{0x02e8, &kCnlI2cInfo}, {0x02e9, &kCnlI2cInfo}, {0x02ea, &kCnlI2cInfo},
	{0x02eb, &kCnlI2cInfo}, {0x02c5, &kCnlI2cInfo}, {0x02c6, &kCnlI2cInfo},
	{0x06e8, &kCnlI2cInfo}, {0x06e9, &kCnlI2cInfo}, {0x06ea, &kCnlI2cInfo},
	{0x06eb, &kCnlI2cInfo},
	{0xa3e0, &kSptI2cInfo}, {0xa3e1, &kSptI2cInfo}, {0xa3e2, &kSptI2cInfo},
	{0xa3e3, &kSptI2cInfo},
	{0x34e8, &kBxtI2cInfo}, {0x34e9, &kBxtI2cInfo}, {0x34ea, &kBxtI2cInfo},
	{0x34eb, &kBxtI2cInfo}, {0x34c5, &kBxtI2cInfo}, {0x34c6, &kBxtI2cInfo},
	{0x43d8, &kBxtI2cInfo}, {0x43e8, &kBxtI2cInfo}, {0x43e9, &kBxtI2cInfo},
	{0x43ea, &kBxtI2cInfo}, {0x43eb, &kBxtI2cInfo}, {0x43ad, &kBxtI2cInfo},
	{0x43ae, &kBxtI2cInfo},
	{0xa0c5, &kSptI2cInfo}, {0xa0c6, &kSptI2cInfo}, {0xa0d8, &kSptI2cInfo},
	{0xa0d9, &kSptI2cInfo}, {0xa0e8, &kSptI2cInfo}, {0xa0e9, &kSptI2cInfo},
	{0xa0ea, &kSptI2cInfo}, {0xa0eb, &kSptI2cInfo},
	{0x31ac, &kGlkI2cInfo}, {0x31ae, &kGlkI2cInfo}, {0x31b0, &kGlkI2cInfo},
	{0x31b2, &kGlkI2cInfo}, {0x31b4, &kGlkI2cInfo}, {0x31b6, &kGlkI2cInfo},
	{0x31b8, &kGlkI2cInfo}, {0x31ba, &kGlkI2cInfo},
	{0x51e8, &kBxtI2cInfo}, {0x51e9, &kBxtI2cInfo}, {0x51ea, &kBxtI2cInfo},
	{0x51eb, &kBxtI2cInfo}, {0x51c5, &kBxtI2cInfo}, {0x51c6, &kBxtI2cInfo},
	{0x51d8, &kBxtI2cInfo}, {0x51d9, &kBxtI2cInfo},
	{0x7acc, &kBxtI2cInfo}, {0x7acd, &kBxtI2cInfo}, {0x7ace, &kBxtI2cInfo},
	{0x7acf, &kBxtI2cInfo}, {0x7afc, &kBxtI2cInfo}, {0x7afd, &kBxtI2cInfo},
	{0x54e8, &kBxtI2cInfo}, {0x54e9, &kBxtI2cInfo}, {0x54ea, &kBxtI2cInfo},
	{0x54eb, &kBxtI2cInfo}, {0x54c5, &kBxtI2cInfo}, {0x54c6, &kBxtI2cInfo},
	{0x7e50, &kBxtI2cInfo}, {0x7e51, &kBxtI2cInfo}, {0x7e78, &kBxtI2cInfo},
	{0x7e79, &kBxtI2cInfo}, {0x7e7a, &kBxtI2cInfo}, {0x7e7b, &kBxtI2cInfo},
	{0, NULL}
};

// PCI_PM_D3HOT_WAIT: the wait after D3hot before the device is used (ms)
static const bigtime_t kD3HotDelay = 10000;
// pcibios_set_cache_line_size() on x86: 64 bytes, in 32-bit words
static const uint8 kCacheLineSize = 64 / 4;
// SPDX-SnippetEnd

typedef struct {
	pch_i2c_sim_info info;
	pci_device_module_info* pci;
	pci_device* device;
	pch_i2c_irq_type irq_type;

	pci_info pciinfo;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	device_node* acpi_node;
// SPDX-SnippetEnd
} pch_i2c_pci_sim_info;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The _BBN of a host bridge: the first bus number under it, 0 without
	the method.
*/
static uint32
host_bridge_bus(device_node* hostBridge)
{
	acpi_device_module_info* acpi;
	acpi_device device;
	if (gDeviceManager->get_driver(hostBridge, (driver_module_info**)&acpi,
			(void**)&device) != B_OK) {
		return 0;
	}

	acpi_object_type object;
	acpi_data buffer;
	buffer.pointer = &object;
	buffer.length = sizeof(object);
	if (acpi->evaluate_method(device, "_BBN", NULL, &buffer) != B_OK
		|| object.object_type != ACPI_TYPE_INTEGER) {
		return 0;
	}
	return (uint32)object.integer.integer;
}


/*!	The ACPI device of this controller (its companion), as
	acpi_pci_find_companion() in drivers/acpi/pci_root.c and
	acpi_find_child_device() find it: a direct child, with this _ADR, of
	the host bridge (PNP0A08 or PNP0A03) whose _BBN is the controller's bus.
	The LPSS controllers sit on the root bus.
*/
static void
pci_find_acpi_companion(pch_i2c_pci_sim_info* bus)
{
	pci_info* pciInfo = &bus->pciinfo;
	uint32 addr = (pciInfo->device << 16) | pciInfo->function;
	if (addr == 0)
		return;

	static const char* const kHostBridgeIDs[] = { "PNP0A08", "PNP0A03" };

	device_node* deviceRoot = gDeviceManager->get_root_node();
	device_node* acpiNode = NULL;
	for (size_t i = 0; i < B_COUNT_OF(kHostBridgeIDs) && acpiNode == NULL;
			i++) {
		device_attr hostAttrs[] = {
			{ B_DEVICE_BUS, B_STRING_TYPE, { .string = "acpi" }},
			{ ACPI_DEVICE_HID_ITEM, B_STRING_TYPE,
				{ .string = kHostBridgeIDs[i] }},
			{ NULL }
		};
		device_node* hostBridge = NULL;
		while (acpiNode == NULL && gDeviceManager->find_child_node(deviceRoot,
				hostAttrs, &hostBridge) == B_OK) {
			if (host_bridge_bus(hostBridge) != pciInfo->bus)
				continue;

			device_attr childAttrs[] = {
				{ B_DEVICE_BUS, B_STRING_TYPE, { .string = "acpi" }},
				{ ACPI_DEVICE_ADDR_ITEM, B_UINT32_TYPE, {.ui32 = addr}},
				{ NULL }
			};
			gDeviceManager->get_next_child_node(hostBridge, childAttrs,
				&acpiNode);
		}
		// find_child_node() released the last one when it found no more.
		if (acpiNode != NULL)
			gDeviceManager->put_node(hostBridge);
	}
	gDeviceManager->put_node(deviceRoot);

	if (acpiNode == NULL) {
		ERROR("init_device() acpi device not found\n");
		return;
	}

	const char* path;
	if (gDeviceManager->get_driver(acpiNode,
			(driver_module_info**)&bus->info.acpi,
			(void**)&bus->info.acpi_cookie) != B_OK
		|| gDeviceManager->get_attr_string(acpiNode, ACPI_DEVICE_PATH_ITEM,
			&path, false) != B_OK
		|| gACPI->get_handle(NULL, path, &bus->info.acpi_object) != B_OK) {
		bus->info.acpi = NULL;
		bus->info.acpi_cookie = NULL;
		bus->info.acpi_object = NULL;
		gDeviceManager->put_node(acpiNode);
		return;
	}
	bus->acpi_node = acpiNode;
}


/*!	pci_power_up() in drivers/pci/pci.c: the platform (ACPI _PS0) first,
	then PMCSR to D0, then PCI_PM_D3HOT_WAIT when the device was in D3hot.
	The X1 Carbon's I2C1 has a _PS0 that clears PMCSR itself.
*/
static void
pci_power_up(pch_i2c_pci_sim_info* bus)
{
	uint8 oldState = bus->pci->get_powerstate(bus->device);

	if (bus->info.acpi != NULL) {
		status_t status = bus->info.acpi->evaluate_method(
			bus->info.acpi_cookie, "_PS0", NULL, NULL);
		TRACE_ALWAYS("init_device() _PS0: %s\n", strerror(status));
	}

	bus->pci->set_powerstate(bus->device, PCI_pm_state_d0);
	if (oldState == PCI_pm_state_d3) {
		TRACE_ALWAYS("init_device() controller was in D3, waiting\n");
		snooze(kD3HotDelay);
	}
}


/*!	pci_try_set_mwi() in drivers/pci/pci.c, which intel_lpss_pci_probe()
	calls: the cache line size first, then Memory Write and Invalidate.
*/
static void
pci_try_set_mwi(pch_i2c_pci_sim_info* bus)
{
	uint8 lineSize = bus->pci->read_pci_config(bus->device, PCI_line_size, 1);
	if (lineSize < kCacheLineSize || (lineSize % kCacheLineSize) != 0) {
		bus->pci->write_pci_config(bus->device, PCI_line_size, 1,
			kCacheLineSize);
		lineSize = bus->pci->read_pci_config(bus->device, PCI_line_size, 1);
		if (lineSize != kCacheLineSize)
			return;
	}

	uint16 command = bus->pci->read_pci_config(bus->device, PCI_command, 2);
	if ((command & PCI_command_mwi) == 0) {
		bus->pci->write_pci_config(bus->device, PCI_command, 2,
			command | PCI_command_mwi);
	}
}


static void
pci_set_lpss_info(pch_i2c_pci_sim_info* bus)
{
	for (size_t i = 0; kLpssI2cDevices[i].id != 0; i++) {
		if (kLpssI2cDevices[i].id != bus->pciinfo.device_id)
			continue;
		const pch_lpss_info* info = kLpssI2cDevices[i].info;
		bus->info.clock_khz = info->clock_khz;
		bus->info.sda_hold_ns = info->sda_hold_ns;
		bus->info.sda_fall_ns = info->sda_fall_ns;
		bus->info.scl_fall_ns = info->scl_fall_ns;
		return;
	}
}
// SPDX-SnippetEnd


//	#pragma mark -


static status_t
pci_scan_bus(i2c_bus_cookie cookie)
{
	CALLED();
	pch_i2c_pci_sim_info* bus = (pch_i2c_pci_sim_info*)cookie;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// init_device() found the ACPI device of this controller
	if (bus->info.acpi == NULL) {
		ERROR("init_bus() acpi device not found\n");
		return B_DEV_CONFIGURATION_ERROR;
	}

	// find out I2C device nodes
	bus->info.acpi->walk_namespace(bus->info.acpi_cookie, ACPI_TYPE_DEVICE, 1,
		pch_i2c_scan_bus_callback, NULL, bus, NULL);
// SPDX-SnippetEnd

	return B_OK;
}


static status_t
register_child_devices(void* cookie)
{
	CALLED();

	pch_i2c_pci_sim_info* bus = (pch_i2c_pci_sim_info*)cookie;
	device_node* node = bus->info.driver_node;

	char prettyName[25];
	sprintf(prettyName, "PCH I2C Controller %" B_PRIu16, 0);

	device_attr attrs[] = {
		// properties of this controller for i2c bus manager
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE,
			{ .string = prettyName }},
		{ B_DEVICE_FIXED_CHILD, B_STRING_TYPE,
			{ .string = I2C_FOR_CONTROLLER_MODULE_NAME }},

		// private data to identify the device
		{ NULL }
	};

	return gDeviceManager->register_node(node, PCH_I2C_SIM_MODULE_NAME,
		attrs, NULL, NULL);
}


static status_t
init_device(device_node* node, void** device_cookie)
{
	CALLED();
	status_t status = B_OK;

	pch_i2c_pci_sim_info* bus = (pch_i2c_pci_sim_info*)calloc(1,
		sizeof(pch_i2c_pci_sim_info));
	if (bus == NULL)
		return B_NO_MEMORY;

	pci_device_module_info* pci;
	pci_device* device;
	{
		device_node* pciParent = gDeviceManager->get_parent_node(node);
		gDeviceManager->get_driver(pciParent, (driver_module_info**)&pci,
			(void**)&device);
		gDeviceManager->put_node(pciParent);
	}

	bus->pci = pci;
	bus->device = device;
	bus->info.driver_node = node;
	bus->info.scan_bus = pci_scan_bus;

	pci_info *pciInfo = &bus->pciinfo;
	pci->get_pci_info(device, pciInfo);

	size_t dev = 0;
	while (pch_pci_devices[dev].id != 0) {
		if (pch_pci_devices[dev].id == pciInfo->device_id) {
			bus->info.version = pch_pci_devices[dev].version;
			break;
		}
		dev++;
	}

	bus->info.base_addr = pciInfo->u.h0.base_registers[0];
	bus->info.map_size = pciInfo->u.h0.base_register_sizes[0];
	if ((pciInfo->u.h0.base_register_flags[0] & PCI_address_type)
			== PCI_address_type_64) {
		bus->info.base_addr |= (uint64)pciInfo->u.h0.base_registers[1] << 32;
		bus->info.map_size |= (uint64)pciInfo->u.h0.base_register_sizes[1] << 32;
	}

	if (bus->info.base_addr == 0) {
		ERROR("PCI BAR not assigned\n");
		free(bus);
		return B_ERROR;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	pci_set_lpss_info(bus);
	pci_find_acpi_companion(bus);

	// enable power
	pci_power_up(bus);
// SPDX-SnippetEnd

	// enable bus master and memory
	uint16 pcicmd = pci->read_pci_config(device, PCI_command, 2);
	pcicmd |= PCI_command_master | PCI_command_memory;
	pci->write_pci_config(device, PCI_command, 2, pcicmd);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	pci_try_set_mwi(bus);
// SPDX-SnippetEnd

	// try MSI-X
	if (pci->get_msix_count(device) >= 1) {
		uint32 vector;
		if (pci->configure_msix(device, 1, &vector) == B_OK
			&& pci->enable_msix(device) == B_OK) {
			TRACE_ALWAYS("using MSI-X vector %" B_PRIu32 "\n", vector);
			bus->info.irq = vector;
			bus->irq_type = PCH_I2C_IRQ_MSI_X_SHARED;
		} else {
			ERROR("couldn't use MSI-X SHARED\n");
		}
	} else if (pci->get_msi_count(device) >= 1) {
		// try MSI
		uint32 vector;
		if (pci->configure_msi(device, 1, &vector) == B_OK
			&& pci->enable_msi(device) == B_OK) {
			TRACE_ALWAYS("using MSI vector %" B_PRIu32 "\n", vector);
			bus->info.irq = vector;
			bus->irq_type = PCH_I2C_IRQ_MSI;
		} else {
			ERROR("couldn't use MSI\n");
		}
	}
	if (bus->irq_type == PCH_I2C_IRQ_LEGACY) {
		bus->info.irq = pciInfo->u.h0.interrupt_line;
		if (bus->info.irq == 0xff)
			bus->info.irq = 0;

		TRACE_ALWAYS("using legacy interrupt %" B_PRIu32 "\n", bus->info.irq);
	}
	if (bus->info.irq == 0) {
		ERROR("PCI IRQ not assigned\n");
		status = B_ERROR;
		goto err;
	}

	*device_cookie = bus;
	return B_OK;

err:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (bus->acpi_node != NULL)
		gDeviceManager->put_node(bus->acpi_node);
// SPDX-SnippetEnd
	free(bus);
	return status;
}


static void
uninit_device(void* device_cookie)
{
	pch_i2c_pci_sim_info* bus = (pch_i2c_pci_sim_info*)device_cookie;
	if (bus->irq_type != PCH_I2C_IRQ_LEGACY) {
		bus->pci->disable_msi(bus->device);
		bus->pci->unconfigure_msi(bus->device);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (bus->acpi_node != NULL)
		gDeviceManager->put_node(bus->acpi_node);
// SPDX-SnippetEnd
	free(bus);
}


static status_t
register_device(device_node* parent)
{
	device_attr attrs[] = {
		{B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = "PCH I2C PCI"}},
		{}
	};

	return gDeviceManager->register_node(parent,
		PCH_I2C_PCI_DEVICE_MODULE_NAME, attrs, NULL, NULL);
}


static float
supports_device(device_node* parent)
{
	const char* bus;
	uint16 vendorID, deviceID;

	// make sure parent is a PCH I2C PCI device node
	if (gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
		< B_OK || gDeviceManager->get_attr_uint16(parent, B_DEVICE_VENDOR_ID,
				&vendorID, false) < B_OK
		|| gDeviceManager->get_attr_uint16(parent, B_DEVICE_ID, &deviceID,
				false) < B_OK) {
		return -1;
	}

	if (strcmp(bus, "pci") != 0)
		return 0.0f;

	if (vendorID == 0x8086) {
		size_t dev = 0;
		bool found = false;

		while (pch_pci_devices[dev].id != 0) {
			if (pch_pci_devices[dev].id == deviceID) {
				found = true;
				break;
			}
			dev++;
		}

		if (!found)
			return 0.0f;

		pci_device_module_info* pci;
		pci_device* device;
		gDeviceManager->get_driver(parent, (driver_module_info**)&pci,
			(void**)&device);
#ifdef TRACE_PCH_I2C
		uint8 pciSubDeviceId = pci->read_pci_config(device, PCI_revision,
			1);

		TRACE("PCH I2C device found! vendor 0x%04x, device 0x%04x, subdevice 0x%02x\n", vendorID,
			deviceID, pciSubDeviceId);
#endif
		return 0.8f;
	}

	return 0.0f;
}


//	#pragma mark -


driver_module_info gPchI2cPciDevice = {
	{
		PCH_I2C_PCI_DEVICE_MODULE_NAME,
		0,
		NULL
	},

	supports_device,
	register_device,
	init_device,
	uninit_device,
	register_child_devices,
	NULL,	// rescan
	NULL,	// device removed
};

