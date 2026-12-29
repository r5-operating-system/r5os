/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Buffers in a program's memory; see r5_mmap.h.
 *
 * Haiku's side (haiku/Mmap.cpp) makes the area, and calls lx_mmap_fault() when
 * a program touches a page that is not there. The driver's handler then holds
 * the lock of the buffer and puts pages there with the calls below. A driver
 * that moves a buffer holds the same lock and takes the pages away first, with
 * unmap_mapping_range(). So no program sees a page after the driver gave it
 * back.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>

/* where every mapping starts; see r5_mmap.h */
#define START_ADDRESS	0x100000000ul
/* places for pages on the stack */
#define ENTRIES		64


/* what a thread is doing for a program that touched a page */
struct lx_fault {
	struct vm_area_struct* area;
	void* haiku;
	unsigned long inserted;
	int error;
	bool unlocked;
};


static inline unsigned long
first_page(const struct vm_area_struct* area)
{
	return area->vm_pgoff;
}


static inline unsigned long
last_page(const struct vm_area_struct* area)
{
	return vma_end_pgoff(area) - 1;
}


INTERVAL_TREE_DEFINE(struct vm_area_struct, lx_node, unsigned long,
	lx_last_below, first_page, last_page, static, areas)


/* #pragma mark - pages for a program */


static int
insert(struct vm_area_struct* area, unsigned long address,
	unsigned long* frames, unsigned long count, unsigned long protection)
{
	static const int kTypes[] = { LX_HAIKU_MAP_WB, LX_HAIKU_MAP_WC,
		LX_HAIKU_MAP_UC };
	struct lx_fault* fault = current->lx_fault;
	int error;

	if (WARN_ON(fault == NULL || fault->area != area || fault->unlocked)
			|| WARN_ON(protection >= ARRAY_SIZE(kTypes))
			|| WARN_ON(address < area->vm_start || address >= area->vm_end
				|| count > (area->vm_end - address) >> PAGE_SHIFT)) {
		return -EFAULT;
	}
	error = lx_haiku_fault_insert(fault->haiku,
		(address - area->vm_start) >> PAGE_SHIFT, frames, count,
		kTypes[protection]);
	if (error == 0)
		fault->inserted += count;
	else
		fault->error = error;
	return error;
}


vm_fault_t
vmf_insert_pfn_prot(struct vm_area_struct* area, unsigned long address,
	unsigned long pfn, pgprot_t protection)
{
	switch (insert(area, address, &pfn, 1, pgprot_val(protection))) {
		case 0:
			return VM_FAULT_NOPAGE;
		case -ENOMEM:
			return VM_FAULT_OOM;
		default:
			return VM_FAULT_SIGBUS;
	}
}


/*	Shows the pages of these places. All in one go when they are kept in the
	same way, as those of one buffer are. */
static int
insert_entries(struct vm_area_struct* area, unsigned long address,
	const pte_t* entries, unsigned long count)
{
	unsigned long frames[ENTRIES];
	unsigned long i = 0;

	while (i < count) {
		unsigned long protection = entries[i].lx_entry >> 1 & 3;
		unsigned long first = i;
		unsigned long number = 0;
		int error;

		if (pte_none(entries[i])) {
			i++;
			continue;
		}
		while (i < count && pte_present(entries[i])
				&& (entries[i].lx_entry >> 1 & 3) == protection) {
			frames[number++] = entries[i++].lx_entry >> 3;
		}
		error = insert(area, address + first * PAGE_SIZE, frames, number,
			protection);
		if (error != 0)
			return error;
	}
	return 0;
}


int
apply_to_page_range(struct mm_struct* mm, unsigned long address,
	unsigned long size, pte_fn_t function, void* data)
{
	struct lx_fault* fault = current->lx_fault;
	pte_t entries[ENTRIES];
	unsigned long left = PFN_UP(size);
	int error = 0;

	if (WARN_ON(fault == NULL || fault->area->vm_mm != mm))
		return -EFAULT;
	while (left > 0 && error == 0) {
		unsigned long count = min(left, (unsigned long)ENTRIES);
		unsigned long i;
		int insert_error;

		for (i = 0; i < count && error == 0; i++) {
			entries[i].lx_entry = 0;
			error = function(&entries[i], address + i * PAGE_SIZE, data);
		}
		insert_error = insert_entries(fault->area, address, entries, i);
		if (error == 0)
			error = insert_error;
		address += count * PAGE_SIZE;
		left -= count;
	}
	return error;
}


void
zap_special_vma_range(struct vm_area_struct* area, unsigned long address,
	unsigned long size)
{
	if (WARN_ON(address < area->vm_start || address > area->vm_end))
		return;
	size = min(PFN_UP(size), (area->vm_end - address) >> PAGE_SHIFT);
	if (size > 0) {
		lx_haiku_buffer_unmap(area->lx_buffer,
			(address - area->vm_start) >> PAGE_SHIFT, size);
	}
}


void
unmap_mapping_range(struct address_space* mapping, loff_t start, loff_t size,
	int even_cows)
{
	unsigned long first = start >> PAGE_SHIFT;
	unsigned long last = size == 0 ? ULONG_MAX
		: first + PFN_UP(size) - 1;
	struct vm_area_struct* area;

	if (WARN_ON(start < 0 || size < 0) || last < first)
		return;
	down_read(&mapping->lx_areas_lock);
	for (area = areas_iter_first(&mapping->lx_areas, first, last);
			area != NULL; area = areas_iter_next(area, first, last)) {
		unsigned long from = max(first, first_page(area));
		unsigned long to = min(last, last_page(area));

		lx_haiku_buffer_unmap(area->lx_buffer, from - area->vm_pgoff,
			to - from + 1);
	}
	up_read(&mapping->lx_areas_lock);
}


