/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Buffers of a driver in a program's memory, for r5_layer_haiku.h.

	That a cache of its own can do this, with VMCache::Fault(), was learned from
	air/OS (MIT, air/haiku/i915/driver.cpp). This is written anew: the pages are
	put there while the driver holds the lock of the buffer, and the area is an
	ordinary one of the program.
*/


#include <new>
#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>

#include <arch/vm.h>
#include <lock.h>
#include <r5_oom.h>
#include <thread.h>
#include <util/AutoLock.h>
#include <vm/VMAddressSpace.h>
#include <vm/VMArea.h>
#include <vm/VMCache.h>
#include <vm/VMTranslationMap.h>
#include <vm/vm.h>
#include <vm/vm_page.h>
#include <vm/vm_priv.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>


static const int kLinuxEINTR = 4;
static const int kLinuxEAGAIN = 11;
static const int kLinuxENOMEM = 12;
static const int kLinuxEFAULT = 14;
static const int kLinuxEBUSY = 16;
static const int kLinuxEINVAL = 22;

// how many pages go in one round, on the stack
static const unsigned long kBatch = 64;

// how long a copy of the kernel tries when the heap refuses
static const bigtime_t kMaxRefused = 10000000;


/*!	One mapping of a file of the driver. It has no pages of its own. After a
	fork, or when a program unmaps a part in the middle, more than one area
	shows it.

	Locks, from the outside in: the program's address space, the driver's own
	locks, fPagesLock, the cache, the page tables. The kernel calls Fault() with
	the cache locked, so that is unlocked first.
*/
class BufferCache final : public VMCache {
public:
			// what one page fault works on
			struct Request {
				BufferCache*	cache;
				VMAddressSpace*	addressSpace;
				page_num_t		page;
					// the one that was touched
				bool			unlocked;
				bool			shown;
					// that page is there now
				bool			refused;
					// the kernel's heap had nothing at once
			};

public:
								BufferCache(page_num_t pageCount, uint32 rights);

			status_t			Init();
			status_t			InitPages();
			int					Open(void* file, unsigned long long offset,
									int write);
			void				ReleaseUser();

	virtual	status_t			Fault(VMAddressSpace* addressSpace,
									off_t offset);
	virtual	void				AcquireStoreRef();
	virtual	void				ReleaseStoreRef();

			int					Insert(Request& request, page_num_t page,
									const unsigned long* frames,
									unsigned long count, uint32 type);
			void				Unmap(page_num_t page, page_num_t count);

	static	void				DeleteAll();

protected:
	virtual	void				DeleteObject();

private:
			void				_Close();
			int					_Ask(Request& request);
			int					_HoldType(page_num_t page,
									const unsigned long* frames,
									unsigned long count, uint32 type);
			void				_ReleaseType(page_num_t page, page_num_t count);
			bool				_HasExtraRights(const VMArea* area) const;
			bool				_Range(const VMArea* area, page_num_t page,
									page_num_t count, page_num_t& _first,
									page_num_t& _end) const;

private:
			const page_num_t	fPageCount;
			const uint32		fRights;
				// what the driver was told that programs may do
			void*				fArea;
				// the layer's vm_area_struct
			int32				fUsers;
				// areas, faults that run, and who makes the first area
			mutex				fPagesLock;
			phys_addr_t*		fHeld;
				// pages of RAM whose type this holds, with the type in the low
				// bits; 0 for the others
			BufferCache*		fNext;
			BufferCache**		fLink;

	static	mutex				sLock;
	static	BufferCache*		sFirst;
				// those that are open
	static	int32				sCount;
				// all that exist; the kernel lowers it
};


mutex BufferCache::sLock = MUTEX_INITIALIZER("linux layer buffers");
BufferCache* BufferCache::sFirst;
int32 BufferCache::sCount;


static uint32
memory_type(int type)
{
	switch (type) {
		case LX_HAIKU_MAP_WC:
			return B_WRITE_COMBINING_MEMORY;
		case LX_HAIKU_MAP_UC:
			return B_UNCACHED_MEMORY;
		default:
			return B_WRITE_BACK_MEMORY;
	}
}


static int
linux_error(status_t status)
{
	switch (status) {
		case B_OK:
			return 0;
		case B_NO_MEMORY:
			return -kLinuxENOMEM;
		case B_BUSY:
			return -kLinuxEBUSY;
		case B_INTERRUPTED:
			return -kLinuxEINTR;
		default:
			return -kLinuxEINVAL;
	}
}


