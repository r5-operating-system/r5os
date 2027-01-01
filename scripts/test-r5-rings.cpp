/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The GPU core with a driver that offers a second ring (video decoding, step
 * A2), on the host. It runs the real r5_gpu_core.cpp through its device
 * hooks, with scripts/gpu-host in place of the kernel's headers. Nothing
 * here says how a video engine works: the second ring is only a counter.
 * scripts/quality/host-tests.py runs it. By hand, from the repository root:
 *
 *   g++ -std=c++17 -Iscripts/gpu-host \
 *     -Idistro/graphics/headers/private/r5gpu \
 *     -Idistro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu \
 *     scripts/test-r5-rings.cpp -o /tmp/test-r5-rings && /tmp/test-r5-rings
 *
 * Pass line: ok rings <n> cases. Fail line: fail rings <line> <case>.
 */

#define HOST_KERNEL_AREAS

#include "r5_gpu_core.cpp"
#include "r5_share.h"


#define CHECK(name, expr) \
	do { \
		if (!(expr)) { \
			fprintf(stderr, "fail rings %d %s\n", __LINE__, name); \
			return 1; \
		} \
		gCases++; \
	} while (0)


static const uint32 kVideo = 1;
static const uint64 kVa = 0x100000000ull;

static int gCases;
static char gLog[65536];

bigtime_t gHostNow = 1000000;
void (*gHostWait)(bigtime_t);
r5_gpu_backend_ops gR5GpuOps;

/* The driver. */
static int gDevice;
static bool gUsable = true;
static bool gTakes = true;
static bool gFull;
static bool gFails;
static bool gHolds;
static int gStopFails;
static int gResets;
static int gStops;
static uint64 gWritten[2];
static uint64 gSeen[2];
static int gTrees;
static int gVramFrees;
static bool gCalls;
static int gLateUsable;
static int gActivity;
static uint32 gHangState;
static uint32 gHangPasid;
static r5_gpu_ring_job gLastJob;
static uint64 gLastVa;
static uint8_t gVram[256 * 4096];
static uint64 gVramNext;


extern "C" void
dprintf(const char* format, ...)
{
	size_t used = strlen(gLog);
	if (used > sizeof(gLog) / 2)
		used = 0;
	va_list args;
	va_start(args, format);
	vsnprintf(gLog + used, sizeof(gLog) - used, format, args);
	va_end(args);
}


extern "C" unsigned int secure_random_value(void) { return 4; }


void
gpu_cache_log_settings()
{
	sRenderOn = 1;
	sDebugOn = 0;
}


static void* drv_device() { return &gDevice; }
static int drv_one() { return 1; }
static int drv_zero() { return 0; }
static int drv_va_fits(uint64_t, uint64_t) { return 1; }


/* A page table is one byte per page from kVa on. */
static int
drv_vm_map(void* vm, uint64_t va, uint64_t pte)
{
	if (va < kVa || va >= kVa + 64 * 4096)
		return 0;
	((uint8*)vm)[(va - kVa) / 4096] = pte != 0;
	return 1;
}


static int
drv_map_prt(void* vm, uint64_t va)
{
	return drv_vm_map(vm, va, 1ull << 51);
}


static int
drv_vm_lookup(void* vm, uint64_t va)
{
	return va >= kVa && va < kVa + 64 * 4096
		&& ((uint8*)vm)[(va - kVa) / 4096] != 0;
}


static uint64_t drv_pte(uint64_t at, uint32_t, int) { return at | 1; }
static void drv_debug(int) {}
static void drv_pasid(uint32_t, uint64_t) {}
static uint32_t drv_dwords(uint32_t, int, uint32_t) { return 16; }
static int drv_room(uint32_t) { return 1; }
static uint64_t drv_seen() { return gSeen[0]; }
static uint32_t drv_shared_id() { return 1; }
static uint32_t drv_bind(void*, uint32_t, uint64_t, uint64_t) { return 2; }
static void drv_unbind(int, uint64_t) {}
static uint64_t drv_busy_until(uint32_t) { return 0; }
static uint32_t drv_pages(void*) { return 1; }


static int
drv_vram_raw(uint64_t bytes, uint64_t* offset, uint8_t** cpu)
{
	if (gVramNext + bytes > sizeof(gVram))
		return B_NO_MEMORY;
	*offset = gVramNext;
	*cpu = gVram + gVramNext;
	gVramNext += bytes;
	return B_OK;
}


static int
drv_vram_phys(void*, uint64_t at, uint64_t* phys)
{
	*phys = at;
	return B_OK;
}


static void drv_vram_free(uint64_t) { gVramFrees++; }
static int drv_vram_bytes(void*, uint64_t* bytes) { *bytes = 1u << 30; return B_OK; }


static int
drv_ib_span(uint64_t va, uint32_t dwords, uint64_t* first, uint64_t* last)
{
	if ((va & 3) != 0 || dwords == 0)
		return 0;
	*first = va & ~4095ull;
	*last = (va + dwords * 4ull - 1) & ~4095ull;
	return 1;
}


static void*
drv_tree(uint32_t* pages)
{
	*pages = 1;
	gTrees++;
	return calloc(1, 64);
}


static void
drv_tree_free(void* vm)
{
	gTrees--;
	free(vm);
}


static int
drv_submit(const uint64_t* va, const uint32_t*, const uint32_t*,
	const uint32_t*, uint32_t, uint64_t, int32_t*, uint64_t* sequence)
{
	gLastVa = va[0];
	*sequence = ++gWritten[0];
	return 1;
}


static void
ring_info(void* engines)
{
	r5_gpu_engine_table* info = (r5_gpu_engine_table*)engines;
	r5_gpu_ring* row = &info->ring[info->ring_count++];
	row->engine = R5_GPU_ENGINE_VIDEO_DEC;
	row->ring = kVideo;
	/* The core decides this, not the driver. */
	row->flags = 0xffu;
	info->format[0].codec = R5_GPU_VIDEO_H264;
	info->format[0].engine = R5_GPU_ENGINE_VIDEO_DEC;
	/* More than there is room for. */
	info->format_count = 99;
}


/* The core may not ask this while a reset runs or the computer sleeps. */
static int
ring_usable(uint32_t ring)
{
	if (sResetting || sSleeping)
		gLateUsable++;
	return ring == kVideo && gUsable;
}


static int ring_check(const r5_gpu_ring_job*) { return gTakes; }
static int ring_room(uint32_t, uint32_t) { return !gFull; }
static uint64_t ring_seen(uint32_t ring) { return ring == kVideo ? gSeen[1] : 0; }
static int ring_holds(uint32_t) { return gHolds; }


static int
ring_submit(const r5_gpu_ring_job* job, uint64_t* sequence)
{
	if (gFails)
		return R5_GPU_RING_FAILED;
	gLastJob = *job;
	gLastVa = job->va[0];
	*sequence = ++gWritten[1];
	return R5_GPU_RING_WRITTEN;
}


