/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tests of buffers in a program's memory. A made-up driver shows them in
 * the two ways of AMD's and Intel's: some pages at a time while it holds the
 * lock of the buffer, or all of them at once. host_program() is the program.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "test.h"

/* more than the layer shows in one go (64) */
#define PAGES		72
/* the buffers have places in one file, as those of a card have */
#define FIRST_PLACE	0x1000ul
#define PREFAULT	16

struct buffer {
	struct file* file;
	struct inode* inode;
	unsigned long place;
	struct mutex lock;
	struct page* pages[PAGES];
	pgprot_t type;
	bool all;			/* shows all at once */
	bool scarce;		/* it may fail for lack of memory */
	bool pool;			/* its pages have the type all the time */
	bool late;			/* and get it when a program touches one */
	vm_fault_t answer;		/* gives only this, when not 0 */
	atomic_t opened, closed, faults, retries;
};

static atomic_t sReleased;


/* #pragma mark - the driver */


static void
pages_free(struct buffer* buffer, struct page** pages)
{
	int i;

	if (buffer->pool)
		CHECK(set_pages_array_wb(pages, PAGES) == 0);
	for (i = 0; i < PAGES; i++)
		__free_page(pages[i]);
}


static void
pages_alloc(struct buffer* buffer, struct page** pages)
{
	int i;

	for (i = 0; i < PAGES; i++) {
		pages[i] = alloc_page(GFP_KERNEL | __GFP_ZERO);
		BUG_ON(pages[i] == NULL);
	}
	if (buffer->pool) {
		CHECK((pgprot_val(buffer->type) == 1
			? set_pages_array_wc(pages, PAGES)
			: set_pages_array_uc(pages, PAGES)) == 0);
	}
}


static int
show_page(pte_t* place, unsigned long address, void* data)
{
	struct page*** next = data;

	set_pte_at(current->mm, address, place, pte_mkspecial(
		pfn_pte(page_to_pfn(*(*next)++), PAGE_KERNEL)));
	return 0;
}


static int
show_page_combined(pte_t* place, unsigned long address, void* data)
{
	struct page*** next = data;

	set_pte_at(current->mm, address, place, pte_mkspecial(pfn_pte(
		page_to_pfn(*(*next)++), pgprot_writecombine(PAGE_KERNEL))));
	return 0;
}


static vm_fault_t
show_all(struct buffer* buffer, struct vm_fault* fault)
{
	struct vm_area_struct* area = fault->vma;
	struct page** next = buffer->pages + (area->vm_pgoff - buffer->place);
	int error = apply_to_page_range(area->vm_mm, area->vm_start,
		area->vm_end - area->vm_start,
		pgprot_val(buffer->type) == 1 ? show_page_combined : show_page, &next);

	if (error == -ENOMEM && buffer->scarce)
		return VM_FAULT_OOM;
	CHECK(error == 0);
	return error == 0 ? VM_FAULT_NOPAGE : VM_FAULT_SIGBUS;
}


static vm_fault_t
buffer_fault(struct vm_fault* fault)
{
	struct vm_area_struct* area = fault->vma;
	struct buffer* buffer = area->vm_private_data;
	unsigned long page = linear_page_index(area, fault->address)
		- buffer->place;
	unsigned long address = fault->address;
	vm_fault_t result = VM_FAULT_NOPAGE;
	int i;

	atomic_inc(&buffer->faults);
	if (buffer->answer != 0)
		return buffer->answer;
	if (!mutex_trylock(&buffer->lock)) {
		if (fault_flag_allow_retry_first(fault->flags)) {
			atomic_inc(&buffer->retries);
			mmap_read_unlock(area->vm_mm);
			if (mutex_lock_interruptible(&buffer->lock) == 0)
				mutex_unlock(&buffer->lock);
			return VM_FAULT_RETRY;
		}
		if (mutex_lock_interruptible(&buffer->lock) != 0)
			return VM_FAULT_NOPAGE;
	}
	if (buffer->late) {
		/* as ttm_bo_vm_fault_reserved() does it, with the same answers */
		int error = set_pages_array_wc(buffer->pages, PAGES);

		if (error != 0) {
			mutex_unlock(&buffer->lock);
			return error == -EINTR ? VM_FAULT_NOPAGE : VM_FAULT_SIGBUS;
		}
		buffer->late = false;
		buffer->pool = true;
	}
	if (buffer->all)
		result = show_all(buffer, fault);
	for (i = 0; i < PREFAULT && !buffer->all && address < area->vm_end; i++) {
		result = vmf_insert_pfn_prot(area, address,
			page_to_pfn(buffer->pages[page + i]), buffer->type);
		if (result == VM_FAULT_OOM && buffer->scarce)
			break;
		CHECK(result == VM_FAULT_NOPAGE);
		address += PAGE_SIZE;
	}
	mutex_unlock(&buffer->lock);
	return result;
}


