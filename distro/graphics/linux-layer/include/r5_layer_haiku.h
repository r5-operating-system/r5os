/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What R5's part of the layer needs from Haiku's kernel, next to
 * lx/haiku.h. Seen by both sides, so only plain C types. A status is 0 or a
 * negative Linux error number.
 */
#ifndef R5_LAYER_HAIKU_H
#define R5_LAYER_HAIKU_H

#ifdef __cplusplus
extern "C" {
#endif

/* Before anything else of the layer, and after everything else of it. "driver"
 * is the name that the kernel's settings use for the IOMMU */
int lx_haiku_init(const char* driver);
void lx_haiku_exit(void);

/* the steps of those two */
int lx_haiku_pci_init(void);
void lx_haiku_pci_exit(void);
int lx_haiku_dma_init(const char* driver);
void lx_haiku_dma_exit(void);
int lx_haiku_tasks_free(void);

/* where the kernel sees physical address 0 */
void* lx_haiku_physical_map(void);

/* address space without memory; the second gives a part of it zeroed memory
 * that stays in place. Offset and size are whole pages */
void* lx_haiku_reserve(unsigned long size);
int lx_haiku_reserve_back(void* base, unsigned long offset, unsigned long size);
void lx_haiku_reserve_free(void* base);

/* gives back frames of lx_haiku_pages_alloc(), all of a run or some of it */
void lx_haiku_frames_free(unsigned long frame, unsigned long count);

/* Addresses for a card, of Haiku's DMA module (<DMA.h>). With "translated" the
 * card reaches only what is mapped; otherwise the address is the physical one
 * and map and unmap are not called. The status is 0 when there is no IOMMU. */
#define LX_HAIKU_DMA_NO_IOMMU		0
#define LX_HAIKU_DMA_PASS_THROUGH	1
#define LX_HAIKU_DMA_TRANSLATED		2
int lx_haiku_dma_open(int bus, int device, int function, void** _handle,
	int* _mode);
void lx_haiku_dma_close(void* handle);
int lx_haiku_dma_map(void* handle, unsigned long long physical,
	unsigned long size, int device_writes, unsigned long long* _address);
void lx_haiku_dma_unmap(void* handle, unsigned long long address,
	unsigned long size);

#ifdef __cplusplus
}
#endif

#endif	/* R5_LAYER_HAIKU_H */