/* Another program asks for the activity while the lock is dropped. */
static void
other_program()
{
	if (!gCalls)
		return;
	r5_gpu_activity out;
	memset(&out, 0, sizeof(out));
	out.size = sizeof(out);
	out.version = R5_GPU_ACTIVITY_VERSION;
	if (gpu_get_activity(&gDevice, &out, sizeof(out)) == B_OK
		&& out.engine_count == 2)
		gActivity++;
}


static int
rings_stop(void*)
{
	gStops++;
	other_program();
	return gStopFails;
}


static int drv_reset(void*) { gResets++; other_program(); return B_OK; }
static int drv_restart(void*) { return B_OK; }


/* The real one drops the lock while it polls. */
static int
drv_selftest(void*)
{
	gpu_unlock();
	other_program();
	gpu_lock();
	return B_OK;
}


/* As Intel's driver: it reset ring 0's engine when the GPU goes off. */
static void drv_hang_release() { gpu_engine_stopped(); }


static uint32_t
drv_hang_state(uint32_t* pasid)
{
	*pasid = gHangPasid;
	return gHangState;
}


static void
driver_init(bool rings)
{
	r5_gpu_backend_ops& ops = gR5GpuOps;
	memset(&ops, 0, sizeof(ops));
	ops.device = drv_device;
	ops.vram_bytes = drv_vram_bytes;
	ops.vram_phys = drv_vram_phys;
	ops.vram_alloc_raw = drv_vram_raw;
	ops.vram_free = drv_vram_free;
	ops.encode_pte = drv_pte;
	ops.vm_map = drv_vm_map;
	ops.vm_lookup = drv_vm_lookup;
	ops.map_prt = drv_map_prt;
	ops.vm_flush = drv_one;
	ops.vmid_prepare = drv_one;
	ops.vmid_per_file = drv_one;
	ops.shared_vm = drv_device;
	ops.commit_dwords = drv_dwords;
	ops.user_room = drv_room;
	ops.user_seen = drv_seen;
	ops.set_debug = drv_debug;
	ops.set_job_pasid = drv_pasid;
	ops.user_submit = drv_submit;
	ops.gtt_wc = drv_zero;
	ops.va_fits = drv_va_fits;
	ops.ib_span = drv_ib_span;
	ops.file_vm_create = drv_tree;
	ops.file_vm_destroy = drv_tree_free;
	ops.vm_pages = drv_pages;
	ops.as_shared_id = drv_shared_id;
	ops.as_bind = drv_bind;
	ops.as_unbind = drv_unbind;
	ops.as_busy_until = drv_busy_until;
	ops.reset_mode2 = drv_reset;
	ops.restart = drv_restart;
	ops.selftest = drv_selftest;
	if (!rings)
		return;
	ops.engine_info = ring_info;
	ops.ring_usable = ring_usable;
	ops.ring_check = ring_check;
	ops.ring_room = ring_room;
	ops.ring_submit = ring_submit;
	ops.ring_seen = ring_seen;
	ops.ring_holds = ring_holds;
	ops.rings_stop = rings_stop;
}


/* What the retire thread does in one pass. */
static void
retire_pass()
{
	gpu_lock();
	r5_gpu_eop();
	gpu_release_parked(gpu_hw_seen());
	gpu_watchdog();
	if (gpu_queue_pump() > 0)
		r5_gpu_eop();
	gpu_unlock();
}


static void
wait_only(bigtime_t timeout)
{
	gHostNow += timeout > 0 ? timeout : 1;
}


static gpu_client*
open_file()
{
	void* cookie = NULL;
	if (gpu_open("", 0, &cookie) != B_OK)
		return NULL;
	gpu_client* client = (gpu_client*)cookie;
	r5_gpu_ctx context;
	memset(&context, 0, sizeof(context));
	context.size = sizeof(context);
	context.version = 1;
	if (gpu_control(client, R5_GPU_CTX_CREATE, &context, sizeof(context))
			!= B_OK)
		return NULL;
	r5_gpu_bo bo;
	memset(&bo, 0, sizeof(bo));
	bo.size = sizeof(bo);
	bo.version = 1;
	bo.domain = R5_GPU_DOMAIN_VRAM;
	bo.bytes = 4096;
	if (gpu_control(client, R5_GPU_BO_CREATE, &bo, sizeof(bo)) != B_OK)
		return NULL;
	r5_gpu_va va;
	memset(&va, 0, sizeof(va));
	va.size = sizeof(va);
	va.version = 1;
	va.context = 1;
	va.handle = bo.handle;
	va.gpu_va = kVa;
	va.map_bytes = 4096;
	if (gpu_control(client, R5_GPU_VA_MAP, &va, sizeof(va)) != B_OK)
		return NULL;
	return client;
}


static void
close_file(gpu_client* client)
{
	gpu_close(client);
	gpu_free(client);
}


static status_t
submit(gpu_client* client, uint32 ring, uint64* sequence, uint64 va = kVa)
{
	r5_gpu_ib ib;
	memset(&ib, 0, sizeof(ib));
	ib.gpu_va = va;
	ib.dwords = 16;
	r5_gpu_cs cs;
	memset(&cs, 0, sizeof(cs));
	cs.size = sizeof(cs);
	cs.version = R5_GPU_SEQUENCE_VERSION;
	cs.context = 1;
	cs.ring = ring;
	cs.ib_count = 1;
	cs.ibs = (uint64)(addr_t)&ib;
	status_t status = gpu_control(client, R5_GPU_CS_SUBMIT, &cs, sizeof(cs));
	if (sequence != NULL)
		*sequence = cs.sequence;
	return status;
}


static status_t
fence_wait(gpu_client* client, uint64 sequence, uint64 timeout = 0)
{
	r5_gpu_fence fence;
	memset(&fence, 0, sizeof(fence));
	fence.size = sizeof(fence);
	fence.version = R5_GPU_SEQUENCE_VERSION;
	fence.sequence = sequence;
	fence.timeout_us = timeout;
	return gpu_control(client, R5_GPU_FENCE_WAIT, &fence, sizeof(fence));
}


static uint64
mark(gpu_client* client, uint32 op)
{
	r5_gpu_bo_mark in;
	memset(&in, 0, sizeof(in));
	in.size = sizeof(in);
	in.version = 1;
	in.handle = client->handles[0];
	in.op = op;
	if (gpu_control(client, R5_GPU_BO_PRESENT_MARK, &in, sizeof(in)) != B_OK)
		return ~0ull;
	return in.sequence;
}


static uint32
live_jobs()
{
	uint32 live = 0;
	for (uint32 i = 0; i < kMaxJob; i++)
		live += sJobs[i].live ? 1 : 0;
	return live;
}


static void
finish_all()
{
	for (int i = 0; i < 4; i++) {
		gSeen[0] = gWritten[0];
		gSeen[1] = gWritten[1];
		retire_pass();
	}
}