BufferCache::BufferCache(page_num_t pageCount, uint32 rights)
	:
	fPageCount(pageCount),
	fRights(rights),
	fArea(NULL),
	fUsers(1),
	fHeld(NULL),
	fNext(NULL),
	fLink(NULL)
{
	mutex_init(&fPagesLock, "linux layer buffer");
	atomic_add(&sCount, 1);
	SetLiveCount(&sCount);
}


status_t
BufferCache::Init()
{
	status_t status = VMCache::Init("linux layer buffer", CACHE_TYPE_DEVICE, 0);
	if (status != B_OK)
		return status;
	virtual_end = static_cast<off_t>(fPageCount) * B_PAGE_SIZE;
	return B_OK;
}


/*!	Called when the driver agreed, because the size comes from a program. And not
	as late as when the first page needs it: a fault holds locks then.
*/
status_t
BufferCache::InitPages()
{
	phys_addr_t* held = static_cast<phys_addr_t*>(
		calloc(fPageCount, sizeof(phys_addr_t)));
	if (held == NULL)
		return B_NO_MEMORY;

	// The driver can call Unmap() already.
	MutexLocker pagesLocker(fPagesLock);
	fHeld = held;
	return B_OK;
}


/*!	Lets the driver say what is to be seen. From then on it may call Unmap(). */
int
BufferCache::Open(void* file, unsigned long long offset, int write)
{
	int error = lx_mmap(file, offset, fPageCount * B_PAGE_SIZE, write, this,
		&fArea);
	if (error != 0) {
		fArea = NULL;
		return error;
	}

	MutexLocker locker(sLock);
	fNext = sFirst;
	fLink = &sFirst;
	if (fNext != NULL)
		fNext->fLink = &fNext;
	sFirst = this;
	return 0;
}


/*!	The last one closes the mapping. Called without the cache locked. A driver's
	Unmap() can still run then, and _Close() waits for it; until that is done
	there is a reference to the cache.
*/
void
BufferCache::ReleaseUser()
{
	if (atomic_add(&fUsers, -1) == 1)
		_Close();
}


/*!	An area comes (the cache is locked). There is another one already then, or
	the first is being made.
*/
void
BufferCache::AcquireStoreRef()
{
	atomic_add(&fUsers, 1);
}


/*!	An area is going, and its pages are unmapped. */
void
BufferCache::ReleaseStoreRef()
{
	ReleaseUser();
}


void
BufferCache::_Close()
{
	{
		// A driver's Unmap() may be at the same pages.
		MutexLocker pagesLocker(fPagesLock);
		_ReleaseType(0, fPageCount);
	}
	if (fArea != NULL) {
		{
			MutexLocker locker(sLock);
			*fLink = fNext;
			if (fNext != NULL)
				fNext->fLink = fLink;
		}
		lx_mmap_end(fArea);
	}
	ReleaseRef();
}


void
BufferCache::DeleteObject()
{
	mutex_destroy(&fPagesLock);
	free(fHeld);
	delete this;
}


/*!	The driver shows the page. The thread may be one that it does not know yet. */
int
BufferCache::_Ask(Request& request)
{
	if (lx_task_enter() != 0) {
		request.refused = true;
		return -kLinuxENOMEM;
	}
	return lx_mmap_fault(fArea, request.page, &request);
}


