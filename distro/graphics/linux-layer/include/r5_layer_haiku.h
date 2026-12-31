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

/* The layer itself, after lx_haiku_init() and before lx_haiku_exit(). When it
 * does not start, nothing of it is left */
int lx_layer_start(void);
void lx_layer_stop(void);
/* whether what Linux's code says goes to the log; it does until this says 0 */
void lx_layer_log(int on);
/* Somebody who wants each line of that log as well, or NULL. It is called where
 * the line is said, which can be an interrupt. After NULL nobody is in it */
void lx_layer_log_also(void (*hook)(const char* line));
/* A line for that hook alone: what a core is about to do */
void lx_layer_step(const char* format, ...)
	__attribute__((__format__(__printf__, 1, 2)));

/* A thread that may be new here calls one of these before anything else, once
 * for each time that it comes in. The first says -ENOMEM; the second waits, for
 * where nobody can be told */
int lx_task_enter(void);
void lx_task_enter_wait(void);

/* where the kernel sees physical address 0 */
void* lx_haiku_physical_map(void);

/* address space without memory; the second gives a part of it zeroed memory
 * that stays in place. Offset and size are whole pages. It does not wait for
 * memory: -ENOMEM when there is none at this moment */
void* lx_haiku_reserve(unsigned long size);
int lx_haiku_reserve_back(void* base, unsigned long offset, unsigned long size);
void lx_haiku_reserve_free(void* base);

/* Waits up to two seconds until there are so many free pages. 0 when there are
 * not or when the thread is being killed, and otherwise it is worth it to ask for them once more */
int lx_haiku_pages_wait(unsigned long count);
/* gives back frames of lx_haiku_pages_alloc(), all of a run or some of it */
void lx_haiku_frames_free(unsigned long frame, unsigned long count);

/* The kernel's own view of these frames gets that type (LX_HAIKU_MAP_*), once
 * more for each call. LX_HAIKU_MAP_WB takes one call back. A frame that has
 * another type already is refused, and then nothing changed */
int lx_haiku_frames_type(const unsigned long long* physical,
	unsigned long count, int type);

/* Shows "size" bytes of a file of the driver from "offset" on to the calling
 * program. The driver's handler gives the pages when they are touched. An
 * address that is not NULL is the only one that will do. Afterwards the area is
 * the program's: it can delete it like any other. */
int lx_haiku_mmap(void* file, unsigned long long offset, unsigned long size,
	int write, void** _address, int* _area);
/* deletes what is left of all those, in every program */
void lx_haiku_unmap_files(void);

/* The rest of that. The first three are the layer's own and Haiku's side calls
 * them; "buffer" is what Haiku's side knows a mapping by, "area" the layer. */
int lx_mmap(void* file, unsigned long long offset, unsigned long size,
	int write, void* buffer, void** _area);
void lx_mmap_end(void* area);
int lx_mmap_fault(void* area, unsigned long page, void* fault);
/* inside lx_mmap_fault(): shows frames, from that page of the mapping on */
int lx_haiku_fault_insert(void* fault, unsigned long page,
	const unsigned long* frames, unsigned long count, int type);
/* inside it: the program's memory may change now; nothing can be shown then */
void lx_haiku_fault_unlock(void* fault);
/* takes pages away wherever they are seen */
void lx_haiku_buffer_unmap(void* buffer, unsigned long page,
	unsigned long count);

/* whether the calling program may do everything; the kernel may */
int lx_haiku_is_root(void);

/* What Haiku's kernel knows of the first processor. Family and model are the
 * whole numbers, with their second parts */
#define LX_HAIKU_CPU_CLFLUSH		0x1
#define LX_HAIKU_CPU_CLFLUSHOPT		0x2
#define LX_HAIKU_CPU_SSE4_1		0x4
#define LX_HAIKU_CPU_HYPERVISOR		0x8
struct lx_haiku_cpu_info {
	unsigned int features;
	int intel;
	int amd;
	unsigned int family;
	unsigned int model;
	/* in one package; a core with two threads counts once */
	unsigned int cores;
	/* bytes that one clflush covers, or 0 */
	unsigned int flush_line;
	/* thousands of ticks of its counter in a second */
	unsigned int tsc_khz;
};
void lx_haiku_cpu_info(struct lx_haiku_cpu_info* info);

/*	A table of the computer's firmware (ACPI), which stays where it is, or NULL.
	The first with that name has the number 0. */
const void* lx_haiku_acpi_table(const char* name, unsigned int number);

/* any number; may be asked anywhere */
unsigned long long lx_haiku_random(void);

/* zeros in the memory of the calling program */
int lx_haiku_user_clear(void* address, unsigned long size);

/* the processor that runs the caller at this moment */
int lx_haiku_cpu(void);
/* Calls it on every processor, with interrupts off, and waits for all */
void lx_haiku_on_each_cpu(void (*function)(void*), void* data);
/* every processor writes back and forgets all of its caches */
void lx_haiku_flush_caches(void);
/*	To measure how much of its stack a thread uses: fills what is free of it, and
	later says how many bytes of that nobody touched. An interrupt in between
	counts too. */
void lx_haiku_stack_fill(void);
unsigned long lx_haiku_stack_untouched(void);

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


#endif	// R5_LAYER_HAIKU_H