void
mmap_read_unlock(struct mm_struct* mm)
{
	struct lx_fault* fault = current->lx_fault;

	if (fault == NULL) {
		up_read(&mm->mmap_lock);
		return;
	}
	if (WARN_ON(fault->unlocked))
		return;
	fault->unlocked = true;
	lx_haiku_fault_unlock(fault->haiku);
}


/* #pragma mark - a mapping */


void
vma_set_file(struct vm_area_struct* area, struct file* file)
{
	struct file* old = area->vm_file;

	area->vm_file = get_file(file);
	fput(old);
}


int
vfs_mmap(struct file* file, struct vm_area_struct* area)
{
	return file->f_op->mmap != NULL ? file->f_op->mmap(file, area) : -ENODEV;
}


static void
area_free(struct vm_area_struct* area)
{
	fput(area->vm_file);
	if (area->vm_mm != NULL)
		mmdrop(area->vm_mm);
	kfree(area);
}


/* for Haiku's side, before the program has an address */
int
lx_mmap(void* _file, unsigned long long offset, unsigned long size, int write,
	void* buffer, void** _area)
{
	struct file* file = _file;
	struct address_space* mapping;
	struct vm_area_struct* area;
	int error;

	if (size == 0 || offset_in_page(size) != 0 || offset_in_page(offset) != 0
			|| offset > LLONG_MAX || size > LLONG_MAX - offset
			|| size > ULONG_MAX - START_ADDRESS) {
		return -EINVAL;
	}
	if ((file->f_mode & FMODE_READ) == 0
			|| (write && (file->f_mode & FMODE_WRITE) == 0)) {
		return -EACCES;
	}

	area = kzalloc(sizeof(struct vm_area_struct), GFP_KERNEL);
	if (area == NULL)
		return -ENOMEM;
	area->vm_start = START_ADDRESS;
	area->vm_end = START_ADDRESS + size;
	area->vm_pgoff = offset >> PAGE_SHIFT;
	area->vm_flags = VM_SHARED | VM_MAYSHARE | VM_READ | VM_MAYREAD
		| (write ? VM_WRITE | VM_MAYWRITE : 0);
	area->vm_page_prot = PAGE_KERNEL;
	area->vm_file = get_file(file);
	area->vm_mm = current->mm;
	if (area->vm_mm != NULL)
		mmgrab(area->vm_mm);
	area->lx_buffer = buffer;

	error = vfs_mmap(file, area);
	if (error != 0) {
		area_free(area);
		return error;
	}
	/*	A driver may also map all of it at once, and give no handler. None of
		these does. */
	if (WARN_ON(area->vm_ops == NULL || area->vm_ops->fault == NULL
			|| (area->vm_flags & VM_DONTCOPY) != 0)) {
		if (area->vm_ops != NULL && area->vm_ops->close != NULL)
			area->vm_ops->close(area);
		area_free(area);
		return -ENODEV;
	}

	mapping = area->vm_file->f_mapping;
	area->lx_mapping = mapping;
	down_write(&mapping->lx_areas_lock);
	areas_insert(area, &mapping->lx_areas);
	up_write(&mapping->lx_areas_lock);
	*_area = area;
	return 0;
}


/* no program sees it any more, and no fault runs */
void
lx_mmap_end(void* _area)
{
	struct vm_area_struct* area = _area;
	struct address_space* mapping = area->lx_mapping;

	/* any thread that deletes an area */
	lx_task_enter_wait();
	/* also waits for who takes its pages away */
	down_write(&mapping->lx_areas_lock);
	areas_remove(area, &mapping->lx_areas);
	up_write(&mapping->lx_areas_lock);
	if (area->vm_ops->close != NULL)
		area->vm_ops->close(area);
	area_free(area);
}


/*	0: the page is there, or may be when the program tries again. -EAGAIN: a
	signal kept the driver from waiting, so it is too early to try again. */
int
lx_mmap_fault(void* _area, unsigned long page, void* haiku)
{
	struct vm_area_struct* area = _area;
	struct task_struct* task = current;
	struct lx_fault* outer = task->lx_fault;
	struct lx_fault fault = { .area = area, .haiku = haiku };
	struct vm_fault request = {
		.vma = area,
		.gfp_mask = GFP_KERNEL,
		.pgoff = area->vm_pgoff + page,
		.address = area->vm_start + page * PAGE_SIZE,
		.flags = FAULT_FLAG_ALLOW_RETRY | FAULT_FLAG_KILLABLE
			| FAULT_FLAG_INTERRUPTIBLE | FAULT_FLAG_USER,
	};
	vm_fault_t result;

	/*	Haiku does not say whether the program writes. A buffer that can be
		written to counts as written. */
	if ((area->vm_flags & VM_WRITE) != 0)
		request.flags |= FAULT_FLAG_WRITE;

	/*	A driver may not touch a program's memory while it handles a fault, but
		a fault can come while it does. */
	task->lx_fault = &fault;
	result = area->vm_ops->fault(&request);
	task->lx_fault = outer;

	if (fault.inserted > 0)
		return 0;
	/* some drivers say "try again" when a page could not be shown */
	if (fault.error != 0)
		return fault.error;
	if ((result & VM_FAULT_OOM) != 0)
		return -ENOMEM;
	if ((result & VM_FAULT_ERROR) != 0)
		return -EFAULT;
	if ((result & VM_FAULT_RETRY) != 0 && !signal_pending(task))
		return 0;
	/* a page to map would be in "fault", and no driver here does that */
	return WARN_ON((result & (VM_FAULT_RETRY | VM_FAULT_NOPAGE)) == 0)
		? -EFAULT : -EAGAIN;
}