/*!	A program touched a page that is not there. */
status_t
BufferCache::Fault(VMAddressSpace* addressSpace, off_t offset)
{
	const page_num_t page = offset / B_PAGE_SIZE;
	if (offset < 0 || page >= fPageCount)
		return B_BAD_ADDRESS;
	// The driver may allocate, and the kernel's heap needs this lock to grow.
	if (addressSpace == VMAddressSpace::Kernel())
		return B_BAD_ADDRESS;

	// The area stays as long as the address space is locked. The driver may
	// unlock that to wait, and then only this count keeps the mapping open.
	atomic_add(&fUsers, 1);
	Unlock();

	Request request = { this, addressSpace, page };
	int error = _Ask(request);

	// The heap does not wait inside the driver, so it can refuse while there is
	// memory enough. B_NO_MEMORY would make the kernel close a program.
	const bigtime_t deadline = system_time() + kMaxRefused;
	status_t status = B_OK;
	bool refused = request.refused && !request.shown;
	while (refused) {
		if (!request.unlocked)
			addressSpace->ReadUnlock();
		if (!lx_haiku_signal_pending(1)) {
			lx_haiku_pages_wait(kBatch);
			snooze(10000);
		}
		addressSpace->ReadLock();
		request.unlocked = false;

		// A program touches the page again by itself. When the kernel copies,
		// nobody would count how often.
		if (lx_haiku_signal_pending(1))
			status = B_INTERRUPTED;
		else if (thread_get_current_thread()->fault_handler != NULL) {
			if (system_time() < deadline) {
				request = { this, addressSpace, page };
				error = _Ask(request);
				refused = request.refused && !request.shown;
				continue;
			}
			status = B_NO_MEMORY;
		}
		break;
	}

	if (refused) {
		// status says it
	} else if (error == -kLinuxEAGAIN || error == -kLinuxEINTR) {
		// A signal kept the driver from waiting. A program gets it after this;
		// a call of the kernel that copies does not end before it has copied.
		if (lx_haiku_signal_pending(1))
			status = B_INTERRUPTED;
		else
			snooze(1000);
	} else if (error != 0 && lx_haiku_signal_pending(1)) {
		// It may have failed only because it did not wait any more.
		status = B_INTERRUPTED;
	} else if (error == -kLinuxENOMEM)
		status = B_NO_MEMORY;
	else if (error != 0)
		status = B_BAD_ADDRESS;

	ReleaseUser();
	if (request.unlocked)
		addressSpace->ReadLock();
	Lock();
	return status;
}


/*!	Whether the area allows more than the driver was told. The kernel refuses
	that to programs, but not to itself.
*/
bool
BufferCache::_HasExtraRights(const VMArea* area) const
{
	return (area->protection & (B_USER_PROTECTION | B_KERNEL_PROTECTION)
		& ~fRights) != 0;
}


/*!	The part of the pages that \a area shows. */
bool
BufferCache::_Range(const VMArea* area, page_num_t page, page_num_t count,
	page_num_t& _first, page_num_t& _end) const
{
	const page_num_t start = area->cache_offset / B_PAGE_SIZE;
	_first = max_c(page, start);
	_end = min_c(page + count, start + area->Size() / B_PAGE_SIZE);
	return _first < _end;
}


/*!	Puts pages in the program that touched one. The driver holds the lock of the
	buffer, so they stay the buffer's until this is done.
*/
int
BufferCache::Insert(Request& request, page_num_t page,
	const unsigned long* frames, unsigned long count, uint32 type)
{
	if (request.unlocked || page >= fPageCount || count > fPageCount - page)
		return -kLinuxEFAULT;

	MutexLocker pagesLocker(fPagesLock);
	if (type != B_WRITE_BACK_MEMORY) {
		int error = _HoldType(page, frames, count, type);
		if (error != 0) {
			request.refused = request.refused || error == -kLinuxENOMEM;
			return error;
		}
	}

	// The areas of the program do not change: its address space is locked.
	VMTranslationMap* map = request.addressSpace->TranslationMap();
	size_t tablePages = 0;
	bool refused = false;
	Lock();
	for (VMArea* area = areas.First(); area != NULL;
			area = areas.GetNext(area)) {
		page_num_t first, end;
		if (area->address_space != request.addressSpace
			|| !_Range(area, page, count, first, end)) {
			continue;
		}
		// To leave it out is not enough: the program would try forever.
		refused = refused || _HasExtraRights(area);
		const addr_t base = area->Base() - area->cache_offset;
		tablePages += map->MaxPagesNeededToMap(base + first * B_PAGE_SIZE,
			base + end * B_PAGE_SIZE - 1);
	}
	Unlock();
	if (refused)
		return -kLinuxEFAULT;

	vm_page_reservation tables;
	if (r5_vm_page_reserve_pages_killable(&tables, tablePages,
			VM_PRIORITY_USER) != B_OK) {
		return -kLinuxEINTR;
	}

	Lock();
	map->Lock();
	for (VMArea* area = areas.First(); area != NULL;
			area = areas.GetNext(area)) {
		page_num_t first, end;
		if (area->address_space != request.addressSpace
			|| !_Range(area, page, count, first, end)) {
			continue;
		}
		const uint32 protection = area->protection
			& (B_USER_PROTECTION | B_KERNEL_PROTECTION);
		if (protection == 0)
			continue;

		// The copy of a fork does not get this. It says that the kernel keeps
		// no books of the pages.
		area->cache_type = CACHE_TYPE_DEVICE;
		for (page_num_t i = first; i < end; i++) {
			const addr_t address = area->Base() - area->cache_offset
				+ i * B_PAGE_SIZE;
			phys_addr_t physical;
			uint32 flags;
			if (map->Query(address, &physical, &flags) == B_OK
				&& (flags & PAGE_PRESENT) != 0) {
				continue;
			}
			map->Map(address,
				static_cast<phys_addr_t>(frames[i - page]) * B_PAGE_SIZE,
				protection, type, &tables);
		}
	}
	map->Unlock();
	Unlock();
	vm_page_unreserve_pages(&tables);
	if (request.page >= page && request.page - page < count)
		request.shown = true;
	return 0;
}