/* A driver without another ring: the state of today. */
static int
test_no_rings()
{
	driver_init(false);
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	uint64 first = 0;
	CHECK("ring 0", submit(client, 0, &first) == B_OK && first != 0);
	for (uint32 ring = 1; ring < R5_GPU_RING_MAX + 2; ring++) {
		CHECK("other ring refused",
			submit(client, ring, NULL) == B_BAD_VALUE);
	}
	CHECK("ring max refused", submit(client, ~0u, NULL) == B_BAD_VALUE);
	r5_gpu_engine_table table;
	gpu_lock();
	gpu_engine_table(&table);
	gpu_unlock();
	CHECK("one row", table.ring_count == 1 && table.format_count == 0
		&& table.ring[0].engine == R5_GPU_ENGINE_3D
		&& table.ring[0].flags == R5_GPU_RING_USABLE);
	CHECK("limit is all", r5_ring_job_limit(0, 0, kMaxJob) == kMaxJob);
	CHECK("not done", fence_wait(client, first) != B_OK);
	finish_all();
	CHECK("done", fence_wait(client, first) == B_OK
		&& client->retired == first);
	/* One entry missing: the driver offers nothing. */
	driver_init(true);
	gR5GpuOps.rings_stop = NULL;
	CHECK("half a table", submit(client, kVideo, NULL) == B_BAD_VALUE);
	close_file(client);
	CHECK("tree freed", gTrees == 0);
	return 0;
}


static int
test_table()
{
	r5_gpu_engine_table table;
	uint8 buffer[32 + sizeof(table)];
	memset(buffer, 0xaa, sizeof(buffer));
	CHECK("short buffer untouched", gpu_engine_info_out(buffer,
		sizeof(buffer) - 1, 32) == B_OK && buffer[32] == 0xaa);
	CHECK("before the offset", gpu_engine_info_out(buffer, 16, 32) == B_OK
		&& buffer[32] == 0xaa);
	CHECK("fits", gpu_engine_info_out(buffer, sizeof(buffer), 32) == B_OK
		&& buffer[31] == 0xaa);
	memcpy(&table, buffer + 32, sizeof(table));
	CHECK("header", table.size == sizeof(table)
		&& table.version == R5_GPU_ENGINE_INFO_VERSION);
	CHECK("rows", table.ring_count == 2 && table.ring[1].ring == kVideo
		&& table.ring[1].flags == R5_GPU_RING_USABLE);
	CHECK("formats held to the room",
		table.format_count == R5_GPU_VIDEO_FORMAT_MAX);
	gUsable = false;
	gpu_lock();
	gpu_engine_table(&table);
	gpu_unlock();
	gUsable = true;
	CHECK("not usable", table.ring[1].flags == 0
		&& table.ring[0].flags == R5_GPU_RING_USABLE);
	return 0;
}


static int
test_submit()
{
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	uint64 video = 0;
	uint64 gfx = 0;
	gUsable = false;
	CHECK("not usable refused", submit(client, kVideo, NULL) == B_BAD_VALUE);
	gUsable = true;
	gTakes = false;
	CHECK("driver refuses the job",
		submit(client, kVideo, NULL) == B_BAD_VALUE);
	gTakes = true;
	CHECK("not mapped", submit(client, kVideo, NULL, kVa + 8192) != B_OK);
	CHECK("nothing left", live_jobs() == 0);
	CHECK("video", submit(client, kVideo, &video) == B_OK);
	CHECK("what the driver got", gLastJob.ring == kVideo
		&& gLastJob.count == 1 && gLastVa == kVa
		&& gLastJob.owner == client->tree->owner
		&& gLastJob.vm == client->tree->space.vm
		&& gLastJob.pasid == client->pasid);
	CHECK("gfx", submit(client, 0, &gfx) == B_OK && gfx == video + 1);

	/* Ring 0 finishes first: its job is done, the video job is not, and
	 * the fence page, which has one number, does not say otherwise. */
	gSeen[0] = gWritten[0];
	retire_pass();
	CHECK("gfx done", fence_wait(client, gfx) == B_OK);
	CHECK("video not done", fence_wait(client, video) != B_OK);
	CHECK("retired stays", client->retired < video);
	CHECK("finished known", client->finished == gfx);
	gSeen[1] = gWritten[1];
	retire_pass();
	CHECK("video done", fence_wait(client, video) == B_OK);
	CHECK("retired is both", client->retired == gfx);

	/* A full ring 1 does not hold ring 0 up. */
	gFull = true;
	CHECK("video queued", submit(client, kVideo, &video) == B_OK);
	uint64 before = gWritten[0];
	CHECK("gfx goes on", submit(client, 0, &gfx) == B_OK
		&& gWritten[0] == before + 1);
	gFull = false;
	before = gWritten[1];
	retire_pass();
	CHECK("video written later", gWritten[1] == before + 1);
	finish_all();
	CHECK("all done", live_jobs() == 0 && client->retired == gfx);
	close_file(client);
	return 0;
}


static int
test_limits()
{
	gpu_client* client = open_file();
	gpu_client* second = open_file();
	CHECK("open", client != NULL && second != NULL);
	gHostWait = wait_only;
	for (uint32 i = 0; i < R5_RING_JOBS; i++)
		CHECK("video fits", submit(client, kVideo, NULL) == B_OK);
	CHECK("one ring has its limit", submit(second, kVideo, NULL) != B_OK);
	/* Ring 0 keeps its own part, for the other file too. */
	for (uint32 i = 0; i < kMaxJob - R5_RING_JOBS; i++)
		CHECK("gfx fits", submit(second, 0, NULL) == B_OK);
	CHECK("ring 0 has the rest", submit(second, 0, NULL) != B_OK);
	finish_all();
	CHECK("all done", live_jobs() == 0);
	CHECK("free again", submit(second, kVideo, NULL) == B_OK);
	finish_all();
	gHostWait = NULL;
	close_file(client);
	close_file(second);
	CHECK("trees freed", gTrees == 0);
	return 0;
}


static int
test_marks()
{
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	uint64 video = 0;
	uint64 gfx = 0;
	CHECK("video", submit(client, kVideo, &video) == B_OK);
	CHECK("gfx", submit(client, 0, &gfx) == B_OK);
	CHECK("ring 0's", mark(client, R5_GPU_MARK_SET) == gfx);
	CHECK("read", mark(client, R5_GPU_MARK_GET) == gfx);
	gSeen[0] = gWritten[0];
	retire_pass();
	CHECK("not the video job", mark(client, R5_GPU_MARK_GET) == gfx
		&& fence_wait(client, gfx) == B_OK
		&& fence_wait(client, video) != B_OK);
	finish_all();
	close_file(client);

	/* A file that only decodes has drawn nothing. */
	client = open_file();
	CHECK("open again", client != NULL);
	CHECK("only video", submit(client, kVideo, &video) == B_OK);
	CHECK("no mark", mark(client, R5_GPU_MARK_SET) == 0);
	finish_all();
	close_file(client);
	return 0;
}


/* app_server's reading of a mark (r5_mark_wait) on the real core: a copy on
 * ring 0, and a video job after it for the next picture. */
static uint64 gLastWaited;


static r5_mark_state
image_state(gpu_client* client, bigtime_t* budget)
{
	return r5_mark_wait(
		[&](uint64_t* sequence) {
			*sequence = mark(client, R5_GPU_MARK_GET);
			return *sequence == ~0ull ? -1 : 0;
		},
		[&](uint64_t sequence) {
			bigtime_t start = gHostNow;
			bool done = fence_wait(client, sequence,
				(uint64)*budget) == B_OK;
			*budget -= gHostNow - start;
			return done;
		}, &gLastWaited);
}


