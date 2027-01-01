/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's library for Mesa (distro/graphics/libdrm-r5) on Intel's own driver xe and the
 * made-up card of xe_card.c. It asks what ANV asks, in ANV's order: the questions
 * about the card, an address space with a hole of "nothing", buffers, jobs that wait
 * and signal, and a job that hangs. Mesa itself is not here.
 */


#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <vector>

#include <drm.h>
#include "xe_drm.h"

extern "C" {
int r5_drm_ioctl(int fd, unsigned long request, void* arg, size_t size);
int r5_bo_cpu_map(int fd, unsigned int handle, void** cpu, int* area);
void host_fail(const char* what);
/* libdrm's own, for its list of cards, which nothing here asks */
void drmFreeDevice(void**) {}
}

typedef uint32_t uint32;
typedef uint64_t uint64;

/* xe_shell.cpp */
void library_command(unsigned int* commands, unsigned int slot, bool hang,
	unsigned int number, unsigned long target);
unsigned int library_word(unsigned int* place);
void library_set_word(unsigned int* place, unsigned int value);
void xe_library(int first, int second, bool hasMemory, unsigned int device,
	bool isArcA);

#define CHECK(c) \
	do { \
		if (!(c)) { \
			static char what[512]; \
			snprintf(what, sizeof(what), "xe_library.cpp:%d: %s (errno %d)", \
				__LINE__, #c, errno); \
			host_fail(what); \
		} \
	} while (0)
#define ASK(fd, name, arg) \
	r5_drm_ioctl(fd, DRM_IOCTL_##name, arg, sizeof(*(arg)))
#define REFUSED(call, error) CHECK((call) == -1 && errno == (error))

static const uint64 kPage = 4096;
/* the size that every card takes */
static const uint64 kBuffer = 65536;
/* Mesa has a part of its addresses above bit 47, and writes those with all the bits
 * above it set */
static const uint64 kHigh = 0x800000000000ull;
static const uint64 kHighBits = 0xffff000000000000ull;
static const uint64 kHole = 0x200000000ull;
static const uint64 kHoleBytes = 0x100000000ull;
/* the slots of put_command() are at this address */
static const uint64 kCommands = 0x100000000ull;
static const unsigned int kSlot = 256;
/* Mesa's numbers for memory that the processor sees through its cache, and not: for
 * graphics 20, and for Arc A */
static uint16_t kCached = 1;
static uint16_t kUncached = 0;
static uint16_t kHidden = 11;
static unsigned int sDevice;
static bool sIsArcA;


/* #pragma mark - questions */


static std::vector<uint8_t>
ask(int fd, uint32 what)
{
	struct drm_xe_device_query query = {};
	query.query = what;
	CHECK(ASK(fd, XE_DEVICE_QUERY, &query) == 0);
	CHECK(query.size > 0);
	std::vector<uint8_t> answer(query.size);
	query.data = (uintptr_t)answer.data();
	CHECK(ASK(fd, XE_DEVICE_QUERY, &query) == 0);
	query.size++;
	REFUSED(ASK(fd, XE_DEVICE_QUERY, &query), EINVAL);
	return answer;
}


static void
test_questions(int fd, bool hasMemory)
{
	char name[16] = {};
	struct drm_version version = {};
	version.name = name;
	version.name_len = sizeof(name);
	CHECK(ASK(fd, VERSION, &version) == 0);
	CHECK(strcmp(name, "xe") == 0);

	std::vector<uint8_t> bytes = ask(fd, DRM_XE_DEVICE_QUERY_CONFIG);
	const auto* config = (const struct drm_xe_query_config*)bytes.data();
	CHECK(config->num_params == DRM_XE_QUERY_CONFIG_MAX_EXEC_QUEUE_PRIORITY + 1);
	CHECK((config->info[DRM_XE_QUERY_CONFIG_REV_AND_DEVICE_ID] & 0xffff)
		== sDevice);
	CHECK(config->info[DRM_XE_QUERY_CONFIG_FLAGS]
		== (hasMemory ? DRM_XE_QUERY_CONFIG_FLAG_HAS_VRAM : 0));
	CHECK(config->info[DRM_XE_QUERY_CONFIG_VA_BITS] == 48);
	CHECK(config->info[DRM_XE_QUERY_CONFIG_MIN_ALIGNMENT] <= kBuffer);

	bytes = ask(fd, DRM_XE_DEVICE_QUERY_MEM_REGIONS);
	const auto* memory = (const struct drm_xe_query_mem_regions*)bytes.data();
	CHECK(memory->num_mem_regions == (hasMemory ? 2 : 1));
	for (uint32 i = 0; i < memory->num_mem_regions; i++) {
		const struct drm_xe_mem_region& region = memory->mem_regions[i];
		CHECK(region.instance == i);
		CHECK(region.mem_class == (i == 0 ? DRM_XE_MEM_REGION_CLASS_SYSMEM
			: DRM_XE_MEM_REGION_CLASS_VRAM));
		CHECK(region.total_size > 0 && region.used <= region.total_size);
		CHECK(region.cpu_visible_size <= region.total_size);
		CHECK((region.cpu_visible_size > 0) == (i == 1));
	}

	bytes = ask(fd, DRM_XE_DEVICE_QUERY_GT_LIST);
	const auto* parts = (const struct drm_xe_query_gt_list*)bytes.data();
	CHECK(parts->num_gt == 1);
	CHECK(parts->gt_list[0].type == DRM_XE_QUERY_GT_TYPE_MAIN);
	/* an Arc A has no register for it, and Linux says 0 then */
	CHECK(parts->gt_list[0].ip_ver_major == (sIsArcA ? 0 : 20));
	CHECK(parts->gt_list[0].reference_clock > 0);

	/* the table of the made-up card, word for word */
	bytes = ask(fd, DRM_XE_DEVICE_QUERY_HWCONFIG);
	static const uint32 kTable[] = { 1, 1, 1, 70, 1, 8 };
	CHECK(bytes.size() == sizeof(kTable));
	CHECK(memcmp(bytes.data(), kTable, sizeof(kTable)) == 0);

	bytes = ask(fd, DRM_XE_DEVICE_QUERY_GT_TOPOLOGY);
	uint32 seen = 0;
	for (size_t at = 0; at < bytes.size(); ) {
		struct drm_xe_query_topology_mask mask;
		CHECK(at + sizeof(mask) <= bytes.size());
		memcpy(&mask, &bytes[at], sizeof(mask));
		at += sizeof(mask) + mask.num_bytes;
		CHECK(at <= bytes.size() && mask.gt_id == 0);
		bool any = false;
		for (size_t i = at - mask.num_bytes; i < at; i++)
			any = any || bytes[i] != 0;
		CHECK(any || mask.type == DRM_XE_TOPO_L3_BANK);
		seen |= 1u << mask.type;
	}
	CHECK((seen & 1u << DRM_XE_TOPO_DSS_GEOMETRY) != 0);
	CHECK((seen & 1u << DRM_XE_TOPO_DSS_COMPUTE) != 0);
	CHECK((seen & 1u << (sIsArcA ? DRM_XE_TOPO_EU_PER_DSS
		: DRM_XE_TOPO_SIMD16_EU_PER_DSS)) != 0);

	bytes = ask(fd, DRM_XE_DEVICE_QUERY_ENGINES);
	const auto* engines = (const struct drm_xe_query_engines*)bytes.data();
	CHECK(engines->num_engines == 1);
	CHECK(engines->engines[0].instance.engine_class
		== DRM_XE_ENGINE_CLASS_RENDER);

	struct drm_xe_device_query query = {};
	struct drm_xe_query_uc_fw_version firmware = {};
	firmware.uc_type = XE_QUERY_UC_TYPE_GUC_SUBMISSION;
	query.query = DRM_XE_DEVICE_QUERY_UC_FW_VERSION;
	query.size = sizeof(firmware);
	query.data = (uintptr_t)&firmware;
	CHECK(ASK(fd, XE_DEVICE_QUERY, &query) == 0);
	CHECK(firmware.major_ver >= 1);
	firmware.uc_type = XE_QUERY_UC_TYPE_HUC;
	REFUSED(ASK(fd, XE_DEVICE_QUERY, &query), ENODEV);

	struct drm_xe_query_engine_cycles clock = {};
	clock.clockid = CLOCK_MONOTONIC;
	query.query = DRM_XE_DEVICE_QUERY_ENGINE_CYCLES;
	query.size = sizeof(clock);
	query.data = (uintptr_t)&clock;
	CHECK(ASK(fd, XE_DEVICE_QUERY, &query) == 0);
	CHECK(clock.width == (sIsArcA ? 36 : 64) && clock.cpu_timestamp != 0);
	clock.eci.engine_class = DRM_XE_ENGINE_CLASS_COPY;
	REFUSED(ASK(fd, XE_DEVICE_QUERY, &query), EINVAL);

	query.size = 0;
	query.query = DRM_XE_DEVICE_QUERY_PXP_STATUS;
	REFUSED(ASK(fd, XE_DEVICE_QUERY, &query), ENODEV);
	query.query = DRM_XE_DEVICE_QUERY_OA_UNITS;
	REFUSED(ASK(fd, XE_DEVICE_QUERY, &query), ENODEV);
	query.query = 99;
	REFUSED(ASK(fd, XE_DEVICE_QUERY, &query), EINVAL);
	struct drm_xe_vm_get_property faults = {};
	faults.vm_id = ~0u;
	REFUSED(ASK(fd, XE_VM_GET_PROPERTY, &faults), EINVAL);
}


/* #pragma mark - buffers and addresses */


static uint32
new_syncobj(int fd)
{
	struct drm_syncobj_create create = {};
	CHECK(ASK(fd, SYNCOBJ_CREATE, &create) == 0);
	return create.handle;
}


static struct drm_xe_sync
at_point(uint32 handle, uint64 point, bool signal)
{
	struct drm_xe_sync sync = {};
	sync.type = point != 0 ? DRM_XE_SYNC_TYPE_TIMELINE_SYNCOBJ
		: DRM_XE_SYNC_TYPE_SYNCOBJ;
	sync.flags = signal ? DRM_XE_SYNC_FLAG_SIGNAL : 0;
	sync.handle = handle;
	sync.timeline_value = point;
	return sync;
}


/* 0, or the error. */
static int
wait_for(int fd, uint32 handle, uint64 point, int seconds)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	struct drm_syncobj_timeline_wait wait = {};
	wait.handles = (uintptr_t)&handle;
	wait.points = (uintptr_t)&point;
	wait.count_handles = 1;
	wait.timeout_nsec = (now.tv_sec + seconds) * 1000000000ll + now.tv_nsec;
	wait.flags = DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT;
	return ASK(fd, SYNCOBJ_TIMELINE_WAIT, &wait) == 0 ? 0 : errno;
}


static uint32
new_buffer(int fd, uint32 vm, uint32 placement, uint16_t caching, uint32 flags)
{
	struct drm_xe_gem_create create = {};
	create.size = kBuffer;
	create.placement = placement;
	create.cpu_caching = caching;
	create.vm_id = vm;
	create.flags = flags;
	CHECK(ASK(fd, XE_GEM_CREATE, &create) == 0);
	CHECK(create.handle != 0);
	return create.handle;
}


static uint32*
look_into(int fd, uint32 handle)
{
	void* address = NULL;
	CHECK(r5_bo_cpu_map(fd, handle, &address, NULL) == 0 && address != NULL);
	return (uint32*)address;
}


static struct drm_xe_vm_bind_op
to_map(uint32 handle, uint64 va, uint16_t type)
{
	struct drm_xe_vm_bind_op op = {};
	op.op = DRM_XE_VM_BIND_OP_MAP;
	op.obj = handle;
	op.addr = va;
	op.range = kBuffer;
	op.pat_index = type;
	return op;
}


static int
change(int fd, uint32 vm, uint32 queue, const std::vector<drm_xe_vm_bind_op>& ops,
	const std::vector<drm_xe_sync>& syncs)
{
	struct drm_xe_vm_bind bind = {};
	bind.vm_id = vm;
	bind.exec_queue_id = queue;
	bind.num_binds = ops.size();
	if (ops.size() == 1)
		bind.bind = ops[0];
	else
		bind.vector_of_binds = (uintptr_t)ops.data();
	bind.num_syncs = syncs.size();
	bind.syncs = (uintptr_t)syncs.data();
	return ASK(fd, XE_VM_BIND, &bind);
}


static int
new_queue(int fd, uint32 vm, uint16_t engine, uint64 priority, uint32* _queue)
{
	struct drm_xe_engine_class_instance place = {};
	place.engine_class = engine;
	struct drm_xe_ext_set_property property = {};
	property.base.name = DRM_XE_EXEC_QUEUE_EXTENSION_SET_PROPERTY;
	property.property = DRM_XE_EXEC_QUEUE_SET_PROPERTY_PRIORITY;
	property.value = priority;
	struct drm_xe_exec_queue_create create = {};
	create.width = 1;
	create.num_placements = 1;
	create.vm_id = vm;
	create.instances = (uintptr_t)&place;
	create.extensions = (uintptr_t)&property;
	int status = ASK(fd, XE_EXEC_QUEUE_CREATE, &create);
	*_queue = create.exec_queue_id;
	return status;
}


static int
do_job(int fd, uint32 queue, uint64 address,
	const std::vector<drm_xe_sync>& syncs)
{
	struct drm_xe_exec exec = {};
	exec.exec_queue_id = queue;
	exec.num_batch_buffer = address != 0;
	exec.address = address;
	exec.num_syncs = syncs.size();
	exec.syncs = (uintptr_t)syncs.data();
	return ASK(fd, XE_EXEC, &exec);
}


static uint64
is_banned(int fd, uint32 queue)
{
	struct drm_xe_exec_queue_get_property get = {};
	get.exec_queue_id = queue;
	get.property = DRM_XE_EXEC_QUEUE_GET_PROPERTY_BAN;
	CHECK(ASK(fd, XE_EXEC_QUEUE_GET_PROPERTY, &get) == 0);
	return get.value;
}


static void
test_program(int fd, bool hasMemory)
{
	struct drm_xe_vm_create vm = {};
	/* Mesa wants a spare page behind empty addresses before version 20 */
	vm.flags = DRM_XE_VM_CREATE_FLAG_SCRATCH_PAGE;
	if (!sIsArcA) {
		REFUSED(ASK(fd, XE_VM_CREATE, &vm), EINVAL);
		vm.flags = 0;
	}
	CHECK(ASK(fd, XE_VM_CREATE, &vm) == 0);

	uint32 jobs, changes, none;
	CHECK(new_queue(fd, vm.vm_id, DRM_XE_ENGINE_CLASS_RENDER, 1, &jobs) == 0);
	CHECK(new_queue(fd, vm.vm_id, DRM_XE_ENGINE_CLASS_VM_BIND, 1, &changes) == 0);
	CHECK(jobs != changes);
	REFUSED(new_queue(fd, vm.vm_id, DRM_XE_ENGINE_CLASS_RENDER, 2, &none), EPERM);
	REFUSED(new_queue(fd, vm.vm_id, DRM_XE_ENGINE_CLASS_COMPUTE, 1, &none), EINVAL);
	REFUSED(new_queue(fd, vm.vm_id + 1, DRM_XE_ENGINE_CLASS_RENDER, 1, &none),
		ENOENT);

	const uint32 changed = new_syncobj(fd);
	const uint32 done = new_syncobj(fd);
	const uint32 once = new_syncobj(fd);

	/* a large hole where writing does nothing */
	drm_xe_vm_bind_op hole = {};
	hole.op = DRM_XE_VM_BIND_OP_MAP;
	hole.flags = DRM_XE_VM_BIND_FLAG_NULL;
	hole.addr = kHole;
	hole.range = kHoleBytes;
	CHECK(change(fd, vm.vm_id, 0, { hole }, { at_point(changed, 1, true) }) == 0);
	CHECK(wait_for(fd, changed, 1, 0) == 0);

	/* the commands, twice: as Mesa has them, at a high address too */
	const uint32 commands = new_buffer(fd, vm.vm_id, 1,
		DRM_XE_GEM_CPU_CACHING_WB, 0);
	const uint32 high = new_buffer(fd, 0, 1, DRM_XE_GEM_CPU_CACHING_WC,
		DRM_XE_GEM_CREATE_FLAG_SCANOUT);
	const uint32 data = new_buffer(fd, vm.vm_id, hasMemory ? 2 : 1,
		DRM_XE_GEM_CPU_CACHING_WC,
		hasMemory ? DRM_XE_GEM_CREATE_FLAG_NEEDS_VISIBLE_VRAM : 0);
	const uint64 inHole = kHole + 16 * kBuffer;
	CHECK(change(fd, vm.vm_id, changes, { to_map(commands, kCommands, kCached),
			to_map(high, kHigh, kUncached), to_map(data, inHole, kUncached) },
		{ at_point(changed, 1, false), at_point(changed, 2, true),
			at_point(once, 0, true) }) == 0);
	CHECK(wait_for(fd, once, 0, 0) == 0);

	uint32* command = look_into(fd, commands);
	uint32* above = look_into(fd, high);
	uint32* word = look_into(fd, data);
	CHECK(library_word(word) == 0);
	library_set_word(word, 5);
	library_command(command, 0, false, 1, inHole);
	library_command(above, 0, false, 2, inHole);
	library_command(command, 1, false, 9, kHole + 2 * kPage);

	CHECK(do_job(fd, jobs, kCommands,
		{ at_point(changed, 2, false), at_point(done, 1, true) }) == 0);
	CHECK(do_job(fd, jobs, kHigh | kHighBits,
		{ at_point(done, 1, false), at_point(done, 2, true) }) == 0);
	CHECK(wait_for(fd, done, 2, 60) == 0);
	CHECK(library_word(word) == (5 * 3 + 1) * 3 + 2);
	/* and a job that writes in the hole does no harm */
	CHECK(do_job(fd, jobs, kCommands + kSlot, { at_point(done, 3, true) }) == 0);
	CHECK(wait_for(fd, done, 3, 60) == 0);

	/* more to wait for and to signal than one call of R5 takes */
	std::vector<drm_xe_sync> many;
	std::vector<uint32> last;
	for (uint64 i = 0; i < 12; i++) {
		last.push_back(new_syncobj(fd));
		many.push_back(at_point(last[i], i % 2 == 0 ? 0 : i, true));
		many.push_back(at_point(done, 1 + i % 3, false));
	}
	CHECK(do_job(fd, jobs, kCommands, many) == 0);
	for (uint64 i = 0; i < 12; i++)
		CHECK(wait_for(fd, last[i], i % 2 == 0 ? 0 : i, 60) == 0);
	CHECK(library_word(word) == 50 * 3 + 1);
	/* no job, only the signal when the queue has nothing more to do */
	CHECK(do_job(fd, jobs, 0, { at_point(done, 4, true) }) == 0);
	CHECK(wait_for(fd, done, 4, 60) == 0);
	CHECK(is_banned(fd, jobs) == 0);

	/* what goes wrong */
	REFUSED(do_job(fd, changes, kCommands, {}), ENOENT);
	REFUSED(do_job(fd, jobs, kHigh + 64 * kBuffer, {}), EFAULT);
	drm_xe_sync memoryFence = at_point(done, 9, true);
	memoryFence.type = DRM_XE_SYNC_TYPE_USER_FENCE;
	REFUSED(do_job(fd, jobs, kCommands, { memoryFence }), EOPNOTSUPP);
	const uint32 spare = new_buffer(fd, vm.vm_id, 1, DRM_XE_GEM_CPU_CACHING_WB, 0);
	REFUSED(change(fd, vm.vm_id, 0, { to_map(spare, inHole + kBuffer, 999) }, {}),
		EINVAL);
	/* memory in the cache of the processor, and a card that does not look there */
	REFUSED(change(fd, vm.vm_id, 0, { to_map(spare, inHole + kBuffer, kUncached) },
		{}), EINVAL);
	drm_xe_vm_bind_op own = to_map(0, inHole + kBuffer, kCached);
	own.op = DRM_XE_VM_BIND_OP_MAP_USERPTR;
	REFUSED(change(fd, vm.vm_id, 0, { own }, {}), ENOMEM);
	struct drm_xe_gem_mmap_offset offset = {};
	offset.handle = spare;
	REFUSED(ASK(fd, XE_GEM_MMAP_OFFSET, &offset), ENOSYS);
	struct drm_xe_gem_create wrong = {};
	wrong.size = kBuffer;
	wrong.placement = 4;
	wrong.cpu_caching = DRM_XE_GEM_CPU_CACHING_WC;
	REFUSED(ASK(fd, XE_GEM_CREATE, &wrong), EINVAL);
	if (sIsArcA) {
		wrong.placement = 1;
		wrong.flags = DRM_XE_GEM_CREATE_FLAG_NO_COMPRESSION;
		REFUSED(ASK(fd, XE_GEM_CREATE, &wrong), EOPNOTSUPP);
	}

	/* "nothing" in the place of a buffer, as when one goes from the hole */
	hole.addr = inHole;
	hole.range = kBuffer;
	CHECK(change(fd, vm.vm_id, 0, { hole }, {}) == 0);
	CHECK(do_job(fd, jobs, kCommands, { at_point(done, 5, true) }) == 0);
	CHECK(wait_for(fd, done, 5, 60) == 0);
	CHECK(library_word(word) == 50 * 3 + 1);
	/* and everywhere that a buffer is */
	drm_xe_vm_bind_op away = {};
	away.op = DRM_XE_VM_BIND_OP_UNMAP_ALL;
	away.obj = high;
	CHECK(change(fd, vm.vm_id, 0, { away }, {}) == 0);
	CHECK(change(fd, vm.vm_id, 0, { away }, {}) == 0);
	REFUSED(do_job(fd, jobs, kHigh, {}), EFAULT);

	if (hasMemory) {
		/* no program looks into this one; on a card of which the processor sees
		 * all memory it could */
		const uint32 hidden = new_buffer(fd, vm.vm_id, 3,
			DRM_XE_GEM_CPU_CACHING_WC, 0);
		CHECK(change(fd, vm.vm_id, 0, { to_map(hidden, inHole, kHidden) }, {}) == 0);
		CHECK(do_job(fd, jobs, kCommands, { at_point(done, 6, true) }) == 0);
		CHECK(wait_for(fd, done, 6, 60) == 0);
		struct drm_gem_close close = {};
		close.handle = hidden;
		CHECK(ASK(fd, GEM_CLOSE, &close) == 0);
	}

	/* a job that hangs ends, and the program hears that its queue is gone */
	library_command(command, 2, true, 1, 0);
	CHECK(do_job(fd, jobs, kCommands + 2 * kSlot, { at_point(done, 7, true) }) == 0);
	wait_for(fd, done, 7, 120);
	CHECK(is_banned(fd, jobs) == DRM_XE_EXEC_QUEUE_BAN_REASON_GPU_HANG);

	struct drm_xe_exec_queue_destroy end = {};
	end.exec_queue_id = jobs;
	CHECK(ASK(fd, XE_EXEC_QUEUE_DESTROY, &end) == 0);
	REFUSED(ASK(fd, XE_EXEC_QUEUE_DESTROY, &end), ENOENT);
	struct drm_xe_vm_destroy gone = {};
	gone.vm_id = vm.vm_id;
	CHECK(ASK(fd, XE_VM_DESTROY, &gone) == 0);
	REFUSED(ASK(fd, XE_VM_DESTROY, &gone), ENOENT);
}


/* The first file asks and goes on to live; Mesa has another one for the work. */
void
xe_library(int first, int second, bool hasMemory, unsigned int device, bool isArcA)
{
	sDevice = device;
	sIsArcA = isArcA;
	if (isArcA) {
		kCached = 0;
		kUncached = kHidden = 1;
	}
	test_questions(first, hasMemory);
	test_questions(second, hasMemory);
	test_program(second, hasMemory);
	/* the hang of the other file is not the first one's */
	struct drm_xe_vm_create vm = {};
	uint32 queue;
	CHECK(ASK(first, XE_VM_CREATE, &vm) == 0);
	CHECK(new_queue(first, vm.vm_id, DRM_XE_ENGINE_CLASS_RENDER, 1, &queue) == 0);
	CHECK(is_banned(first, queue) == 0);
	struct drm_xe_vm_destroy gone = {};
	gone.vm_id = vm.vm_id;
	CHECK(ASK(first, XE_VM_DESTROY, &gone) == 0);
	fprintf(stderr, "xe: R5's library gave the answers that Mesa asks\n");
}
