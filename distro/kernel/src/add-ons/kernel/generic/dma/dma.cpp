/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The DMA mapping layer (DMA.h, docs/KERNEL.md "DMA mapping and the IOMMU").

	Turns "this memory, for this device" into the address the device must
	use. When it is first loaded (at the latest by the kernel, right after
	the device manager starts) it turns the IOMMU on, if the kernel settings
	say "iommu true" and the boot menu does not say "Disable IOMMU". Every
	device starts in pass-through: the address it hands out is the physical
	address, with or without an IOMMU.
	Round 2: a device whose DMA path maps everything through this module
	asks for translation with request_translation(); it is translated only
	when its driver is named on the "iommu_translate" line of the kernel
	settings. Its addresses then come from the vendor module's I/O page
	table. An id the firmware does not list stays blocked and gets an error,
	never a wrong address.
*/


#include <DMA.h>

#include <new>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>
#include <bus/PCI.h>
#include <device_manager.h>

#include <interrupts.h>
#include <r5_iommu.h>
#include <safemode.h>


#define TRACE_ALWAYS(a...)	dprintf("dma: " a)


// The size of dma_device_info in DMA.h version 1 (generic/dma/v1): up to
// and including iommu[]. Fields added later come after it.
static const size_t kDeviceInfoSizeV1 = offsetof(dma_device_info, iommu)
	+ B_OS_NAME_LENGTH;


struct dma_device_cookie {
	uint32	domain;
	uint8	bus;
	uint8	device;
	uint8	function;
};


// The vendor modules, tried in this order. Later: Intel VT-d on x86, the
// SMMU on ARM64, the RISC-V IOMMU.
static const char* const kIOMMUModules[] = {
#if defined(__x86_64__)
	R5_IOMMU_AMD_VI_MODULE_NAME,
#endif
	NULL
};


static device_manager_info* sDeviceManager;
static r5_iommu_module_info* sIOMMU;
static const char* sIOMMUModuleName;

// The driver names on the "iommu_translate" line; set once at start.
static const int32 kMaxTranslateNames = 8;
static char sTranslateNames[kMaxTranslateNames][B_OS_NAME_LENGTH];
static int32 sTranslateNameCount;


static uint32
device_mode(const dma_device_cookie* device)
{
	if (sIOMMU == NULL)
		return B_DMA_NO_IOMMU;
	return sIOMMU->device_mode(device->domain, device->bus, device->device,
		device->function);
}


static bool
valid_flags(uint32 flags)
{
	// the lock_memory() flags
	return (flags & ~(uint32)(B_DMA_IO | B_READ_DEVICE)) == 0;
}


//! Reads "iommu_translate <driver> [<driver> ...]" (spaces or commas).
static void
read_translate_setting()
{
	char buffer[256];
	size_t size = sizeof(buffer);
	if (get_safemode_option(R5_IOMMU_TRANSLATE_SETTING, buffer, &size)
			!= B_OK) {
		TRACE_ALWAYS("no \"%s\" line: no device is translated\n",
			R5_IOMMU_TRANSLATE_SETTING);
		return;
	}
	buffer[sizeof(buffer) - 1] = '\0';

	char* next = buffer;
	while (*next != '\0') {
		while (*next == ' ' || *next == '\t' || *next == ',')
			next++;
		if (*next == '\0')
			break;
		char* name = next;
		while (*next != '\0' && *next != ' ' && *next != '\t'
			&& *next != ',') {
			next++;
		}
		if (*next != '\0')
			*next++ = '\0';

		if (sTranslateNameCount == kMaxTranslateNames) {
			TRACE_ALWAYS("%s: more than %" B_PRId32 " drivers, \"%s\" and "
				"the rest skipped\n", R5_IOMMU_TRANSLATE_SETTING,
				kMaxTranslateNames, name);
			break;
		}
		strlcpy(sTranslateNames[sTranslateNameCount++], name,
			B_OS_NAME_LENGTH);
		TRACE_ALWAYS("translation asked for driver %s\n", name);
	}
}


static bool
translation_wanted(const char* driverName)
{
	if (driverName == NULL)
		return false;
	for (int32 i = 0; i < sTranslateNameCount; i++) {
		if (strcmp(sTranslateNames[i], driverName) == 0)
			return true;
	}
	return false;
}