/* The copy ends 100 us after a wait began. The video job goes on. */
static void
copy_ends(bigtime_t)
{
	gHostNow += 100;
	gSeen[0] = gWritten[0];
	retire_pass();
}


static int
test_mark_order()
{
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	bigtime_t none = 0;
	CHECK("no mark", image_state(client, &none) == R5_MARK_NONE);
	uint64 copy = 0;
	uint64 video = 0;
	CHECK("copy", submit(client, 0, &copy) == B_OK);
	CHECK("video", submit(client, kVideo, &video) == B_OK && video > copy);
	CHECK("set", mark(client, R5_GPU_MARK_SET) == copy);
	CHECK("both run", image_state(client, &none) == R5_MARK_WAITING
		&& gLastWaited == copy);
	gSeen[0] = gWritten[0];
	retire_pass();
	CHECK("only the video job runs", fence_wait(client, video) != B_OK
		&& image_state(client, &none) == R5_MARK_PASSED);

	CHECK("again", submit(client, 0, &copy) == B_OK
		&& submit(client, kVideo, &video) == B_OK
		&& mark(client, R5_GPU_MARK_SET) == copy);
	gHostWait = copy_ends;
	bigtime_t budget = 1000;
	CHECK("one wait", image_state(client, &budget) == R5_MARK_PASSED
		&& budget == 900);
	gHostWait = NULL;
	finish_all();
	uint64 number = 0;
	CHECK("gone", r5_mark_wait([](uint64_t*) { return -1; },
		[](uint64_t) { return true; }, &number) == R5_MARK_GONE);
	uint64 next = 0;
	CHECK("new marks do not keep it busy",
		r5_mark_wait([&](uint64_t* out) { *out = ++next; return 0; },
			[](uint64_t) { return true; }, &number) == R5_MARK_WAITING);
	close_file(client);
	return 0;
}


static int
test_busy()
{
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	uint64 gfx = sBusyUs[0];
	uint64 video = sBusyUs[kVideo];
	CHECK("video", submit(client, kVideo, NULL) == B_OK);
	gHostNow += 5000;
	gpu_lock();
	CHECK("running counts", gpu_busy_now_us(kVideo, gHostNow) == video + 5000
		&& gpu_busy_now_us(0, gHostNow) == gfx);
	gpu_unlock();
	finish_all();
	CHECK("counted once", sBusyUs[kVideo] == video + 5000
		&& sBusyUs[0] == gfx && client->busyUs[kVideo] == 5000
		&& client->busyUs[0] == 0);
	close_file(client);
	return 0;
}


static int
test_failures()
{
	gpu_client* client = open_file();
	gpu_client* other = open_file();
	CHECK("open", client != NULL && other != NULL);
	uint64 gfx = 0;
	gFull = true;
	CHECK("queued", submit(client, kVideo, NULL) == B_OK);
	gFull = false;
	gFails = true;
	retire_pass();
	gFails = false;
	CHECK("the file is lost", submit(client, 0, NULL) != B_OK);
	CHECK("the other one is not", submit(other, 0, &gfx) == B_OK);
	finish_all();
	CHECK("other done", fence_wait(other, gfx) == B_OK);
	close_file(client);

	/* The file's table stays while the ring may still read it. */
	int trees = gTrees;
	gHolds = true;
	close_file(other);
	CHECK("table kept", gTrees == trees);
	retire_pass();
	CHECK("table still kept", gTrees == trees);
	/* No job is left, so only the thread's own look finds the end. */
	CHECK("the thread looks again", live_jobs() == 0
		&& gpu_retire_has_work());
	sGpuOff = true;
	CHECK("not once the GPU is off", !gpu_retire_has_work());
	sGpuOff = false;
	gHolds = false;
	retire_pass();
	CHECK("table freed by the next pass", gTrees == 0);
	CHECK("then it sleeps", !gpu_retire_has_work());
	return 0;
}


/* As after a start of the computer. Files must be closed. */
static void
fresh_gpu()
{
	memset(&sHang, 0, sizeof(sHang));
	sGpuOff = false;
	sLost = false;
	sResetting = false;
	sCpStopped = false;
	sRingsStuck = false;
	sGuilty = NULL;
	gStopFails = 0;
	gStops = 0;
	gResets = 0;
	gCalls = false;
	gLateUsable = 0;
	gActivity = 0;
	gHangState = 0;
	gHangPasid = 0;
	gR5GpuOps.hang_release = NULL;
	gR5GpuOps.hang_state = NULL;
	gLog[0] = '\0';
	/* What a GPU that is off kept. */
	gHolds = false;
	gSeen[0] = gWritten[0];
	gSeen[1] = gWritten[1];
	retire_pass();
	gVramFrees = 0;
}


static bool
no_ring_usable()
{
	r5_gpu_engine_table table;
	gpu_lock();
	gpu_engine_table(&table);
	gpu_unlock();
	return table.ring[0].flags == 0 && table.ring[1].flags == 0;
}


/* A hang on ring 1: the watchdog finds it and stops the ring before the
 * reset. A second one stops the ring before the GPU goes off. */
static int
test_hang()
{
	fresh_gpu();
	gCalls = true;
	gpu_client* client = open_file();
	gpu_client* other = open_file();
	CHECK("open", client != NULL && other != NULL);
	CHECK("video", submit(client, kVideo, NULL) == B_OK);
	uint64 gfx = 0;
	gHostNow += kWatchdogUs / 2;
	CHECK("gfx", submit(other, 0, &gfx) == B_OK);
	gSeen[0] = gWritten[0];
	retire_pass();
	CHECK("not yet", gStops == 0 && gResets == 0);
	gHostNow += kWatchdogUs;
	retire_pass();
	CHECK("stop, then reset", gStops == 1 && gResets == 1);
	CHECK("the log names the ring",
		strstr(gLog, "gpu hang ring video") != NULL);
	CHECK("the table during the reset", gActivity == 3 && gLateUsable == 0);
	finish_all();
	CHECK("guilty file lost", submit(client, 0, NULL) != B_OK);
	close_file(client);
	close_file(other);

	client = open_file();
	CHECK("open after the reset", client != NULL);
	CHECK("ring 0 again", submit(client, 0, NULL) == B_OK);
	finish_all();
	gHostNow += 3600ll * 1000000;
	CHECK("ring 1 again", submit(client, kVideo, NULL) == B_OK);
	gHostNow += 2 * kWatchdogUs;
	retire_pass();
	CHECK("off without a reset", sGpuOff && gResets == 1);
	CHECK("but with a stop", gStops == 2);
	CHECK("no ring usable", no_ring_usable());
	CHECK("ring_usable not asked", gLateUsable == 0);
	close_file(client);
	return 0;
}


/* The first hang, and the ring does not stop: no reset, the GPU off, and no
 * memory back, whatever ring 0's driver says. */