/*!	Takes pages away from every program. After this none of them can reach them,
	and the driver may free them.
*/
void
BufferCache::Unmap(page_num_t page, page_num_t count)
{
	if (page >= fPageCount)
		return;
	count = min_c(count, fPageCount - page);

	MutexLocker pagesLocker(fPagesLock);
	Lock();
	for (VMArea* area = areas.First(); area != NULL;
			area = areas.GetNext(area)) {
		page_num_t first, end;
		if (!_Range(area, page, count, first, end))
			continue;
		const addr_t base = area->Base() - area->cache_offset;
		VMTranslationMap* map = area->address_space->TranslationMap();
		map->Lock();
		map->Unmap(base + first * B_PAGE_SIZE, base + end * B_PAGE_SIZE - 1);
		map->Unlock();
	}
	Unlock();
	_ReleaseType(page, count);
}


/*!	No page of RAM may be seen with two types at once (docs/KERNEL.md), so the
	kernel's own view of it follows. fPagesLock is held.
*/
int
BufferCache::_HoldType(page_num_t page, const unsigned long* frames,
	unsigned long count, uint32 type)
{
	const phys_addr_t mark = type == B_WRITE_COMBINING_MEMORY ? 1 : 2;
	phys_addr_t pages[kBatch];
	page_num_t places[kBatch];

	unsigned long done = 0;
	while (done < count) {
		uint32 batch = 0;
		for (; done < count && batch < kBatch; done++) {
			if (vm_lookup_page(frames[done]) == NULL)
				continue;

			const phys_addr_t physical
				= static_cast<phys_addr_t>(frames[done]) * B_PAGE_SIZE;
			const phys_addr_t held = fHeld[page + done];
			if (held == (physical | mark))
				continue;
			if (held != 0) {
				// another page is there, and was never taken away
				return -kLinuxEBUSY;
			}
			pages[batch] = physical;
			places[batch++] = page + done;
		}

		status_t status = batch == 0 ? B_OK
			: arch_vm_direct_map_set_pages(pages, batch, type);
		if (status != B_OK)
			return linux_error(status);
		for (uint32 i = 0; i < batch; i++)
			fHeld[places[i]] = pages[i] | mark;
	}
	return 0;
}


/*!	No program sees the pages any more. fPagesLock is held. */
void
BufferCache::_ReleaseType(page_num_t page, page_num_t count)
{
	if (fHeld == NULL) {
		// the mapping was never made
		return;
	}

	phys_addr_t pages[kBatch];
	uint32 batch = 0;
	for (page_num_t i = page; i < page + count; i++) {
		if (fHeld[i] != 0) {
			pages[batch++] = fHeld[i] & ~static_cast<phys_addr_t>(
				B_PAGE_SIZE - 1);
			fHeld[i] = 0;
		}
		if (batch == kBatch || (batch > 0 && i + 1 == page + count)) {
			arch_vm_direct_map_set_pages(pages, batch, B_WRITE_BACK_MEMORY);
			batch = 0;
		}
	}
}


