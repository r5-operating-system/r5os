/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Showing a buffer in a program's memory, as driver files know it: the parts
 * they use of linux/mm.h, mm_types.h, mman.h, mmap_lock.h and pgtable.h.
 *
 * To a driver a "vm_area_struct" is a file that a program sees. Here it stands
 * for one mapping and all its copies: after a fork two programs see the same
 * one. Its addresses are the layer's own and no program's; only the distance
 * from the start means something. Haiku's side keeps the real areas.
 */
#ifndef R5_MMAP_H
#define R5_MMAP_H


#define VM_READ		0x0001ul
#define VM_WRITE	0x0002ul
#define VM_EXEC		0x0004ul
#define VM_SHARED	0x0008ul
#define VM_MAYREAD	0x0010ul
#define VM_MAYWRITE	0x0020ul
#define VM_MAYSHARE	0x0040ul
/* these say nothing to Haiku: no such mapping grows or is saved */
#define VM_IO		0x0100ul
#define VM_PFNMAP	0x0200ul
#define VM_DONTEXPAND	0x0400ul
#define VM_DONTDUMP	0x0800ul
#define VM_MIXEDMAP	0x1000ul
/* not for a program that forks; the layer cannot, and refuses it */
#define VM_DONTCOPY	0x2000ul

#define VM_ACCESS_FLAGS	(VM_READ | VM_WRITE | VM_EXEC)

typedef unsigned int vm_fault_t;

#define VM_FAULT_OOM		0x01u
#define VM_FAULT_SIGBUS		0x02u
#define VM_FAULT_SIGSEGV	0x04u
/* the driver put the page there itself */
#define VM_FAULT_NOPAGE		0x10u
/* it waited without the program's lock, so the program tries again */
#define VM_FAULT_RETRY		0x20u
#define VM_FAULT_ERROR \
	(VM_FAULT_OOM | VM_FAULT_SIGBUS | VM_FAULT_SIGSEGV)

#define FAULT_FLAG_WRITE		0x01u
#define FAULT_FLAG_ALLOW_RETRY		0x02u
#define FAULT_FLAG_RETRY_NOWAIT		0x04u
#define FAULT_FLAG_KILLABLE		0x08u
#define FAULT_FLAG_TRIED		0x10u
#define FAULT_FLAG_USER			0x20u
#define FAULT_FLAG_INTERRUPTIBLE	0x40u
#define fault_flag_allow_retry_first(flags) \
	(((flags) & (FAULT_FLAG_ALLOW_RETRY | FAULT_FLAG_TRIED)) \
		== FAULT_FLAG_ALLOW_RETRY)

struct vm_area_struct;

struct vm_fault {
	struct vm_area_struct* vma;
	gfp_t gfp_mask;
	unsigned long pgoff;
	unsigned long address;
	unsigned int flags;
};

struct vm_operations_struct {
	/*	Not called: a mapping that is copied or cut stays one here, until the
		last piece of it is gone. */
	void (*open)(struct vm_area_struct* area);
	void (*close)(struct vm_area_struct* area);
	vm_fault_t (*fault)(struct vm_fault* fault);
	/* not called either: nothing is split, see above */
	int (*may_split)(struct vm_area_struct* area, unsigned long address);
	/* for a debugger; not called */
	int (*access)(struct vm_area_struct* area, unsigned long address,
		void* buffer, int size, int write);
};

struct vm_area_struct {
	unsigned long vm_start;
	unsigned long vm_end;
	unsigned long vm_pgoff;
	unsigned long vm_flags;
	pgprot_t vm_page_prot;
	/* of the program that asked for it */
	struct mm_struct* vm_mm;
	struct file* vm_file;
	const struct vm_operations_struct* vm_ops;
	void* vm_private_data;

	void* lx_buffer;			/* Haiku's side of it */
	struct address_space* lx_mapping;	/* that it is in the tree of */
	struct rb_node lx_node;
	unsigned long lx_last_below;
};

#define vm_flags_set(area, flags)	((void)((area)->vm_flags |= (flags)))
#define vm_flags_clear(area, flags)	((void)((area)->vm_flags &= ~(flags)))
#define vm_flags_mod(area, set, clear) \
	((void)((area)->vm_flags = ((area)->vm_flags | (set)) & ~(clear)))
#define vma_get_page_prot(area)		((void)(area), PAGE_KERNEL)
#define vm_get_page_prot(flags)		((void)(flags), PAGE_KERNEL)
#define pgprot_decrypted(protection)	(protection)
#define pgprot_encrypted(protection)	(protection)
/*	These bits of an entry choose a type of memory on x86 (Intel's manual, volume
	3A, 4.9). A card of Intel has them at the same places. */