static int
test_stop_fails()
{
	fresh_gpu();
	gR5GpuOps.hang_release = drv_hang_release;
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	/* A program that gave its only buffer back: nothing but the rule keeps
	 * its page table. */
	gpu_client* empty = open_file();
	CHECK("open an empty one", empty != NULL);
	r5_gpu_bo bo;
	memset(&bo, 0, sizeof(bo));
	bo.size = sizeof(bo);
	bo.version = 1;
	bo.handle = empty->handles[0];
	CHECK("its buffer", gpu_control(empty, R5_GPU_BO_FREE, &bo, sizeof(bo))
		== B_OK && gVramFrees == 1);
	gVramFrees = 0;
	int trees = gTrees;
	CHECK("video", submit(client, kVideo, NULL) == B_OK);
	gStopFails = 1;
	gHostNow += 2 * kWatchdogUs;
	retire_pass();
	CHECK("asked once, no reset", gStops == 1 && gResets == 0);
	CHECK("the log says so",
		strstr(gLog, "another ring did not stop") != NULL
		&& strstr(gLog, "gpu reset not tried") != NULL
		&& strstr(gLog, "gpu off until reboot: reset failed") != NULL);
	CHECK("gpu off", sGpuOff && no_ring_usable());
	gHolds = false;
	close_file(client);
	close_file(empty);
	finish_all();
	CHECK("nothing back", gVramFrees == 0 && gTrees == trees);
	CHECK("the thread sleeps", !gpu_retire_has_work());

	/* The same at a second hang. */
	fresh_gpu();
	gR5GpuOps.hang_release = drv_hang_release;
	sHang.hangs = 1;
	client = open_file();
	CHECK("open again", client != NULL);
	trees = gTrees;
	CHECK("video again", submit(client, kVideo, NULL) == B_OK);
	gStopFails = 1;
	gHostNow += 2 * kWatchdogUs;
	retire_pass();
	CHECK("second hang", sGpuOff && gStops == 1 && gResets == 0);
	close_file(client);
	finish_all();
	CHECK("nothing back either", gVramFrees == 0 && gTrees == trees);

	/* And when it does stop, the driver's word gives the memory back. */
	fresh_gpu();
	gR5GpuOps.hang_release = drv_hang_release;
	sHang.hangs = 1;
	client = open_file();
	CHECK("open third", client != NULL);
	trees = gTrees;
	CHECK("video third", submit(client, kVideo, NULL) == B_OK);
	gHostNow += 2 * kWatchdogUs;
	retire_pass();
	close_file(client);
	finish_all();
	CHECK("given back", sGpuOff && gStops == 1 && gVramFrees == 1
		&& gTrees == trees - 1);

	/* After a sleep the chip does not answer: nobody can stop anything. */
	fresh_gpu();
	client = open_file();
	CHECK("open fourth", client != NULL);
	gR5GpuOps.hang_release = drv_hang_release;
	trees = gTrees;
	CHECK("a job before", submit(client, kVideo, NULL) == B_OK);
	finish_all();
	CHECK("asleep", r5_gpu_sleep() == B_OK);
	CHECK("no answer", r5_gpu_wake(false, false) != B_OK && sGpuOff
		&& gStops == 0 && gResets == 0);
	close_file(client);
	finish_all();
	CHECK("kept", gVramFrees == 0 && gTrees == trees);
	fresh_gpu();
	return 0;
}


/* While the computer sleeps a job stays in its queue, and the driver is not
 * asked whether its ring works. */
static int
test_sleep()
{
	fresh_gpu();
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	gFull = true;
	CHECK("queued", submit(client, kVideo, NULL) == B_OK);
	CHECK("asleep", r5_gpu_sleep() == B_OK);
	gFull = false;
	gCalls = true;
	other_program();
	CHECK("the table while asleep", gActivity == 1 && gLateUsable == 0);
	gpu_lock();
	uint32 written = gpu_queue_pump();
	gpu_unlock();
	CHECK("the job waits", written == 0 && live_jobs() == 1);
	r5_gpu_sleep_cancel();
	retire_pass();
	CHECK("and goes on", live_jobs() == 1 && gSeen[1] + 1 == gWritten[1]);
	finish_all();
	CHECK("not lost", submit(client, 0, NULL) == B_OK);
	finish_all();
	close_file(client);
	return 0;
}


/* A fatal error of ring 0's engine, while an older job of another program
 * runs on ring 1. */
static int
test_guilty()
{
	for (int named = 0; named < 2; named++) {
		fresh_gpu();
		gR5GpuOps.hang_state = drv_hang_state;
		gpu_client* video = open_file();
		gpu_client* gfx = open_file();
		CHECK("open", video != NULL && gfx != NULL);
		CHECK("video", submit(video, kVideo, NULL) == B_OK);
		gHostNow += 1000;
		CHECK("gfx", submit(gfx, 0, NULL) == B_OK);
		gHostNow += 1000;
		gfx->pasid = 77;
		gHangState = R5_GPU_HANG_FATAL | (named ? R5_GPU_HANG_PASID : 0);
		gHangPasid = named ? 77 : 0;
		retire_pass();
		CHECK("hang", gResets == 1);
		CHECK("the program of ring 0", gfx->guilty && !video->guilty);
		CHECK("and its ring", strstr(gLog, "gpu hang ring gfx") != NULL);
		gfx->pasid = 0;
		gHangState = 0;
		close_file(video);
		close_file(gfx);
	}

	/* No job of ring 0: the watchdog's limit decides for ring 1. */
	fresh_gpu();
	gR5GpuOps.hang_state = drv_hang_state;
	gpu_client* video = open_file();
	CHECK("open", video != NULL);
	CHECK("video", submit(video, kVideo, NULL) == B_OK);
	gHangState = R5_GPU_HANG_FATAL;
	gHostNow += 1000;
	retire_pass();
	CHECK("not ring 1's fault", gResets == 0);
	gHostNow += 2 * kWatchdogUs;
	retire_pass();
	CHECK("its own limit", gResets == 1 && video->guilty);
	close_file(video);
	fresh_gpu();
	return 0;
}


static uint32
sync_create(gpu_client* client)
{
	r5_gpu_syncobj in;
	memset(&in, 0, sizeof(in));
	in.size = sizeof(in);
	in.version = 1;
	return gpu_control(client, R5_GPU_SYNCOBJ_CREATE, &in, sizeof(in)) == B_OK
		? in.handle : 0;
}


static status_t
sync_destroy(gpu_client* client, uint32 handle)
{
	r5_gpu_syncobj in;
	memset(&in, 0, sizeof(in));
	in.size = sizeof(in);
	in.version = 1;
	in.handle = handle;
	return gpu_control(client, R5_GPU_SYNCOBJ_DESTROY, &in, sizeof(in));
}


static status_t
sync_fence(gpu_client* client, uint32 op, uint32 handle, uint64 point,
	uint64* sequence)
{
	r5_gpu_syncobj_fence in;
	memset(&in, 0, sizeof(in));
	in.size = sizeof(in);
	in.version = 1;
	in.op = op;
	in.handle = handle;
	in.point = point;
	in.sequence = op == R5_GPU_SYNC_FENCE_SET ? *sequence : ~0ull;
	status_t status = gpu_control(client, R5_GPU_SYNCOBJ_FENCE, &in,
		sizeof(in));
	*sequence = in.sequence;
	return status;
}