static void
buffer_close(struct vm_area_struct* area)
{
	struct buffer* buffer = area->vm_private_data;

	atomic_inc(&buffer->closed);
}


static const struct vm_operations_struct kAreaCalls = {
	.fault = buffer_fault,
	.close = buffer_close,
};


static int
buffer_mmap(struct file* file, struct vm_area_struct* area)
{
	struct buffer* buffer = file->private_data;

	if (area->vm_pgoff < buffer->place
			|| vma_end_pgoff(area) > buffer->place + PAGES) {
		return -EINVAL;
	}
	CHECK(!vma_is_cow_mapping(area));
	vm_flags_set(area, VM_IO | VM_PFNMAP | VM_DONTEXPAND | VM_DONTDUMP);
	area->vm_ops = &kAreaCalls;
	area->vm_private_data = buffer;
	atomic_inc(&buffer->opened);
	return 0;
}


static int
buffer_release(struct inode* inode, struct file* file)
{
	atomic_inc(&sReleased);
	return 0;
}


static const struct file_operations kFileCalls = {
	.mmap = buffer_mmap,
	.release = buffer_release,
};


static struct buffer*
buffer_create(struct inode* inode, int number, pgprot_t type, bool all,
	bool pool)
{
	struct buffer* buffer = kzalloc_obj(struct buffer);

	BUG_ON(buffer == NULL);
	mutex_init(&buffer->lock);
	buffer->inode = inode;
	buffer->place = FIRST_PLACE + number * PAGES;
	buffer->type = type;
	buffer->all = all;
	buffer->pool = pool;
	pages_alloc(buffer, buffer->pages);
	buffer->file = anon_inode_getfile("buffer", &kFileCalls, buffer, O_RDWR);
	BUG_ON(IS_ERR(buffer->file));
	buffer->file->f_mapping = inode->i_mapping;
	return buffer;
}


/* all that saw it is gone */
static void
buffer_free(struct buffer* buffer)
{
	CHECK(atomic_read(&buffer->opened) == atomic_read(&buffer->closed));
	fput(buffer->file);
	flush_delayed_fput();
	pages_free(buffer, buffer->pages);
	mutex_destroy(&buffer->lock);
	kfree(buffer);
}


/* to other pages, as when a card needs its memory for something else */
static void
buffer_move(struct buffer* buffer)
{
	struct page** pages = kmalloc_array(PAGES, sizeof(*pages), GFP_KERNEL);
	struct page** old = kmalloc_array(PAGES, sizeof(*old), GFP_KERNEL);
	int i;

	BUG_ON(pages == NULL || old == NULL);
	pages_alloc(buffer, pages);
	mutex_lock(&buffer->lock);
	unmap_mapping_range(buffer->inode->i_mapping,
		(loff_t)buffer->place << PAGE_SHIFT, PAGES * PAGE_SIZE, 1);
	for (i = 0; i < PAGES; i++) {
		memcpy(page_address(pages[i]), page_address(buffer->pages[i]),
			PAGE_SIZE);
		old[i] = buffer->pages[i];
		buffer->pages[i] = pages[i];
	}
	/* while the lock is held, so that a page shown too late is noticed */
	pages_free(buffer, old);
	mutex_unlock(&buffer->lock);
	kfree(pages);
	kfree(old);
}


static void*
show(struct buffer* buffer, int first, int count, bool write)
{
	void* address = NULL;
	int area = -1;
	int error = lx_haiku_mmap(buffer->file,
		(u64)(buffer->place + first) << PAGE_SHIFT, count * PAGE_SIZE, write,
		&address, &area);

	CHECK(error == 0 && address != NULL && area >= 0);
	return address;
}


/* how many words are not what the program wrote */
static int
wrong_words(struct buffer* buffer, int first, int count, u32 seed)
{
	int wrong = 0;
	int page, i;

	/* nobody sees it now, so nothing the processor still has is missed */
	unmap_mapping_range(buffer->inode->i_mapping,
		(loff_t)buffer->place << PAGE_SHIFT, 0, 1);
	for (page = 0; page < count; page++) {
		const u32* words = page_address(buffer->pages[first + page]);

		for (i = 0; i < PAGE_SIZE / 4; i++) {
			if (words[i] != seed + page * PAGE_SIZE / 4 + i)
				wrong++;
		}
	}
	return wrong;
}


