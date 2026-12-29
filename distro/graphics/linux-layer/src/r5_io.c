/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Mapping the registers and the memory of a card.
 */


#include <lx/haiku.h>


void __iomem*
lx_ioremap(phys_addr_t physical, size_t size, int type)
{
	size_t offset = offset_in_page(physical);
	char* address;

	if (size == 0 || physical + size < physical)
		return NULL;
	address = lx_haiku_map_physical(physical - offset, PAGE_ALIGN(offset + size),
		type);
	return address != NULL ? address + offset : NULL;
}


void
iounmap(const volatile void __iomem* address)
{
	if (address != NULL)
		lx_haiku_unmap_physical((void*)((unsigned long)address & PAGE_MASK));
}


struct io_mapping*
io_mapping_init_wc(struct io_mapping* mapping, resource_size_t base,
	unsigned long size)
{
	mapping->iomem = ioremap_wc(base, size);
	if (mapping->iomem == NULL)
		return NULL;
	mapping->base = base;
	mapping->size = size;
	mapping->prot = pgprot_writecombine(PAGE_KERNEL);
	return mapping;
}


void
io_mapping_fini(struct io_mapping* mapping)
{
	iounmap(mapping->iomem);
	mapping->iomem = NULL;
}


struct resource*
devm_request_mem_region(struct device* device, resource_size_t start,
	resource_size_t size, const char* name)
{
	struct resource* place;

	if (size == 0 || start + size - 1 < start)
		return NULL;
	place = devm_kzalloc(device, sizeof(*place), GFP_KERNEL);
	if (place == NULL)
		return NULL;
	*place = DEFINE_RES_MEM(start, size);
	place->name = name;
	return place;
}
