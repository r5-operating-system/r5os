/*
 * Copyright 2020, Jérôme Duval, jerome.duval@gmail.com.
 * Distributed under the terms of the MIT License.
 */


#include <new>
#include <stdio.h>
#include <string.h>

#include <ACPI.h>
#include <ByteOrder.h>
#include <bus/PCI.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Akakor
// SPDX-License-Identifier: MIT
#include <AutoDeleter.h>
// SPDX-SnippetEnd


#include "pch_i2c.h"


device_manager_info* gDeviceManager;
i2c_for_controller_interface* gI2c;
acpi_module_info* gACPI;


//	#pragma mark -


static void
set_sim(i2c_bus_cookie cookie, i2c_bus sim)
{
	CALLED();
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	bus->sim = sim;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
exec_command(i2c_bus_cookie cookie, i2c_op op, i2c_addr slaveAddress,
	const void *cmdBuffer, size_t cmdLength, void* dataBuffer,
	size_t dataLength)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;

	if (atomic_test_and_set(&bus->busy, 1, 0) != 0)
		return B_BUSY;

	status_t status = pch_i2c_transfer(&bus->r5, op, slaveAddress, cmdBuffer,
		cmdLength, dataBuffer, dataLength);

	atomic_set(&bus->busy, 0);
	return status;
}
// SPDX-SnippetEnd


static acpi_status
pch_i2c_scan_parse_callback(ACPI_RESOURCE *res, void *context)
{
	struct pch_i2c_crs* crs = (struct pch_i2c_crs*)context;

	TRACE("pch_i2c_scan_parse_callback: res type %x\n", res->Type);

	if (res->Type == ACPI_RESOURCE_TYPE_SERIAL_BUS) {
		TRACE("scan_parse_callback:     serial bus type %x\n", res->Data.CommonSerialBus.Type);
		if (res->Data.CommonSerialBus.Type == ACPI_RESOURCE_SERIAL_TYPE_I2C) {
			crs->i2c_addr = B_LENDIAN_TO_HOST_INT16(res->Data.I2cSerialBus.SlaveAddress);
			crs->bus_speed = res->Data.I2cSerialBus.ConnectionSpeed;
		}
	}

	return B_OK;
}


static status_t
acpi_GetInteger(acpi_handle acpiCookie,
	const char* path, int64* number)
{
	acpi_data buf;
	acpi_object_type object;
	buf.pointer = &object;
	buf.length = sizeof(acpi_object_type);

	// Assume that what we've been pointed at is an Integer object, or
	// a method that will return an Integer.
	status_t status = gACPI->evaluate_method(acpiCookie, path, NULL, &buf);
	if (status == B_OK) {
		if (object.object_type == ACPI_TYPE_INTEGER)
			*number = object.integer.integer;
		else
			status = B_BAD_VALUE;
	}
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Akakor
// SPDX-License-Identifier: MIT
/*!	Registers the I2C device that \a object describes, if it is one.

	A device that can not be registered is skipped, and the scan goes on with
	the next one: returning an error would stop the walk over the children of
	the bus, so that a single broken or unrelated child would hide all devices
	that come after it.
*/
// SPDX-SnippetEnd
acpi_status
pch_i2c_scan_bus_callback(acpi_handle object, uint32 nestingLevel,
	void *context, void** returnValue)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)context;
	TRACE("pch_i2c_scan_bus_callback %p\n", object);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	acpi_data buffer;
	buffer.pointer = NULL;
	buffer.length = ACPI_ALLOCATE_BUFFER;
	status_t status = gACPI->ns_handle_to_pathname(object, &buffer);
	if (status != B_OK) {
		ERROR("pch_i2c_scan_bus_callback ns_handle_to_pathname failed: %#"
			B_PRIx32 "\n", status);
		return B_OK;
	}
	MemoryDeleter pathDeleter(buffer.pointer);
	const char* path = (const char*)buffer.pointer;

	// skip absent devices
	int64 sta;
	status = acpi_GetInteger(object, "_STA", &sta);
	// SPDX-SnippetEnd
	if (status == B_OK && (sta & ACPI_STA_DEVICE_PRESENT) == 0)
		return B_OK;

	// Attach devices for I2C resources
	struct pch_i2c_crs crs = { .i2c_addr = UINT16_MAX };
	status = gACPI->walk_resources(object, (ACPI_STRING)"_CRS",
		pch_i2c_scan_parse_callback, &crs);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (status != B_OK) {
		TRACE("%s: no I2C resources (%#" B_PRIx32 "), skipping\n", path,
			status);
		return B_OK;
	}

	if (crs.i2c_addr == UINT16_MAX) {
		TRACE("%s: no I2C address in the device resources, skipping\n",
			path);
		return B_OK;
	}
	// SPDX-SnippetEnd

	TRACE("pch_i2c_scan_bus_callback deviceAddress %x speed %x irq 0x%x\n", crs.i2c_addr, crs.bus_speed, crs.irq);

	char* hid = NULL;
	char* cidList[8] = { NULL };
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	status = gACPI->get_device_info(path, &hid, (char**)&cidList, 8, NULL,
		NULL);
	if (status != B_OK) {
		ERROR("%s: get_device_info failed: %#" B_PRIx32 "\n", path, status);
		return B_OK;
	}
	// SPDX-SnippetEnd

	status = gI2c->register_device(bus->sim, crs.i2c_addr, hid, cidList,
		object);
	free(hid);
	for (int i = 0; cidList[i] != NULL; i++)
		free(cidList[i]);

	TRACE("pch_i2c_scan_bus_callback registered device: %s\n", strerror(status));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (status != B_OK) {
		ERROR("%s: registering the I2C device failed: %s\n", path,
			strerror(status));
	}

	return B_OK;
	// SPDX-SnippetEnd
}