/* #pragma mark - the tests */


static void
test_show(struct inode* inode, pgprot_t type, bool all, bool pool)
{
	struct buffer* buffer = buffer_create(inode, 0, type, all, pool);
	const size_t size = PAGES * PAGE_SIZE;
	char* address = show(buffer, 0, PAGES, true);

	CHECK(atomic_read(&buffer->faults) == 0);
	CHECK(host_program(PROGRAM_CHECK_ZERO, address, size, 0) == 0);
	/* it does not come back for every page */
	CHECK(atomic_read(&buffer->faults)
		== (all ? 1 : DIV_ROUND_UP(PAGES, PREFAULT)));
	/* the kernel keeps the page in the same way, so not in another */
	if (pgprot_val(type) == 1)
		CHECK(set_pages_array_uc(&buffer->pages[PAGES - 1], 1) != 0);
	else if (pgprot_val(type) != 0)
		CHECK(set_pages_array_wc(&buffer->pages[PAGES - 1], 1) != 0);
	CHECK(host_program(PROGRAM_FILL, address, size, 1000) == 0);
	CHECK(wrong_words(buffer, 0, PAGES, 1000) == 0);
	CHECK(host_program(PROGRAM_CHECK, address, size, 1000) == 0);
	buffer_move(buffer);
	CHECK(host_program(PROGRAM_CHECK, address, size, 1000) == 0);
	CHECK(host_program(PROGRAM_FILL, address, size, 5000) == 0);
	buffer_move(buffer);
	CHECK(wrong_words(buffer, 0, PAGES, 5000) == 0);

	/* a part of it, seen at a second place */
	{
		char* part = show(buffer, 7, 20, true);

		CHECK(host_program(PROGRAM_CHECK, part, 20 * PAGE_SIZE,
			5000 + 7 * PAGE_SIZE / 4) == 0);
		CHECK(host_program(PROGRAM_FILL, part, 20 * PAGE_SIZE, 1) == 0);
		CHECK(host_program(PROGRAM_CHECK, address + 7 * PAGE_SIZE,
			20 * PAGE_SIZE, 1) == 0);
		CHECK(host_program(PROGRAM_DELETE, part, 20 * PAGE_SIZE, 0) == 0);
		CHECK(atomic_read(&buffer->closed) == 1);
	}

	/* the program forks, and both see the same */
	CHECK(host_program(PROGRAM_FILL, address, size, 77) == 0);
	CHECK(host_program(PROGRAM_FORK, address, size, 77) == 0);
	CHECK(host_program(PROGRAM_CHECK, address, size, 78) == 0);
	CHECK(atomic_read(&buffer->closed) == 1);

	/* a hole in the middle; what is left works, and moves */
	CHECK(host_program(PROGRAM_CUT, address + 10 * PAGE_SIZE, 10 * PAGE_SIZE,
		0) == 0);
	buffer_move(buffer);
	CHECK(host_program(PROGRAM_CHECK, address, 10 * PAGE_SIZE, 78) == 0);
	CHECK(host_program(PROGRAM_CHECK, address + 20 * PAGE_SIZE,
		(PAGES - 20) * PAGE_SIZE, 78 + 20 * PAGE_SIZE / 4) == 0);
	CHECK(host_program(PROGRAM_CUT, address, 10 * PAGE_SIZE, 0) == 0);
	CHECK(atomic_read(&buffer->closed) == 1);
	CHECK(host_program(PROGRAM_CUT, address + 20 * PAGE_SIZE,
		(PAGES - 20) * PAGE_SIZE, 0) == 0);
	CHECK(atomic_read(&buffer->closed) == 2);
	buffer_free(buffer);
}


