/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Pages in a row in the address space of the kernel, of r5_memory.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "r5_memory_private.h"


/* #pragma mark - mappings */

struct mapping {
	struct list_head link;
	void* address;
	struct page** pages;
	unsigned int count;
};

static LIST_HEAD(sMappings);
static DEFINE_MUTEX(sMappingsLock);


static void*
map_frames(unsigned long long* physical, unsigned int count,
	pgprot_t protection)
{
	static const int kTypes[] = { LX_HAIKU_MAP_WB, LX_HAIKU_MAP_WC,
		LX_HAIKU_MAP_UC };
	return lx_haiku_vmap(physical, count, kTypes[pgprot_val(protection)]);
}


void*
vmap(struct page** pages, unsigned int count, unsigned long flags,
	pgprot_t protection)
{
	unsigned long long* physical = kmalloc_array(count, sizeof(*physical),
		GFP_KERNEL);
	struct mapping* mapping = NULL;
	void* address = NULL;
	unsigned int i;

	if (count == 0 || physical == NULL)
		goto out;
	if ((flags & VM_MAP_PUT_PAGES) != 0) {
		mapping = kmalloc_obj(*mapping);
		if (mapping == NULL)
			goto out;
	}
	for (i = 0; i < count; i++)
		physical[i] = page_to_phys(pages[i]);
	address = map_frames(physical, count, protection);
	if (address == NULL) {
		kfree(mapping);
	} else if (mapping != NULL) {
		mapping->address = address;
		mapping->pages = pages;
		mapping->count = count;
		mutex_lock(&sMappingsLock);
		list_add(&mapping->link, &sMappings);
		mutex_unlock(&sMappingsLock);
	}
out:
	kfree(physical);
	return address;
}


/* the numbers may be of a card's memory */
void*
vmap_pfn(unsigned long* pfns, unsigned int count, pgprot_t protection)
{
	unsigned long long* physical = kmalloc_array(count, sizeof(*physical),
		GFP_KERNEL);
	void* address = NULL;
	unsigned int i;

	if (count != 0 && physical != NULL) {
		for (i = 0; i < count; i++)
			physical[i] = PFN_PHYS(pfns[i]);
		address = map_frames(physical, count, protection);
	}
	kfree(physical);
	return address;
}


/*	The kernel's heap does not wait for what it has to write down, so it can
	refuse while there is memory enough. A driver that fills a buffer while a
	program touches it (ttm_bo_vm_fault_reserved()) would end that program for it.
	To give a type back needs no memory. */
static int
hold_pages_type(const unsigned long long* physical, int count, int type)
{
	const unsigned long end = jiffies + 2 * HZ;
	/* nobody waits for memory while giving some back */
	const bool wait = type != LX_HAIKU_MAP_WB
		&& (current->flags & PF_MEMALLOC) == 0;

	for (;;) {
		int error = lx_haiku_frames_type(physical, count, type);

		if (error != -ENOMEM || !wait)
			return error;
		if (fatal_signal_pending(current))
			return -EINTR;
		if (time_after(jiffies, end) || !lx_haiku_pages_wait(count))
			return fatal_signal_pending(current) ? -EINTR : -ENOMEM;
		msleep(10);
	}
}


/*	A driver gives pages back in other groups than it asked for them, so this
	keeps nothing: Haiku's kernel counts for every page. The pages are the ones
	in the list, or a run from "first" on. */
static int
set_pages_type(struct page** pages, struct page* first, int count, int type)
{
	unsigned long long physical[32];
	int done = 0;

	while (done < count) {
		int part = min(count - done, (int)ARRAY_SIZE(physical));
		int error, i;

		for (i = 0; i < part; i++) {
			physical[i] = page_to_phys(pages != NULL ? pages[done + i]
				// cppcheck-suppress nullPointerArithmetic ; NULL only with "pages"
				: first + done + i);
		}
		error = hold_pages_type(physical, part, type);
		if (error != 0) {
			if (type != LX_HAIKU_MAP_WB)
				set_pages_type(pages, first, done, LX_HAIKU_MAP_WB);
			return error;
		}
		done += part;
	}
	return 0;
}


int
set_pages_array_wc(struct page** pages, int count)
{
	return set_pages_type(pages, NULL, count, LX_HAIKU_MAP_WC);
}


int
set_pages_array_uc(struct page** pages, int count)
{
	return set_pages_type(pages, NULL, count, LX_HAIKU_MAP_UC);
}


int
set_pages_array_wb(struct page** pages, int count)
{
	return set_pages_type(pages, NULL, count, LX_HAIKU_MAP_WB);
}


int
set_pages_wb(struct page* page, int count)
{
	return set_pages_type(NULL, page, count, LX_HAIKU_MAP_WB);
}


void
vunmap(const void* address)
{
	if (address != NULL)
		lx_haiku_vunmap((void*)address);
}


void
vfree(const void* pointer)
{
	struct mapping* mapping;
	struct mapping* found = NULL;
	unsigned int i;

	if (pointer == NULL || lx_haiku_area_free((void*)pointer) == 0)
		return;
	mutex_lock(&sMappingsLock);
	list_for_each_entry(mapping, &sMappings, link) {
		// cppcheck-suppress uninitvar ; the loop sets "mapping"
		if (mapping->address == pointer) {
			found = mapping;
			list_del(&found->link);
			break;
		}
	}
	mutex_unlock(&sMappingsLock);
	if (WARN_ON(found == NULL))
		return;
	vunmap(pointer);
	for (i = 0; i < found->count; i++)
		put_page(found->pages[i]);
	kvfree(found->pages);
	kfree(found);
}