/* A job is done and the retire thread did not come yet (#6396). */
static int
test_done_not_retired()
{
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	uint32 handle = sync_create(client);
	uint64 first;
	uint64 second;
	uint64 answer;
	CHECK("jobs", submit(client, 0, &first) == B_OK
		&& submit(client, 0, &second) == B_OK);
	CHECK("points", sync_fence(client, R5_GPU_SYNC_FENCE_SET, handle, 5,
			&first) == B_OK
		&& sync_fence(client, R5_GPU_SYNC_FENCE_SET, handle, 6, &second)
			== B_OK);
	CHECK("it runs", sync_fence(client, R5_GPU_SYNC_FENCE_GET, handle, 5,
		&answer) == B_OK && answer == first);
	gSeen[0]++;
	CHECK("5 is there", sync_fence(client, R5_GPU_SYNC_FENCE_GET, handle, 5,
		&answer) == B_OK && answer == 0 && live_jobs() == 2);
	CHECK("6 is not", sync_fence(client, R5_GPU_SYNC_FENCE_GET, handle, 6,
		&answer) == B_OK && answer == second);
	CHECK("both, as binary", sync_fence(client, R5_GPU_SYNC_FENCE_GET, handle,
		0, &answer) == B_OK && answer == second);
	gSeen[0]++;
	CHECK("6 is there", sync_fence(client, R5_GPU_SYNC_FENCE_GET, handle, 6,
		&answer) == B_OK && answer == 0 && live_jobs() == 2);
	CHECK("and binary", sync_fence(client, R5_GPU_SYNC_FENCE_GET, handle, 0,
		&answer) == B_OK && answer == 0);
	CHECK("7 never was", sync_fence(client, R5_GPU_SYNC_FENCE_GET, handle, 7,
		&answer) == B_BAD_VALUE);
	finish_all();
	CHECK("the same after it", sync_fence(client, R5_GPU_SYNC_FENCE_GET,
		handle, 6, &answer) == B_OK && answer == 0);
	close_file(client);
	return 0;
}


/* Which objects may still join a job (#6396). */
static int
test_followers()
{
	gpu_client* client = open_file();
	gpu_client* other = open_file();
	CHECK("open", client != NULL && other != NULL);
	uint64 job;
	CHECK("job", submit(client, 0, &job) == B_OK);
	for (int i = 0; i < 40; i++) {
		uint32 handle = sync_create(client);
		CHECK("one after the other", sync_fence(client, R5_GPU_SYNC_FENCE_SET,
			handle, 0, &job) == B_OK && sync_destroy(client, handle) == B_OK);
	}
	uint32 others = 0;
	uint32 last = 0;
	status_t status = B_OK;
	while (status == B_OK && others < 40) {
		uint32 handle = sync_create(other);
		status = sync_fence(other, R5_GPU_SYNC_FENCE_SET, handle, 0, &job);
		if (status == B_OK) {
			others++;
			last = handle;
		}
	}
	CHECK("another program's", status == B_NO_MEMORY
		&& others == kMaxSignals - R5_JOB_OWN_PLACES);
	uint32 own = 0;
	status = B_OK;
	while (status == B_OK && own < 40) {
		status = sync_fence(client, R5_GPU_SYNC_FENCE_SET, sync_create(client),
			0, &job);
		if (status == B_OK)
			own++;
	}
	CHECK("its own", status == B_NO_MEMORY && own == R5_JOB_OWN_PLACES);
	finish_all();
	uint64 answer;
	CHECK("all are told", sync_fence(other, R5_GPU_SYNC_FENCE_GET, last, 0,
		&answer) == B_OK && answer == 0);
	close_file(client);
	close_file(other);
	return 0;
}


static status_t
fence_page(gpu_client* client, r5_gpu_fence_page_map* in)
{
	memset(in, 0, sizeof(*in));
	in->size = sizeof(*in);
	in->version = 1;
	return gpu_control(client, R5_GPU_FENCE_PAGE, in, sizeof(*in));
}


/* The page stays while the program lives (#6396). */
static int
test_fence_pages()
{
	r5_gpu_fence_page_map first;
	r5_gpu_fence_page_map map;
	void* old = NULL;
	const int before = host_areas_left();
	gpu_client* client = open_file();
	CHECK("page", client != NULL && fence_page(client, &first) == B_OK);
	close_file(client);
	uint32 generation = first.generation;
	for (int i = 0; i < 20; i++) {
		client = open_file();
		CHECK("the same", client != NULL && fence_page(client, &map) == B_OK
			&& map.area == first.area && map.offset == first.offset);
		CHECK("another file", map.generation != generation);
		generation = map.generation;
		close_file(client);
	}
	CHECK("two areas", host_areas_left() == before + 2);

	/* exec() takes the area. A child of the old program can still read its pages,
	 * so the new program gets others. */
	client = open_file();
	CHECK("before exec", fence_page(client, &map) == B_OK);
	area_id child = vm_clone_area(6, "", &old, 0, 0, 0, map.area, true);
	const r5_gpu_fence_page* seen = (r5_gpu_fence_page*)((uint8*)old
		+ map.offset);
	generation = map.generation;
	close_file(client);
	CHECK("closed", seen->flags == (R5_GPU_FENCE_GONE | R5_GPU_FENCE_CLOSED));
	const uint32 closed = seen->generation;
	CHECK("exec", delete_area(map.area) == B_OK);
	client = open_file();
	CHECK("after exec", fence_page(client, &map) == B_OK
		&& map.generation != generation && map.generation != closed);
	CHECK("not for the child", seen->generation == closed
		&& seen->flags == (R5_GPU_FENCE_GONE | R5_GPU_FENCE_CLOSED));
	CHECK("a job", submit(client, 0, NULL) == B_OK);
	finish_all();
	CHECK("nor this", seen->retired == 0);
	/* A file that is still open after exec() keeps its block. */
	generation = map.generation;
	CHECK("exec", delete_area(map.area) == B_OK);
	CHECK("the same file", fence_page(client, &map) == B_OK
		&& map.generation == generation);
	CHECK("exec", delete_area(map.area) == B_OK);
	gpu_client* other = open_file();
	r5_gpu_fence_page_map next;
	CHECK("next to it", fence_page(other, &next) == B_OK
		&& next.offset != map.offset);
	CHECK("still the same", fence_page(client, &map) == B_OK
		&& map.generation == generation && map.area == next.area);
	close_file(other);
	close_file(client);
	delete_area(child);
	CHECK("two areas", host_areas_left() == before + 2);

	/* Two accounts with 40 programs each: neither is in the way of the other. */
	const uint32 before7 = map.generation;
	const uint32 kPrograms = 40;
	gpu_client* files[2 * kPrograms];
	r5_gpu_fence_page_map kept;
	for (uint32 i = 0; i < 2 * kPrograms; i++) {
		tHostTeam = 20 + i;
		tHostUser = i < kPrograms ? 1000 : 1001;
		files[i] = open_file();
		CHECK("each has one", files[i] != NULL
			&& fence_page(files[i], &kept) == B_OK);
	}
	/* The first account goes on, with programs that close their file. At its
	 * limit it loses entries of its own that are not in use. */
	tHostUser = 1000;
	const uint32 kMore = 40;
	for (uint32 i = 0; i < kMore; i++) {
		tHostTeam = 20 + 2 * kPrograms + i;
		client = open_file();
		CHECK("one more", client != NULL && fence_page(client, &map) == B_OK);
		close_file(client);
	}
	uint32 ofUser[2] = {};
	for (gpu_fence_team* team = sFenceTeams; team != NULL; team = team->next) {
		if (team->uid == 1000 || team->uid == 1001)
			ofUser[team->uid - 1000]++;
	}
	CHECK("its limit", ofUser[0] == kMaxUserFenceTeams);
	CHECK("not of the other", ofUser[1] == kPrograms);
	area_info info;
	CHECK("in use stays", get_area_info(kept.area, &info) == B_OK);
	for (uint32 i = 0; i < 2 * kPrograms; i++) {
		tHostTeam = 20 + i;
		tHostUser = i < kPrograms ? 1000 : 1001;
		CHECK("still has it", fence_page(files[i], &map) == B_OK);
		close_file(files[i]);
	}
	tHostUser = 1000;

	/* Programs that ended leave nothing. */
	for (uint32 i = 0; i < 2 * kPrograms + kMore; i++)
		host_team_ends(20 + i);
	tHostTeam = 7;
	client = open_file();
	CHECK("again", client != NULL && fence_page(client, &map) == B_OK);
	CHECK("it had another entry", map.generation > before7);
	close_file(client);
	host_team_ends(7);
	gHostTeamGone[7] = false;
	CHECK("one is left", host_areas_left() == before + 1);
	return 0;
}