static void
test_refusals(struct inode* inode)
{
	struct buffer* buffer = buffer_create(inode, 0, PAGE_KERNEL, false, false);
	const u64 start = (u64)buffer->place << PAGE_SHIFT;
	const size_t size = PAGES * PAGE_SIZE;
	void* address = NULL;
	int area;

	CHECK(lx_haiku_mmap(buffer->file, start + PAGE_SIZE, size, 1, &address,
		&area) == -EINVAL);
	/* far more than there is; nothing is made for that size */
	host_largest_books();
	CHECK(lx_haiku_mmap(buffer->file, start, 1ul << 40, 1, &address, &area)
		== -EINVAL);
	CHECK(host_largest_books() < PAGE_SIZE);
	CHECK(lx_haiku_mmap(buffer->file, start + 1, size, 1, &address, &area)
		== -EINVAL);
	CHECK(lx_haiku_mmap(buffer->file, start, 0, 1, &address, &area)
		== -EINVAL);
	buffer->file->f_mode = FMODE_READ;
	CHECK(lx_haiku_mmap(buffer->file, start, size, 1, &address, &area)
		== -EACCES);
	CHECK(atomic_read(&buffer->opened) == 0);

	/* for reading only; the program cannot give itself more */
	address = show(buffer, 0, PAGES, false);
	CHECK(host_program(PROGRAM_READ, address, 4, 0) == 0);
	CHECK(host_program(PROGRAM_WRITE, address, 4, 0) == 1);
	CHECK(host_program(PROGRAM_TAKE_RIGHTS, address, size, 0) == 0);
	CHECK(host_program(PROGRAM_WRITE, address, 4, 0) == 1);
	CHECK(host_program(PROGRAM_CHECK_ZERO, address, size, 0) == 0);

	/* the driver has no page for it: the program gets a signal */
	unmap_mapping_range(inode->i_mapping, 0, 0, 1);
	buffer->answer = VM_FAULT_SIGBUS;
	CHECK(host_program(PROGRAM_READ, address, 4, 0) == 1);
	buffer->answer = 0;
	CHECK(host_program(PROGRAM_READ, address, 4, 0) == 0);
	CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);

	/* pages outside a fault are refused */
	host_expect_warnings(1);
	CHECK(apply_to_page_range(NULL, 0, PAGE_SIZE, show_page, NULL)
		== -EFAULT);
	host_expect_warnings(0);
	buffer_free(buffer);
}


/* other rights do not change how a page is kept */
static void
test_rights(struct inode* inode, pgprot_t type, bool all)
{
	static const int kTypes[] = { LX_HAIKU_MAP_WB, LX_HAIKU_MAP_WC,
		LX_HAIKU_MAP_UC };
	const int expected = kTypes[pgprot_val(type)];
	struct buffer* buffer = buffer_create(inode, 0, type, all, false);
	const size_t size = PAGES * PAGE_SIZE;
	char* address = show(buffer, 0, PAGES, true);
	int round, i;

	CHECK(host_page_type(address) == -1);
	CHECK(host_program(PROGRAM_FILL, address, size, 9) == 0);
	for (round = 0; round < 3; round++) {
		CHECK(host_program(round == 1 ? PROGRAM_READ_WRITE : PROGRAM_READ_ONLY,
			address, size, 0) == 0);
		/* it may be gone until the program touches it, but not different */
		for (i = 0; i < PAGES; i++) {
			int now = host_page_type(address + i * PAGE_SIZE);

			CHECK(now == -1 || now == expected);
		}
		CHECK(host_program(PROGRAM_WRITE, address, 4, 0) == (round == 1 ? 0 : 1));
		CHECK(host_program(PROGRAM_CHECK, address, size, 9) == 0);
		for (i = 0; i < PAGES; i++)
			CHECK(host_page_type(address + i * PAGE_SIZE) == expected);
	}
	CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
	buffer_free(buffer);
}


/* The kernel has no memory at once for what it keeps about a page. That is no
   reason to stop the program, or to close another one. */
static void
test_scarce(struct inode* inode, bool all)
{
	struct buffer* buffer = buffer_create(inode, 0,
		pgprot_writecombine(PAGE_KERNEL), all, false);
	const size_t size = PAGES * PAGE_SIZE;
	char* address = show(buffer, 0, PAGES, true);

	buffer->scarce = true;
	host_refuse_types(3);
	CHECK(host_fault(address) == 0);
	CHECK(host_page_type(address) == -1);
	CHECK(host_program(PROGRAM_WRITE, address, 4, 0) == 0);
	CHECK(host_refuse_types(0) == 0);
	CHECK(host_program(PROGRAM_FILL, address, size, 5) == 0);
	CHECK(wrong_words(buffer, 0, PAGES, 5) == 0);

	/* the same when the kernel copies from it */
	host_refuse_types(3);
	CHECK(host_copy(address) == 0);
	CHECK(host_refuse_types(0) == 0);
	CHECK(host_program(PROGRAM_CHECK, address, size, 5) == 0);

	/* the driver itself has none: that is said */
	CHECK(wrong_words(buffer, 0, PAGES, 5) == 0);
	buffer->answer = VM_FAULT_OOM;
	CHECK(host_fault(address) != 0);
	buffer->answer = 0;
	CHECK(host_fault(address) == 0);
	CHECK(host_page_type(address) == LX_HAIKU_MAP_WC);
	CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
	buffer_free(buffer);
}


