/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The mappings of r5_dma.h, through Haiku's DMA module.
 */


#include <linux/scatterlist.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

/*	The IOMMU aligns a mapping to its size, and has 2 GiB of addresses for a
	card. Pieces of this size leave no holes that nothing fits in. */
#define MAX_TRANSLATED	SZ_2M


int
lx_dma_open(struct device* device, int bus, int slot, int function)
{
	device->lx_dma_mask = DMA_BIT_MASK(32);
	device->coherent_dma_mask = DMA_BIT_MASK(32);
	device->dma_mask = &device->lx_dma_mask;
	return lx_haiku_dma_open(bus, slot, function, &device->lx_dma,
		&device->lx_dma_mode);
}


void
lx_dma_close(struct device* device)
{
	if (device->lx_dma != NULL)
		lx_haiku_dma_close(device->lx_dma);
	device->lx_dma = NULL;
}


bool
device_iommu_mapped(struct device* device)
{
	return device->lx_dma_mode != LX_HAIKU_DMA_NO_IOMMU;
}


bool
dma_addressing_limited(struct device* device)
{
	u64 mask = device->dma_mask != NULL ? *device->dma_mask : 0;

	/* the IOMMU gives an address that it does reach */
	if (device->lx_dma_mode == LX_HAIKU_DMA_TRANSLATED)
		return false;
	/* the memory goes around a hole below 4 GiB, so it ends further on */
	return mask < (u64)totalram_pages() * PAGE_SIZE + SZ_4G;
}


struct iommu_domain*
iommu_get_domain_for_dev(struct device* device)
{
	static struct iommu_domain sIdentity = { IOMMU_DOMAIN_IDENTITY };
	static struct iommu_domain sMapped = { IOMMU_DOMAIN_DMA };
	struct iommu_domain* domain = NULL;

	if (device->lx_dma_mode == LX_HAIKU_DMA_PASS_THROUGH)
		domain = &sIdentity;
	else if (device->lx_dma_mode == LX_HAIKU_DMA_TRANSLATED)
		domain = &sMapped;
	return domain;
}


int
dma_set_mask(struct device* device, u64 mask)
{
	if (device->dma_mask == NULL || mask < DMA_BIT_MASK(24))
		return -EIO;
	*device->dma_mask = mask;
	return 0;
}


int
dma_set_coherent_mask(struct device* device, u64 mask)
{
	if (mask < DMA_BIT_MASK(24))
		return -EIO;
	device->coherent_dma_mask = mask;
	return 0;
}


int
dma_set_mask_and_coherent(struct device* device, u64 mask)
{
	int error = dma_set_mask(device, mask);
	return error != 0 ? error : dma_set_coherent_mask(device, mask);
}


size_t
dma_max_mapping_size(struct device* device)
{
	return device->lx_dma_mode == LX_HAIKU_DMA_TRANSLATED
		? MAX_TRANSLATED : SIZE_MAX;
}


static dma_addr_t
map(struct device* device, phys_addr_t physical, size_t size, u64 mask,
	enum dma_data_direction direction)
{
	unsigned long long address = physical;

	if (WARN_ON_ONCE(device->lx_dma == NULL || size == 0
			|| direction == DMA_NONE)) {
		return DMA_MAPPING_ERROR;
	}
	if (device->lx_dma_mode == LX_HAIKU_DMA_TRANSLATED
			&& lx_haiku_dma_map(device->lx_dma, physical, size,
				direction != DMA_TO_DEVICE, &address) != 0) {
		return DMA_MAPPING_ERROR;
	}
	/*	The card cannot reach it. Linux would copy the data to and from low
		memory; a graphics card has no use for that. */
	if (address > mask || size - 1 > mask - address) {
		lx_dma_unmap(device, address, size);
		return DMA_MAPPING_ERROR;
	}
	return address;
}


dma_addr_t
lx_dma_map(struct device* device, phys_addr_t physical, size_t size,
	enum dma_data_direction direction)
{
	u64 mask = device->dma_mask != NULL ? *device->dma_mask : 0;
	return map(device, physical, size, mask, direction);
}


void
lx_dma_unmap(struct device* device, dma_addr_t address, size_t size)
{
	if (WARN_ON_ONCE(address == DMA_MAPPING_ERROR))
		return;
	if (device->lx_dma_mode == LX_HAIKU_DMA_TRANSLATED)
		lx_haiku_dma_unmap(device->lx_dma, address, size);
}


int
lx_dma_map_sg(struct device* device, struct scatterlist* list, int count,
	enum dma_data_direction direction)
{
	struct scatterlist* entry;
	int i;

	for_each_sg(list, entry, count, i) {
		dma_addr_t address = lx_dma_map(device, sg_phys(entry), entry->length,
			direction);

		if (address == DMA_MAPPING_ERROR) {
			lx_dma_unmap_sg(device, list, i);
			return -ENOMEM;
		}
		sg_dma_address(entry) = address;
		sg_dma_len(entry) = entry->length;
	}
	return count;
}


void
lx_dma_unmap_sg(struct device* device, struct scatterlist* list, int count)
{
	struct scatterlist* entry;
	int i;

	for_each_sg(list, entry, count, i)
		lx_dma_unmap(device, sg_dma_address(entry), sg_dma_len(entry));
}


int
dma_map_sgtable(struct device* device, struct sg_table* table,
	enum dma_data_direction direction, unsigned long attributes)
{
	int count = lx_dma_map_sg(device, table->sgl, table->orig_nents, direction);

	if (count < 0)
		return count;
	table->nents = count;
	return 0;
}


void
dma_unmap_sgtable(struct device* device, struct sg_table* table,
	enum dma_data_direction direction, unsigned long attributes)
{
	lx_dma_unmap_sg(device, table->sgl, table->orig_nents);
}


void*
dma_alloc_attrs(struct device* device, size_t size, dma_addr_t* _address,
	gfp_t gfp, unsigned long attributes)
{
	unsigned int order = get_order(size);
	u64 mask = device->coherent_dma_mask;
	int low;

	/* more than there is, or nonsense */
	if (size == 0 || PHYS_PFN(size) >= totalram_pages())
		return NULL;

	/* any memory first, then below 4 GiB for a card that cannot reach it */
	for (low = 0; low < 2; low++) {
		struct page* pages = lx_alloc_run(gfp | __GFP_ZERO
			| (low != 0 ? __GFP_DMA32 : 0), order);

		if (pages == NULL)
			break;
		*_address = map(device, page_to_phys(pages), PAGE_SIZE << order, mask,
			DMA_BIDIRECTIONAL);
		if (*_address != DMA_MAPPING_ERROR)
			return page_address(pages);
		__free_pages(pages, order);
	}
	return NULL;
}


void
dma_free_attrs(struct device* device, size_t size, void* memory,
	dma_addr_t address, unsigned long attributes)
{
	unsigned int order = get_order(size);

	if (memory == NULL)
		return;
	lx_dma_unmap(device, address, PAGE_SIZE << order);
	__free_pages(virt_to_page(memory), order);
}
