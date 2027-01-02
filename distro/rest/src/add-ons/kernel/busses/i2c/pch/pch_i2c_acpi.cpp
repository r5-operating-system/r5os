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

#include "pch_i2c.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <r5_sleep.h>
// SPDX-SnippetEnd


struct {
	const char* name;
	pch_version version;
} pch_acpi_devices [] = {
	{"INT33C2", PCH_ATOM},
	{"INT33C3", PCH_ATOM},
	{"INT3332", PCH_ATOM},
	{"INT3433", PCH_ATOM},
	{"INT3442", PCH_ATOM},
	{"INT3443", PCH_ATOM},
	{"INT3444", PCH_ATOM},
	{"INT3445", PCH_ATOM},
	{"INT3446", PCH_ATOM},
	{"INT3447", PCH_ATOM},
	{"80860AAC", PCH_ATOM},
	{"80865AAC", PCH_ATOM},
	{"80860F41", PCH_ATOM},
	{"808622C1", PCH_ATOM},
	{"808662C1", PCH_ATOM},
	{"AMD0010", PCH_ATOM},
	{"AMDI0010", PCH_ATOM},
	{"AMDI0510", PCH_ATOM},
	{"APMC0D0F", PCH_EMAG},
	{NULL, PCH_NONE}
};

typedef struct {
	pch_i2c_sim_info info;
	acpi_device_module_info* acpi;
	acpi_device device;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool cannot_sleep;
	// SPDX-SnippetEnd
} pch_i2c_acpi_sim_info;


static status_t
pch_i2c_acpi_set_powerstate(pch_i2c_acpi_sim_info* info, uint8 power)
{
	status_t status = info->acpi->evaluate_method(info->device,
		power == 1 ? "_PS0" : "_PS3", NULL, NULL);
	return status;
}



static acpi_status
pch_i2c_scan_parse_callback(ACPI_RESOURCE *res, void *context)
{
	struct pch_i2c_crs* crs = (struct pch_i2c_crs*)context;

	if (res->Type == ACPI_RESOURCE_TYPE_IRQ) {
		crs->irq = res->Data.Irq.Interrupts[0];
		crs->irq_triggering = res->Data.Irq.Triggering;
		crs->irq_polarity = res->Data.Irq.Polarity;
		crs->irq_shareable = res->Data.Irq.Shareable;
	} else if (res->Type == ACPI_RESOURCE_TYPE_EXTENDED_IRQ) {
		crs->irq = res->Data.ExtendedIrq.Interrupts[0];
		crs->irq_triggering = res->Data.ExtendedIrq.Triggering;
		crs->irq_polarity = res->Data.ExtendedIrq.Polarity;
		crs->irq_shareable = res->Data.ExtendedIrq.Shareable;
	} else if (res->Type == ACPI_RESOURCE_TYPE_FIXED_MEMORY32) {
		crs->addr_bas = res->Data.FixedMemory32.Address;
		crs->addr_len = res->Data.FixedMemory32.AddressLength;
	} else {
		TRACE_ALWAYS("acpi pch_i2c_scan_parse_callback unknown type %d\n", res->Type);
	}

	return B_OK;
}


//	#pragma mark -


static status_t
acpi_scan_bus(i2c_bus_cookie cookie)
{
	CALLED();
	pch_i2c_acpi_sim_info* bus = (pch_i2c_acpi_sim_info*)cookie;

	bus->acpi->walk_namespace(bus->device, ACPI_TYPE_DEVICE, 1,
		pch_i2c_scan_bus_callback, NULL, bus, NULL);

	return B_OK;
}