/* The same when the driver gives its pages the type itself: outside a fault, and
   when it fills the buffer in one. */
static void
test_scarce_pool(struct inode* inode)
{
	struct buffer* buffer = buffer_create(inode, 0,
		pgprot_writecombine(PAGE_KERNEL), false, false);
	const size_t size = PAGES * PAGE_SIZE;
	struct page** pages = buffer->pages;
	unsigned long start;
	char* address;

	host_refuse_types(3);
	CHECK(set_pages_array_wc(pages, PAGES) == 0);
	CHECK(host_refuse_types(0) == 0);
	CHECK(set_pages_array_wb(pages, PAGES) == 0);

	/* who gives memory back does not wait, and who is being killed neither */
	current->flags |= PF_MEMALLOC;
	host_refuse_types(5);
	CHECK(set_pages_array_uc(pages, PAGES) == -ENOMEM);
	CHECK(host_refuse_types(1000) == 4);
	current->flags &= ~PF_MEMALLOC;
	host_kill(true);
	start = jiffies;
	CHECK(set_pages_array_uc(pages, PAGES) == -EINTR);
	CHECK(jiffies - start < HZ);
	host_kill(false);
	CHECK(host_refuse_types(0) == 999);

	/* what fails halfway leaves no type behind */
	CHECK(set_pages_array_uc(pages + PAGES - 1, 1) == 0);
	CHECK(set_pages_array_wc(pages, PAGES) == -EBUSY);
	CHECK(set_pages_array_uc(pages, PAGES - 1) == 0);
	CHECK(set_pages_array_wb(pages, PAGES) == 0);

	buffer->late = true;
	address = show(buffer, 0, PAGES, true);
	host_refuse_types(3);
	CHECK(host_fault(address) == 0);
	CHECK(host_refuse_types(0) == 0);
	CHECK(host_page_type(address) == LX_HAIKU_MAP_WC);
	CHECK(host_program(PROGRAM_FILL, address, size, 5) == 0);
	CHECK(host_program(PROGRAM_CHECK, address, size, 5) == 0);
	CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
	buffer_free(buffer);
}


static struct buffer* sMoving;


static int
move_thread(void* unused)
{
	while (!kthread_should_stop()) {
		buffer_move(sMoving);
		cond_resched();
	}
	return 0;
}


/* the last program lets go of it while the driver moves it */
static void
test_ends(struct inode* inode, pgprot_t type, bool pool)
{
	struct buffer* buffer = buffer_create(inode, 0, type, false, pool);
	struct task_struct* task;
	int i;

	sMoving = buffer;
	task = kthread_run(move_thread, NULL, "mover");
	BUG_ON(IS_ERR(task));
	for (i = 0; i < 300; i++) {
		char* address = show(buffer, 0, PAGES, true);
		int page;

		for (page = 0; page < PAGES; page += PREFAULT) {
			CHECK(host_program(PROGRAM_READ, address + page * PAGE_SIZE, 4, 0)
				== 0);
		}
		CHECK(host_program(PROGRAM_DELETE, address, PAGES * PAGE_SIZE, 0)
			== 0);
	}
	kthread_stop(task);
	CHECK(atomic_read(&buffer->closed) == i);
	buffer_free(buffer);
}


/* Buffers that come and go, each at an address of its own. It is what makes the
   program's page tables grow in the other tests; scripts/linux-layer-root.sh
   measures it. */
void
test_mmap_often(void)
{
	struct inode* inode = alloc_anon_inode(NULL);
	const size_t size = PAGES * PAGE_SIZE;
	struct buffer* buffer;
	int i;

	BUG_ON(IS_ERR(inode));
	buffer = buffer_create(inode, 0, PAGE_KERNEL, false, false);
	for (i = 0; i < 600; i++) {
		char* address = show(buffer, 0, PAGES, true);

		CHECK(host_program(PROGRAM_WRITE, address, 4, 0) == 0);
		CHECK(host_program(PROGRAM_WRITE, address + size - PAGE_SIZE, 4, 0)
			== 0);
		CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
	}
	CHECK(atomic_read(&buffer->closed) == i);
	buffer_free(buffer);
	iput(inode);
}


