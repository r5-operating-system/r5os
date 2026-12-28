/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Addresses of memory for a card, from Haiku's DMA module (<DMA.h>). */


#include <string.h>

#include <DMA.h>
#include <KernelExport.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>


static_assert(LX_HAIKU_DMA_NO_IOMMU == static_cast<int>(B_DMA_NO_IOMMU)
	&& LX_HAIKU_DMA_PASS_THROUGH == static_cast<int>(B_DMA_PASS_THROUGH)
	&& LX_HAIKU_DMA_TRANSLATED == static_cast<int>(B_DMA_TRANSLATED),
	"modes of <DMA.h>");


static const int kLinuxENODEV = 19;
static const int kLinuxENOMEM = 12;

static dma_module_info* sDMA;
static char sDriver[B_OS_NAME_LENGTH];


int
lx_haiku_dma_init(const char* driver)
{
	strlcpy(sDriver, driver, sizeof(sDriver));
	return get_module(B_DMA_MODULE_NAME, reinterpret_cast<module_info**>(&sDMA)) == B_OK
		? 0 : -kLinuxENODEV;
}


void
lx_haiku_dma_exit(void)
{
	if (sDMA != NULL)
		put_module(B_DMA_MODULE_NAME);
	sDMA = NULL;
}


/*!	The layer maps all memory of a card through this module, so the IOMMU may
	translate the card when the kernel's settings name the driver.
*/
int
lx_haiku_dma_open(int bus, int device, int function, void** _handle,
	int* _mode)
{
	dma_device card;
	if (sDMA == NULL || bus < 0 || bus > 255
		|| sDMA->get_pci_device(0, bus, device, function, &card) != B_OK) {
		return -kLinuxENODEV;
	}

	// when that fails, the card stays as it was, and "mode" says how
	sDMA->request_translation(card, sDriver);

	dma_device_info info;
	info.size = sizeof(info);
	if (sDMA->get_device_info(card, &info) != B_OK) {
		sDMA->put_device(card);
		return -kLinuxENODEV;
	}
	*_handle = card;
	*_mode = info.mode;
	return 0;
}


void
lx_haiku_dma_close(void* handle)
{
	if (sDMA != NULL && handle != NULL)
		sDMA->put_device(static_cast<dma_device>(handle));
}


int
lx_haiku_dma_map(void* handle, unsigned long long physical,
	unsigned long size, int deviceWrites, unsigned long long* _address)
{
	generic_addr_t address;
	if (sDMA->map_physical(static_cast<dma_device>(handle), physical, size,
			deviceWrites != 0 ? B_READ_DEVICE : 0, &address) != B_OK) {
		return -kLinuxENOMEM;
	}
	*_address = address;
	return 0;
}


void
lx_haiku_dma_unmap(void* handle, unsigned long long address,
	unsigned long size)
{
	status_t status = sDMA->unmap_physical(static_cast<dma_device>(handle),
		address, size);
	if (status != B_OK) {
		dprintf("linux layer: %#llx, %lu bytes, stays mapped for the card: "
			"%s\n", address, size, strerror(status));
	}
}