static status_t
context(gpu_client* client, uint32 op)
{
	r5_gpu_ctx in;
	memset(&in, 0, sizeof(in));
	in.size = sizeof(in);
	in.version = 1;
	in.context = 1;
	return gpu_control(client, op, &in, sizeof(in));
}


static status_t
address(gpu_client* client, uint32 op, uint32 handle, uint32 page, uint32 pages)
{
	r5_gpu_va va;
	memset(&va, 0, sizeof(va));
	va.size = sizeof(va);
	va.version = 1;
	va.context = 1;
	va.handle = handle;
	va.gpu_va = kVa + page * 4096ull;
	va.map_bytes = pages * 4096ull;
	va.flags = handle == 0 && op != R5_GPU_VA_CLEAR ? R5_GPU_VA_PRT : 0;
	return gpu_control(client, op, &va, sizeof(va));
}


/* A part of an area without contents goes. A buffer fits there afterwards, and
 * the rest of the area is still taken. */
static int
test_empty_areas()
{
	gpu_client* client = open_file();
	CHECK("open", client != NULL);
	r5_gpu_bo bo;
	memset(&bo, 0, sizeof(bo));
	bo.size = sizeof(bo);
	bo.version = 1;
	bo.domain = R5_GPU_DOMAIN_VRAM;
	bo.bytes = 2 * 4096;
	CHECK("buffer", gpu_control(client, R5_GPU_BO_CREATE, &bo, sizeof(bo))
		== B_OK);
	CHECK("area", address(client, R5_GPU_VA_MAP, 0, 8, 8) == B_OK);
	CHECK("taken", address(client, R5_GPU_VA_MAP, bo.handle, 10, 2) != B_OK);
	CHECK("middle", address(client, R5_GPU_VA_CLEAR, 0, 10, 2) == B_OK);
	CHECK("in front", address(client, R5_GPU_VA_MAP, bo.handle, 9, 2) != B_OK);
	CHECK("behind", address(client, R5_GPU_VA_MAP, bo.handle, 11, 2) != B_OK);
	CHECK("fits", address(client, R5_GPU_VA_MAP, bo.handle, 10, 2) == B_OK);
	CHECK("again", address(client, R5_GPU_VA_CLEAR, 0, 10, 2) == B_OK);
	CHECK("start", address(client, R5_GPU_VA_CLEAR, 0, 6, 3) == B_OK);
	CHECK("end", address(client, R5_GPU_VA_CLEAR, 0, 15, 4) == B_OK);
	CHECK("at the start", address(client, R5_GPU_VA_MAP, bo.handle, 7, 2)
		== B_OK);
	CHECK("gone", address(client, R5_GPU_VA_CLEAR, 0, 7, 2) == B_OK);
	CHECK("over the rest", address(client, R5_GPU_VA_CLEAR, 0, 9, 5) == B_OK);
	CHECK("one is left", address(client, R5_GPU_VA_MAP, bo.handle, 13, 2)
		!= B_OK);
	CHECK("all", address(client, R5_GPU_VA_CLEAR, 0, 1, 40) == B_OK);

	// all rows in use: one that becomes two is refused, and stays as it is
	for (uint32 i = 0; i < 4; i++)
		CHECK("rows", address(client, R5_GPU_VA_MAP, 0, 8 + i * 4, 3) == B_OK);
	for (uint32 i = 4; i < kMaxPrt; i++)
		CHECK("rows", address(client, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("no row", address(client, R5_GPU_VA_CLEAR, 0, 9, 1) == B_NO_MEMORY);
	CHECK("still there", address(client, R5_GPU_VA_MAP, bo.handle, 9, 2)
		!= B_OK && gpu_hw_lookup(gpu_vm(client), kVa + 9 * 4096) != 0);
	// this one takes a whole area away, so there is a row for the other
	CHECK("a row", address(client, R5_GPU_VA_CLEAR, 0, 8, 5) == B_OK);
	CHECK("two", address(client, R5_GPU_VA_CLEAR, 0, 17, 1) == B_OK);
	CHECK("full", address(client, R5_GPU_VA_CLEAR, 0, 21, 1) == B_NO_MEMORY);

	// a small one inside a large one that comes before it in the table: its row
	// is free only after it went
	CHECK("empty", address(client, R5_GPU_VA_CLEAR, 0, 0, 60) == B_OK);
	CHECK("first", address(client, R5_GPU_VA_MAP, 0, 1, 1) == B_OK);
	CHECK("small", address(client, R5_GPU_VA_MAP, 0, 10, 1) == B_OK);
	CHECK("first goes", address(client, R5_GPU_VA_CLEAR, 0, 1, 1) == B_OK);
	CHECK("large", address(client, R5_GPU_VA_REPLACE, 0, 8, 8) == B_OK);
	for (uint32 i = 2; i < kMaxPrt; i++)
		CHECK("rows", address(client, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("its row", address(client, R5_GPU_VA_CLEAR, 0, 10, 1) == B_OK);
	CHECK("behind it", address(client, R5_GPU_VA_MAP, bo.handle, 13, 2) != B_OK);
	CHECK("both in the list",
		gpu_prt_covers(gpu_vm(client), kVa + 8 * 4096, 2 * 4096)
		&& gpu_prt_covers(gpu_vm(client), kVa + 11 * 4096, 5 * 4096));

	// two that begin at the same place inside each other need one row for what
	// is behind the hole, and it is there
	CHECK("empty", address(client, R5_GPU_VA_CLEAR, 0, 0, 60) == B_OK);
	CHECK("small", address(client, R5_GPU_VA_MAP, 0, 8, 6) == B_OK);
	CHECK("large", address(client, R5_GPU_VA_REPLACE, 0, 8, 8) == B_OK);
	for (uint32 i = 2; i < kMaxPrt; i++)
		CHECK("rows", address(client, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("no more than it needs",
		address(client, R5_GPU_VA_CLEAR, 0, 10, 1) == B_OK);
	CHECK("in front of it", address(client, R5_GPU_VA_MAP, bo.handle, 9, 2)
		!= B_OK);
	CHECK("behind it", address(client, R5_GPU_VA_MAP, bo.handle, 14, 2) != B_OK);
	CHECK("free", address(client, R5_GPU_VA_CLEAR, 0, 8, 1) == B_OK);

	// one that is not touched covers what is left: no row is needed
	CHECK("empty", address(client, R5_GPU_VA_CLEAR, 0, 0, 60) == B_OK);
	CHECK("small", address(client, R5_GPU_VA_MAP, 0, 9, 1) == B_OK);
	CHECK("over it", address(client, R5_GPU_VA_REPLACE, 0, 9, 4) == B_OK);
	CHECK("also", address(client, R5_GPU_VA_REPLACE, 0, 8, 2) == B_OK);
	for (uint32 i = 3; i < kMaxPrt; i++)
		CHECK("rows", address(client, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("a hole", address(client, R5_GPU_VA_CLEAR, 0, 10, 1) == B_OK);
	CHECK("it is still taken", address(client, R5_GPU_VA_MAP, bo.handle, 8, 2)
		!= B_OK);

	// all rows of this file in use: another file has its own
	CHECK("empty", address(client, R5_GPU_VA_CLEAR, 0, 0, 60) == B_OK);
	for (uint32 i = 0; i < kMaxPrt; i++)
		CHECK("rows", address(client, R5_GPU_VA_MAP, 0, 2 * i, 1) == B_OK);
	CHECK("no row", address(client, R5_GPU_VA_MAP, 0, 2 * kMaxPrt, 1) != B_OK);
	gpu_client* other = open_file();
	CHECK("open", other != NULL);
	CHECK("its own rows", address(other, R5_GPU_VA_MAP, 0, 2, 1) == B_OK
		&& gpu_prt_covers(gpu_vm(other), kVa + 2 * 4096, 4096)
		&& !gpu_prt_covers(gpu_vm(other), kVa + 4 * 4096, 4096));
	close_file(other);
	CHECK("they stay", gpu_prt_covers(gpu_vm(client), kVa + 2 * 4096, 4096));
	close_file(client);
	return 0;
}


static gpu_client* gChanged;
static bool gRenews;


/* While a submit waits for its place, another thread destroys the context, and
 * the GPU gets on. */
static void
context_goes(bigtime_t timeout)
{
	wait_only(timeout);
	if (gChanged == NULL)
		return;
	gpu_client* client = gChanged;
	gChanged = NULL;
	context(client, R5_GPU_CTX_DESTROY);
	if (gRenews)
		context(client, R5_GPU_CTX_CREATE);
	gSeen[1] = gWritten[1];
	retire_pass();
}


/* The job was for the context that went, so it is refused. */
static int
test_context_in_wait()
{
	for (int renews = 0; renews < 2; renews++) {
		gpu_client* client = open_file();
		CHECK("open", client != NULL);
		for (uint32 i = 0; i < R5_RING_JOBS; i++)
			CHECK("fits", submit(client, kVideo, NULL) == B_OK);
		const uint64 last = client->lastSequence;
		gRenews = renews != 0;
		gChanged = client;
		gHostWait = context_goes;
		status_t status = submit(client, kVideo, NULL);
		gHostWait = NULL;
		CHECK("it waited", gChanged == NULL);
		CHECK("refused", status == B_BAD_VALUE);
		CHECK("no job", client->lastSequence == last && live_jobs() == 0);
		if (renews == 0)
			CHECK("a new one", context(client, R5_GPU_CTX_CREATE) == B_OK);
		CHECK("works", submit(client, kVideo, NULL) == B_OK);
		finish_all();
		CHECK("not lost", !client->lost);
		close_file(client);
	}
	return 0;
}


/* A job in a queue fails after its context went. */
static int
test_old_context()
{
	for (int renewed = 0; renewed < 2; renewed++) {
		gpu_client* client = open_file();
		CHECK("open", client != NULL);
		gFull = true;
		uint64 last = 0;
		CHECK("two wait", submit(client, kVideo, NULL) == B_OK
			&& submit(client, kVideo, &last) == B_OK && live_jobs() == 2);
		CHECK("without a context",
			context(client, R5_GPU_CTX_DESTROY) == B_OK);
		uint64 job = 0;
		if (renewed) {
			CHECK("a new one", context(client, R5_GPU_CTX_CREATE) == B_OK
				&& submit(client, kVideo, &job) == B_OK);
		}
		gFull = false;
		gFails = true;
		gpu_lock();
		gpu_queue_write(client, kVideo, &sQueueLater);
		gpu_unlock();
		gFails = false;
		CHECK("both ended", live_jobs() == (renewed ? 1u : 0u));
		CHECK("the file works", !client->lost);
		CHECK("they count as done", client->retired == last);
		if (!renewed)
			CHECK("a new one", context(client, R5_GPU_CTX_CREATE) == B_OK);
		CHECK("and its jobs", submit(client, 0, NULL) == B_OK);
		finish_all();
		CHECK("done", !client->lost && live_jobs() == 0
			&& fence_wait(client, job) == B_OK);

		gFull = true;
		CHECK("one more", submit(client, kVideo, NULL) == B_OK);
		gFull = false;
		gFails = true;
		retire_pass();
		gFails = false;
		CHECK("this one counts", client->lost);
		close_file(client);
	}
	return 0;
}


int
main()
{
	driver_init(true);
	r5_gpu_init();
	int result = test_no_rings();
	driver_init(true);
	if (result == 0)
		result = test_table() | test_submit();
	if (result == 0)
		result = test_limits() | test_marks() | test_mark_order() | test_busy();
	if (result == 0)
		result = test_failures();
	if (result == 0)
		result = test_done_not_retired() | test_followers();
	if (result == 0)
		result = test_fence_pages() | test_context_in_wait()
			| test_old_context() | test_empty_areas();
	if (result == 0)
		result = test_hang();
	if (result == 0)
		result = test_stop_fails();
	if (result == 0)
		result = test_sleep();
	if (result == 0)
		result = test_guilty();
	if (result != 0) {
		fprintf(stderr, "%s\n", gLog);
		return result;
	}
	printf("ok rings %d cases\n", gCases);
	return 0;
}