/* one that moves does not touch the one beside it */
static void
test_neighbours(struct inode* inode)
{
	struct buffer* first = buffer_create(inode, 0, PAGE_KERNEL, false, false);
	struct buffer* second = buffer_create(inode, 1, PAGE_KERNEL, false, false);
	const size_t size = PAGES * PAGE_SIZE;
	void* one = show(first, 0, PAGES, true);
	void* two = show(second, 0, PAGES, true);
	int faults;

	CHECK(host_program(PROGRAM_FILL, one, size, 10) == 0);
	CHECK(host_program(PROGRAM_FILL, two, size, 20) == 0);
	faults = atomic_read(&second->faults);
	buffer_move(first);
	CHECK(host_program(PROGRAM_CHECK, two, size, 20) == 0);
	CHECK(atomic_read(&second->faults) == faults);
	CHECK(host_program(PROGRAM_CHECK, one, size, 10) == 0);
	CHECK(host_program(PROGRAM_DELETE, one, size, 0) == 0);
	CHECK(host_program(PROGRAM_DELETE, two, size, 0) == 0);
	buffer_free(first);
	buffer_free(second);
}


/* what programs do with memory: files, locks, rights */
static void
test_habits(struct inode* inode, pgprot_t type)
{
	struct buffer* buffer = buffer_create(inode, 0, type, false, false);
	const size_t size = PAGES * PAGE_SIZE;
	void* address = show(buffer, 0, PAGES, true);
	long step = host_program(PROGRAM_HABITS, address, size, 0);

	if (step != 0)
		pr_err("the program failed at step %ld\n", step);
	CHECK(step == 0);
	CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
	buffer_free(buffer);
}


/* threads of the program use it while it moves */
static void
test_moves(struct inode* inode, pgprot_t type, bool all, bool pool)
{
	struct buffer* buffer = buffer_create(inode, 0, type, all, pool);
	const size_t size = PAGES * PAGE_SIZE;
	void* address = show(buffer, 0, PAGES, true);
	int i;

	CHECK(host_program(PROGRAM_CROWD, address, size, 0) == 0);
	for (i = 0; i < 200; i++) {
		buffer_move(buffer);
		if (i % 8 == 0)
			msleep(1);
	}
	CHECK(host_program(PROGRAM_CROWD_END, address, size, 0) == 0);
	pr_info("moved %d times, %d faults, %d waited\n", i,
		atomic_read(&buffer->faults), atomic_read(&buffer->retries));
	CHECK(atomic_read(&buffer->faults) > i / 8);
	CHECK(host_program(PROGRAM_DELETE, address, size, 0) == 0);
	buffer_free(buffer);
}


void
test_mmap(void)
{
	const pgprot_t combined = pgprot_writecombine(PAGE_KERNEL);
	const pgprot_t uncached = pgprot_noncached(PAGE_KERNEL);
	struct inode* inode = alloc_anon_inode(NULL);
	struct buffer* left;

	BUG_ON(IS_ERR(inode));
	atomic_set(&sReleased, 0);
	test_show(inode, PAGE_KERNEL, false, false);
	test_show(inode, PAGE_KERNEL, true, false);
	test_show(inode, combined, false, false);
	test_show(inode, combined, true, false);
	test_show(inode, combined, false, true);
	test_show(inode, uncached, false, false);
	test_show(inode, uncached, false, true);
	test_refusals(inode);
	test_neighbours(inode);
	test_rights(inode, PAGE_KERNEL, false);
	test_rights(inode, combined, false);
	test_rights(inode, combined, true);
	test_rights(inode, uncached, false);
	test_scarce(inode, false);
	test_scarce(inode, true);
	test_scarce_pool(inode);
	test_ends(inode, combined, false);
	test_ends(inode, combined, true);
	test_habits(inode, PAGE_KERNEL);
	test_habits(inode, combined);
	test_moves(inode, PAGE_KERNEL, false, false);
	test_moves(inode, combined, true, false);
	test_moves(inode, combined, false, true);

	/* the program still has one when the driver goes */
	left = buffer_create(inode, 0, combined, false, false);
	CHECK(host_program(PROGRAM_FILL, show(left, 0, PAGES, true),
		PAGES * PAGE_SIZE, 3) == 0);
	lx_haiku_unmap_files();
	CHECK(atomic_read(&left->closed) == 1);
	buffer_free(left);
	iput(inode);
	CHECK(atomic_read(&sReleased) == 14 + 6 + 2 + 1 + 2);
}