static status_t
scan_bus(i2c_bus_cookie cookie)
{
	CALLED();
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	if (bus->scan_bus != NULL)
		return bus->scan_bus(bus);
	return B_OK;
}


static status_t
acquire_bus(i2c_bus_cookie cookie)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	return mutex_lock(&bus->lock);
}


static void
release_bus(i2c_bus_cookie cookie)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	mutex_unlock(&bus->lock);
}


//	#pragma mark -


static status_t
init_bus(device_node* node, void** bus_cookie)
{
	CALLED();
	status_t status = B_OK;

	driver_module_info* driver;
	pch_i2c_sim_info* bus;
	device_node* parent = gDeviceManager->get_parent_node(node);
	gDeviceManager->get_driver(parent, &driver, (void**)&bus);
	gDeviceManager->put_node(parent);

	TRACE_ALWAYS("init_bus() addr 0x%" B_PRIxPHYSADDR " size 0x%" B_PRIx64
		" irq 0x%" B_PRIx32 "\n", bus->base_addr, bus->map_size, bus->irq);

	bus->wait_read.Init(bus, "pch_i2c bus");
	bus->wait_write.Init(bus, "pch_i2c bus");
	bus->wait_busy.Init(bus, "pch_i2c bus");
	mutex_init(&bus->lock, "pch_i2c");

	bus->registersArea = map_physical_memory("PCHI2C memory mapped registers",
		bus->base_addr, bus->map_size, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
		(void **)&bus->registers);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bus->r5.registers = bus->registers;
	pch_i2c_controller_init(&bus->r5);
	// SPDX-SnippetEnd

	// init bus
	uint32 version = read32(bus->registers + PCH_IC_COMP_VERSION);
	TRACE_ALWAYS("version 0x%" B_PRIx32 "\n", version);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Every LPSS function found on PCI gets the private registers set up,
	// also the ones the generation table does not know.
	if (bus->version >= PCH_SKYLAKE || bus->r5.lpss) {
		bus->capabilities = read32(bus->registers + PCH_SUP_CAPABLITIES);
		TRACE_ALWAYS("init_bus() 0x%" B_PRIx32 " (0x%" B_PRIx32 ")\n",
			(bus->capabilities >> PCH_SUP_CAPABLITIES_TYPE_SHIFT) & PCH_SUP_CAPABLITIES_TYPE_MASK,
			bus->capabilities);
		if (((bus->capabilities >> PCH_SUP_CAPABLITIES_TYPE_SHIFT) & PCH_SUP_CAPABLITIES_TYPE_MASK)
			!= 0) {
			status = B_ERROR;
			ERROR("init_bus() device type not supported\n");
			goto err;
		}

		write32(bus->registers + PCH_SUP_RESETS, 0);
		write32(bus->registers + PCH_SUP_RESETS, PCH_SUP_RESETS_FUNC | PCH_SUP_RESETS_IDMA);

		// The function must know the address of its own registers.
		if (bus->r5.lpss) {
			write32(bus->registers + PCH_SUP_REMAP_ADDR_LO,
				(uint32)bus->r5.lpssBase);
			write32(bus->registers + PCH_SUP_REMAP_ADDR_HI,
				(uint32)((uint64)bus->r5.lpssBase >> 32));
			TRACE_ALWAYS("LPSS out of reset, remap 0x%" B_PRIxPHYSADDR "\n",
				bus->r5.lpssBase);
		}
	}

	// Timings, FIFO depths and the master configuration; the controller
	// stays disabled until a transfer.
	pch_i2c_configure(&bus->r5);
	// SPDX-SnippetEnd

	write32(bus->registers + PCH_IC_INTR_MASK, 0);
	read32(bus->registers + PCH_IC_CLR_INTR);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = install_io_interrupt_handler(bus->irq,
		pch_i2c_handle_interrupt, &bus->r5, 0);
	// SPDX-SnippetEnd
	if (status != B_OK) {
		ERROR("install interrupt handler failed\n");
		goto err;
	}

	*bus_cookie = bus;
	return status;

err:
	if (bus->registersArea >= 0)
		delete_area(bus->registersArea);
	return status;
}


static void
uninit_bus(void* bus_cookie)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)bus_cookie;

	mutex_destroy(&bus->lock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	remove_io_interrupt_handler(bus->irq, pch_i2c_handle_interrupt,
		&bus->r5);
	// SPDX-SnippetEnd
	if (bus->registersArea >= 0)
		delete_area(bus->registersArea);
}


//	#pragma mark -


module_dependency module_dependencies[] = {
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&gDeviceManager },
	{ B_ACPI_MODULE_NAME, (module_info**)&gACPI },
	{ I2C_FOR_CONTROLLER_MODULE_NAME, (module_info**)&gI2c },
	{}
};


static i2c_sim_interface sPchI2cDeviceModule = {
	{
		{
			PCH_I2C_SIM_MODULE_NAME,
			0,
			NULL
		},

		NULL,	// supports device
		NULL,	// register device
		init_bus,
		uninit_bus,
		NULL,	// register child devices
		NULL,	// rescan
		NULL, 	// device removed
	},

	set_sim,
	exec_command,
	scan_bus,
	acquire_bus,
	release_bus,
};


module_info* modules[] = {
	(module_info* )&gPchI2cAcpiDevice,
	(module_info* )&gPchI2cPciDevice,
	(module_info* )&sPchI2cDeviceModule,
	NULL
};