static void
start_iommu()
{
	if (get_safemode_boolean(B_SAFEMODE_DISABLE_IOMMU, false)) {
		TRACE_ALWAYS("IOMMU off (\"Disable IOMMU\" in the boot menu)\n");
		return;
	}
	if (get_safemode_boolean(B_SAFEMODE_SAFE_MODE, false)) {
		// Safe mode starts with the fewest moving parts, like the EFI
		// runtime module.
		TRACE_ALWAYS("IOMMU off (Safe mode)\n");
		return;
	}
	if (!get_safemode_boolean(R5_IOMMU_KERNEL_SETTING, false)) {
		TRACE_ALWAYS("IOMMU off (no \"%s true\" in the kernel settings)\n",
			R5_IOMMU_KERNEL_SETTING);
		return;
	}

	bool found = false;
	for (int32 i = 0; kIOMMUModules[i] != NULL; i++) {
		r5_iommu_module_info* iommu;
		if (get_module(kIOMMUModules[i], (module_info**)&iommu) != B_OK) {
			TRACE_ALWAYS("%s is not installed\n", kIOMMUModules[i]);
			continue;
		}

		status_t status = iommu->start();
		if (status == B_OK) {
			sIOMMU = iommu;
			sIOMMUModuleName = kIOMMUModules[i];
			TRACE_ALWAYS("IOMMU on (%s), every device in pass-through\n",
				iommu->name);
			if (iommu->translate_device != NULL && iommu->map != NULL
				&& iommu->unmap != NULL) {
				read_translate_setting();
			}
			return;
		}

		if (status != B_ENTRY_NOT_FOUND) {
			TRACE_ALWAYS("%s did not start: %s; IOMMU off\n", iommu->name,
				strerror(status));
			found = true;
		}
		put_module(kIOMMUModules[i]);
	}

	if (!found)
		TRACE_ALWAYS("no IOMMU found; physical addresses\n");
}


//	#pragma mark - module calls


static status_t
dma_get_pci_device(uint32 domain, uint8 bus, uint8 device, uint8 function,
	dma_device* _device)
{
	if (_device == NULL || device > 31 || function > 7)
		return B_BAD_VALUE;

	dma_device_cookie* cookie = new(std::nothrow) dma_device_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;

	cookie->domain = domain;
	cookie->bus = bus;
	cookie->device = device;
	cookie->function = function;
	*_device = cookie;
	return B_OK;
}


static status_t
dma_get_node_device(device_node* node, dma_device* _device)
{
	if (node == NULL || _device == NULL)
		return B_BAD_VALUE;
	if (sDeviceManager == NULL)
		return B_NOT_SUPPORTED;

	// The PCI bus manager sets the B_PCI_DEVICE_* attributes only on the
	// nodes it registers; a recursive read finds them on the nearest one
	// above the node: the function that does the DMA (the NVMe controller
	// for its disk, the card reader for an MMC card).
	uint8 bus, device, function;
	if (sDeviceManager->get_attr_uint8(node, B_PCI_DEVICE_BUS, &bus, true)
			!= B_OK
		|| sDeviceManager->get_attr_uint8(node, B_PCI_DEVICE_DEVICE, &device,
			true) != B_OK
		|| sDeviceManager->get_attr_uint8(node, B_PCI_DEVICE_FUNCTION,
			&function, true) != B_OK) {
		return B_NAME_NOT_FOUND;
	}

	// The PCI bus manager stores the domain as uint8, the header documents
	// uint32: accept both.
	uint32 domain = 0;
	uint8 domain8;
	if (sDeviceManager->get_attr_uint8(node, B_PCI_DEVICE_DOMAIN, &domain8,
			true) == B_OK) {
		domain = domain8;
	} else {
		sDeviceManager->get_attr_uint32(node, B_PCI_DEVICE_DOMAIN, &domain,
			true);
	}

	return dma_get_pci_device(domain, bus, device, function, _device);
}


static void
dma_put_device(dma_device device)
{
	delete device;
}


static status_t
dma_get_device_info(dma_device device, dma_device_info* info)
{
	// info->size says which version of the struct the caller has. Fields
	// are only ever added at the end, so an older, smaller struct gets the
	// part it knows; a size smaller than version 1 is refused.
	if (device == NULL || info == NULL || info->size < kDeviceInfoSizeV1)
		return B_BAD_VALUE;

	dma_device_info full;
	memset(&full, 0, sizeof(full));
	full.mode = device_mode(device);
	full.pci_domain = device->domain;
	full.pci_bus = device->bus;
	full.pci_device = device->device;
	full.pci_function = device->function;
	strlcpy(full.iommu, sIOMMU != NULL ? sIOMMU->name : "",
		sizeof(full.iommu));

	size_t size = min_c((size_t)info->size, sizeof(full));
	full.size = info->size;
	memcpy(info, &full, size);
	return B_OK;
}


static status_t
dma_map_physical(dma_device device, phys_addr_t physicalAddress, size_t size,
	uint32 flags, generic_addr_t* _deviceAddress)
{
	if (device == NULL || size == 0 || _deviceAddress == NULL
		|| !valid_flags(flags))
		return B_BAD_VALUE;

	switch (device_mode(device)) {
		case B_DMA_NO_IOMMU:
		case B_DMA_PASS_THROUGH:
			*_deviceAddress = physicalAddress;
			return B_OK;
		default:
			// Translated, or an id the firmware does not list (the vendor
			// module says B_NOT_ALLOWED for that one).
			if (sIOMMU->map == NULL)
				return B_NOT_SUPPORTED;
			if (!are_interrupts_enabled())
				return B_NOT_ALLOWED;
			return sIOMMU->map(device->domain, device->bus, device->device,
				device->function, physicalAddress, size, flags,
				_deviceAddress);
	}
}


