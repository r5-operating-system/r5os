/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Giving a card addresses of memory (Linux's dma-mapping.h). Haiku's DMA
 * module says which address: the plain one, or with an IOMMU that translates
 * for this card, one that only this card can use and that is taken back when
 * the driver unmaps it. x86 keeps the memory and the card's view of it the
 * same, so the "sync" calls have nothing to do.
 */
#ifndef R5_DMA_H
#define R5_DMA_H


enum dma_data_direction {
	DMA_BIDIRECTIONAL = 0,
	DMA_TO_DEVICE = 1,
	DMA_FROM_DEVICE = 2,
	DMA_NONE = 3,
};

#define DMA_BIT_MASK(bits)	((bits) == 64 ? ~0ull : (1ull << (bits)) - 1)
#define DMA_MAPPING_ERROR	(~(dma_addr_t)0)

#define DMA_ATTR_WRITE_COMBINE		0x0004ul
#define DMA_ATTR_NO_KERNEL_MAPPING	0x0010ul
#define DMA_ATTR_SKIP_CPU_SYNC		0x0020ul
/* dma_alloc_attrs() always gives one piece */
#define DMA_ATTR_FORCE_CONTIGUOUS	0x0040ul
#define DMA_ATTR_NO_WARN		0x0100ul

struct sg_table;
struct scatterlist;

/* a driver sets the masks before it maps anything */
int dma_set_mask(struct device* device, u64 mask);
int dma_set_coherent_mask(struct device* device, u64 mask);
int dma_set_mask_and_coherent(struct device* device, u64 mask);
size_t dma_max_mapping_size(struct device* device);
/* an IOMMU stands between this card and the memory */
bool device_iommu_mapped(struct device* device);
/* whether there may be memory that the device cannot reach */
bool dma_addressing_limited(struct device* device);
/* how: every address as it is, or only what is mapped. NULL without an IOMMU */
#define IOMMU_DOMAIN_IDENTITY	1
#define IOMMU_DOMAIN_DMA	2
struct iommu_domain {
	unsigned int type;
};
struct iommu_domain* iommu_get_domain_for_dev(struct device* device);

dma_addr_t lx_dma_map(struct device* device, phys_addr_t physical, size_t size,
	enum dma_data_direction direction);
void lx_dma_unmap(struct device* device, dma_addr_t address, size_t size);
/* how many entries there are for the card, or a negative error */
int lx_dma_map_sg(struct device* device, struct scatterlist* list, int count,
	enum dma_data_direction direction);
void lx_dma_unmap_sg(struct device* device, struct scatterlist* list,
	int count);
int dma_map_sgtable(struct device* device, struct sg_table* table,
	enum dma_data_direction direction, unsigned long attributes);
void dma_unmap_sgtable(struct device* device, struct sg_table* table,
	enum dma_data_direction direction, unsigned long attributes);
/* zeroed memory next to each other that the card and the driver share */
void* dma_alloc_attrs(struct device* device, size_t size, dma_addr_t* _address,
	gfp_t gfp, unsigned long attributes);
void dma_free_attrs(struct device* device, size_t size, void* memory,
	dma_addr_t address, unsigned long attributes);

/* called for a pci_dev; 0 also without an IOMMU */
int lx_dma_open(struct device* device, int bus, int slot, int function);
void lx_dma_close(struct device* device);


static inline int
dma_map_sg_attrs(struct device* device, struct scatterlist* list, int count,
	enum dma_data_direction direction, unsigned long attributes)
{
	int mapped = lx_dma_map_sg(device, list, count, direction);
	return mapped < 0 ? 0 : mapped;
}


#define dma_mapping_error(device, address) \
	((address) == DMA_MAPPING_ERROR ? -ENOMEM : 0)
#define dma_map_page(device, page, offset, size, direction) \
	lx_dma_map(device, page_to_phys(page) + (offset), size, direction)
#define dma_map_page_attrs(device, page, offset, size, direction, attributes) \
	dma_map_page(device, page, offset, size, direction)
#define dma_unmap_page(device, address, size, direction) \
	lx_dma_unmap(device, address, size)
#define dma_unmap_page_attrs(device, address, size, direction, attributes) \
	lx_dma_unmap(device, address, size)
#define dma_map_single(device, memory, size, direction) \
	lx_dma_map(device, virt_to_phys(memory), size, direction)
#define dma_unmap_single(device, address, size, direction) \
	lx_dma_unmap(device, address, size)
#define dma_map_resource(device, physical, size, direction, attributes) \
	lx_dma_map(device, physical, size, direction)
#define dma_unmap_resource(device, address, size, direction, attributes) \
	lx_dma_unmap(device, address, size)
#define dma_map_sg(device, list, count, direction) \
	dma_map_sg_attrs(device, list, count, direction, 0)
#define dma_unmap_sg(device, list, count, direction) \
	lx_dma_unmap_sg(device, list, count)
#define dma_unmap_sg_attrs(device, list, count, direction, attributes) \
	lx_dma_unmap_sg(device, list, count)
#define dma_alloc_coherent(device, size, _address, gfp) \
	dma_alloc_attrs(device, size, _address, gfp, 0)
#define dma_free_coherent(device, size, memory, address) \
	dma_free_attrs(device, size, memory, address, 0)
/* the length of an entry is a full 32 bits here */
#define dma_set_max_seg_size(device, size)	((void)(device), (void)(size))
#define dma_get_max_seg_size(device)	UINT_MAX
#define dma_sync_single_for_cpu(device, address, size, direction) \
	do { } while (0)
#define dma_sync_single_for_device(device, address, size, direction) \
	do { } while (0)
#define dma_sync_sg_for_cpu(device, list, count, direction) \
	do { } while (0)
#define dma_sync_sg_for_device(device, list, count, direction) \
	do { } while (0)
#define dma_sync_sgtable_for_cpu(device, table, direction) \
	do { } while (0)
#define dma_sync_sgtable_for_device(device, table, direction) \
	do { } while (0)


#endif	/* R5_DMA_H */