static status_t
register_child_devices(void* cookie)
{
	CALLED();

	pch_i2c_acpi_sim_info* bus = (pch_i2c_acpi_sim_info*)cookie;
	device_node* node = bus->info.driver_node;

	char prettyName[25];
	sprintf(prettyName, "PCH I2C Controller");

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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Akakor
// SPDX-License-Identifier: MIT
// Whether the firmware reports the controller as present and enabled.
// Firmware often keeps the ACPI mode controller nodes in the namespace while
// the controllers run in PCI mode, where the PCI variant of this driver
// handles them. Such nodes should report themselves absent in _STA; their
// fixed _CRS address decodes to nothing.
static bool
pch_i2c_acpi_is_enabled(acpi_device_module_info* acpi, acpi_device device)
{
	acpi_object_type object;
	acpi_data buffer;
	buffer.pointer = &object;
	buffer.length = sizeof(object);

	if (acpi->evaluate_method(device, "_STA", NULL, &buffer) != B_OK
		|| object.object_type != ACPI_TYPE_INTEGER) {
		// no _STA: the device is present and enabled (ACPI 6.5, 6.3.7)
		return true;
	}

	const uint64 mask = ACPI_STA_DEVICE_PRESENT | ACPI_STA_DEVICE_ENABLED;
	return (object.integer.integer & mask) == mask;
}


/*!	Bay Trail and Cherry Trail: the bus to the PMIC is shared with the
	P-Unit, which ACPI marks with a _SEM method returning 1.
*/
static bool
pch_i2c_acpi_shares_punit(acpi_device_module_info* acpi, acpi_device device)
{
	acpi_object_type object;
	acpi_data buffer;
	buffer.pointer = &object;
	buffer.length = sizeof(object);
	return acpi->evaluate_method(device, "_SEM", NULL, &buffer) == B_OK
		&& object.object_type == ACPI_TYPE_INTEGER
		&& object.integer.integer == 1;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Intel's controllers that the firmware shows through ACPI (Haswell,
	Broadwell, Bay Trail, Cherry Trail, Braswell). They lose private registers
	in a sleep that nothing here puts back, and some share their bus with the
	P-Unit, which needs it while the computer sleeps. Nobody has tried it on
	one yet.
*/
static bool
cannot_sleep(const char* name)
{
	return strncmp(name, "INT", 3) == 0 || strncmp(name, "8086", 4) == 0;
}


//!	Keeps the computer awake before the first device stops.
static status_t
sleep_check(void* /*cookie*/, char* reason, size_t size)
{
	r5_sleep_refuse(reason, size, "the driver %s cannot sleep",
		PCH_I2C_ACPI_DEVICE_MODULE_NAME);
	return B_NOT_SUPPORTED;
}
// SPDX-SnippetEnd


static status_t
init_device(device_node* node, void** device_cookie)
{
	CALLED();
	status_t status = B_OK;

	pch_i2c_acpi_sim_info* bus = (pch_i2c_acpi_sim_info*)calloc(1,
		sizeof(pch_i2c_acpi_sim_info));
	if (bus == NULL)
		return B_NO_MEMORY;

	acpi_device_module_info* acpi;
	acpi_device device;
	{
		device_node* acpiParent = gDeviceManager->get_parent_node(node);
		gDeviceManager->get_driver(acpiParent, (driver_module_info**)&acpi,
			(void**)&device);

		const char* name;
		if (gDeviceManager->get_attr_string(acpiParent, ACPI_DEVICE_HID_ITEM, &name, false)
			== B_OK) {

			size_t device = 0;

			while (pch_acpi_devices[device].name) {
				if (strcmp(name, pch_acpi_devices[device].name) == 0) {
					bus->info.version = pch_acpi_devices[device].version;
					break;
				}
				device++;
			}
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bus->info.r5.maskRetrigger = pch_i2c_acpi_retriggers_mask(name);
			bus->cannot_sleep = cannot_sleep(name);
			// SPDX-SnippetEnd
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The ACPI device of the controller: its count methods and the
		// devices on its bus name it.
		uint64 handle;
		if (gDeviceManager->get_attr_uint64(acpiParent, ACPI_DEVICE_HANDLE_ITEM,
				&handle, false) == B_OK) {
			bus->info.r5.acpiHandle = (acpi_handle)handle;
		}
		// SPDX-SnippetEnd

		gDeviceManager->put_node(acpiParent);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (!pch_i2c_acpi_is_enabled(acpi, device)) {
		TRACE("skipping disabled I2C controller\n");
		free(bus);
		return B_DEVICE_NOT_FOUND;
	}
	// SPDX-SnippetEnd

	bus->acpi = acpi;
	bus->device = device;
	bus->info.driver_node = node;
	bus->info.scan_bus = acpi_scan_bus;

	// Attach devices for I2C resources
	struct pch_i2c_crs crs = {};
	status = acpi->walk_resources(device, (ACPI_STRING)"_CRS",
		pch_i2c_scan_parse_callback, &crs);
	if (status != B_OK) {
		ERROR("Error while getting I2C devices\n");
		free(bus);
		return status;
	}
	if (crs.addr_bas == 0 || crs.addr_len == 0) {
		TRACE("skipping non configured I2C devices\n");
		free(bus);
		return B_BAD_VALUE;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	// The semaphore is reached through PCI configuration space, so the
	// PCI module is held for as long as the bus uses it.
	if (pch_i2c_acpi_shares_punit(acpi, device)
		&& get_module(B_PCI_MODULE_NAME,
			(module_info**)&bus->info.punit_pci) == B_OK) {
		dprintf("pch_i2c: bus at %#" B_PRIx32 " is shared with the "
			"P-Unit (PMIC bus), using its semaphore\n", crs.addr_bas);
		bus->info.punit_semaphore = true;
	}
	// SPDX-SnippetEnd

	bus->info.base_addr = crs.addr_bas;
	bus->info.map_size = crs.addr_len;
	bus->info.irq = crs.irq;

	pch_i2c_acpi_set_powerstate(bus, 1);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Without memory for the check, suspend_device() still refuses.
	if (bus->cannot_sleep)
		r5_register_sleep_check(&sleep_check, bus);
	// SPDX-SnippetEnd

	*device_cookie = bus;
	return B_OK;
}


static void
uninit_device(void* device_cookie)
{
	pch_i2c_acpi_sim_info* bus = (pch_i2c_acpi_sim_info*)device_cookie;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (bus->cannot_sleep)
		r5_unregister_sleep_check(&sleep_check, bus);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (bus->info.punit_semaphore)
		put_module(B_PCI_MODULE_NAME);
	// SPDX-SnippetEnd
	free(bus);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The bus below has stopped the controller. Nobody else switches it off: one
	that stays on keeps the processor out of its deepest state in S0ix.
*/
static status_t
suspend_device(void* device_cookie, int32 /*state*/)
{
	pch_i2c_acpi_sim_info* bus = (pch_i2c_acpi_sim_info*)device_cookie;
	if (bus->cannot_sleep)
		return B_NOT_SUPPORTED;

	pch_i2c_acpi_set_powerstate(bus, 0);
		// a controller without _PS3 stays on
	return B_OK;
}


static status_t
resume_device(void* device_cookie)
{
	pch_i2c_acpi_set_powerstate((pch_i2c_acpi_sim_info*)device_cookie, 1);
		// a controller without _PS0 is always on
	return B_OK;
}
// SPDX-SnippetEnd


static status_t
register_device(device_node* parent)
{
	device_attr attrs[] = {
		{B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = "PCH I2C ACPI"}},
		{}
	};

	return gDeviceManager->register_node(parent,
		PCH_I2C_ACPI_DEVICE_MODULE_NAME, attrs, NULL, NULL);
}


static float
supports_device(device_node* parent)
{
	const char* bus;

	// make sure parent is a PCH I2C ACPI device node
	if (gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
		< B_OK) {
		return -1;
	}

	if (strcmp(bus, "acpi") != 0)
		return 0.0f;

	// check whether it's really a device
	uint32 device_type;
	if (gDeviceManager->get_attr_uint32(parent, ACPI_DEVICE_TYPE_ITEM,
			&device_type, false) != B_OK
		|| device_type != ACPI_TYPE_DEVICE) {
		return 0.0;
	}

	// check whether it's a PCH I2C device
	const char *name;
	if (gDeviceManager->get_attr_string(parent, ACPI_DEVICE_HID_ITEM, &name,
		false) != B_OK) {
		return 0.0;
	}

	size_t device = 0;

	while (pch_acpi_devices[device].name) {
		if (strcmp(name, pch_acpi_devices[device].name) == 0) {
			TRACE("PCH I2C device found! name %s\n", name);
			return 0.6f;
		}
		device++;
	}

	return 0.0f;
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
driver_module_info gPchI2cAcpiDevice = {
	{
		PCH_I2C_ACPI_DEVICE_MODULE_NAME,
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
	suspend_device,
	resume_device
};
// SPDX-SnippetEnd