/*!	The driver goes, and with it the code that programs' areas need. */
/*static*/ void
BufferCache::DeleteAll()
{
	while (atomic_get(&sCount) > 0) {
		MutexLocker locker(sLock);
		BufferCache* cache = sFirst;
		if (cache == NULL) {
			// another thread is about to delete the last ones
			locker.Unlock();
			snooze(1000);
			continue;
		}
		cache->AcquireRef();
		locker.Unlock();

		cache->Lock();
		VMArea* area = cache->areas.First();
		const area_id id = area != NULL ? area->id : -1;
		const team_id team = area != NULL ? area->address_space->ID() : -1;
		cache->ReleaseRefAndUnlock();

		// The program may do it itself at this moment.
		if (id < 0 || vm_delete_area(team, id, true) != B_OK)
			snooze(1000);
	}
}


// #pragma mark - for the layer


int
lx_haiku_mmap(void* file, unsigned long long offset, unsigned long size,
	int write, void** _address, int* _area)
{
	if (size == 0 || size % B_PAGE_SIZE != 0
		|| size > static_cast<unsigned long>(INT64_MAX)) {
		return -kLinuxEINVAL;
	}

	// A fork gives the child the buffer itself (B_SHARED_AREA), not a copy.
	uint32 rights = B_READ_AREA | B_KERNEL_READ_AREA;
	if (write != 0)
		rights |= B_WRITE_AREA | B_KERNEL_WRITE_AREA;
	const uint32 protection = rights | B_SHARED_AREA;

	BufferCache* cache = new(std::nothrow) BufferCache(size / B_PAGE_SIZE,
		rights);
	if (cache == NULL)
		return -kLinuxENOMEM;
	status_t status = cache->Init();
	if (status != B_OK) {
		cache->ReleaseUser();
		return linux_error(status);
	}
	int error = cache->Open(file, offset, write);
	if (error != 0) {
		cache->ReleaseUser();
		return error;
	}
	status = cache->InitPages();
	if (status != B_OK) {
		cache->ReleaseUser();
		return linux_error(status);
	}

	virtual_address_restrictions restrictions = {};
	restrictions.address = *_address;
	restrictions.address_specification
		= *_address != NULL ? B_EXACT_ADDRESS : B_RANDOMIZED_ANY_ADDRESS;

	VMAddressSpace* addressSpace = VMAddressSpace::GetCurrent();
	if (addressSpace == NULL) {
		cache->ReleaseUser();
		return -kLinuxEINVAL;
	}
	addressSpace->WriteLock();
	cache->Lock();
	VMArea* area;
	void* address;
	// The last right that is given is the most a program can ask for later.
	status = vm_map_cache(addressSpace, cache, 0, "graphics buffer", size,
		B_NO_LOCK, protection, protection & B_USER_PROTECTION,
		REGION_NO_PRIVATE_MAP, CREATE_AREA_DONT_COMMIT_MEMORY, &restrictions,
		true, &area, &address);
	if (status == B_OK) {
		area->cache_type = CACHE_TYPE_DEVICE;
		cache->AcquireRefLocked();
		*_area = area->id;
		*_address = address;
	}
	cache->Unlock();
	addressSpace->WriteUnlock();
	addressSpace->Put();

	cache->ReleaseUser();
	return linux_error(status);
}


void
lx_haiku_unmap_files(void)
{
	BufferCache::DeleteAll();
}


int
lx_haiku_fault_insert(void* fault, unsigned long page,
	const unsigned long* frames, unsigned long count, int type)
{
	BufferCache::Request* request = static_cast<BufferCache::Request*>(fault);
	return request->cache->Insert(*request, page, frames, count,
		memory_type(type));
}


void
lx_haiku_fault_unlock(void* fault)
{
	BufferCache::Request* request = static_cast<BufferCache::Request*>(fault);
	request->unlocked = true;
	request->addressSpace->ReadUnlock();
}


void
lx_haiku_buffer_unmap(void* buffer, unsigned long page, unsigned long count)
{
	static_cast<BufferCache*>(buffer)->Unmap(page, count);
}


int
lx_haiku_frames_type(const unsigned long long* physical, unsigned long count,
	int type)
{
	static_assert(sizeof(phys_addr_t) == sizeof(unsigned long long),
		"physical addresses have 64 bits");
	if (count > UINT32_MAX)
		return -kLinuxEINVAL;
	return linux_error(arch_vm_direct_map_set_pages(
		reinterpret_cast<const phys_addr_t*>(physical), count,
		memory_type(type)));
}
