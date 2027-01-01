/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Runs the tests of the Linux layer in Haiku's kernel, on Haiku's side of the
	layer. A driver in no image: scripts/linux-layer-root.sh loads it, and the
	program of run.cpp tells it to start.

	The tests are those of the PC. Here is what they ask of host.c there. The
	calls from the layer to Haiku that have to be counted or limited go through
	the functions with __wrap_ first (the linker's --wrap), and then on to the
	real one. The made-up card is left out: qemu_card.c has a better one.
*/


#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <Drivers.h>
#include <KernelExport.h>
#include <OS.h>

#include <kernel.h>
#include <low_resource_manager.h>
#include <smp.h>
#include <team.h>
#include <thread.h>
#include <arch/vm.h>
#include <vm/VMAddressSpace.h>
#include <vm/VMArea.h>
#include <vm/VMCache.h>
#include <vm/vm.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

extern "C" {
#include "test.h"
}
#include "test_device.h"


#define WRAPPED(result, name, arguments) \
	extern "C" result __real_lx_haiku_##name arguments; \
	extern "C" result __wrap_lx_haiku_##name arguments; \
	result __wrap_lx_haiku_##name arguments

// the same for a call of the kernel
#define WRAPPED_KERNEL(result, name, arguments) \
	extern "C" result __real_##name arguments; \
	extern "C" result __wrap_##name arguments; \
	result __wrap_##name arguments


struct TeamCall {
	thread_id	thread;
	int			team;
	void		(*entry)(void);
};


// Waits in the driver, in its own thread, until there is something to do.
struct SecondProgram {
	sem_id		ready;
	sem_id		request;
	sem_id		done;
	thread_id	thread;		// -1 when it is not there
	team_id		team;
	bool		taken;		// one came
	bool		known;		// and the first one saw that
	bool		ran;		// entry() did
	char*		user;
	void		(*entry)(void);		// NULL is the end
};


int32 api_version = B_CUR_DRIVER_API_VERSION;

static const int kLinuxENOENT = 2;

static const char* sDevices[] = { LINUX_LAYER_TEST_DEVICE, NULL };

// The layer starts and ends once per start of the driver.
enum {
	LAYER_NOT_STARTED,
	LAYER_BUSY,
	LAYER_IDLE,		// the next program can go on
	LAYER_ENDED
};
static int32 sLayer = LAYER_NOT_STARTED;
static int32 sFailed;
static uint64 sClocks;
static int32 sWarnings;
static int32 sRefusals;
static thread_id sRefusedThread = -1;
static int32 sThreadRefusals;
static int sNotRoot;
static int32 sTypeRefusals;
static int32 sFramesCome;
static int64 sLargestBooks;
static int64 sAllocations;
static int64 sRegions;
static int64 sFramesUsed;
static int64 sFramesAllowed = INT64_MAX;
static void (*sLowMemory)(int);
static char* sUser;
static LayerTestOrder* sOrder;
static bool sProgramGone;
static thread_id sKilled = -1;
static TeamCall sTeamCall = { -1, 0, NULL };
static SecondProgram sSecond = { -1, -1, -1, -1, -1, false, false, false,
	NULL, NULL };


// #pragma mark - what the tests ask for


void
host_fail(const char* what)
{
	dprintf("stab: layer FAIL %s\n", what);
	atomic_add(&sFailed, 1);
}


void
host_expect_warnings(int count)
{
	if (count == 0 && atomic_get(&sWarnings) != 0)
		host_fail("a warning did not come");
	atomic_set(&sWarnings, count);
}


unsigned long long
host_clocks(void)
{
	return sClocks;
}


long
host_allocations(void)
{
	return atomic_get64(&sAllocations);
}


unsigned long
host_frames_used(void)
{
	return atomic_get64(&sFramesUsed);
}


void
host_allow_frames(unsigned long count)
{
	atomic_set64(&sFramesAllowed, count > INT64_MAX ? INT64_MAX : count);
}


void
host_frames_come(void)
{
	atomic_set(&sFramesCome, 1);
}


bool
host_has_low_memory(void)
{
	return true;
}


void
host_low_memory(int level)
{
	if (sLowMemory != NULL)
		sLowMemory(level);
}


void
host_refuse_memory(int count)
{
	atomic_set(&sRefusals, count);
}


/*!	Only one thread at a time asks for this. */
void
host_refuse_me(int count)
{
	atomic_set(&sRefusedThread, -1);
	sThreadRefusals = count;
	atomic_set(&sRefusedThread, count > 0 ? find_thread(NULL) : -1);
}


/*!	A thread of the kernel gets no signals, so only a program's does. */
bool
host_signal(int thread)
{
	thread_info info;
	if (get_thread_info(thread, &info) != B_OK || info.team == B_SYSTEM_TEAM)
		return false;
	return send_signal_etc(thread, LINUX_LAYER_TEST_SIGNAL, 0) == B_OK;
}


/*!	A real kill would end the test. */
void
host_kill(bool killed)
{
	atomic_set(&sKilled, killed ? find_thread(NULL) : -1);
}


/*!	The program's memory at the place where the kernel has it: the kernel does
	not touch a program's addresses itself (SMAP).
*/
char*
host_user(unsigned long offset)
{
	return (find_thread(NULL) == sSecond.thread ? sSecond.user : sUser) + offset;
}


/*!	A thread of the program does it, because the kernel cannot touch the
	program's memory as a program does.
*/
long
host_program(int what, void* address, unsigned long size, unsigned int seed)
{
	if (sProgramGone)
		return -1;
	sOrder->what = what;
	sOrder->address = address;
	sOrder->size = size;
	sOrder->seed = seed;
	if (release_sem(sOrder->request) != B_OK
		|| acquire_sem_etc(sOrder->done, 1, B_RELATIVE_TIMEOUT, 120000000)
			!= B_OK) {
		host_fail("the program does not answer");
		sProgramGone = true;
		return -1;
	}
	return sOrder->result;
}


/*!	How the processor keeps the page at this address, from the page tables that
	it uses now: LX_HAIKU_MAP_*, or -1 when nothing is there. The tables stay as
	long as this processor takes no interrupt, because one that is freed is
	first announced to all of them.
*/
static int
type_of_page(addr_t address)
{
	static const uint64 kPresent = 1 << 0;
	static const uint64 kCacheBits = 1 << 3 | 1 << 4;
	static const uint64 kLarge = 1 << 7;
	static const uint64 kPatSmall = 1 << 7;
	static const uint64 kPatLarge = 1 << 12;
	static const uint64 kAddress = 0x000ffffffffff000;
	const addr_t memory = reinterpret_cast<addr_t>(lx_haiku_physical_map());

	cpu_status state = disable_interrupts();
	uint64 entry;
	uint64 cr4;
	asm volatile("mov %%cr3, %0" : "=r" (entry));
	asm volatile("mov %%cr4, %0" : "=r" (cr4));
	int shift = (cr4 & (1 << 12)) != 0 ? 48 : 39;
	uint64 pat = kPatSmall;
	for (;; shift -= 9) {
		const volatile uint64* table = reinterpret_cast<uint64*>(
			memory + (entry & kAddress));
		entry = table[address >> shift & 511];
		if ((entry & kPresent) == 0 || shift == 12)
			break;
		if (shift <= 30 && (entry & kLarge) != 0) {
			pat = kPatLarge;
			break;
		}
	}
	restore_interrupts(state);

	if ((entry & kPresent) == 0)
		return -1;
	// as arch_cpu.cpp sets the table of types: number 4 is write-combining
	if ((entry & pat) != 0)
		return LX_HAIKU_MAP_WC;
	return (entry & kCacheBits) != 0 ? LX_HAIKU_MAP_UC : LX_HAIKU_MAP_WB;
}


/*!	The thread that asks is the program's, so the tables are too. */
int
host_page_type(void* address)
{
	return type_of_page(reinterpret_cast<addr_t>(address));
}


/*!	In the kernel's own view of all memory, where a frame without a type is
	cached like any other.
*/
bool
host_frame_has_type(unsigned long frame)
{
	const addr_t memory = reinterpret_cast<addr_t>(lx_haiku_physical_map());
	return type_of_page(memory + frame * B_PAGE_SIZE) != LX_HAIKU_MAP_WB;
}


int
host_refuse_types(int count)
{
	return atomic_get_and_set(&sTypeRefusals, count);
}


unsigned long
host_largest_books(void)
{
	return atomic_get_and_set64(&sLargestBooks, 0);
}


/*!	What the kernel does when the program touches it (r5_soft_fault()), but the
	answer comes here. An answer of B_NO_MEMORY there makes the kernel ask for a
	program to be closed.
*/
int
host_fault(void* _address)
{
	const addr_t address = reinterpret_cast<addr_t>(_address);
	VMAddressSpace* addressSpace = VMAddressSpace::GetCurrent();
	addressSpace->ReadLock();
	status_t status = B_BAD_ADDRESS;
	VMArea* area = addressSpace->LookupArea(address);
	if (area != NULL) {
		VMCache* cache = vm_area_get_locked_cache(area);
		status = cache->Fault(addressSpace,
			address - area->Base() + area->cache_offset);
		cache->ReleaseRefAndUnlock();
	}
	addressSpace->ReadUnlock();
	addressSpace->Put();
	return status;
}


int
host_copy(void* address)
{
	uint32 word;
	return user_memcpy(&word, address, sizeof(word)) == B_OK ? 0 : 1;
}


/*!	The heap keeps empty blocks, and gives an eighth of them back every ten
	seconds. When pages are short it gives all of them at once, so that is what
	it is told here. The kernel looks for itself again within a few seconds.
*/
void
host_empty_heap(void)
{
	// what a thread that ended still has
	snooze(100000);
	// the first answer can belong to a round that was under way
	for (int i = 0; i < 2; i++) {
		low_resource(B_KERNEL_RESOURCE_PAGES, VM_PAGE_RESERVE_USER,
			B_RELATIVE_TIMEOUT, 2000000);
	}
}


/*!	"free" is what sysinfo says: without the pages of files that are in use.
	"heap" is the memory in the areas of the kernel's heap, also what it keeps
	for the next time, and "stacks" that of the kernel's threads. The last three
	belong to the test: blocks, pages and mappings of the layer.
*/
void
host_note_memory(int round, const char* part)
{
	system_info info;
	if (get_system_info(&info) != B_OK)
		return;

	uint64 heap = 0;
	uint64 stacks = 0;
	area_info area;
	ssize_t cookie = 0;
	while (get_next_area_info(B_SYSTEM_TEAM, &cookie, &area) == B_OK) {
		if ((area.protection & B_KERNEL_STACK_AREA) != 0)
			stacks += area.ram_size;
		else if (strcmp(area.name, "slab area") == 0
			|| strcmp(area.name, "slab large raw allocation") == 0) {
			heap += area.ram_size;
		}
	}

	dprintf("stab: layer memory %d: %" B_PRId64 " ms, free %" B_PRIu64
		" KiB, cached %" B_PRIu64 " KiB, heap %" B_PRIu64 " KiB, stacks %"
		B_PRIu64 " KiB, %" B_PRIu32 " teams, %" B_PRIu32 " semaphores, %"
		B_PRIu32 " threads, layer %" B_PRId64 " %" B_PRId64 " %" B_PRId64
		", after %s\n",
		round, system_time() / 1000,
		(info.max_pages - info.used_pages) * (B_PAGE_SIZE / 1024),
		info.cached_pages * (B_PAGE_SIZE / 1024), heap / 1024, stacks / 1024,
		info.used_teams, info.used_sems, info.used_threads,
		atomic_get64(&sAllocations), atomic_get64(&sFramesUsed),
		atomic_get64(&sRegions), part);
}


static int
team_main(void* /*unused*/)
{
	sTeamCall.entry();
	return 0;
}


/*!	Runs \a entry in a thread that the layer takes for one of that team. */
void
host_in_team(int team, void (*entry)(void))
{
	sTeamCall.team = team;
	sTeamCall.entry = entry;
	sTeamCall.thread = lx_haiku_spawn(&team_main, "another team",
		LX_HAIKU_PRIORITY_NORMAL, NULL);
	if (sTeamCall.thread < 0) {
		host_fail("no thread for another team");
		return;
	}
	lx_haiku_resume(sTeamCall.thread);
	lx_haiku_wait_for_thread(sTeamCall.thread);
	sTeamCall.thread = -1;
}


/*!	Whether the second program is there. It starts at the same time as this one.
*/
static bool
has_second_program()
{
	if (!sSecond.known) {
		if (acquire_sem_etc(sSecond.ready, 1, B_RELATIVE_TIMEOUT, 10000000)
				!= B_OK) {
			return false;
		}
		sSecond.known = true;
	}
	return sSecond.thread >= 0;
}


int
host_in_program(void (*entry)(void))
{
	if (!has_second_program()) {
		host_fail("no second program");
		return -1;
	}
	sSecond.entry = entry;
	sSecond.ran = false;
	release_sem(sSecond.request);
	acquire_sem(sSecond.done);
	// a signal can end it just after the look above, and it says "done" then too
	if (!sSecond.ran) {
		host_fail("the second program ended before its turn");
		return -1;
	}
	return sSecond.team;
}


/*!	After the layer has ended, because its last look at the threads that called
	it may not cross with the end of one.
*/
static void
end_second_program()
{
	if (!has_second_program()) {
		host_fail("no second program at the end");
		return;
	}
	sSecond.entry = NULL;
	release_sem(sSecond.request);
	acquire_sem(sSecond.done);
}


// #pragma mark - between the layer and Haiku


WRAPPED(void, log, (const char* text))
{
	dprintf("stab: layer %s", text);
}


WRAPPED(void, dump_stack, (void))
{
	if (atomic_add(&sWarnings, -1) > 0)
		return;
	atomic_add(&sWarnings, 1);
	host_fail("a warning of the layer");
	__real_lx_haiku_dump_stack();
}


WRAPPED(lx_thread_id, current_team, (void))
{
	if (sTeamCall.thread == find_thread(NULL))
		return sTeamCall.team;
	return __real_lx_haiku_current_team();
}


WRAPPED(int, is_root, (void))
{
	return !sNotRoot && __real_lx_haiku_is_root();
}


int
host_cpus(void)
{
	return smp_get_num_cpus();
}


void
host_not_root(int notRoot)
{
	sNotRoot = notRoot;
}


WRAPPED(int, signal_pending, (int fatalOnly))
{
	return atomic_get(&sKilled) == find_thread(NULL)
		|| __real_lx_haiku_signal_pending(fatalOnly);
}


WRAPPED(int, low_memory_hook, (void (*hook)(int level)))
{
	sLowMemory = hook;
	return __real_lx_haiku_low_memory_hook(hook);
}


/*!	Whether a request for memory has to fail. */
static bool
refused(int wait)
{
	if (atomic_get(&sRefusedThread) == find_thread(NULL)
		&& sThreadRefusals > 0) {
		sThreadRefusals--;
		return true;
	}
	if (wait != 0 || atomic_get(&sRefusals) <= 0)
		return false;
	if (atomic_add(&sRefusals, -1) > 0)
		return true;
	atomic_add(&sRefusals, 1);
	return false;
}


WRAPPED(void*, malloc, (unsigned long size, int wait))
{
	void* memory = refused(wait) ? NULL
		: __real_lx_haiku_malloc(size, wait);
	if (memory != NULL)
		atomic_add64(&sAllocations, 1);
	return memory;
}


WRAPPED(void, free, (void* memory))
{
	if (memory != NULL)
		atomic_add64(&sAllocations, -1);
	__real_lx_haiku_free(memory);
}


/*!	The firmware of the test is in a folder that scripts/linux-layer-root.sh
	makes, not among the system's.
*/
WRAPPED(int, read_file, (const char* path, void** data, unsigned long* size))
{
	static const char kSystem[] = "/boot/system/";
	char testPath[B_PATH_NAME_LENGTH];
	if (strncmp(path, kSystem, sizeof(kSystem) - 1) != 0) {
		host_fail("a file outside the system");
		return -kLinuxENOENT;
	}
	snprintf(testPath, sizeof(testPath), "%s/%s", LINUX_LAYER_TEST_FILES,
		path + sizeof(kSystem) - 1);

	int error = __real_lx_haiku_read_file(testPath, data, size);
	if (error == 0)
		atomic_add64(&sAllocations, 1);
	return error;
}


WRAPPED(void*, event_create, (void))
{
	void* event = __real_lx_haiku_event_create();
	if (event != NULL)
		atomic_add64(&sAllocations, 1);
	return event;
}


WRAPPED(void, event_delete, (void* event))
{
	if (event != NULL)
		atomic_add64(&sAllocations, -1);
	__real_lx_haiku_event_delete(event);
}


WRAPPED(void*, pages_alloc, (unsigned long count,
	unsigned long long maxAddress, int clear, unsigned long long* physical))
{
	const int64 pages = count;
	void* page = NULL;
	if (atomic_add64(&sFramesUsed, pages) + pages
			<= atomic_get64(&sFramesAllowed)) {
		page = __real_lx_haiku_pages_alloc(count, maxAddress, clear, physical);
	}
	if (page == NULL)
		atomic_add64(&sFramesUsed, -pages);
	return page;
}


WRAPPED(int, pages_wait, (unsigned long count))
{
	if (atomic_get_and_set(&sFramesCome, 0) != 0)
		host_allow_frames(~0ul);
	return __real_lx_haiku_pages_wait(count);
}


WRAPPED_KERNEL(status_t, arch_vm_direct_map_set_pages,
	(const phys_addr_t* pages, uint32 count, uint32 type))
{
	if (type != B_WRITE_BACK_MEMORY && atomic_get(&sTypeRefusals) > 0) {
		if (atomic_add(&sTypeRefusals, -1) > 0)
			return B_NO_MEMORY;
		atomic_add(&sTypeRefusals, 1);
	}
	return __real_arch_vm_direct_map_set_pages(pages, count, type);
}


/*!	In this add-on only the books of a mapping come from here. */
WRAPPED_KERNEL(void*, calloc, (size_t count, size_t size))
{
	atomic_set64(&sLargestBooks, count * size);
	return __real_calloc(count, size);
}


WRAPPED(void, frames_free, (unsigned long frame, unsigned long count))
{
	// The next one that gets the page would have it with two types.
	const addr_t memory = reinterpret_cast<addr_t>(lx_haiku_physical_map());
	for (unsigned long i = 0; i < count; i++) {
		if (type_of_page(memory + (frame + i) * B_PAGE_SIZE)
				!= LX_HAIKU_MAP_WB) {
			host_fail("a page is freed with a type of its own");
		}
	}
	__real_lx_haiku_frames_free(frame, count);
	atomic_add64(&sFramesUsed, -static_cast<int64>(count));
}


static void*
count_region(void* address)
{
	if (address != NULL)
		atomic_add64(&sRegions, 1);
	return address;
}


WRAPPED(void*, area_alloc, (unsigned long size, int wait))
{
	return refused(wait) ? NULL
		: count_region(__real_lx_haiku_area_alloc(size, wait));
}


WRAPPED(int, area_free, (void* address))
{
	int error = __real_lx_haiku_area_free(address);
	if (error == 0)
		atomic_add64(&sRegions, -1);
	return error;
}


WRAPPED(void*, vmap, (const unsigned long long* physical, unsigned long count,
	int type))
{
	return count_region(__real_lx_haiku_vmap(physical, count, type));
}


WRAPPED(void, vunmap, (void* address))
{
	__real_lx_haiku_vunmap(address);
	atomic_add64(&sRegions, -1);
}


WRAPPED(void*, map_physical, (unsigned long long physical, unsigned long size,
	int type))
{
	return count_region(__real_lx_haiku_map_physical(physical, size, type));
}


WRAPPED(void, unmap_physical, (void* address))
{
	const area_id area = area_for(address);
	area_info info;
	__real_lx_haiku_unmap_physical(address);
	// one that stays is a leak
	if (get_area_info(area, &info) != B_OK)
		atomic_add64(&sRegions, -1);
}


WRAPPED(void*, reserve, (unsigned long size))
{
	return count_region(__real_lx_haiku_reserve(size));
}


WRAPPED(void, reserve_free, (void* base))
{
	__real_lx_haiku_reserve_free(base);
	atomic_add64(&sRegions, -1);
}


// #pragma mark - the run


static area_id
clone_user_area(addr_t base, void** _address)
{
	area_id area = vm_clone_area(VMAddressSpace::KernelID(),
		"linux layer test", _address, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, REGION_NO_PRIVATE_MAP,
		area_for(reinterpret_cast<void*>(base)), true);
	if (area < 0)
		host_fail("the memory of the program is not there");
	return area;
}


static void
unmap_program(area_id area, area_id orderArea)
{
	delete_area(orderArea);
	delete_area(area);
	sUser = NULL;
	sOrder = NULL;
}


static status_t
map_program(area_id& area, area_id& orderArea)
{
	void* user = NULL;
	area = clone_user_area(TEST_USER_BASE, &user);
	if (area < 0)
		return area;
	sUser = static_cast<char*>(user);

	void* order = NULL;
	orderArea = clone_user_area(LINUX_LAYER_TEST_ORDERS, &order);
	if (orderArea < 0) {
		delete_area(area);
		return orderArea;
	}
	sOrder = static_cast<LayerTestOrder*>(order);
	return B_OK;
}


/*!	After the layer has ended. */
static status_t
check_what_is_left()
{
	if (sAllocations != 0 || sFramesUsed != 0 || sRegions != 0) {
		dprintf("stab: layer FAIL left: %" B_PRId64 " blocks, %" B_PRId64
			" pages, %" B_PRId64 " mappings\n", sAllocations, sFramesUsed,
			sRegions);
		atomic_add(&sFailed, 1);
	}
	if (atomic_get(&sFailed) != 0)
		return B_ERROR;
	dprintf("stab: layer passed\n");
	return B_OK;
}


static status_t
run_tests(const LayerTestRun& run)
{
	area_id area;
	area_id orderArea;
	status_t status = map_program(area, orderArea);
	if (status != B_OK)
		return status;

	if (lx_haiku_init("linux_layer_test") != 0) {
		host_fail("the layer does not start");
		unmap_program(area, orderArea);
		return B_ERROR;
	}
	sClocks = run.clocks;
	layer_test(run.seconds, 3, run.repeats);
	lx_haiku_exit();
	end_second_program();
	unmap_program(area, orderArea);
	return check_what_is_left();
}


static status_t
be_second_program()
{
	if (sSecond.taken)
		return B_BUSY;
	sSecond.taken = true;

	void* user = NULL;
	area_id area = clone_user_area(TEST_USER_BASE, &user);
	if (area < 0)
		return area;
	sSecond.user = static_cast<char*>(user);
	sSecond.team = team_get_current_team_id();
	sSecond.thread = find_thread(NULL);
	release_sem(sSecond.ready);

	status_t status;
	while ((status = acquire_sem_etc(sSecond.request, 1, B_CAN_INTERRUPT, 0))
			== B_OK && sSecond.entry != NULL) {
		sSecond.entry();
		sSecond.ran = true;
		release_sem(sSecond.done);
	}
	sSecond.thread = -1;
	delete_area(area);
	release_sem(sSecond.done);
	return status;
}


/*!	One program's share of the tests with buffers. */
static status_t
run_buffers(const LayerTestBuffers& run)
{
	const bool first
		= atomic_test_and_set(&sLayer, LAYER_BUSY, LAYER_NOT_STARTED)
			== LAYER_NOT_STARTED;
	if (!first
		&& atomic_test_and_set(&sLayer, LAYER_BUSY, LAYER_IDLE) != LAYER_IDLE) {
		return B_BUSY;
	}

	area_id area;
	area_id orderArea;
	status_t status = map_program(area, orderArea);
	if (status != B_OK) {
		atomic_set(&sLayer, first ? LAYER_NOT_STARTED : LAYER_IDLE);
		return status;
	}
	if (first) {
		if (lx_haiku_init("linux_layer_test") != 0) {
			host_fail("the layer does not start");
			unmap_program(area, orderArea);
			atomic_set(&sLayer, LAYER_ENDED);
			return B_ERROR;
		}
		layer_start();
	}
	layer_buffers(run.all != 0, run.rounds);
	if (run.last != 0) {
		layer_end();
		lx_haiku_exit();
	}
	unmap_program(area, orderArea);

	status = run.last != 0 ? check_what_is_left()
		: atomic_get(&sFailed) != 0 ? B_ERROR : B_OK;
	atomic_set(&sLayer, run.last != 0 ? LAYER_ENDED : LAYER_IDLE);
	return status;
}


// #pragma mark - the driver


status_t
init_hardware()
{
	return B_OK;
}


status_t
init_driver()
{
	sSecond.ready = create_sem(0, "second program ready");
	sSecond.request = create_sem(0, "second program request");
	sSecond.done = create_sem(0, "second program done");
	if (sSecond.ready >= 0 && sSecond.request >= 0 && sSecond.done >= 0)
		return B_OK;
	uninit_driver();
	return B_NO_MORE_SEMS;
}


void
uninit_driver()
{
	delete_sem(sSecond.ready);
	delete_sem(sSecond.request);
	delete_sem(sSecond.done);
}


const char**
publish_devices()
{
	return sDevices;
}


static status_t
test_open(const char* /*name*/, uint32 /*flags*/, void** _cookie)
{
	if (geteuid() != 0)
		return B_NOT_ALLOWED;
	*_cookie = NULL;
	return B_OK;
}


static status_t
test_close(void* /*cookie*/)
{
	return B_OK;
}


static status_t
test_free(void* /*cookie*/)
{
	return B_OK;
}


static status_t
test_read(void* /*cookie*/, off_t /*position*/, void* /*buffer*/,
	size_t* _length)
{
	*_length = 0;
	return B_OK;
}


static status_t
test_write(void* /*cookie*/, off_t /*position*/, const void* /*buffer*/,
	size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static status_t
test_control(void* /*cookie*/, uint32 op, void* buffer, size_t length)
{
	if (op == LINUX_LAYER_TEST_SECOND)
		return be_second_program();

	LayerTestRun run;
	LayerTestNote note;
	LayerTestBuffers buffers;
	void* argument;
	size_t size;
	if (op == LINUX_LAYER_TEST_RUN) {
		argument = &run;
		size = sizeof(run);
	} else if (op == LINUX_LAYER_TEST_NOTE_MEMORY) {
		argument = &note;
		size = sizeof(note);
	} else if (op == LINUX_LAYER_TEST_BUFFERS) {
		argument = &buffers;
		size = sizeof(buffers);
	} else
		return B_DEV_INVALID_IOCTL;

	if (length != size)
		return B_BAD_VALUE;
	if (!IS_USER_ADDRESS(buffer)
		|| user_memcpy(argument, buffer, size) != B_OK) {
		return B_BAD_ADDRESS;
	}
	if (op == LINUX_LAYER_TEST_NOTE_MEMORY) {
		note.after[sizeof(note.after) - 1] = '\0';
		if (note.empty != 0)
			host_empty_heap();
		host_note_memory(note.round, note.after);
		return B_OK;
	}
	if (op == LINUX_LAYER_TEST_BUFFERS) {
		if (buffers.rounds < 0 || buffers.rounds > 1000)
			return B_BAD_VALUE;
		return run_buffers(buffers);
	}
	if (run.seconds < 1 || run.seconds > 600
		|| run.repeats < 0 || run.repeats > 1000) {
		return B_BAD_VALUE;
	}

	if (atomic_test_and_set(&sLayer, LAYER_BUSY, LAYER_NOT_STARTED)
			!= LAYER_NOT_STARTED) {
		return B_BUSY;
	}
	status_t status = run_tests(run);
	atomic_set(&sLayer, LAYER_ENDED);
	return status;
}


device_hooks*
find_device(const char* /*name*/)
{
	static device_hooks sHooks = {
		test_open, test_close, test_free, test_control, test_read, test_write
	};
	return &sHooks;
}