static status_t
dma_unmap_physical(dma_device device, generic_addr_t deviceAddress,
	size_t size)
{
	if (device == NULL || size == 0)
		return B_BAD_VALUE;

	switch (device_mode(device)) {
		case B_DMA_NO_IOMMU:
		case B_DMA_PASS_THROUGH:
			return B_OK;
		default:
			if (sIOMMU->unmap == NULL)
				return B_NOT_SUPPORTED;
			if (!are_interrupts_enabled())
				return B_NOT_ALLOWED;
			return sIOMMU->unmap(device->domain, device->bus, device->device,
				device->function, deviceAddress, size);
	}
}


static status_t
dma_unmap_buffer(dma_device device, const dma_segment* table,
	uint32 numEntries)
{
	if (device == NULL || (table == NULL && numEntries > 0))
		return B_BAD_VALUE;

	status_t result = B_OK;
	for (uint32 i = 0; i < numEntries; i++) {
		status_t status = dma_unmap_physical(device, table[i].address,
			(size_t)table[i].size);
		if (status != B_OK)
			result = status;
	}
	return result;
}


static status_t
dma_map_buffer(dma_device device, team_id team, const void* address,
	size_t numBytes, uint32 flags, dma_segment* table, uint32* _numEntries)
{
	if (device == NULL || address == NULL || numBytes == 0 || table == NULL
		|| _numEntries == NULL || *_numEntries == 0 || !valid_flags(flags))
		return B_BAD_VALUE;

	// The physical runs in one call, written into the caller's table
	// (dma_segment has the layout of physical_entry); then each run is
	// mapped in place. B_BUFFER_OVERFLOW: the table is too small.
	static_assert(sizeof(dma_segment) == sizeof(physical_entry)
		&& offsetof(dma_segment, size) == offsetof(physical_entry, size),
		"dma_segment must match physical_entry");
	physical_entry* runs = (physical_entry*)table;
	uint32 count = *_numEntries;
	status_t status = get_memory_map_etc(team, address, numBytes, runs,
		&count);
	if (status != B_OK) {
		*_numEntries = 0;
		return status;
	}

	uint32 used = 0;
	for (; used < count; used++) {
		generic_addr_t deviceAddress;
		status = dma_map_physical(device, runs[used].address,
			(size_t)runs[used].size, flags, &deviceAddress);
		if (status != B_OK)
			break;
		table[used].address = deviceAddress;
	}

	if (status != B_OK) {
		// Nothing stays mapped when the call fails.
		dma_unmap_buffer(device, table, used);
		*_numEntries = 0;
		return status;
	}

	*_numEntries = count;
	return B_OK;
}


static status_t
dma_request_translation(dma_device device, const char* driverName)
{
	if (device == NULL)
		return B_BAD_VALUE;
	if (sIOMMU == NULL || device_mode(device) != B_DMA_PASS_THROUGH
		|| !translation_wanted(driverName)) {
		// No IOMMU, already translated (or blocked), or not asked for.
		return B_OK;
	}

	status_t status = sIOMMU->translate_device(device->domain, device->bus,
		device->device, device->function);
	if (status != B_OK) {
		TRACE_ALWAYS("%02x:%02x.%x (%s) stays in pass-through: %s\n",
			device->bus, device->device, device->function, driverName,
			strerror(status));
		return status;
	}

	TRACE_ALWAYS("%02x:%02x.%x (%s) translated\n", device->bus,
		device->device, device->function, driverName);
	return B_OK;
}


//	#pragma mark - module


static status_t
std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			if (get_module(B_DEVICE_MANAGER_MODULE_NAME,
					(module_info**)&sDeviceManager) != B_OK) {
				// get_node_device() then says B_NOT_SUPPORTED; every other
				// call still works.
				sDeviceManager = NULL;
			}
			start_iommu();
			return B_OK;

		case B_MODULE_UNINIT:
			// B_KEEP_LOADED: only reached if loading failed half-way.
			if (sIOMMU != NULL) {
				sIOMMU->stop();
				put_module(sIOMMUModuleName);
				sIOMMU = NULL;
			}
			if (sDeviceManager != NULL) {
				put_module(B_DEVICE_MANAGER_MODULE_NAME);
				sDeviceManager = NULL;
			}
			return B_OK;

		default:
			return B_ERROR;
	}
}


static dma_module_info sDMAModule = {
	{
		B_DMA_MODULE_NAME,
		B_KEEP_LOADED,
		std_ops
	},

	dma_get_pci_device,
	dma_get_node_device,
	dma_put_device,
	dma_get_device_info,
	dma_map_buffer,
	dma_unmap_buffer,
	dma_map_physical,
	dma_unmap_physical,
	dma_request_translation,
};


module_info* modules[] = {
	(module_info*)&sDMAModule,
	NULL
};
