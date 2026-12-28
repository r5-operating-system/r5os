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
#include <team.h>
#include <thread.h>
#include <vm/VMAddressSpace.h>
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


struct TeamCall {
	thread_id	thread;
	int			team;
	void		(*entry)(void);
};


int32 api_version = B_CUR_DRIVER_API_VERSION;

static const int kLinuxENOENT = 2;

static const char* sDevices[] = { LINUX_LAYER_TEST_DEVICE, NULL };

static int32 sStarted;
static int32 sFailed;
static int32 sWarnings;
static int32 sRefusals;
static int64 sAllocations;
static int64 sRegions;
static int64 sFramesUsed;
static int64 sFramesAllowed = INT64_MAX;
static void (*sLowMemory)(int);
static char* sUser;
static LayerTestOrder* sOrder;
static bool sProgramGone;
static TeamCall sTeamCall = { -1, 0, NULL };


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


/*!	A thread of the kernel gets no signals, so only a program's does. */
bool
host_signal(int thread)
{
	thread_info info;
	if (get_thread_info(thread, &info) != B_OK || info.team == B_SYSTEM_TEAM)
		return false;
	return send_signal_etc(thread, LINUX_LAYER_TEST_SIGNAL, 0) == B_OK;
}


/*!	The program's memory at the place where the kernel has it: the kernel does
	not touch a program's addresses itself (SMAP).
*/
char*
host_user(unsigned long offset)
{
	return sUser + offset;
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


WRAPPED(int, low_memory_hook, (void (*hook)(int level)))
{
	sLowMemory = hook;
	return __real_lx_haiku_low_memory_hook(hook);
}


/*!	Whether a request for memory that may not wait has to fail. */
static bool
refused(int wait)
{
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


WRAPPED(void, frames_free, (unsigned long frame, unsigned long count))
{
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
	__real_lx_haiku_unmap_physical(address);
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


static status_t
run_tests(int32 seconds)
{
	void* user = NULL;
	area_id area = clone_user_area(TEST_USER_BASE, &user);
	if (area < 0)
		return area;
	sUser = static_cast<char*>(user);

	void* order = NULL;
	area_id orderArea = clone_user_area(LINUX_LAYER_TEST_ORDERS, &order);
	if (orderArea < 0) {
		delete_area(area);
		return orderArea;
	}
	sOrder = static_cast<LayerTestOrder*>(order);

	int error = lx_haiku_init("linux_layer_test");
	if (error != 0) {
		host_fail("the layer does not start");
		delete_area(orderArea);
		delete_area(area);
		return B_ERROR;
	}
	layer_test(seconds);
	lx_haiku_exit();
	delete_area(orderArea);
	delete_area(area);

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


// #pragma mark - the driver


status_t
init_hardware()
{
	return B_OK;
}


status_t
init_driver()
{
	return B_OK;
}


void
uninit_driver()
{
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
	if (op != LINUX_LAYER_TEST_RUN)
		return B_DEV_INVALID_IOCTL;

	int32 seconds;
	if (length != sizeof(seconds))
		return B_BAD_VALUE;
	if (!IS_USER_ADDRESS(buffer)
		|| user_memcpy(&seconds, buffer, sizeof(seconds)) != B_OK) {
		return B_BAD_ADDRESS;
	}
	if (seconds < 1 || seconds > 600)
		return B_BAD_VALUE;

	// The tests count from zero, so they run once per start of the driver.
	if (atomic_test_and_set(&sStarted, 1, 0) != 0)
		return B_BUSY;
	return run_tests(seconds);
}


device_hooks*
find_device(const char* /*name*/)
{
	static device_hooks sHooks = {
		test_open, test_close, test_free, test_control, test_read, test_write
	};
	return &sHooks;
}