#define _PAGE_PWT			0x08ul
#define _PAGE_PCD			0x10ul
#define _PAGE_PAT			0x80ul
/* the bits that say how the processor keeps it */
#define _PAGE_CACHE_MASK		0x3ul
/* a processor of x86_64 has no caches by address */
#define flush_cache_range(area, start, end) \
	((void)(area), (void)(start), (void)(end))


static inline unsigned long
vma_pages(const struct vm_area_struct* area)
{
	return (area->vm_end - area->vm_start) >> PAGE_SHIFT;
}


static inline unsigned long
vma_end_pgoff(const struct vm_area_struct* area)
{
	return area->vm_pgoff + vma_pages(area);
}


static inline unsigned long
linear_page_index(const struct vm_area_struct* area, unsigned long address)
{
	return ((address - area->vm_start) >> PAGE_SHIFT) + area->vm_pgoff;
}


/* whether what a program writes stays its own; never here */
static inline bool
vma_is_cow_mapping(const struct vm_area_struct* area)
{
	return (area->vm_flags & (VM_SHARED | VM_MAYWRITE)) == VM_MAYWRITE;
}


/* takes a reference to the new file and lets go of the old one */
void vma_set_file(struct vm_area_struct* area, struct file* file);
int vfs_mmap(struct file* file, struct vm_area_struct* area);

/*	These put pages in a program's memory. Only inside "fault", and only for
	the mapping that it is about; -EFAULT or VM_FAULT_SIGBUS otherwise. */
vm_fault_t vmf_insert_pfn_prot(struct vm_area_struct* area,
	unsigned long address, unsigned long pfn, pgprot_t protection);
#define vmf_insert_pfn(area, address, pfn) \
	vmf_insert_pfn_prot(area, address, pfn, (area)->vm_page_prot)

/*	One place for a page. A driver fills them in one by one, and the layer then
	shows them together. */
typedef struct {
	unsigned long lx_entry;
} pte_t;

#define pfn_pte(pfn, protection) \
	((pte_t) { (pfn) << 3 | pgprot_val(protection) << 1 | 1 })
#define pte_mkspecial(entry)	(entry)
#define pte_none(entry)		((entry).lx_entry == 0)
#define pte_present(entry)	((entry).lx_entry != 0)
#define set_pte_at(mm, address, place, entry) \
	((void)(mm), (void)(address), (void)(*(place) = (entry)))
typedef int (*pte_fn_t)(pte_t* place, unsigned long address, void* data);

int apply_to_page_range(struct mm_struct* mm, unsigned long address,
	unsigned long size, pte_fn_t function, void* data);

/* takes pages away from every program that sees them */
void zap_special_vma_range(struct vm_area_struct* area, unsigned long address,
	unsigned long size);
/* the same for all mappings of a file; "size" 0 is to the end */
void unmap_mapping_range(struct address_space* mapping, loff_t start,
	loff_t size, int even_cows);

/*	The lock of a program's memory. A handler of a fault may let go of the real
	one with mmap_read_unlock(), to wait for something long. It then answers
	VM_FAULT_RETRY. */
#define mmap_read_lock(mm)		down_read(&(mm)->mmap_lock)
void mmap_read_unlock(struct mm_struct* mm);
#define mmap_write_lock(mm)		down_write(&(mm)->mmap_lock)
#define mmap_write_lock_killable(mm)	down_write_killable(&(mm)->mmap_lock)
#define mmap_write_unlock(mm)		up_write(&(mm)->mmap_lock)
#define mmgrab(mm)			atomic_inc(&(mm)->mm_count)

/*	For the calls of Intel's driver from before 2019 only. R5's library uses the
	ones that came after, so a program never gets here. */
#define PROT_READ	0x1ul
#define PROT_WRITE	0x2ul
#define MAP_SHARED	0x1ul
#define vm_mmap(file, address, size, protection, flags, offset) \
	((void)(file), (void)(address), (void)(size), (void)(protection), \
		(void)(flags), (void)(offset), (unsigned long)-ENODEV)
/*	What a program has in its memory is Haiku's to know. This finds nothing, so
	a driver that looks there says -EFAULT. */
struct vma_iterator {
	struct mm_struct* mm;
};
#define VMA_ITERATOR(name, space, address) \
	struct vma_iterator name = { .mm = ((void)(address), (space)) }
#define for_each_vma_range(name, area, end) \
	for ((area) = NULL; (void)&(name), (void)(end), (area) != NULL; )
#define find_vma(mm, address) \
	((void)(mm), (void)(address), (struct vm_area_struct*)NULL)


#endif	/* R5_MMAP_H */
