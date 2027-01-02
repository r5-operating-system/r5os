/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The shell of a driver with a borrowed core (distro/graphics/gpu-shell) and the
 * core of R5's own drivers (r5_gpu_core.cpp) get the same calls, and must answer
 * the same. Both have a made-up card with two rings. Most calls are random; the
 * seed is fixed, or the first argument. scripts/quality/host-tests.py runs it.
 * By hand, from the repository root:
 *
 *   g++ -std=c++17 -Iscripts/gpu-host \
 *     -Idistro/graphics/headers/private/r5gpu -Idistro/graphics/gpu-shell \
 *     -Idistro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu \
 *     scripts/test-r5-shell.cpp -o /tmp/test-r5-shell && /tmp/test-r5-shell
 *
 * Pass line: ok shell <n> cases. Fail line: fail shell <line> <case>.
 *
 * What may differ, and is not compared: the numbers of buffers and areas, the
 * secret in an export, what a card had to do (page tables, interrupts), and who
 * is lost after a hang. The real core of a driver decides that.
 */

#define HOST_KERNEL_AREAS

#include "r5_gpu_core.cpp"

#define private public
#include "Shell.h"
#undef private
#include "Addresses.cpp"
#include "Buffers.cpp"
#include "Card.cpp"
#include "FencePage.cpp"
#include "File.cpp"
#include "Info.cpp"
#include "Jobs.cpp"
#include "Queue.cpp"
#include "Sync.cpp"

#include <map>
#include <vector>


#define CHECK(name, expr) \
	do { \
		if (!(expr)) { \
			size_t used = strlen(gLog); \
			show_state(); \
			fprintf(stderr, "%s\nfail shell %d %s (step %d)\n", \
				used > 6000 ? gLog + used - 6000 : gLog, __LINE__, name, \
				gStep); \
			_exit(1); \
		} \
		gCases++; \
	} while (0)


static void show_state();

static const uint32 kPages = 512;
static const uint64 kVa = 0x100000000ull;

static int gCases;
static int gStep;
static char gLog[65536];
static char gWhat[256];

bigtime_t gHostNow = 1000000;
void (*gHostWait)(bigtime_t);
r5_gpu_backend_ops gR5GpuOps;

static bool gUsable = true;
static bool gFull;
static bool gFails;
static bool gNoMemory;		// buffers without memory, for the limits
static bool gComparing;		// the jobs of the two are the same


extern "C" void
dprintf(const char* format, ...)
{
	size_t used = strlen(gLog);
	if (used > sizeof(gLog) / 2) {
		memmove(gLog, gLog + used / 2, used - used / 2 + 1);
		used -= used / 2;
	}
	va_list args;
	va_start(args, format);
	vsnprintf(gLog + used, sizeof(gLog) - used, format, args);
	va_end(args);
}


static uint32 gRandom = 1;


static uint32
random_below(uint32 limit)
{
	gRandom = gRandom * 1103515245 + 12345;
	return (gRandom >> 8) % limit;
}


extern "C" unsigned int
secure_random_value(void)
{
	static uint32 value = 77;
	return value = value * 1664525 + 1013904223;
}


// #pragma mark - the card under R5's own core


static uint64 gWritten[2];
static uint64 gSeen[2];
static int gTrees;


void
gpu_cache_log_settings()
{
	sRenderOn = 1;
	sDebugOn = 0;
}


static void* old_device() { return &gTrees; }
static int old_one() { return 1; }
static int old_zero() { return 0; }
static uint64_t old_pte(uint64_t at, uint32_t, int) { return at | 1; }
static void old_debug(int) {}
static void old_pasid(uint32_t, uint64_t) {}
static uint32_t old_dwords(uint32_t, int, uint32_t) { return 16; }
static int old_room(uint32_t) { return 1; }
static uint64_t old_seen() { return gSeen[0]; }
static uint32_t old_shared() { return 1; }
static uint32_t old_bind(void*, uint32_t, uint64_t, uint64_t) { return 2; }
static void old_unbind(int, uint64_t) {}
static uint64_t old_busy(uint32_t) { return 0; }
static uint32_t old_pages(void*) { return 1; }
static int old_vram(void*, uint64_t* bytes) { *bytes = 1u << 30; return B_OK; }


static int
old_fits(uint64_t va, uint64_t bytes)
{
	return ((va | bytes) & 4095) == 0 && bytes != 0 && va + bytes > va
		&& va >= kVa && va + bytes <= kVa + kPages * 4096ull;
}


static int
old_map(void* vm, uint64_t va, uint64_t pte)
{
	if (va < kVa || va >= kVa + kPages * 4096ull)
		return 0;
	((uint8*)vm)[(va - kVa) / 4096] = pte != 0;
	return 1;
}


static int old_map_prt(void*, uint64_t) { return 1; }


static int
old_lookup(void* vm, uint64_t va)
{
	return va >= kVa && va < kVa + kPages * 4096ull
		&& ((uint8*)vm)[(va - kVa) / 4096] != 0;
}


static int
old_span(uint64_t va, uint32_t dwords, uint64_t* first, uint64_t* last)
{
	if ((va & 3) != 0 || dwords == 0)
		return 0;
	*first = va & ~4095ull;
	*last = (va + dwords * 4ull - 1) & ~4095ull;
	return 1;
}


static void*
old_tree(uint32_t* pages)
{
	*pages = 1;
	gTrees++;
	return calloc(1, kPages);
}


static void
old_tree_free(void* vm)
{
	gTrees--;
	free(vm);
}


static int
old_submit(const uint64_t*, const uint32_t*, const uint32_t*, const uint32_t*,
	uint32_t, uint64_t, int32_t*, uint64_t* sequence)
{
	*sequence = ++gWritten[0];
	return 1;
}


static void
fill_ring(r5_gpu_engine_table* table)
{
	r5_gpu_ring* row = &table->ring[table->ring_count++];
	memset(row, 0, sizeof(*row));
	row->engine = R5_GPU_ENGINE_VIDEO_DEC;
	row->ring = 1;
	row->address_align = 16;
	row->size_align = 16;
}


static void old_engines(void* table) { fill_ring((r5_gpu_engine_table*)table); }
static int old_usable(uint32_t ring) { return ring == 1 && gUsable; }
static int old_ring_room(uint32_t, uint32_t) { return !gFull; }
static uint64_t old_ring_seen(uint32_t ring) { return ring == 1 ? gSeen[1] : 0; }
static int old_holds(uint32_t) { return 0; }
static int old_stop(void*) { return 0; }
static int old_reset(void*) { return B_OK; }


static int
old_check(const r5_gpu_ring_job* job)
{
	for (uint32 i = 0; i < job->count; i++) {
		if (job->va[i] % 16 != 0 || job->dwords[i] % 4 != 0)
			return 0;
	}
	return 1;
}


static int
old_ring_submit(const r5_gpu_ring_job*, uint64_t* sequence)
{
	if (gFails)
		return R5_GPU_RING_FAILED;
	*sequence = ++gWritten[1];
	return R5_GPU_RING_WRITTEN;
}


static void
old_init()
{
	r5_gpu_backend_ops& ops = gR5GpuOps;
	memset(&ops, 0, sizeof(ops));
	ops.device = old_device;
	ops.vram_bytes = old_vram;
	ops.encode_pte = old_pte;
	ops.vm_map = old_map;
	ops.vm_lookup = old_lookup;
	ops.map_prt = old_map_prt;
	ops.vm_flush = old_one;
	ops.vmid_prepare = old_one;
	ops.vmid_per_file = old_one;
	ops.shared_vm = old_device;
	ops.commit_dwords = old_dwords;
	ops.user_room = old_room;
	ops.user_seen = old_seen;
	ops.set_debug = old_debug;
	ops.set_job_pasid = old_pasid;
	ops.user_submit = old_submit;
	ops.gtt_wc = old_zero;
	ops.va_fits = old_fits;
	ops.ib_span = old_span;
	ops.file_vm_create = old_tree;
	ops.file_vm_destroy = old_tree_free;
	ops.vm_pages = old_pages;
	ops.as_shared_id = old_shared;
	ops.as_bind = old_bind;
	ops.as_unbind = old_unbind;
	ops.as_busy_until = old_busy;
	ops.reset_mode2 = old_reset;
	ops.restart = old_reset;
	ops.engine_info = old_engines;
	ops.ring_usable = old_usable;
	ops.ring_check = old_check;
	ops.ring_room = old_ring_room;
	ops.ring_submit = old_ring_submit;
	ops.ring_seen = old_ring_seen;
	ops.ring_holds = old_holds;
	ops.rings_stop = old_stop;
	r5_gpu_init();
}


static void
old_retire()
{
	gpu_lock();
	r5_gpu_eop();
	gpu_release_parked(gpu_hw_seen());
	if (gpu_queue_pump() > 0)
		r5_gpu_eop();
	// R5's own core does this at the next export or import only.
	gpu_share_purge(system_time());
	gpu_unlock();
}


/* The next job of the ring is done. Its number, or 0. */
static uint64
old_finish(uint32 ring)
{
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (sJobs[i].live && sJobs[i].written && sJobs[i].ring == ring
			&& sJobs[i].sequence == gSeen[ring] + 1) {
			gSeen[ring]++;
			return sJobs[i].sched;
		}
	}
	return 0;
}


// #pragma mark - the core under the shell


struct r5_core_bo {
	int		refs;		/* the shell's, each address and each job */
	int32	area;
	uint64	bytes;
};

struct r5_core_file {
	r5_core_bo*	page[kPages];		/* what the card finds there */
	bool		empty[kPages];
	bool		lost;
};

struct r5_core_fence {
	int							refs;
	int							state;
	std::vector<r5_core_fence*>	waits;
	std::vector<r5_core_bo*>	uses;
	void						(*hook)(void*);
	void*						cookie;
};

static int gBuffers;
static int gFences;
static int gCoreFiles;
static int gTeamsGone;
static team_id gLastGone;
static bool gOpenFails;
static bool gRenewFails;
static int gRenewed;
static int gHooks;
static bool gCardLost;
static bool gLists;		/* a core without va_map() */


static void
core_put(r5_core_bo* bo)
{
	if (--bo->refs > 0)
		return;
	delete_area(bo->area);
	delete bo;
	gBuffers--;
}


static void
fence_drop(r5_core_fence* fence)
{
	if (--fence->refs > 0)
		return;
	gFences--;
	delete fence;
}


static void
core_facts(r5_core_card*, r5_core_facts* facts)
{
	facts->info.vendor = 0x1234;
	facts->info.device = 0x5678;
	facts->info.vram_bytes = 1u << 30;
	facts->info.va_offset = kVa;
	facts->info.va_max = kVa + kPages * 4096ull;
	facts->info.vendor_block_size = 4;
	facts->vendor_block = "abc";
	facts->engines.ring_count = 1;
	facts->engines.ring[0].engine = R5_GPU_ENGINE_3D;
	fill_ring(&facts->engines);
	strcpy(facts->name, "made up");
}


static int core_lost(r5_core_card*) { return gCardLost; }


static int
core_open(r5_core_card*, r5_core_file** _file)
{
	if (gOpenFails)
		return R5_CORE_NO_MEMORY;
	*_file = new r5_core_file();
	gCoreFiles++;
	return R5_CORE_OK;
}


static void
core_close(r5_core_file* file)
{
	for (uint32 i = 0; i < kPages; i++) {
		if (file->page[i] != NULL)
			core_put(file->page[i]);
	}
	delete file;
	gCoreFiles--;
}


static int
core_renew(r5_core_file* file)
{
	if (gRenewFails)
		return R5_CORE_FAILED;
	gRenewed++;
	file->lost = false;
	return R5_CORE_OK;
}


static void
core_team_gone(r5_core_card*, int32_t team)
{
	gTeamsGone++;
	gLastGone = team;
}


static int
core_bo_create(r5_core_file*, uint32_t, uint32_t* flags, uint64_t bytes,
	r5_core_bo** _bo)
{
	r5_core_bo* bo = new r5_core_bo();
	void* address;
	bo->refs = 1;
	bo->bytes = bytes;
	bo->area = gNoMemory ? -1 : create_area("bo", &address,
		B_ANY_KERNEL_ADDRESS, bytes, B_FULL_LOCK, 0);
	*flags &= ~R5_GPU_BO_WC;
	*_bo = bo;
	gBuffers++;
	return R5_CORE_OK;
}


static int
core_bo_map(r5_core_bo* bo, int32_t* _area)
{
	void* address;
	*_area = vm_clone_area(team_get_current_team_id(), "bo", &address,
		B_ANY_ADDRESS, 0, 0, bo->area, true);
	return *_area >= 0 ? R5_CORE_OK : R5_CORE_NO_MEMORY;
}


static void
core_put_page(r5_core_file* file, uint64 page, r5_core_bo* bo)
{
	if (file->page[page] != NULL)
		core_put(file->page[page]);
	if (bo != NULL)
		bo->refs++;
	file->page[page] = bo;
}


static int
core_va_map(r5_core_file* file, const r5_core_mapping* mapping)
{
	CHECK("a whole address", old_fits(mapping->va, mapping->bytes));
	uint64 first = (mapping->va - kVa) / 4096;
	for (uint64 i = first; i < first + mapping->bytes / 4096; i++) {
		CHECK("nothing there yet", file->page[i] == NULL);
		if (mapping->bo == NULL) {
			CHECK("no empty twice", !file->empty[i]);
			file->empty[i] = true;
			continue;
		}
		CHECK("inside", mapping->offset + mapping->bytes <= mapping->bo->bytes);
		core_put_page(file, i, mapping->bo);
		file->empty[i] = false;
	}
	return R5_CORE_OK;
}


static int
core_va_clear(r5_core_file* file, uint64_t va, uint64_t bytes)
{
	uint64 first = (va - kVa) / 4096;
	for (uint64 i = first; i < first + bytes / 4096; i++) {
		core_put_page(file, i, NULL);
		file->empty[i] = false;
	}
	return R5_CORE_OK;
}


static int
core_submit(r5_core_file* file, const r5_core_job* job, r5_core_fence** _fence)
{
	if (job->ring == 1 && gFull)
		return R5_CORE_BUSY;
	// R5's own core still keeps a job that waits, so the ring cannot refuse it.
	bool waits = false;
	for (uint32 i = 0; i < job->wait_count; i++)
		waits |= job->waits[i]->state == R5_CORE_RUNS;
	if (job->ring == 1 && gFails && !waits)
		return R5_CORE_FAILED;
	if (file->lost)
		return R5_CORE_LOST;
	r5_core_fence* fence = new r5_core_fence();
	fence->refs = 2;		/* the shell's and the card's */
	gFences++;
	for (uint32 i = 0; i < job->wait_count; i++) {
		job->waits[i]->refs++;
		fence->waits.push_back(job->waits[i]);
	}
	for (uint32 i = 0; i < job->ib_count; i++) {
		uint64 at = job->ibs[i].gpu_va;
		uint64 last = at + job->ibs[i].dwords * 4ull - 1;
		if (gLists) {
			bool found = false;
			for (uint32 k = 0; k < job->mapping_count; k++) {
				const r5_core_mapping& mapping = job->mappings[k];
				CHECK("in order", k == 0 || job->mappings[k - 1].va
					+ job->mappings[k - 1].bytes <= mapping.va);
				if (at >= mapping.va && at < mapping.va + mapping.bytes)
					found = true;
			}
			CHECK("in the list", found);
			continue;
		}
		CHECK("no list", job->mapping_count == 0);
		for (uint64 page = (at - kVa) / 4096; page <= (last - kVa) / 4096;
				page++) {
			CHECK("the job's memory is there", file->page[page] != NULL);
			file->page[page]->refs++;
			fence->uses.push_back(file->page[page]);
		}
	}
	*_fence = fence;
	return R5_CORE_OK;
}


/* The card ends a job. */
static void
core_finish(r5_core_fence* fence, int state)
{
	CHECK("once", fence->state == R5_CORE_RUNS);
	for (r5_core_fence* wait : fence->waits)
		fence_drop(wait);
	fence->waits.clear();
	for (r5_core_bo* bo : fence->uses)
		core_put(bo);
	fence->uses.clear();
	fence->state = state;
	if (fence->hook != NULL)
		fence->hook(fence->cookie);
	fence_drop(fence);
}


/* Once somebody asked for this one, both are done. */
static r5_core_fence* gAsked;
static r5_core_fence* gWithIt;


static int
core_state(r5_core_fence* fence)
{
	int state = fence->state;
	if (fence == gAsked) {
		gAsked = NULL;
		core_finish(fence, R5_CORE_DONE);
		core_finish(gWithIt, R5_CORE_DONE);
	}
	return state;
}


static int core_usable(r5_core_card*, uint32_t) { return gUsable; }


static void
core_hook(r5_core_fence* fence, void (*hook)(void*), void* cookie)
{
	gHooks++;
	fence->hook = hook;
	fence->cookie = cookie;
	if (fence->state != R5_CORE_RUNS)
		hook(cookie);
}


static void
core_fence_put(r5_core_fence* fence)
{
	fence->hook = NULL;
	fence_drop(fence);
}


// how many calls of core_enter() find no memory
static int gNoRoom;
static int gEntered;


static int
core_enter(r5_core_card*)
{
	gEntered++;
	if (gNoRoom == 0)
		return R5_CORE_OK;
	gNoRoom--;
	return R5_CORE_NO_MEMORY;
}


static r5_core_ops gCoreOps;
static R5Shell::Card* gCard;


static void
new_init(bool lists)
{
	gLists = lists;
	memset(&gCoreOps, 0, sizeof(gCoreOps));
	gCoreOps.name = "made up core";
	gCoreOps.facts = core_facts;
	gCoreOps.lost = core_lost;
	gCoreOps.enter = core_enter;
	gCoreOps.file_open = core_open;
	gCoreOps.file_close = core_close;
	gCoreOps.file_renew = core_renew;
	gCoreOps.team_gone = core_team_gone;
	gCoreOps.bo_create = core_bo_create;
	gCoreOps.bo_put = core_put;
	gCoreOps.bo_map = core_bo_map;
	if (!lists) {
		gCoreOps.va_map = core_va_map;
		gCoreOps.va_clear = core_va_clear;
	}
	gCoreOps.submit = core_submit;
	gCoreOps.ring_usable = core_usable;
	gCoreOps.fence_state = core_state;
	gCoreOps.fence_hook = core_hook;
	gCoreOps.fence_put = core_fence_put;
	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	gCard = new R5Shell::Card(NULL, &gCoreOps, settings);
}


static R5Shell::Job*
new_job(uint64 sched)
{
	for (uint32 i = 0; i < R5Shell::kMaxJobs; i++) {
		if (gCard->fJobs[i].live && gCard->fJobs[i].sched == sched)
			return &gCard->fJobs[i];
	}
	return NULL;
}


/* R5's own core ended this one after 15 seconds in its queue. The shell had
 * already given it to the card. */
static uint64
given_up(const r5_core_fence* fence)
{
	uint64 sched = 0;
	for (uint32 i = 0; i < R5Shell::kMaxJobs; i++) {
		if (gCard->fJobs[i].live && gCard->fJobs[i].fence == fence)
			sched = gCard->fJobs[i].sched;
	}
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (sJobs[i].live && sJobs[i].sched == sched)
			return 0;
	}
	return sched;
}


static void
new_finish(uint64 sched, int state = R5_CORE_DONE)
{
	R5Shell::Job* job = new_job(sched);
	CHECK("the shell has the job", job != NULL);
	if (!job->written) {
		// R5's own core gave it to the card in its last pass.
		gCard->Retire();
		job = new_job(sched);
	}
	CHECK("the core has the job", job != NULL && job->written);
	// A point of a timeline can be reached by another job than the one that
	// the shell told the core to wait for.
	bool timeline = false;
	for (uint32 i = 0; i < job->waitCount; i++)
		timeline |= !job->waits[i].binary;
	for (r5_core_fence* wait : job->fence->waits) {
		if (gComparing && !timeline && wait->state == R5_CORE_RUNS
			&& given_up(wait) != 0)
			new_finish(given_up(wait));
		CHECK("a job starts after what it waits for",
			timeline || wait->state != R5_CORE_RUNS);
	}
	core_finish(job->fence, state);
	// R5's own core does not count the hangs of a program.
	if (gComparing)
		memset(gCard->fHangs, 0, sizeof(gCard->fHangs));
}


static bool
new_queue_waiting()
{
	for (uint32 i = 0; i < R5Shell::kMaxJobs; i++) {
		if (gCard->fJobs[i].live && !gCard->fJobs[i].written)
			return true;
	}
	return false;
}


/* The same jobs wait in the queues of both, and none could go on when another
 * one fails: not for another file, and not after a job of a context that is gone.
 * It may wait for a job that runs. The shell then gives it to the card, and R5's
 * own core also ends that one after 15 seconds. */
static bool
same_queues()
{
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (!sJobs[i].live || sJobs[i].written)
			continue;
		const R5Shell::Job* job = new_job(sJobs[i].sched);
		if (job == NULL || job->written)
			return false;
	}
	for (uint32 i = 0; i < R5Shell::kMaxJobs; i++) {
		const R5Shell::Job& job = gCard->fJobs[i];
		if (!job.live)
			continue;
		for (uint32 k = 0; k < job.signalCount; k++) {
			if (job.signals[k] != NULL && job.signals[k]->owner != job.owner)
				return false;
		}
		if (job.written || job.sched > job.owner->fOldContext)
			continue;
		for (uint32 k = 0; k < R5Shell::kMaxJobs; k++) {
			const R5Shell::Job& next = gCard->fJobs[k];
			if (next.live && !next.written && next.owner == job.owner
				&& next.sched > job.owner->fOldContext)
				return false;
		}
	}
	return true;
}


// #pragma mark - asking both


struct Pair {
	gpu_client*		old;
	R5Shell::File*	neu;
	team_id			team;
	std::map<uint32, uint32>	handles;		/* old: new */
	std::vector<uint32>			olds;
	std::vector<uint64>			sequences;
	area_id			oldPage;
	area_id			newPage;
	uint32			offset;
};

struct Token {
	uint8	old[16];
	uint8	neu[16];
	team_id	team;
};

static std::vector<Pair*> gPairs;
static std::vector<Token> gTokens;

/* How often a call was answered with B_OK, and how often not. */
static int gGood[64];
static int gRefused[64];

/* What the card did while the first of the two waited. */
static std::vector<uint64> gDuring;
static size_t gReplay;
static bool gSecond;
static uint32 gWaitRandom;


/* R5's own core gives a job up when its ring is full for 100 ms. The shell does
 * not while the ring works, so here the ring was never full for so long. */
static void
old_ring_works()
{
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (sJobs[i].live && !sJobs[i].written && sJobs[i].roomSince != 0)
			sJobs[i].roomSince = gHostNow;
	}
}


static void
during_wait(bigtime_t timeout)
{
	gHostNow += timeout < 1000000 ? max_c(timeout, 1) : 1000000;
	gFull = false;
	old_ring_works();
	if (!gSecond) {
		gWaitRandom = gWaitRandom * 1103515245 + 12345;
		uint64 done = old_finish((gWaitRandom >> 8) & 1);
		if (done != 0)
			gDuring.push_back(done);
		old_retire();
		return;
	}
	if (gReplay < gDuring.size())
		new_finish(gDuring[gReplay++]);
	gCard->Retire();
}


static uint32
new_handle(Pair* pair, uint32 handle)
{
	std::map<uint32, uint32>::iterator found = pair->handles.find(handle);
	return found == pair->handles.end() ? handle : found->second;
}


/* The same call to both. "in" is what R5's own core gets, "other" the shell. */
template<typename Type> static status_t
ask(Pair* pair, uint32 op, Type& in, Type& other, const char* name)
{
	tHostTeam = pair->team;
	bool before = pair->neu->fLost;
	bigtime_t start = gHostNow;
	gDuring.clear();
	gReplay = 0;
	gWaitRandom = random_below(1 << 30);
	gHostWait = during_wait;
	gSecond = false;
	status_t status = gpu_control(pair->old, op, &in, sizeof(in));
	bigtime_t end = gHostNow;

	gHostNow = start;
	gSecond = true;
	status_t answer = gCard->Control(pair->neu, op, &other, sizeof(other));
	while (gReplay < gDuring.size())
		new_finish(gDuring[gReplay++]);
	gHostNow = max_c(end, gHostNow);
	// The second time frees what the first one ended.
	for (int i = 0; i < 2; i++) {
		gCard->Retire();
		old_retire();
	}
	// A file that was lost while it waited: R5's own core may still say that
	// the job is done. The shell says what a wait after it would.
	if (status == B_OK && answer == ECANCELED && pair->old->lost
		&& pair->neu->fLost && !before)
		status = answer;
	if (status != answer) {
		dprintf("%s: R5's own core %d, the shell %d; %s\n", name, status,
			answer, gWhat);
	}
	CHECK(name, status == answer);
	(status == B_OK ? gGood : gRefused)[op - R5_GPU_OP_BASE]++;
	return status;
}


template<typename Type> static status_t
ask(Pair* pair, uint32 op, Type& in, const char* name)
{
	Type other = in;
	status_t status = ask(pair, op, in, other, name);
	CHECK(name, memcmp(&in, &other, sizeof(in)) == 0);
	return status;
}


template<typename Type> static Type
make()
{
	Type in;
	memset(&in, 0, sizeof(in));
	in.size = sizeof(in);
	in.version = 1;
	return in;
}


static Pair*
open_pair(team_id team)
{
	Pair* pair = new Pair();
	pair->team = team;
	pair->oldPage = pair->newPage = -1;
	tHostTeam = team;
	void* cookie = NULL;
	status_t status = gpu_open("", 0, &cookie);
	status_t answer = gCard->Open(&pair->neu);
	CHECK("open", status == answer);
	if (status != B_OK) {
		delete pair;
		return NULL;
	}
	pair->old = (gpu_client*)cookie;
	gPairs.push_back(pair);
	return pair;
}


static void
close_pair(size_t index)
{
	Pair* pair = gPairs[index];
	tHostTeam = pair->team;
	gpu_close(pair->old);
	gpu_free(pair->old);
	gCard->Free(pair->neu);
	gPairs.erase(gPairs.begin() + index);
	delete pair;
}


static void
context(Pair* pair)
{
	r5_gpu_ctx in = make<r5_gpu_ctx>();
	// a file that is lost works again without one
	bool destroy = pair->neu->fContexts > 1 || pair->neu->fLost
		|| random_below(4) == 0;
	in.context = destroy ? 1 : 0;
	ask(pair, destroy ? R5_GPU_CTX_DESTROY : R5_GPU_CTX_CREATE, in, "context");
}


static uint32
some_handle(Pair* pair)
{
	if (pair->olds.empty() || random_below(20) == 0)
		return 700;
	return pair->olds[random_below(pair->olds.size())];
}


static uint32
sync_number()
{
	return random_below(30) == 0 ? random_below(140) : 1 + random_below(5);
}


static bool
create(Pair* pair, uint32 pages = 0)
{
	static const uint64 kSizes[] = { 1, 4096, 5000, 16384, 32768, 0, ~0ull - 9 };
	r5_gpu_bo in = make<r5_gpu_bo>();
	in.domain = random_below(20) == 0 ? 7 : R5_GPU_DOMAIN_GTT;
	in.bytes = kSizes[random_below(random_below(10) == 0 ? 7 : 5)];
	in.flags = random_below(2) * R5_GPU_BO_WC;
	if (pages != 0) {
		in.bytes = pages * 4096;
		in.domain = R5_GPU_DOMAIN_GTT;
	}
	r5_gpu_bo other = in;
	if (ask(pair, R5_GPU_BO_CREATE, in, other, "BO_CREATE") != B_OK)
		return false;
	CHECK("the same buffer", in.bytes == other.bytes && in.flags == other.flags
		&& in.area == other.area);
	CHECK("a number that is free", pair->handles.count(in.handle) == 0);
	for (auto& each : pair->handles)
		CHECK("a number that is free here", each.second != other.handle);
	pair->handles[in.handle] = other.handle;
	pair->olds.push_back(in.handle);
	return true;
}


static void
free_bo(Pair* pair)
{
	r5_gpu_bo in = make<r5_gpu_bo>();
	in.handle = some_handle(pair);
	r5_gpu_bo other = in;
	other.handle = new_handle(pair, in.handle);
	if (ask(pair, R5_GPU_BO_FREE, in, other, "BO_FREE") != B_OK)
		return;
	pair->handles.erase(in.handle);
	for (size_t i = 0; i < pair->olds.size(); i++) {
		if (pair->olds[i] == in.handle)
			pair->olds.erase(pair->olds.begin() + i--);
	}
}


static void
map_bo(Pair* pair)
{
	r5_gpu_bo in = make<r5_gpu_bo>();
	in.handle = some_handle(pair);
	r5_gpu_bo other = in;
	other.handle = new_handle(pair, in.handle);
	if (ask(pair, R5_GPU_BO_MAP, in, other, "BO_MAP") != B_OK)
		return;
	area_info info;
	area_info second;
	CHECK("an area of this program", get_area_info(other.area, &second) == B_OK
		&& second.team == pair->team);
	CHECK("the size", get_area_info(in.area, &info) == B_OK
		&& info.size == second.size);
	r5_gpu_bo again = other;
	CHECK("the same area again", gCard->Control(pair->neu, R5_GPU_BO_MAP,
		&again, sizeof(again)) == B_OK && again.area == other.area);
	// a program may take it away itself
	if (random_below(3) == 0) {
		delete_area(in.area);
		delete_area(other.area);
	}
}


static void
address(Pair* pair, uint32 op)
{
	r5_gpu_va in = make<r5_gpu_va>();
	in.context = random_below(40) == 0 ? 2 : 1;
	in.gpu_va = kVa + random_below(48) * 4096;
	in.map_bytes = (1 + random_below(8)) * 4096;
	in.handle = some_handle(pair);
	if (random_below(3) == 0)
		in.bo_offset = random_below(5) * 4096;
	if (random_below(40) == 0)
		in.gpu_va += 8;
	if (random_below(40) == 0)
		in.bo_offset += 8;
	if (random_below(40) == 0)
		in.gpu_va = kVa + kPages * 4096ull - 4096;
	// R5's own core and the shell have 32 of these for each file.
	uint32 empty = 0;
	const gpu_prt* prts = gpu_prt_table(gpu_vm(pair->old));
	for (uint32 i = 0; i < kMaxPrt; i++)
		empty += prts[i].live ? 1 : 0;
	if (!gLists && empty < kMaxPrt - 1 && random_below(5) == 0) {
		in.handle = 0;
		in.flags = random_below(8) == 0 ? 0 : R5_GPU_VA_PRT;
		if (random_below(8) != 0)
			in.bo_offset = 0;
	} else if (random_below(2) == 0)
		in.flags = R5_GPU_VA_READ;
	// often one that is there
	R5Shell::File* file = pair->neu;
	if (file->fMappingCount > 0 && random_below(3) != 0
		&& op != R5_GPU_VA_MAP) {
		const r5_core_mapping& mapping
			= file->fMappings[random_below(file->fMappingCount)];
		in.gpu_va = mapping.va;
		in.map_bytes = mapping.bytes;
		if (op == R5_GPU_VA_UNMAP) {
			in.bo_offset = mapping.offset;
			for (auto& each : pair->handles) {
				if (file->HandleFor(each.second) == mapping.shell)
					in.handle = each.first;
			}
		}
	}
	// A job in a queue looks for its memory when its turn comes, and that can
	// be another moment for the two.
	if (op != R5_GPU_VA_MAP && (gpu_queue_waiting() || new_queue_waiting()))
		return;
	// One that takes the middle out of areas without contents needs more rows.
	if (op == R5_GPU_VA_CLEAR && empty > kMaxPrt / 2) {
		in.context = 1;
		in.handle = 0;
		in.gpu_va = kVa;
		in.map_bytes = 56 * 4096;
	}
	snprintf(gWhat, sizeof(gWhat), "va %lx bytes %lx offset %lx handle %d "
		"flags %d", (long)in.gpu_va, (long)in.map_bytes, (long)in.bo_offset,
		in.handle, in.flags);
	r5_gpu_va other = in;
	other.handle = in.handle == 0 ? 0 : new_handle(pair, in.handle);
	ask(pair, op, in, other, op == R5_GPU_VA_MAP ? "VA_MAP"
		: op == R5_GPU_VA_UNMAP ? "VA_UNMAP"
		: op == R5_GPU_VA_CLEAR ? "VA_CLEAR" : "VA_REPLACE");
}


static void
submit(Pair* pair)
{
	// Not until a queue is full, because one of the two is full first
	// (test_full()).
	uint32 queued = 0;
	uint32 live = 0;
	for (uint32 i = 0; i < kMaxJob; i++) {
		live += sJobs[i].live ? 1 : 0;
		if (sJobs[i].live && !sJobs[i].written && sJobs[i].owner == pair->old)
			queued++;
	}
	if (queued > 10 || live > 25)
		return;
	r5_gpu_ib ibs[10];
	r5_gpu_cs_sync waits[10];
	r5_gpu_cs_sync signals[10];
	memset(ibs, 0, sizeof(ibs));
	memset(waits, 0, sizeof(waits));
	memset(signals, 0, sizeof(signals));
	r5_gpu_cs in = make<r5_gpu_cs>();
	in.version = random_below(50) == 0 ? 1 : R5_GPU_SEQUENCE_VERSION;
	in.context = random_below(50) == 0 ? 0 : 1;
	in.ring = random_below(50) == 0 ? 3 : random_below(2);
	if (in.ring < 2 && r5_ring_jobs(sJobs, kMaxJob, in.ring) + 1
			>= r5_ring_job_limit(in.ring, 1, kMaxJob))
		return;
	in.ib_count = random_below(40) == 0 ? random_below(10) : 1 + random_below(3);
	in.wait_count = random_below(40) == 0 ? 9 : random_below(3);
	in.signal_count = random_below(40) == 0 ? 9 : random_below(3);
	in.ibs = (uint64)(addr_t)ibs;
	in.waits = (uint64)(addr_t)waits;
	in.signals = (uint64)(addr_t)signals;
	if (random_below(80) == 0)
		in.ibs = (uint64)(addr_t)gHostBad;
	R5Shell::File* file = pair->neu;
	for (int i = 0; i < 10; i++) {
		// The memory of a buffer that was freed goes when the jobs before
		// that are done, and that is another moment for the two. So a job
		// takes one that is not, or nothing.
		ibs[i].gpu_va = kVa + (100 + random_below(48)) * 4096;
		ibs[i].dwords = 4 * (1 + random_below(256));
		if (file->fMappingCount > 0 && random_below(50) != 0) {
			const r5_core_mapping& mapping
				= file->fMappings[random_below(file->fMappingCount)];
			bool live = false;
			for (auto& each : pair->handles)
				live |= file->HandleFor(each.second) == mapping.shell;
			if (live) {
				ibs[i].gpu_va = mapping.va
					+ random_below(mapping.bytes / 4096) * 4096;
			}
		}
		if (random_below(60) == 0)
			ibs[i].dwords = random_below(900);
		if (random_below(80) == 0)
			ibs[i].gpu_va += random_below(20);
		ibs[i].flags = random_below(200) == 0;
		waits[i].handle = sync_number();
		waits[i].point = random_below(3) == 0 ? 0 : random_below(60);
		waits[i].flags = random_below(2) * R5_GPU_CS_SYNC_BINARY;
		signals[i].handle = sync_number();
		signals[i].point = random_below(3) == 0 ? 0 : random_below(60);
		signals[i].flags = random_below(2) * R5_GPU_CS_SYNC_BINARY;
	}
	if (ask(pair, R5_GPU_CS_SUBMIT, in, "CS_SUBMIT") == B_OK)
		pair->sequences.push_back(in.sequence);
}


static uint64
some_sequence(Pair* pair)
{
	if (random_below(20) == 0)
		return sHighestSched + random_below(3);
	if (pair->sequences.empty() || random_below(5) == 0)
		return random_below(sHighestSched + 1);
	size_t from = pair->sequences.size() > 6 ? pair->sequences.size() - 6 : 0;
	return pair->sequences[from + random_below(pair->sequences.size() - from)];
}


static uint64
some_timeout()
{
	static const uint64 kTimes[] = { 0, 0, 1, 500, 2000 };
	return kTimes[random_below(5)];
}


static void
fence(Pair* pair)
{
	r5_gpu_fence in = make<r5_gpu_fence>();
	in.version = random_below(50) == 0 ? 1 : R5_GPU_SEQUENCE_VERSION;
	in.sequence = some_sequence(pair);
	in.timeout_us = some_timeout();
	ask(pair, R5_GPU_FENCE_WAIT, in, "FENCE_WAIT");
}


static void
sync_call(Pair* pair, uint32 op, const char* name)
{
	r5_gpu_syncobj in = make<r5_gpu_syncobj>();
	in.handle = op == R5_GPU_SYNCOBJ_CREATE ? 0 : sync_number();
	in.flags = random_below(2) * (op == R5_GPU_SYNCOBJ_CREATE
		? R5_GPU_SYNCOBJ_SIGNALED : R5_GPU_SYNCOBJ_BINARY);
	in.point = random_below(60);
	in.timeout_us = some_timeout();
	ask(pair, op, in, name);
}


static void
wait_list(Pair* pair)
{
	uint32 handles[130];
	uint64 points[130];
	r5_gpu_syncobj_wait in = make<r5_gpu_syncobj_wait>();
	in.count = random_below(30) == 0 ? random_below(130) : 1 + random_below(4);
	in.flags = random_below(16);
	in.handles = (uint64)(addr_t)handles;
	in.points = random_below(5) == 0 ? 0 : (uint64)(addr_t)points;
	in.timeout_us = some_timeout();
	for (int i = 0; i < 130; i++) {
		handles[i] = sync_number();
		points[i] = random_below(60);
	}
	ask(pair, R5_GPU_SYNCOBJ_WAIT_LIST, in, "SYNCOBJ_WAIT_LIST");
}


static void
batch(Pair* pair)
{
	uint32 handles[4];
	uint64 points[4];
	uint64 others[4];
	r5_gpu_syncobj_batch in = make<r5_gpu_syncobj_batch>();
	in.op = 1 + random_below(random_below(10) == 0 ? 4 : 3);
	if (in.op == R5_GPU_SYNCOBJ_OP_RESET && random_below(4) != 0)
		in.op = R5_GPU_SYNCOBJ_OP_QUERY;
	in.flags = random_below(2) * R5_GPU_SYNCOBJ_BINARY;
	in.count = random_below(30) == 0 ? 0 : 1 + random_below(4);
	in.handles = (uint64)(addr_t)handles;
	bool none = random_below(20) == 0;
	in.points = none ? 0 : (uint64)(addr_t)points;
	for (int i = 0; i < 4; i++) {
		handles[i] = sync_number();
		points[i] = others[i] = random_below(60);
	}
	r5_gpu_syncobj_batch other = in;
	other.points = none ? 0 : (uint64)(addr_t)others;
	ask(pair, R5_GPU_SYNCOBJ_BATCH, in, other, "SYNCOBJ_BATCH");
	CHECK("the points", memcmp(points, others, sizeof(points)) == 0);
}


static void
transfer(Pair* pair)
{
	r5_gpu_syncobj_transfer in = make<r5_gpu_syncobj_transfer>();
	in.src_handle = sync_number();
	in.dst_handle = sync_number();
	in.src_point = random_below(2) * random_below(60);
	in.dst_point = random_below(2) * random_below(60);
	in.flags = random_below(50) == 0;
	ask(pair, R5_GPU_SYNCOBJ_TRANSFER, in, "SYNCOBJ_TRANSFER");
}


static void
sync_fence(Pair* pair)
{
	r5_gpu_syncobj_fence in = make<r5_gpu_syncobj_fence>();
	in.handle = sync_number();
	in.op = random_below(30) == 0 ? 5 : R5_GPU_SYNC_FENCE_GET + random_below(2);
	in.point = random_below(2) * random_below(60);
	if (in.op == R5_GPU_SYNC_FENCE_SET)
		in.sequence = some_sequence(pair);
	in.flags = random_below(50) == 0;
	ask(pair, R5_GPU_SYNCOBJ_FENCE, in, "SYNCOBJ_FENCE");
}


static void
export_bo(Pair* pair)
{
	r5_gpu_bo_export in = make<r5_gpu_bo_export>();
	in.handle = some_handle(pair);
	in.target = random_below(20) == 0 ? R5_GPU_SHARE_TEAM
		: R5_GPU_SHARE_COMPOSITOR;
	in.version = random_below(30) == 0 ? 2 : 1;
	r5_gpu_bo_export other = in;
	other.handle = new_handle(pair, in.handle);
	if (ask(pair, R5_GPU_BO_EXPORT, in, other, "BO_EXPORT") != B_OK)
		return;
	CHECK("the exported size", in.bytes == other.bytes);
	Token token;
	memcpy(token.old, in.token, 16);
	memcpy(token.neu, other.token, 16);
	token.team = pair->team;
	gTokens.push_back(token);
}


static void
import_bo(Pair* pair)
{
	if (gTokens.empty())
		return;
	size_t index = random_below(gTokens.size());
	Token token = gTokens[index];
	r5_gpu_bo_import in = make<r5_gpu_bo_import>();
	memcpy(in.token, token.old, 16);
	in.client_team = random_below(10) == 0 ? 99 : token.team;
	r5_gpu_bo_import other = in;
	memcpy(other.token, token.neu, 16);
	uid_t user = tHostUser;
	bool server = random_below(8) != 0;
	tHostUser = server || random_below(2) == 0 ? 0 : 1000;
	tHostArgs = server || tHostUser != 0
		? "/system/servers/app_server --x" : "/bin/test";
	status_t status = ask(pair, R5_GPU_BO_IMPORT, in, other, "BO_IMPORT");
	tHostUser = user;
	tHostArgs = "/bin/test";
	if (status != B_OK)
		return;
	gTokens.erase(gTokens.begin() + index);
	CHECK("the same memory", in.bytes == other.bytes
		&& in.domain == other.domain && in.bo_flags == other.bo_flags);
	pair->handles[in.handle] = other.handle;
	pair->olds.push_back(in.handle);
}


static void
mark_bo(Pair* pair)
{
	r5_gpu_bo_mark in = make<r5_gpu_bo_mark>();
	in.handle = some_handle(pair);
	in.op = random_below(30) == 0 ? 3 : 1 + random_below(2);
	r5_gpu_bo_mark other = in;
	other.handle = new_handle(pair, in.handle);
	ask(pair, R5_GPU_BO_PRESENT_MARK, in, other, "BO_PRESENT_MARK");
	CHECK("the marked job", in.sequence == other.sequence);
}


static void
bo_fence(Pair* pair)
{
	r5_gpu_bo_fence in = make<r5_gpu_bo_fence>();
	in.op = random_below(30) == 0 ? 5
		: R5_GPU_BO_FENCE_SET + random_below(2);
	in.count = in.op == R5_GPU_BO_FENCE_GET && random_below(20) != 0
		? 1 : random_below(R5_GPU_BO_FENCE_HANDLES + 2);
	if (in.op == R5_GPU_BO_FENCE_SET)
		in.sequence = some_sequence(pair);
	else if (random_below(3) == 0)
		in.up_to = some_sequence(pair);
	r5_gpu_bo_fence other = in;
	for (uint32 i = 0; i < R5_GPU_BO_FENCE_HANDLES; i++) {
		in.handles[i] = some_handle(pair);
		other.handles[i] = new_handle(pair, in.handles[i]);
	}
	ask(pair, R5_GPU_BO_FENCE, in, other, "BO_FENCE");
	CHECK("the job of a buffer", in.sequence == other.sequence);
}


static void
fence_page(Pair* pair)
{
	r5_gpu_fence_page_map in = make<r5_gpu_fence_page_map>();
	r5_gpu_fence_page_map other = in;
	if (ask(pair, R5_GPU_FENCE_PAGE, in, other, "FENCE_PAGE") != B_OK)
		return;
	CHECK("the block", in.offset == other.offset
		&& in.generation == other.generation);
	pair->oldPage = in.area;
	pair->newPage = other.area;
	pair->offset = in.offset;
}


/* What both have, when they differ. */
static void
show_state()
{
	if (gCard == NULL)
		return;
	for (uint32 i = 0; i < kMaxJob; i++) {
		const gpu_job& job = sJobs[i];
		if (job.live) {
			fprintf(stderr, "old job %d ring %d written %d count %d waits %d\n",
				(int)job.sched, job.ring, job.written, job.count,
				job.waitCount);
		}
	}
	for (uint32 i = 0; i < R5Shell::kMaxJobs; i++) {
		const R5Shell::Job& job = gCard->fJobs[i];
		if (job.live) {
			fprintf(stderr, "new job %d ring %d written %d count %d waits %d\n",
				(int)job.sched, job.ring, job.written, job.signalCount,
				job.waitCount);
			for (uint32 k = 0; k < job.waitCount && !job.written; k++) {
				fprintf(stderr, "  waits for point %d binary %d of %d\n",
					(int)job.waits[k].point, job.waits[k].binary,
					job.waits[k].sync == NULL ? 0
					: (int)(job.waits[k].sync - job.waits[k].sync->owner->fSyncs)
						+ 1);
			}
		}
	}
	for (Pair* pair : gPairs) {
		fprintf(stderr, "file: lost %d %d, contexts %d %d, retired %d %d, "
			"last %d %d\n", pair->old->lost, pair->neu->fLost,
			(int)pair->old->contexts, (int)pair->neu->fContexts,
			(int)pair->old->retired, (int)pair->neu->fRetired,
			(int)pair->old->lastSequence, (int)pair->neu->fLast);
		for (uint32 i = 0; i < kMaxSync; i++) {
			const gpu_sync& old = pair->old->syncs[i];
			const R5Shell::SyncObject& neu = pair->neu->fSyncs[i];
			if (old.live || neu.live) {
				fprintf(stderr, "  sync %d live %d %d point %d %d submitted "
					"%d %d\n", i + 1, old.live, neu.live, (int)old.point,
					(int)neu.point, (int)old.submitted, (int)neu.submitted);
			}
		}
	}
}


static void
compare_pages()
{
	for (Pair* pair : gPairs) {
		if (pair->oldPage < 0)
			continue;
		area_info info;
		CHECK("the page is there", get_area_info(pair->oldPage, &info) == B_OK);
		const r5_gpu_fence_page* old = (const r5_gpu_fence_page*)
			((uint8*)info.address + pair->offset);
		CHECK("and there", get_area_info(pair->newPage, &info) == B_OK);
		const r5_gpu_fence_page* neu = (const r5_gpu_fence_page*)
			((uint8*)info.address + pair->offset);
		CHECK("nobody writes now", (neu->seq & 1) == 0);
		CHECK("the head of the page", old->magic == neu->magic
			&& old->version == neu->version && old->flags == neu->flags
			&& old->generation == neu->generation
			&& old->slot_count == neu->slot_count);
		CHECK("the last job", old->retired == neu->retired
			&& neu->retired == pair->neu->fRetired);
		for (uint32 i = 0; i < R5_GPU_FENCE_SLOTS; i++) {
			CHECK("a slot of the page", memcmp(&old->slot[i], &neu->slot[i],
				sizeof(old->slot[i])) == 0);
		}
	}
}


static void
counters(Pair* pair)
{
	r5_gpu_counters in = make<r5_gpu_counters>();
	r5_gpu_counters other = in;
	if (ask(pair, R5_GPU_GET_COUNTERS, in, other, "GET_COUNTERS") != B_OK)
		return;
	CHECK("the counts", in.bo_count == other.bo_count
		&& in.bo_count_space == other.bo_count_space
		&& in.trees == other.trees && in.trees_space == other.trees_space);
}


static void
clients(Pair* pair)
{
	r5_gpu_client in = make<r5_gpu_client>();
	in.cookie = random_below(12);
	r5_gpu_client other = in;
	if (ask(pair, R5_GPU_GET_CLIENTS, in, other, "GET_CLIENTS") != B_OK)
		return;
	CHECK("the program", in.team == other.team && in.cookie == other.cookie
		&& in.files == other.files && in.uid == other.uid
		&& in.vram_bytes == other.vram_bytes
		&& in.shared_bytes == other.shared_bytes);
}


static void
card_works()
{
	uint64 done = old_finish(random_below(2));
	if (done != 0)
		new_finish(done);
	if (random_below(2) == 0) {
		old_retire();
		gCard->Retire();
	}
}


static void
finish_all()
{
	for (int i = 0; i < 400; i++) {
		for (uint32 ring = 0; ring < 2; ring++) {
			uint64 done = old_finish(ring);
			if (done != 0)
				new_finish(done);
		}
		gHostNow += 100000;
		old_retire();
		gCard->Retire();
	}
	// what R5's own core gave up before the card had it
	for (uint32 i = 0; i < R5Shell::kMaxJobs; i++) {
		if (gCard->fJobs[i].live && gCard->fJobs[i].written)
			core_finish(gCard->fJobs[i].fence, R5_CORE_DONE);
	}
	gCard->Retire();
	gCard->Retire();
}


static void
random_calls(int steps)
{
	for (; steps > 0; steps--) {
		gStep++;
		gHostNow += random_below(50);
		if (random_below(20) == 0)
			gFull = !gFull;
		// The two may give a job to the card at another moment, so a ring
		// only stops or fails when none waits.
		bool waiting = gpu_queue_waiting() || new_queue_waiting();
		gFails = random_below(300) == 0 && !waiting;
		if (random_below(60) == 0 && (!waiting || !gUsable))
			gUsable = !gUsable;
		if (waiting && random_below(25) == 0 && same_queues()) {
			// some of them wait in vain
			gFull = false;
			old_retire();
			gCard->Retire();
			if (same_queues()) {
				gHostNow += kFreeWaitUs + 1;
				old_ring_works();
				dprintf("the clock jumps\n");
			}
			for (int i = 0; i < 2; i++) {
				old_retire();
				gCard->Retire();
			}
		}
		if (gPairs.size() < 2 || (gPairs.size() < 6 && random_below(80) == 0)) {
			Pair* pair = open_pair(3 + random_below(3));
			r5_gpu_ctx in = make<r5_gpu_ctx>();
			ask(pair, R5_GPU_CTX_CREATE, in, "a context");
			for (int i = 0; i < 4; i++)
				create(pair);
			continue;
		}
		if (random_below(100) == 0 && !waiting) {
			close_pair(random_below(gPairs.size()));
			continue;
		}
		Pair* pair = gPairs[random_below(gPairs.size())];
		if ((pair->neu->fLost || pair->neu->fContexts == 0)
			&& random_below(4) == 0)
			context(pair);
		switch (random_below(40)) {
			case 0:
				context(pair);
				break;
			case 1:
			case 2:
				if (pair->olds.size() < 12)
					create(pair);
				break;
			case 3:
				free_bo(pair);
				break;
			case 4:
				map_bo(pair);
				break;
			case 5:
			case 6:
			case 7:
				address(pair, R5_GPU_VA_MAP);
				break;
			case 8:
				address(pair, R5_GPU_VA_UNMAP);
				break;
			case 9:
				address(pair, R5_GPU_VA_REPLACE);
				break;
			case 10:
				address(pair, R5_GPU_VA_CLEAR);
				break;
			case 11:
			case 12:
			case 13:
			case 14:
			case 15:
			case 16:
			case 17:
				submit(pair);
				break;
			case 18:
				fence(pair);
				break;
			case 19:
			case 20:
				sync_call(pair, R5_GPU_SYNCOBJ_CREATE, "SYNCOBJ_CREATE");
				break;
			case 21:
				// R5's own core loses a file that destroys what a job in a
				// queue waits for; the shell does not (test_destroyed()).
				if (random_below(2) == 0 && !gpu_queue_waiting()
					&& !new_queue_waiting())
					sync_call(pair, R5_GPU_SYNCOBJ_DESTROY, "SYNCOBJ_DESTROY");
				break;
			case 22:
				sync_call(pair, R5_GPU_SYNCOBJ_WAIT, "SYNCOBJ_WAIT");
				break;
			case 23:
				sync_call(pair, R5_GPU_SYNCOBJ_SIGNAL, "SYNCOBJ_SIGNAL");
				break;
			case 24:
				sync_call(pair, random_below(4) == 0 ? R5_GPU_SYNCOBJ_RESET
					: R5_GPU_SYNCOBJ_QUERY, "SYNCOBJ_QUERY");
				break;
			case 25:
				wait_list(pair);
				break;
			case 26:
				batch(pair);
				break;
			case 27:
				transfer(pair);
				break;
			case 28:
				sync_fence(pair);
				break;
			case 29:
				export_bo(pair);
				break;
			case 30:
				import_bo(pair);
				break;
			case 31:
				mark_bo(pair);
				break;
			case 32:
				bo_fence(pair);
				break;
			case 33:
				fence_page(pair);
				break;
			case 34:
				counters(pair);
				clients(pair);
				break;
			default:
				card_works();
				break;
		}
		if (random_below(8) == 0) {
			old_retire();
			gCard->Retire();
			compare_pages();
		}
	}
}


static void
close_all()
{
	gUsable = true;
	gFull = false;
	gFails = false;
	finish_all();
	while (!gPairs.empty())
		close_pair(0);
	gHostNow += 6000000;
	finish_all();
	gTokens.clear();
	CHECK("no job left", gFences == 0);
	CHECK("no buffer left", gBuffers == 0 && gCard->fMemories == 0
		&& gCard->fHandles == 0);
	CHECK("no memory counted", gCard->fUsed[1] == 0 && gCard->fUsed[2] == 0);
	CHECK("no file left", gCoreFiles == 0);
}


/* Every call that the random part makes must have worked, and must have been
 * refused; otherwise that part says nothing. */
static void
check_counts()
{
	for (uint32 i = 0; i < 64; i++) {
		if (gGood[i] + gRefused[i] == 0)
			continue;
		uint32 op = R5_GPU_OP_BASE + i;
		dprintf("call %d: %d good, %d refused\n", i, gGood[i], gRefused[i]);
		CHECK("worked", gGood[i] > 10);
		CHECK("was refused, too", gRefused[i] > 0
			|| op == R5_GPU_GET_COUNTERS || op == R5_GPU_CTX_CREATE
			|| op == R5_GPU_SYNCOBJ_CREATE || op == R5_GPU_FENCE_PAGE);
	}
}


// #pragma mark - one thing at a time


/* A buffer that no program could give, one that is too short, a size that is
 * not the call's, and memory it may only read. */
static void
test_copies()
{
	static const uint32 kOps[] = { R5_GPU_CTX_CREATE, R5_GPU_CTX_DESTROY,
		R5_GPU_BO_CREATE, R5_GPU_BO_FREE, R5_GPU_BO_MAP, R5_GPU_VA_MAP,
		R5_GPU_VA_UNMAP, R5_GPU_VA_REPLACE, R5_GPU_VA_CLEAR, R5_GPU_CS_SUBMIT,
		R5_GPU_FENCE_WAIT, R5_GPU_SYNCOBJ_CREATE, R5_GPU_SYNCOBJ_DESTROY,
		R5_GPU_SYNCOBJ_WAIT, R5_GPU_SYNCOBJ_SIGNAL, R5_GPU_SYNCOBJ_RESET,
		R5_GPU_SYNCOBJ_QUERY, R5_GPU_SYNCOBJ_WAIT_LIST,
		R5_GPU_SYNCOBJ_TRANSFER, R5_GPU_SYNCOBJ_BATCH, R5_GPU_SYNCOBJ_FENCE,
		R5_GPU_BO_EXPORT, R5_GPU_BO_IMPORT, R5_GPU_BO_PRESENT_MARK,
		R5_GPU_BO_FENCE, R5_GPU_FENCE_PAGE, R5_GPU_GET_COUNTERS,
		R5_GPU_RING_FILL, R5_GPU_IH_COUNTS, R5_GPU_GET_SENSORS,
		R5_GPU_GET_ACTIVITY, R5_GPU_GET_CLIENTS, R5_GPU_OP_BASE + 60 };
	Pair* pair = open_pair(3);
	uint32 buffer[256];
	for (uint32 op : kOps) {
		snprintf(gWhat, sizeof(gWhat), "op %d", op - R5_GPU_OP_BASE);
		dprintf("%s\n", gWhat);
		CHECK("no buffer", gpu_control(pair->old, op, NULL, 0)
			== gCard->Control(pair->neu, op, NULL, 0));
		CHECK("a bad buffer", gpu_control(pair->old, op, gHostBad, 1024)
			== gCard->Control(pair->neu, op, gHostBad, 1024));
		for (uint32 size = 0; size < 200; size += 4) {
			for (uint32 length = 0; length < 1024; length += 512) {
				memset(buffer, 0, sizeof(buffer));
				buffer[0] = size;
				// not its real size, so nothing happens
				if (gCard->Control(pair->neu, op, buffer, length) == B_OK)
					break;
				memset(buffer, 0, sizeof(buffer));
				buffer[0] = size;
				status_t answer = gCard->Control(pair->neu, op, buffer, length);
				memset(buffer, 0, sizeof(buffer));
				buffer[0] = size;
				CHECK("another size", gpu_control(pair->old, op, buffer, length)
					== answer || op == R5_GPU_GET_CLIENTS);
			}
		}
	}
	close_all();

	// The answer cannot be written: nothing may stay behind.
	pair = open_pair(3);
	r5_gpu_bo* bo = (r5_gpu_bo*)gHostReadOnly;
	*bo = make<r5_gpu_bo>();
	bo->domain = R5_GPU_DOMAIN_GTT;
	bo->bytes = 4096;
	tHostTeam = 3;
	CHECK("BO_CREATE", gCard->Control(pair->neu, R5_GPU_BO_CREATE, bo,
		sizeof(*bo)) == B_BAD_ADDRESS && gBuffers == 0
		&& pair->neu->fHandleCount == 0);
	*(r5_gpu_syncobj*)gHostReadOnly = make<r5_gpu_syncobj>();
	CHECK("SYNCOBJ_CREATE", gCard->Control(pair->neu, R5_GPU_SYNCOBJ_CREATE,
		gHostReadOnly, sizeof(r5_gpu_syncobj)) == B_BAD_ADDRESS
		&& !pair->neu->fSyncs[0].live);
	*(r5_gpu_ctx*)gHostReadOnly = make<r5_gpu_ctx>();
	CHECK("CTX_CREATE", gCard->Control(pair->neu, R5_GPU_CTX_CREATE,
		gHostReadOnly, sizeof(r5_gpu_ctx)) == B_BAD_ADDRESS
		&& pair->neu->fContexts == 0);
	CHECK("a buffer", create(pair, 1));
	r5_gpu_bo_export* share = (r5_gpu_bo_export*)gHostReadOnly;
	*share = make<r5_gpu_bo_export>();
	share->handle = pair->handles.begin()->second;
	share->target = R5_GPU_SHARE_COMPOSITOR;
	CHECK("BO_EXPORT", gCard->Control(pair->neu, R5_GPU_BO_EXPORT, share,
		sizeof(*share)) == B_BAD_ADDRESS && gCard->fAllMemory->refs == 1);
	close_all();
}


/* What GET_INFO says for each length of the buffer. */
static void
test_info()
{
	tHostTeam = 3;
	R5Shell::File* file = NULL;
	CHECK("open", gCard->Open(&file) == B_OK);
	uint8 buffer[sizeof(r5_gpu_info) + 4 + sizeof(r5_gpu_engine_table) + 8];
	const size_t all = sizeof(buffer) - 8;
	for (size_t length = 0; length <= sizeof(buffer); length++) {
		memset(buffer, 0, sizeof(buffer));
		memset(buffer + length, 0xaa, sizeof(buffer) - length);
		status_t status = gCard->Control(file, R5_GPU_GET_INFO, buffer, length);
		CHECK("GET_INFO", status == (length < 8 ? B_BAD_VALUE : B_OK));
		for (size_t i = length; i < sizeof(buffer); i++)
			CHECK("not beyond the end", buffer[i] == 0xaa);
		if (length < sizeof(r5_gpu_info))
			continue;
		const r5_gpu_info& info = *(r5_gpu_info*)buffer;
		CHECK("the card", info.vendor == 0x1234 && info.device == 0x5678
			&& info.size == sizeof(info) && info.version == 1
			&& info.capabilities == R5_GPU_CAP_RENDER
			&& info.gtt_bytes == R5Shell::system_memory() / 4);
		const char* block = (char*)buffer + sizeof(info);
		CHECK("the vendor's block", (memcmp(block, "abc", 4) == 0)
			== (length >= sizeof(info) + 4));
		r5_gpu_engine_table table;
		memcpy(&table, block + 4, sizeof(table));
		CHECK("the rings", length < all || (table.ring_count == 2
			&& table.ring[1].ring == 1
			&& table.ring[1].flags == R5_GPU_RING_USABLE));
	}
	// Linux's calls (its header drm.h: 'd', 256 numbers) in all their forms
	for (uint32 form = 0; form < 4; form++) {
		for (uint32 op = 0; op < 256; op++) {
			uint32 number = form << 30 | 64 << 16 | 'd' << 8 | op;
			memset(buffer, 0, sizeof(buffer));
			CHECK("a call of Linux", gCard->Control(file, number, buffer, 64)
				== B_UNSUPPORTED);
		}
	}
	*(uint32*)buffer = sizeof(buffer) + 1;
	CHECK("more than there is", gCard->Control(file, R5_GPU_GET_INFO, buffer,
		sizeof(buffer)) == B_BAD_VALUE);
	gCard->fSettings.render = false;
	r5_gpu_ctx context = make<r5_gpu_ctx>();
	CHECK("not for programs", gCard->Control(file, R5_GPU_CTX_CREATE, &context,
		sizeof(context)) == B_NOT_ALLOWED);
	gCard->fSettings.render = true;
	static const uint32 kOps[] = { R5_GPU_SCANOUT_BO, R5_GPU_SELFTEST,
		R5_GPU_STAGE_P, R5_GPU_STAGE_R1, R5_GPU_DEBUG_SWITCH, R5_GPU_LOG_REGS };
	for (uint32 op : kOps) {
		CHECK("not for this card", gCard->Control(file, op, &context,
			sizeof(context)) == B_NOT_SUPPORTED);
	}
	gCard->Free(file);
}


static status_t
call(R5Shell::File* file, uint32 op, void* in, size_t bytes)
{
	return gCard->Control(file, op, in, bytes);
}


/* A file of the shell with a context, a buffer at kVa and two objects. */
static R5Shell::File*
simple_file(team_id team)
{
	tHostTeam = team;
	R5Shell::File* file = NULL;
	CHECK("open", gCard->Open(&file) == B_OK);
	r5_gpu_ctx context = make<r5_gpu_ctx>();
	CHECK("context", call(file, R5_GPU_CTX_CREATE, &context, sizeof(context))
		== B_OK);
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = 4096;
	CHECK("buffer", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK
		&& bo.handle == 1);
	r5_gpu_va va = make<r5_gpu_va>();
	va.context = 1;
	va.handle = 1;
	va.gpu_va = kVa;
	va.map_bytes = 4096;
	CHECK("address", call(file, R5_GPU_VA_MAP, &va, sizeof(va)) == B_OK);
	for (uint32 i = 1; i <= 2; i++) {
		r5_gpu_syncobj sync = make<r5_gpu_syncobj>();
		CHECK("object", call(file, R5_GPU_SYNCOBJ_CREATE, &sync, sizeof(sync))
			== B_OK && sync.handle == i);
	}
	return file;
}


static R5Shell::File*
desktop_file(team_id team)
{
	tHostUser = 0;
	tHostArgs = "/system/servers/app_server --x";
	R5Shell::File* file = simple_file(team);
	tHostArgs = "/bin/test";
	tHostUser = 1000;
	return file;
}


/* "wait" and "signal" are points of object 1 and 2; 0 is none. */
/* For the wait of simple_submit(): the last job of object 1. */
static const uint64 kLast = ~0ull;


static status_t
simple_submit(R5Shell::File* file, uint32 ring, uint64 wait, uint64 signal,
	uint64* _sequence = NULL)
{
	r5_gpu_ib ib;
	memset(&ib, 0, sizeof(ib));
	ib.gpu_va = kVa;
	ib.dwords = 16;
	r5_gpu_cs_sync waits;
	r5_gpu_cs_sync signals;
	memset(&waits, 0, sizeof(waits));
	memset(&signals, 0, sizeof(signals));
	waits.handle = 1;
	waits.point = wait != kLast ? wait : 0;
	signals.handle = 2;
	signals.point = signal;
	r5_gpu_cs cs = make<r5_gpu_cs>();
	cs.version = R5_GPU_SEQUENCE_VERSION;
	cs.context = 1;
	cs.ring = ring;
	cs.ib_count = 1;
	cs.ibs = (uint64)(addr_t)&ib;
	cs.wait_count = wait != 0;
	cs.waits = (uint64)(addr_t)&waits;
	cs.signal_count = signal != 0;
	cs.signals = (uint64)(addr_t)&signals;
	status_t status = call(file, R5_GPU_CS_SUBMIT, &cs, sizeof(cs));
	if (_sequence != NULL)
		*_sequence = cs.sequence;
	return status;
}


static status_t
simple_sync(R5Shell::File* file, uint32 op, uint32 handle, uint64 point,
	uint64 timeout = 0)
{
	r5_gpu_syncobj in = make<r5_gpu_syncobj>();
	in.handle = handle;
	in.point = point;
	in.timeout_us = timeout;
	return call(file, op, &in, sizeof(in));
}


static status_t
simple_wait(R5Shell::File* file, uint64 sequence, uint64 timeout = 0)
{
	r5_gpu_fence in = make<r5_gpu_fence>();
	in.version = R5_GPU_SEQUENCE_VERSION;
	in.sequence = sequence;
	in.timeout_us = timeout;
	return call(file, R5_GPU_FENCE_WAIT, &in, sizeof(in));
}


static status_t
simple_context(R5Shell::File* file, uint32 op)
{
	r5_gpu_ctx in = make<r5_gpu_ctx>();
	in.context = 1;
	return call(file, op, &in, sizeof(in));
}


/* This object follows a job, as a binary one. */
static status_t
simple_follow(R5Shell::File* file, uint32 handle, uint64 sequence)
{
	r5_gpu_syncobj_fence in = make<r5_gpu_syncobj_fence>();
	in.op = R5_GPU_SYNC_FENCE_SET;
	in.handle = handle;
	in.sequence = sequence;
	return call(file, R5_GPU_SYNCOBJ_FENCE, &in, sizeof(in));
}


/* The job that a point of object 2 waits for. */
static status_t
simple_fence(R5Shell::File* file, uint64 point, uint64* _sequence)
{
	r5_gpu_syncobj_fence in = make<r5_gpu_syncobj_fence>();
	in.op = R5_GPU_SYNC_FENCE_GET;
	in.handle = 2;
	in.point = point;
	in.sequence = ~0ull;
	status_t status = call(file, R5_GPU_SYNCOBJ_FENCE, &in, sizeof(in));
	*_sequence = in.sequence;
	return status;
}


static uint32
caps(R5Shell::File* file)
{
	r5_gpu_info info;
	memset(&info, 0, sizeof(info));
	CHECK("GET_INFO", call(file, R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	return info.capabilities;
}


static uint32
live_jobs(bool written)
{
	uint32 count = 0;
	for (uint32 i = 0; i < R5Shell::kMaxJobs; i++) {
		if (gCard->fJobs[i].live && gCard->fJobs[i].written == written)
			count++;
	}
	return count;
}


static void
pass_time(bigtime_t timeout)
{
	gHostNow += timeout < 1000000 ? max_c(timeout, 1) : 1000000;
	gCard->Retire();
}


static void
finish(uint64 sequence)
{
	new_finish(sequence);
	gCard->Retire();
}


/* A program may destroy an object as soon as it gave the jobs. */
static void
test_destroyed()
{
	gHostWait = pass_time;
	R5Shell::File* file = simple_file(3);
	uint64 first;
	uint64 second;
	gFull = true;
	CHECK("signals 5", simple_submit(file, 1, 0, 5, &first) == B_OK);
	// 2 is what the first signals, so exchange them
	r5_gpu_syncobj_transfer in = make<r5_gpu_syncobj_transfer>();
	in.src_handle = 2;
	in.dst_handle = 1;
	in.src_point = 5;
	in.dst_point = 5;
	CHECK("1 follows 2", call(file, R5_GPU_SYNCOBJ_TRANSFER, &in, sizeof(in))
		== B_OK);
	CHECK("waits for 5", simple_submit(file, 0, 5, 0, &second) == B_OK);
	CHECK("both wait", live_jobs(false) == 2);
	CHECK("gone", simple_sync(file, R5_GPU_SYNCOBJ_DESTROY, 1, 0) == B_OK);
	gCard->Retire();
	CHECK("still", live_jobs(false) == 2 && !file->fLost);
	gFull = false;
	gCard->Retire();
	CHECK("both run", live_jobs(true) == 2);
	CHECK("in order", new_job(second)->fence->waits.size() == 1
		&& new_job(second)->fence->waits[0] == new_job(first)->fence);
	new_finish(first);
	new_finish(second);
	gCard->Retire();
	CHECK("done", simple_wait(file, second) == B_OK && !file->fLost);

	// and one that nobody can signal any more
	CHECK("in vain", simple_sync(file, R5_GPU_SYNCOBJ_CREATE, 0, 0) == B_OK
		&& simple_submit(file, 0, 9, 0, &second) == B_OK);
	CHECK("it waits", live_jobs(false) == 1);
	CHECK("gone, too", simple_sync(file, R5_GPU_SYNCOBJ_DESTROY, 1, 0) == B_OK);
	gCard->Retire();
	CHECK("lost", file->fLost && live_jobs(false) == 0
		&& simple_wait(file, second) == ECANCELED);
	gCard->Free(file);
}


static uint64
simple_mark(R5Shell::File* file, uint32 op)
{
	r5_gpu_bo_mark in = make<r5_gpu_bo_mark>();
	in.handle = 1;
	in.op = op;
	CHECK("mark", call(file, R5_GPU_BO_PRESENT_MARK, &in, sizeof(in)) == B_OK);
	return in.sequence;
}


/* A picture is shown when its job on ring 0 is done, also while the video ring
 * works on a later one. */
static void
test_mark()
{
	gHostWait = pass_time;
	R5Shell::File* file = simple_file(3);
	uint64 video;
	uint64 copy;
	CHECK("only video", simple_submit(file, 1, 0, 5, &video) == B_OK);
	CHECK("no mark", simple_mark(file, R5_GPU_MARK_SET) == 0);
	new_finish(video);
	gCard->Retire();
	CHECK("copy", simple_submit(file, 0, 0, 6, &copy) == B_OK
		&& simple_submit(file, 1, 0, 7, &video) == B_OK && video > copy);
	CHECK("the copy", simple_mark(file, R5_GPU_MARK_SET) == copy);
	new_finish(copy);
	gCard->Retire();
	CHECK("still the copy", simple_mark(file, R5_GPU_MARK_GET) == copy
		&& simple_wait(file, copy) == B_OK && simple_wait(file, video) != B_OK);
	new_finish(video);
	gCard->Retire();
	CHECK("both", simple_wait(file, video) == B_OK);
	gCard->Free(file);
}


/* Two jobs end while the shell looks for jobs that are done, the first one just
 * after the shell looked at it. The program may go on when the second one is done,
 * so the first may not come later. */
static void
test_both()
{
	gHostWait = pass_time;
	R5Shell::File* file = simple_file(3);
	uint64 first;
	uint64 second;
	CHECK("two", simple_submit(file, 0, 0, 5, &first) == B_OK
		&& simple_submit(file, 1, 0, 6, &second) == B_OK
		&& new_job(first) < new_job(second));
	gWithIt = new_job(second)->fence;
	gAsked = new_job(first)->fence;
	gCard->Retire();
	CHECK("both", gAsked == NULL && live_jobs(true) == 0 && file->fSyncs[1].point == 6
		&& file->fRetired == second);
	CHECK("reset", simple_sync(file, R5_GPU_SYNCOBJ_RESET, 2, 0) == B_OK);
	gCard->Retire();
	CHECK("nothing comes later", file->fSyncs[1].point == 0);
	gCard->Free(file);
}


/* A program ends that fills the ring, and another one waited for its place. */
static R5Shell::File* gInTheWay;


static void
make_place(bigtime_t timeout)
{
	pass_time(timeout);
	if (gInTheWay != NULL)
		gCard->Free(gInTheWay);
	gInTheWay = NULL;
}


static void
test_place()
{
	gHostWait = make_place;
	gInTheWay = simple_file(3);
	for (uint32 i = 0; i < R5_RING_JOBS; i++)
		CHECK("fits", simple_submit(gInTheWay, 1, 9, 0) == B_OK);
	R5Shell::File* file = simple_file(4);
	r5_gpu_fence_page_map map = make<r5_gpu_fence_page_map>();
	CHECK("page", call(file, R5_GPU_FENCE_PAGE, &map, sizeof(map)) == B_OK);
	area_info info;
	CHECK("it is there", get_area_info(map.area, &info) == B_OK);
	const r5_gpu_fence_page* page = (const r5_gpu_fence_page*)
		((uint8*)info.address + map.offset);
	uint64 job;
	CHECK("after the other", simple_submit(file, 1, 0, 7, &job) == B_OK
		&& gInTheWay == NULL);
	CHECK("the page says it", page->slot[1].submitted == 7
		&& (page->slot[1].flags & R5_GPU_FENCE_SLOT_PENDING) != 0);
	finish(job);
	gCard->Free(file);
	host_team_ends(4);
	gHostTeamGone[4] = false;
	tHostTeam = 3;
}


static R5Shell::File* gChanged;
static bool gRenews;


/* While a submit waits for its place, another thread destroys the context. */
static void
context_goes(bigtime_t timeout)
{
	if (gChanged != NULL) {
		simple_context(gChanged, R5_GPU_CTX_DESTROY);
		if (gRenews)
			simple_context(gChanged, R5_GPU_CTX_CREATE);
	}
	gChanged = NULL;
	make_place(timeout);
}


/* The job was for the context that went, so it is refused. */
static void
test_context_in_wait()
{
	gHostWait = context_goes;
	for (int renews = 0; renews < 2; renews++) {
		gInTheWay = simple_file(3);
		for (uint32 i = 0; i < R5_RING_JOBS; i++)
			CHECK("fits", simple_submit(gInTheWay, 1, 9, 0) == B_OK);
		R5Shell::File* file = simple_file(4);
		gRenews = renews != 0;
		gChanged = file;
		CHECK("refused", simple_submit(file, 1, 0, 7) == B_BAD_VALUE
			&& gInTheWay == NULL && gChanged == NULL && file->fLast == 0);
		if (renews == 0)
			CHECK("a new one", simple_context(file, R5_GPU_CTX_CREATE) == B_OK);
		uint64 job;
		CHECK("works", simple_submit(file, 1, 0, 7, &job) == B_OK);
		finish(job);
		gCard->Free(file);
	}
	host_team_ends(4);
	gHostTeamGone[4] = false;
	tHostTeam = 3;
}


/* The queue of a file holds 16 jobs of a ring; after that CS_SUBMIT waits. */
static void
test_full()
{
	gHostWait = pass_time;
	R5Shell::File* file = simple_file(3);
	gFull = true;
	for (uint32 i = 0; i < R5Shell::kMaxQueued; i++)
		CHECK("fits", simple_submit(file, 0, 9, 0) == B_OK);
	bigtime_t start = gHostNow;
	// The limit of a wait ends them all before the one of a place does.
	CHECK("the 17th", simple_submit(file, 0, 9, 0) == ECANCELED);
	CHECK("waited", gHostNow - start >= 14000000 && file->fLost
		&& live_jobs(false) == 0);
	r5_gpu_ctx context = make<r5_gpu_ctx>();
	CHECK("no new context", call(file, R5_GPU_CTX_CREATE, &context,
		sizeof(context)) == ECANCELED);
	context.context = 1;
	CHECK("the old one goes", call(file, R5_GPU_CTX_DESTROY, &context,
		sizeof(context)) == B_OK && !file->fLost);
	CHECK("a new one", call(file, R5_GPU_CTX_CREATE, &context, sizeof(context))
		== B_OK);

	// A full ring is no fault as long as it works.
	uint64 runs;
	gFull = false;
	CHECK("a long one", simple_submit(file, 1, 0, 0, &runs) == B_OK);
	gFull = true;
	CHECK("no room", simple_submit(file, 1, 0, 3) == B_OK
		&& live_jobs(false) == 1);
	for (int i = 0; i < 10; i++) {
		gHostNow += R5Shell::kRoomWait;
		gCard->Retire();
	}
	CHECK("it waits", live_jobs(false) == 1 && !file->fLost);
	gFull = false;
	uint64 last = file->fLast;
	finish(runs);
	CHECK("its turn", live_jobs(true) == 1);
	finish(last);
	gFull = true;

	// a ring that does nothing and has no room for too long
	CHECK("no room", simple_submit(file, 1, 0, 3) == B_OK
		&& live_jobs(false) == 1);
	CHECK("asks again soon", gCard->Retire() == 2000);
	gHostNow += R5Shell::kRoomWait - 1;
	gCard->Retire();
	CHECK("not yet", live_jobs(false) == 1);
	gHostNow += 1;
	gCard->Retire();
	CHECK("lost", live_jobs(false) == 0 && file->fLost && !file->fGuilty);
	CHECK("its point is there", file->fSyncs[1].point == 3);
	CHECK("a wait says it", simple_sync(file, R5_GPU_SYNCOBJ_WAIT, 2, 3)
		== ECANCELED);
	gFull = false;
	gCard->Free(file);
}


/* What waits in the queues of programs, and what runs for them, leaves places for
 * app_server. One program cannot have all the places of the others. */
static void
test_desktop_places()
{
	gHostWait = pass_time;
	std::vector<R5Shell::File*> files;
	uint32 count = 0;
	// two programs with two files each, whose jobs wait for a point that is not there
	for (int i = 0; i < 4; i++) {
		files.push_back(simple_file(3 + i / 2));
		for (uint32 k = 0; k < R5Shell::kMaxQueued; k++)
			count += simple_submit(files[i], 0, 9, 0) == B_OK ? 1 : 0;
	}
	CHECK("all places of programs", count == R5Shell::kProgramJobs
		&& live_jobs(false) == count);
	R5Shell::File* server = desktop_file(7);
	bigtime_t start = gHostNow;
	uint64 jobs[R5Shell::kDesktopJobs];
	for (uint32 i = 0; i < R5Shell::kDesktopJobs; i++) {
		CHECK("app_server has places", simple_submit(server, 0, 0, 0, &jobs[i])
			== B_OK);
	}
	CHECK("at once", gHostNow == start && live_jobs(true) == R5Shell::kDesktopJobs);
	for (uint32 i = 0; i < R5Shell::kDesktopJobs; i++)
		finish(jobs[i]);
	gCard->Free(server);
	for (R5Shell::File* file : files)
		gCard->Free(file);
	files.clear();

	// a third file of one program finds no place, another program does
	for (int i = 0; i < 3; i++)
		files.push_back(simple_file(3));
	for (uint32 i = 0; i < R5Shell::kMaxTeamQueued; i++) {
		CHECK("a place", simple_submit(files[i / R5Shell::kMaxQueued], 0, 9, 0)
			== B_OK);
	}
	R5Shell::File* other = simple_file(4);
	start = gHostNow;
	CHECK("another program", simple_submit(other, 0, 0, 0, &jobs[0]) == B_OK
		&& gHostNow == start);
	finish(jobs[0]);
	CHECK("its third file waits", simple_submit(files[2], 0, 0, 0, &jobs[0]) == B_OK
		&& gHostNow > start && files[0]->fLost && !files[2]->fLost);
	finish(jobs[0]);
	gCard->Free(other);
	for (R5Shell::File* file : files)
		gCard->Free(file);
}


/* A program whose jobs keep hanging gets no new context for some time, also not
 * with another file. */
static void
test_hangs_often()
{
	gHostWait = pass_time;
	memset(gCard->fHangs, 0, sizeof(gCard->fHangs));
	R5Shell::File* server = desktop_file(7);
	uint64 job;
	uint64 next;
	for (uint32 i = 0; i < R5Shell::kMaxHangs; i++) {
		R5Shell::File* file = simple_file(3);
		CHECK("two jobs", simple_submit(file, 0, 0, 0, &job) == B_OK
			&& simple_submit(file, 0, 0, 0, &next) == B_OK);
		new_finish(job, R5_CORE_GUILTY);
		new_finish(next, R5_CORE_GUILTY);
		gCard->Retire();
		CHECK("one hang", file->fGuilty
			&& gCard->_HangsTooOften(3) == (i + 1 == R5Shell::kMaxHangs));
		gCard->Free(file);
		CHECK("app_server's", simple_submit(server, 0, 0, 0, &job) == B_OK);
		new_finish(job, R5_CORE_GUILTY);
		gCard->Retire();
		CHECK("goes on", simple_context(server, R5_GPU_CTX_DESTROY) == B_OK
			&& simple_context(server, R5_GPU_CTX_CREATE) == B_OK);
	}
	R5Shell::File* other = simple_file(4);
	CHECK("another program", other->fContexts == 1);
	// simple_file() makes a context, so this one comes from there
	tHostTeam = 4;
	R5Shell::File* file = simple_file(4);
	tHostTeam = 3;
	file->fTeam = 3;
	CHECK("not a new one", simple_context(file, R5_GPU_CTX_CREATE) == ECANCELED);
	gHostNow += R5Shell::kHangTime;
	CHECK("later", simple_context(file, R5_GPU_CTX_CREATE) == B_OK);
	file->fTeam = 4;

	// a program that ends while its job runs
	memset(gCard->fHangs, 0, sizeof(gCard->fHangs));
	CHECK("runs", simple_submit(other, 0, 0, 0, &job) == B_OK);
	r5_core_fence* fence = new_job(job)->fence;
	gCard->Free(other);
	core_finish(fence, R5_CORE_GUILTY);
	gCard->Retire();
	CHECK("is no hang", gCard->fHangs[0].count == 0);
	gCard->Free(file);
	gCard->Free(server);
}


/* A program gives its file to one child after the other. */
static void
test_children()
{
	R5Shell::File* file = simple_file(3);
	const int gone = gTeamsGone;
	for (int i = 0; i < 20; i++) {
		tHostTeam = 60 + i;
		r5_gpu_info info = make<r5_gpu_info>();
		CHECK("a child", call(file, R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
		tHostTeam = 3;
		host_team_ends(60 + i);
	}
	uint32 uses = 0;
	for (R5Shell::TeamUse* use = gCard->fTeamUses; use != NULL; use = use->next)
		uses += use->file == file ? 1 : 0;
	CHECK("the last one and its own", uses == 2 && gTeamsGone == gone + 19);
	gCard->Free(file);
	for (int i = 0; i < 20; i++)
		gHostTeamGone[60 + i] = false;
}


/* The core ended a job without a result. */
static void
test_hang()
{
	gHostWait = pass_time;
	R5Shell::File* guilty = simple_file(3);
	R5Shell::File* other = simple_file(4);
	R5Shell::File* idle = simple_file(5);
	uint64 first;
	uint64 second;
	uint64 third;
	CHECK("jobs", simple_submit(guilty, 0, 0, 7, &first) == B_OK
		&& simple_submit(other, 1, 0, 7, &second) == B_OK
		&& simple_submit(guilty, 0, 9, 8, &third) == B_OK);
	new_finish(first, R5_CORE_GUILTY);
	new_finish(second, R5_CORE_INNOCENT);
	gCard->Retire();
	CHECK("who", caps(guilty) == (R5_GPU_CAP_RENDER | R5_GPU_CAP_LOST
			| R5_GPU_CAP_GUILTY)
		&& caps(other) == (R5_GPU_CAP_RENDER | R5_GPU_CAP_LOST)
		&& caps(idle) == R5_GPU_CAP_RENDER);
	CHECK("its queue is gone", live_jobs(false) == 0
		&& guilty->fSyncs[1].point == 8);
	CHECK("no result", simple_wait(guilty, first) == ECANCELED
		&& simple_submit(guilty, 0, 0, 0) == ECANCELED);
	CHECK("the third goes on", simple_submit(idle, 0, 0, 0, &first) == B_OK);
	new_finish(first);
	gCard->Retire();
	CHECK("with a result", simple_wait(idle, first) == B_OK);
	r5_gpu_ctx context = make<r5_gpu_ctx>();
	context.context = 1;
	CHECK("anew", call(guilty, R5_GPU_CTX_DESTROY, &context, sizeof(context))
			== B_OK
		&& call(guilty, R5_GPU_CTX_CREATE, &context, sizeof(context)) == B_OK
		&& simple_submit(guilty, 0, 0, 0, &first) == B_OK);
	new_finish(first);
	gCard->Retire();
	CHECK("works again", simple_wait(guilty, first) == B_OK
		&& caps(guilty) == R5_GPU_CAP_RENDER);
	gCard->Free(guilty);
	gCard->Free(other);
	gCard->Free(idle);
}


/* A job of a context that is gone says nothing about the file any more. */
static void
test_old_context()
{
	gHostWait = pass_time;
	uint64 first;
	uint64 second;
	uint64 third;

	// it hangs after the last context went, and before the next one
	R5Shell::File* file = simple_file(3);
	for (int state = R5_CORE_GUILTY; state <= R5_CORE_INNOCENT; state++) {
		CHECK("a job", simple_submit(file, 0, 0, 0, &first) == B_OK
			&& simple_context(file, R5_GPU_CTX_DESTROY) == B_OK);
		file->fCore->lost = true;
		new_finish(first, state);
		gCard->Retire();
		CHECK("not lost", !file->fLost && !file->fGuilty
			&& simple_wait(file, first) == B_OK);
		CHECK("a new one", simple_context(file, R5_GPU_CTX_CREATE) == B_OK
			&& simple_submit(file, 0, 0, 0, &second) == B_OK);
		CHECK("runs", live_jobs(true) == 1);
		finish(second);
		CHECK("with a result", simple_wait(file, second) == B_OK);
	}

	// it hangs with the next one there; the core knows it before the shell
	CHECK("two", simple_submit(file, 0, 0, 0, &first) == B_OK
		&& simple_submit(file, 1, 0, 0, &third) == B_OK
		&& simple_context(file, R5_GPU_CTX_DESTROY) == B_OK
		&& simple_context(file, R5_GPU_CTX_CREATE) == B_OK);
	file->fCore->lost = true;
	CHECK("a new job", simple_submit(file, 0, 0, 0, &second) == B_OK
		&& live_jobs(false) == 1 && !file->fLost);
	int renewed = gRenewed;
	finish(third);
	CHECK("it waits", live_jobs(false) == 1 && gRenewed == renewed);
	new_finish(first, R5_CORE_GUILTY);
	gCard->Retire();
	CHECK("runs", !file->fLost && live_jobs(true) == 1
		&& live_jobs(false) == 0 && gRenewed == renewed + 1);
	finish(second);

	memset(gCard->fHangs, 0, sizeof(gCard->fHangs));

	// The core knows of an old one that hung, but this is a new one.
	CHECK("old", simple_submit(file, 0, 0, 0, &first) == B_OK
		&& simple_context(file, R5_GPU_CTX_DESTROY) == B_OK
		&& simple_context(file, R5_GPU_CTX_CREATE) == B_OK
		&& simple_submit(file, 0, 0, 0, &second) == B_OK);
	new_finish(first, R5_CORE_GUILTY);
	new_finish(second, R5_CORE_GUILTY);
	gCard->Retire();
	CHECK("lost", file->fLost && file->fGuilty);
	CHECK("and again", simple_context(file, R5_GPU_CTX_DESTROY) == B_OK
		&& !file->fLost && !file->fGuilty
		&& simple_context(file, R5_GPU_CTX_CREATE) == B_OK);

	// in the queue: it cannot be given to the core any more
	gFull = true;
	CHECK("two wait", simple_submit(file, 1, 0, 11, &first) == B_OK
		&& simple_submit(file, 0, 9, 12) == B_OK
		&& simple_context(file, R5_GPU_CTX_DESTROY) == B_OK
		&& simple_context(file, R5_GPU_CTX_CREATE) == B_OK
		&& simple_submit(file, 0, 9, 13, &third) == B_OK
		&& live_jobs(false) == 3);
	gHostNow += R5Shell::kRoomWait;
	gCard->Retire();
	CHECK("only the old ones ended", !file->fLost && live_jobs(false) == 1
		&& file->fRetired == third - 1
		&& new_job(third) != NULL && file->fSyncs[1].point == 12);
	gFull = false;
	CHECK("its turn", simple_sync(file, R5_GPU_SYNCOBJ_SIGNAL, 1, 9) == B_OK);
	gCard->Retire();
	finish(third);
	CHECK("done", simple_wait(file, third) == B_OK
		&& file->fSyncs[1].point == 13);

	memset(gCard->fHangs, 0, sizeof(gCard->fHangs));

	// the core cannot make a new one now, and later it can
	CHECK("a job", simple_submit(file, 0, 0, 0, &first) == B_OK);
	new_finish(first, R5_CORE_GUILTY);
	gCard->Retire();
	gRenewFails = true;
	CHECK("lost", file->fLost
		&& simple_context(file, R5_GPU_CTX_DESTROY) == B_OK
		&& simple_context(file, R5_GPU_CTX_CREATE) == ECANCELED);
	gRenewFails = false;
	CHECK("later", simple_context(file, R5_GPU_CTX_CREATE) == B_OK
		&& !file->fLost && simple_submit(file, 0, 0, 0, &first) == B_OK);
	finish(first);
	gCard->Free(file);
}


/* No memory for the thread of a program: the call fails and nothing else, and
 * closing waits. */
static void
test_enter()
{
	R5Shell::File* file = simple_file(3);
	R5Shell::File* second;
	r5_gpu_syncobj sync = make<r5_gpu_syncobj>();
	const uint32 before = file->fHandleCount;

	gNoRoom = 1;
	CHECK("open", gCard->Open(&second) == B_NO_MEMORY);
	gNoRoom = 1;
	CHECK("call", call(file, R5_GPU_SYNCOBJ_CREATE, &sync, sizeof(sync))
		== B_NO_MEMORY && file->fHandleCount == before && !file->fLost);
	CHECK("call again", call(file, R5_GPU_SYNCOBJ_CREATE, &sync, sizeof(sync))
		== B_OK);
	r5_gpu_activity activity = make<r5_gpu_activity>();
	gNoRoom = 1;
	CHECK("sensors", gCard->SensorControl(R5_GPU_GET_ACTIVITY, &activity,
		sizeof(activity)) == B_NO_MEMORY);
	activity = make<r5_gpu_activity>();
	CHECK("the driver's name", gCard->SensorControl(R5_GPU_GET_ACTIVITY,
		&activity, sizeof(activity)) == B_OK
		&& strcmp(activity.driver, "made up core") == 0);
	gNoRoom = 3;
	gEntered = 0;
	gCard->Free(file);
	CHECK("closing waits", gNoRoom == 0 && gEntered == 4);
}


/* The core hears once that a team has nothing left. */
static void
test_teams()
{
	gHostWait = pass_time;
	int gone = gTeamsGone;
	R5Shell::File* file = simple_file(3);
	R5Shell::File* second;
	gOpenFails = true;
	CHECK("no room", gCard->Open(&second) == B_NO_MEMORY && gTeamsGone == gone);
	tHostTeam = 4;
	CHECK("its only one", gCard->Open(&second) == B_NO_MEMORY
		&& gTeamsGone == gone + 1 && gLastGone == 4);
	gOpenFails = false;

	// a child that got the file, and one that has a file of its own as well
	tHostTeam = 5;
	CHECK("child", simple_wait(file, 0) == B_OK && simple_wait(file, 0) == B_OK);
	tHostTeam = 6;
	CHECK("child", simple_wait(file, 0) == B_OK
		&& gCard->Open(&second) == B_OK);
	tHostTeam = 3;
	gone = gTeamsGone;
	gCard->Free(file);
	CHECK("3 and 5", gTeamsGone == gone + 2 && gLastGone != 6);
	gCard->Free(second);
	CHECK("and 6", gTeamsGone == gone + 3 && gLastGone == 6
		&& gCard->fTeamUses == NULL);
}


static r5_gpu_fence_page_map
simple_page(R5Shell::File* file, status_t expected = B_OK)
{
	r5_gpu_fence_page_map in = make<r5_gpu_fence_page_map>();
	CHECK("page", call(file, R5_GPU_FENCE_PAGE, &in, sizeof(in)) == expected);
	return in;
}


/* A program that opens the card again and again has one page. */
static void
test_pages()
{
	// what the tests before this one left
	while (gCard->fFenceTeams != NULL)
		gCard->_DropPages(gCard->fFenceTeams);
	const int before = host_areas_left();
	tHostTeam = 40;
	R5Shell::File* file = NULL;
	area_id area = -1;
	uint32 generation = 0;
	for (int i = 0; i < 20; i++) {
		CHECK("open", gCard->Open(&file) == B_OK);
		r5_gpu_fence_page_map page = simple_page(file);
		CHECK("the same area", area < 0 || page.area == area);
		CHECK("another file", page.generation != generation);
		area = page.area;
		generation = page.generation;
		gCard->Free(file);
	}
	CHECK("two areas", host_areas_left() == before + 2);

	// exec() takes the area. A child of the old program can still read its pages,
	// so the new program gets others, unless a file is still open.
	CHECK("open", gCard->Open(&file) == B_OK);
	r5_gpu_fence_page_map page = simple_page(file);
	void* old = NULL;
	area_id child = vm_clone_area(39, "", &old, 0, 0, 0, page.area, true);
	const r5_gpu_fence_page* seen
		= (r5_gpu_fence_page*)((uint8*)old + page.offset);
	generation = page.generation;
	gCard->Free(file);
	const uint32 closed = seen->generation;
	CHECK("exec", delete_area(page.area) == B_OK);
	CHECK("open", gCard->Open(&file) == B_OK);
	page = simple_page(file);
	CHECK("after exec", page.generation != generation
		&& page.generation != closed && seen->generation == closed
		&& seen->flags == (R5_GPU_FENCE_GONE | R5_GPU_FENCE_CLOSED));
	generation = page.generation;
	CHECK("exec", delete_area(page.area) == B_OK);
	page = simple_page(file);
	CHECK("the same file", page.generation == generation);
	CHECK("exec", delete_area(page.area) == B_OK);
	R5Shell::File* other = NULL;
	CHECK("open", gCard->Open(&other) == B_OK);
	r5_gpu_fence_page_map next = simple_page(other);
	page = simple_page(file);
	CHECK("next to it", next.offset != page.offset && next.area == page.area
		&& page.generation == generation);
	gCard->Free(other);
	gCard->Free(file);
	delete_area(child);
	CHECK("two areas", host_areas_left() == before + 2);

	// Two accounts with 40 programs each: neither is in the way of the other.
	const uint32 kPrograms = 40;
	std::vector<R5Shell::File*> files;
	for (uint32 i = 0; i < 2 * kPrograms; i++) {
		tHostTeam = 41 + i;
		tHostUser = i < kPrograms ? 1000 : 1001;
		CHECK("open", gCard->Open(&file) == B_OK);
		simple_page(file);
		files.push_back(file);
	}
	// The first goes on, with programs that close their file. At its limit it
	// loses pages of its own that are not in use.
	const uint32 kMore = 40;
	tHostUser = 1000;
	for (uint32 i = 0; i < kMore; i++) {
		tHostTeam = 41 + 2 * kPrograms + i;
		CHECK("open", gCard->Open(&file) == B_OK);
		simple_page(file);
		gCard->Free(file);
	}
	uint32 ofUser[2] = {};
	for (R5Shell::FenceTeam* team = gCard->fFenceTeams; team != NULL;
			team = team->next) {
		if (team->uid == 1000 || team->uid == 1001)
			ofUser[team->uid - 1000]++;
	}
	CHECK("its limit", ofUser[0] == R5Shell::Card::kMaxUserFenceTeams);
	CHECK("not of the other", ofUser[1] == kPrograms);
	for (uint32 i = 0; i < 2 * kPrograms; i++) {
		tHostTeam = 41 + i;
		simple_page(files[i]);
		gCard->Free(files[i]);
	}

	// what ended leaves nothing
	const uint32 teams = 2 * kPrograms + kMore;
	for (uint32 i = 0; i <= teams; i++)
		host_team_ends(40 + i);
	tHostTeam = 39;
	CHECK("open", gCard->Open(&file) == B_OK);
	simple_page(file);
	gCard->Free(file);
	host_team_ends(39);
	CHECK("one is left", host_areas_left() == before + 1);
	for (uint32 i = 39; i <= 40 + teams; i++)
		gHostTeamGone[i] = false;
	tHostUser = 1000;
}


static R5Shell::File* gWaiting;


static void
card_goes(bigtime_t)
{
	gHostNow += 1000;
	gCardLost = true;
	gCard->Retire();
}


/* The card is gone for good: nobody waits any more, and all can be closed. */
static void
test_lost()
{
	gWaiting = simple_file(3);
	r5_gpu_fence_page_map page = make<r5_gpu_fence_page_map>();
	CHECK("page", call(gWaiting, R5_GPU_FENCE_PAGE, &page, sizeof(page))
		== B_OK);
	area_info info;
	CHECK("area", get_area_info(page.area, &info) == B_OK);
	const r5_gpu_fence_page* block
		= (r5_gpu_fence_page*)((uint8*)info.address + page.offset);
	uint64 sequence;
	CHECK("jobs", simple_submit(gWaiting, 0, 0, 7, &sequence) == B_OK
		&& simple_submit(gWaiting, 0, 9, 8) == B_OK);
	CHECK("not gone", block->flags == 0);
	r5_core_fence* fence = new_job(sequence)->fence;
	gHostWait = card_goes;
	CHECK("no result", simple_wait(gWaiting, sequence, 5000000) == ECANCELED);
	CHECK("all of them", live_jobs(true) == 0 && live_jobs(false) == 0);
	CHECK("the page says it", block->flags == R5_GPU_FENCE_GONE);
	CHECK("and GET_INFO", (caps(gWaiting) & (R5_GPU_CAP_LOST
		| R5_GPU_CAP_RENDER)) == R5_GPU_CAP_LOST);
	CHECK("nothing to look at", gCard->Retire() == B_INFINITE_TIMEOUT);
	gCard->Free(gWaiting);
	CHECK("closed", block->flags == (R5_GPU_FENCE_GONE | R5_GPU_FENCE_CLOSED));
	gCardLost = false;
	core_finish(fence, R5_CORE_INNOCENT);
}


/* Around sleep: the core gets its jobs done first, and is then left alone. */
static status_t gSleptInside;


/* The computer wants to sleep while the core reads a sensor. */
static void
sensors_and_sleep(r5_core_card*, r5_gpu_sensors*)
{
	gSleptInside = gCard->Sleep();
}


static void
test_sleep()
{
	gHostWait = NULL;

	gCoreOps.read_sensors = sensors_and_sleep;
	r5_gpu_sensors reading = make<r5_gpu_sensors>();
	CHECK("not while a sensor is read", gCard->SensorControl(R5_GPU_GET_SENSORS,
		&reading, sizeof(reading)) == B_OK && gSleptInside == B_BUSY);
	gCoreOps.read_sensors = NULL;
	CHECK("then it can", gCard->Sleep() == B_OK);
	gCard->WakeUp();

	R5Shell::File* file = simple_file(3);
	uint64 first, second;
	CHECK("jobs", simple_submit(file, 0, 0, 7, &first) == B_OK
		&& simple_submit(file, 0, 0, 8, &second) == B_OK);

	// they do not end: the computer stays awake, and the card goes on
	const bigtime_t start = gHostNow;
	CHECK("busy", gCard->Sleep() == B_BUSY);
	CHECK("not for ever", gHostNow - start < 6000000);
	CHECK("still there", live_jobs(true) == 2);
	uint64 third;
	CHECK("goes on", simple_submit(file, 0, 0, 9, &third) == B_OK
		&& live_jobs(true) == 3);
	core_finish(new_job(first)->fence, R5_CORE_DONE);

	// now they end while it looks
	gAsked = new_job(second)->fence;
	gWithIt = new_job(third)->fence;
	CHECK("asleep", gCard->Sleep() == B_OK && live_jobs(true) == 0);
	const int entered = gEntered;
	CHECK("nothing to look at", gCard->Retire() == B_INFINITE_TIMEOUT);
	r5_gpu_sensors sensors = make<r5_gpu_sensors>();
	CHECK("not now", gCard->SensorControl(R5_GPU_GET_SENSORS, &sensors,
		sizeof(sensors)) == B_BUSY);
	CHECK("the core is left alone", gEntered == entered);

	// a job from just before waits until it wakes
	CHECK("taken", simple_submit(file, 0, 0, 10, &third) == B_OK);
	// and one for a point that nobody has given yet; the clock goes on
	uint64 waits;
	CHECK("taken, too", simple_submit(file, 0, 90, 0, &waits) == B_OK);
	CHECK("not given", live_jobs(false) == 2 && live_jobs(true) == 0);
	gHostNow += 3 * R5Shell::kFreeWait;
	gCard->WakeUp();
	gCard->Retire();
	CHECK("given", live_jobs(true) == 1);
	CHECK("the other still waits", live_jobs(false) == 1 && !file->fLost);
	CHECK("its point", simple_sync(file, R5_GPU_SYNCOBJ_SIGNAL, 1, 90) == B_OK);
	gCard->Retire();
	CHECK("given, too", live_jobs(true) == 2);
	core_finish(new_job(waits)->fence, R5_CORE_DONE);
	core_finish(new_job(third)->fence, R5_CORE_DONE);
	gCard->Retire();
	CHECK("done", simple_wait(file, third) == B_OK);
	CHECK("not lost", !gCard->IsLost());
	gCard->Free(file);
}


/* The number of the job that keeps this buffer busy. */
static uint64
busy_with(R5Shell::File* file, uint32 handle)
{
	r5_gpu_bo_fence in = make<r5_gpu_bo_fence>();
	in.version = 1;
	in.op = R5_GPU_BO_FENCE_GET;
	in.count = 1;
	in.handles[0] = handle;
	CHECK("BO_FENCE", call(file, R5_GPU_BO_FENCE, &in, sizeof(in)) == B_OK);
	return in.sequence;
}


/* What the random part does not come to, or cannot see. */
static void
test_details()
{
	gHostWait = pass_time;
	R5Shell::File* file = simple_file(3);
	uint64 job[4];

	// of two jobs that reach a point, the first
	CHECK("two", simple_submit(file, 0, 0, 5, &job[0]) == B_OK
		&& simple_submit(file, 0, 0, 6, &job[1]) == B_OK);
	r5_gpu_syncobj_transfer transfer = make<r5_gpu_syncobj_transfer>();
	transfer.src_handle = 2;
	transfer.dst_handle = 1;
	for (uint32 point = 5; point <= 6; point++) {
		transfer.src_point = transfer.dst_point = point;
		CHECK("1 follows 2", call(file, R5_GPU_SYNCOBJ_TRANSFER, &transfer,
			sizeof(transfer)) == B_OK);
	}
	CHECK("a third", simple_submit(file, 1, 5, 0, &job[2]) == B_OK);
	const std::vector<r5_core_fence*>& waits = new_job(job[2])->fence->waits;
	CHECK("waits for the first", waits.size() == 1
		&& waits[0] == new_job(job[0])->fence);
	gCard->fAwake = 0;
	new_finish(job[0]);
	CHECK("the core says it", gCard->fAwake == 1);
	finish(job[1]);
	finish(job[2]);

	// the same, when the object goes before the jobs do
	gFull = true;
	CHECK("two", simple_submit(file, 0, 0, 15, &job[0]) == B_OK
		&& simple_submit(file, 0, 0, 16, &job[1]) == B_OK);
	for (uint32 point = 15; point <= 16; point++) {
		transfer.src_point = transfer.dst_point = point;
		CHECK("1 follows 2", call(file, R5_GPU_SYNCOBJ_TRANSFER, &transfer,
			sizeof(transfer)) == B_OK);
	}
	CHECK("a third", simple_submit(file, 1, 15, 0, &job[2]) == B_OK
		&& simple_sync(file, R5_GPU_SYNCOBJ_DESTROY, 1, 0) == B_OK);
	gFull = false;
	gCard->Retire();
	const std::vector<r5_core_fence*>& after = new_job(job[2])->fence->waits;
	CHECK("still the first", after.size() == 1
		&& after[0] == new_job(job[0])->fence);
	for (int i = 0; i < 3; i++)
		finish(job[i]);
	CHECK("1 again", simple_sync(file, R5_GPU_SYNCOBJ_CREATE, 0, 0) == B_OK);

	// The time of two jobs, with the later one first in the list.
	CHECK("two", simple_submit(file, 0, 0, 0, &job[0]) == B_OK
		&& simple_submit(file, 0, 0, 0, &job[1]) == B_OK);
	finish(job[0]);
	uint64 busy = file->fBusy[0];
	gHostNow += 100;
	CHECK("a third", simple_submit(file, 0, 0, 0, &job[2]) == B_OK
		&& new_job(job[2]) < new_job(job[1]));
	gHostNow += 100;
	new_finish(job[1]);
	new_finish(job[2]);
	gCard->Retire();
	CHECK("all of it, once", file->fBusy[0] - busy == 200);

	// what a buffer waits for, once it is shared
	CHECK("a job", simple_submit(file, 0, 0, 0, &job[0]) == B_OK
		&& busy_with(file, 1) == 0);
	r5_gpu_bo_export share = make<r5_gpu_bo_export>();
	share.handle = 1;
	share.target = R5_GPU_SHARE_COMPOSITOR;
	CHECK("export", call(file, R5_GPU_BO_EXPORT, &share, sizeof(share))
		== B_OK && busy_with(file, 1) == job[0]);
	finish(job[0]);
	CHECK("free", busy_with(file, 1) == 0);

	// Only so many objects follow one job. The last places are for the file
	// that gave it, and one whose object is gone is free again.
	R5Shell::File* other = simple_file(4);
	tHostTeam = 3;
	CHECK("a job", simple_submit(file, 0, 0, 0, &job[0]) == B_OK);
	for (uint32 i = 0; i < 40; i++) {
		CHECK("one after the other", simple_sync(file, R5_GPU_SYNCOBJ_CREATE, 0,
				0) == B_OK
			&& simple_follow(file, 3, job[0]) == B_OK
			&& simple_sync(file, R5_GPU_SYNCOBJ_DESTROY, 3, 0) == B_OK);
	}
	const uint32 room = R5Shell::kMaxSignals - R5_JOB_OWN_PLACES;
	for (uint32 i = 1; i <= room + 1; i++) {
		if (i > 2) {
			CHECK("object", simple_sync(other, R5_GPU_SYNCOBJ_CREATE, 0, 0)
				== B_OK);
		}
		CHECK("another's", simple_follow(other, i, job[0])
			== (i <= room ? B_OK : B_NO_MEMORY));
	}
	for (uint32 i = 1; i <= R5_JOB_OWN_PLACES + 1; i++) {
		if (i > 2) {
			CHECK("object", simple_sync(file, R5_GPU_SYNCOBJ_CREATE, 0, 0)
				== B_OK);
		}
		CHECK("its own", simple_follow(file, i, job[0])
			== (i <= R5_JOB_OWN_PLACES ? B_OK : B_NO_MEMORY));
	}
	finish(job[0]);
	CHECK("all are told", simple_sync(other, R5_GPU_SYNCOBJ_WAIT, room, 1)
		== B_OK);
	gCard->Free(other);

	// a job that waits for the last one of an object
	CHECK("a job", simple_submit(file, 0, 0, 0, &job[0]) == B_OK
		&& simple_follow(file, 1, job[0]) == B_OK
		&& simple_submit(file, 1, kLast, 0, &job[1]) == B_OK);
	CHECK("the card knows", new_job(job[1])->fence->waits.size() == 1
		&& new_job(job[1])->fence->waits[0] == new_job(job[0])->fence);
	finish(job[0]);
	finish(job[1]);
	CHECK("nobody gave it one", simple_sync(file, R5_GPU_SYNCOBJ_RESET, 1, 0)
			== B_OK
		&& simple_submit(file, 1, kLast, 0, &job[0]) == B_OK
		&& live_jobs(false) == 1);
	CHECK("now it runs", simple_sync(file, R5_GPU_SYNCOBJ_SIGNAL, 1, 1) == B_OK);
	gCard->Retire();
	CHECK("and is with the card", live_jobs(false) == 0);
	finish(job[0]);

	// a job that is done, before the shell looked
	// (points above every job, which object 2 followed before)
	const uint64 point = 1ull << 40;
	CHECK("two", simple_submit(file, 0, 0, point, &job[0]) == B_OK
		&& simple_submit(file, 0, 0, point + 1, &job[1]) == B_OK);
	uint64 answer;
	CHECK("it runs", simple_fence(file, point, &answer) == B_OK
		&& answer == job[0]);
	new_finish(job[0]);
	CHECK("one is there", simple_fence(file, point, &answer) == B_OK
		&& answer == 0 && live_jobs(true) == 2);
	CHECK("two is not", simple_fence(file, point + 1, &answer) == B_OK
		&& answer == job[1]);
	CHECK("nor the last", simple_fence(file, 0, &answer) == B_OK
		&& answer == job[1]);
	new_finish(job[1]);
	CHECK("now it is", simple_fence(file, point + 1, &answer) == B_OK
		&& answer == 0
		&& simple_fence(file, 0, &answer) == B_OK && answer == 0
		&& live_jobs(true) == 2);
	CHECK("three never was", simple_fence(file, point + 2, &answer)
		== B_BAD_VALUE);
	gCard->Retire();

	// only so many addresses for one buffer
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = (R5Shell::kMaxRanges + 1) * 4096;
	CHECK("a large one", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	for (uint32 i = 0; i <= R5Shell::kMaxRanges; i++) {
		r5_gpu_va va = make<r5_gpu_va>();
		va.context = 1;
		va.handle = bo.handle;
		va.gpu_va = kVa + (i + 1) * 8192;
		va.bo_offset = i * 4096;
		va.map_bytes = 4096;
		CHECK("address", call(file, R5_GPU_VA_MAP, &va, sizeof(va))
			== (i < R5Shell::kMaxRanges ? B_OK : B_NO_MEMORY));
	}

	// The program sees a buffer until it frees it; a child may not ask.
	CHECK("map", call(file, R5_GPU_BO_MAP, &bo, sizeof(bo)) == B_OK);
	r5_gpu_fence_page_map page = make<r5_gpu_fence_page_map>();
	CHECK("page", call(file, R5_GPU_FENCE_PAGE, &page, sizeof(page)) == B_OK);
	tHostTeam = 4;
	CHECK("not for a child", call(file, R5_GPU_BO_MAP, &bo, sizeof(bo))
			== B_NOT_ALLOWED
		&& call(file, R5_GPU_FENCE_PAGE, &page, sizeof(page))
			== B_NOT_ALLOWED);
	tHostTeam = 3;
	area_id area = bo.area;
	area_info info;
	CHECK("there", get_area_info(area, &info) == B_OK);
	CHECK("free", call(file, R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK
		&& get_area_info(area, &info) != B_OK);

	// The address goes while the job is still in the queue.
	gFull = true;
	CHECK("a job", simple_submit(file, 1, 0, 0, &job[0]) == B_OK
		&& live_jobs(false) == 1);
	r5_gpu_va va = make<r5_gpu_va>();
	va.context = 1;
	va.handle = 1;
	va.gpu_va = kVa;
	va.map_bytes = 4096;
	CHECK("unmap", call(file, R5_GPU_VA_UNMAP, &va, sizeof(va)) == B_OK);
	gFull = false;
	gCard->Retire();
	CHECK("lost", file->fLost && live_jobs(false) + live_jobs(true) == 0);
	gCard->Free(file);

	// and here the ring does
	file = simple_file(3);
	gFull = true;
	CHECK("a job", simple_submit(file, 1, 0, 0, &job[0]) == B_OK
		&& live_jobs(false) == 1);
	gUsable = false;
	gFull = false;
	gCard->Retire();
	CHECK("lost", file->fLost && live_jobs(false) + live_jobs(true) == 0);
	gUsable = true;
	gCard->Free(file);
}


static void
test_limits()
{
	std::vector<R5Shell::File*> files;
	R5Shell::File* file;
	for (team_id team = 10; team < 14; team++) {
		tHostTeam = team;
		for (int i = 0; i < 16; i++) {
			CHECK("open", gCard->Open(&file) == B_OK);
			files.push_back(file);
		}
		CHECK("one team", gCard->Open(&file) == B_NO_MORE_FDS);
	}
	tHostTeam = 20;
	CHECK("one user", gCard->Open(&file) == B_NO_MORE_FDS);
	tHostUser = 1001;
	CHECK("another user", gCard->Open(&file) == B_OK);
	files.push_back(file);
	tHostUser = 0;
	tHostTeam = 13;
	for (int i = 0; i < 70; i++) {
		CHECK("root", gCard->Open(&file) == B_OK);
		files.push_back(file);
	}
	tHostUser = 1000;
	int gone = gTeamsGone;
	for (R5Shell::File* each : files)
		gCard->Free(each);
	CHECK("each team ended once", gTeamsGone == gone + 5);
}


static status_t
address(R5Shell::File* file, uint32 op, uint32 handle, uint32 page,
	uint32 pages)
{
	r5_gpu_va va = make<r5_gpu_va>();
	va.context = 1;
	va.handle = handle;
	va.gpu_va = kVa + page * 4096ull;
	va.map_bytes = pages * 4096ull;
	va.flags = handle == 0 && op != R5_GPU_VA_CLEAR ? R5_GPU_VA_PRT : 0;
	return call(file, op, &va, sizeof(va));
}


/* A part of an area without contents goes, and a buffer fits there after that.
 * R5's own core has the same test in test-r5-rings.cpp. */
static void
test_empty_areas()
{
	R5Shell::File* file = simple_file(3);
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = 2 * 4096;
	CHECK("buffer", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	CHECK("area", address(file, R5_GPU_VA_MAP, 0, 8, 8) == B_OK);
	CHECK("taken", address(file, R5_GPU_VA_MAP, bo.handle, 10, 2) != B_OK);
	CHECK("middle", address(file, R5_GPU_VA_CLEAR, 0, 10, 2) == B_OK);
	CHECK("in front", address(file, R5_GPU_VA_MAP, bo.handle, 9, 2) != B_OK);
	CHECK("behind", address(file, R5_GPU_VA_MAP, bo.handle, 11, 2) != B_OK);
	CHECK("fits", address(file, R5_GPU_VA_MAP, bo.handle, 10, 2) == B_OK);
	CHECK("all", address(file, R5_GPU_VA_CLEAR, 0, 1, 40) == B_OK);

	// all rows in use: one that becomes two is refused, and stays as it is
	const uint32 rows = R5Shell::kMaxEmptyRanges;
	for (uint32 i = 0; i < 4; i++)
		CHECK("rows", address(file, R5_GPU_VA_MAP, 0, 8 + i * 4, 3) == B_OK);
	for (uint32 i = 4; i < rows; i++)
		CHECK("rows", address(file, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("no row", address(file, R5_GPU_VA_CLEAR, 0, 9, 1) == B_NO_MEMORY);
	CHECK("still there", address(file, R5_GPU_VA_MAP, bo.handle, 9, 2) != B_OK);
	CHECK("a row", address(file, R5_GPU_VA_CLEAR, 0, 8, 5) == B_OK);
	CHECK("two", address(file, R5_GPU_VA_CLEAR, 0, 17, 1) == B_OK);
	CHECK("full", address(file, R5_GPU_VA_CLEAR, 0, 21, 1) == B_NO_MEMORY);

	// a small one inside a large one that comes before it in the table: its row
	// is free only after it went
	CHECK("empty", address(file, R5_GPU_VA_CLEAR, 0, 0, 60) == B_OK);
	CHECK("first", address(file, R5_GPU_VA_MAP, 0, 1, 1) == B_OK);
	CHECK("small", address(file, R5_GPU_VA_MAP, 0, 10, 1) == B_OK);
	CHECK("first goes", address(file, R5_GPU_VA_CLEAR, 0, 1, 1) == B_OK);
	CHECK("large", address(file, R5_GPU_VA_REPLACE, 0, 8, 8) == B_OK);
	for (uint32 i = 2; i < rows; i++)
		CHECK("rows", address(file, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("its row", address(file, R5_GPU_VA_CLEAR, 0, 10, 1) == B_OK);
	CHECK("behind it", address(file, R5_GPU_VA_MAP, bo.handle, 13, 2) != B_OK);
	CHECK("before it", address(file, R5_GPU_VA_MAP, bo.handle, 8, 2) != B_OK);

	// two that begin at the same place inside each other need one row for what
	// is behind the hole, and it is there
	CHECK("empty", address(file, R5_GPU_VA_CLEAR, 0, 0, 60) == B_OK);
	CHECK("small", address(file, R5_GPU_VA_MAP, 0, 8, 6) == B_OK);
	CHECK("large", address(file, R5_GPU_VA_REPLACE, 0, 8, 8) == B_OK);
	for (uint32 i = 2; i < rows; i++)
		CHECK("rows", address(file, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("no more than it needs",
		address(file, R5_GPU_VA_CLEAR, 0, 10, 1) == B_OK);
	CHECK("in front of it", address(file, R5_GPU_VA_MAP, bo.handle, 9, 2)
		!= B_OK);
	CHECK("behind it", address(file, R5_GPU_VA_MAP, bo.handle, 14, 2) != B_OK);
	CHECK("free", address(file, R5_GPU_VA_CLEAR, 0, 8, 1) == B_OK);

	// one that is not touched covers what is left: no row is needed
	CHECK("empty", address(file, R5_GPU_VA_CLEAR, 0, 0, 60) == B_OK);
	CHECK("small", address(file, R5_GPU_VA_MAP, 0, 9, 1) == B_OK);
	CHECK("over it", address(file, R5_GPU_VA_REPLACE, 0, 9, 4) == B_OK);
	CHECK("also", address(file, R5_GPU_VA_REPLACE, 0, 8, 2) == B_OK);
	for (uint32 i = 3; i < rows; i++)
		CHECK("rows", address(file, R5_GPU_VA_MAP, 0, 20 + i, 1) == B_OK);
	CHECK("a hole", address(file, R5_GPU_VA_CLEAR, 0, 10, 1) == B_OK);
	CHECK("it is still taken", address(file, R5_GPU_VA_MAP, bo.handle, 8, 2)
		!= B_OK);
	gCard->Free(file);
}


/* How many buffers of this size the file gets before it is refused. */
static uint32
fill(R5Shell::File* file, uint64 bytes, uint32 most = ~0u)
{
	uint32 count = 0;
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = bytes;
	while (count < most) {
		status_t status = call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo));
		CHECK("made or full", status == B_OK || status == B_NO_MEMORY);
		if (status != B_OK)
			break;
		count++;
	}
	return count;
}


static uint64
gtt_of(R5Shell::File* file)
{
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK("GET_INFO", call(file, R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	return info.gtt_bytes;
}


/* Memory is the limit. The computer has 4 GB, so all programs have 2 GB, and the
 * last one of that is for app_server. The core keeps no memory for this. */
static void
test_room()
{
	const uint64 kMB = 1 << 20;
	const uint64 kGB = 1024 * kMB;
	gNoMemory = true;
	R5Shell::File* file = simple_file(3);
	CHECK("what a program may hold", gtt_of(file) == kGB);
	CHECK("more than 4096", fill(file, 4096, 9000) == 9000);
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = 1000 * kMB;
	CHECK("a large one", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_NO_MEMORY);
	bo.bytes = 107024384;
	CHECK("over 64 MB", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	bo.bytes = 1ull << 50;
	CHECK("no memory, so that a program tries another way",
		call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_NO_MEMORY);

	// tiny ones: a quarter of the places stays for app_server
	const uint32 most = 4 * kGB / 32 / R5Shell::kBufferCost;
	CHECK("the stop", fill(file, 1) == most * 3 / 4 - 9000 - 1 - 1);
	R5Shell::File* server = desktop_file(5);
	CHECK("not for app_server", fill(server, 4096) == most / 4 - 1);
	gCard->Free(server);
	gCard->Free(file);
	CHECK("all back", gCard->fMemories == 0 && gCard->fDesktopMemories == 0
		&& gCard->fUsed[R5_GPU_DOMAIN_GTT] == 0);

	// one that takes all it can, then two together
	for (int programs = 1; programs <= 2; programs++) {
		file = simple_file(3);
		R5Shell::File* other = programs == 2 ? simple_file(4) : NULL;
		uint32 count = 0;
		if (other != NULL) {
			tHostTeam = 4;
			count = fill(other, 16 * kMB, 30);
			CHECK("the first", count == 30);
			tHostTeam = 3;
		}
		count += fill(file, 16 * kMB);
		CHECK("all of its part", count == 63);
		tHostTeam = 4;
		if (other != NULL)
			CHECK("nor the other", fill(other, 16 * kMB) == 0);
		// who says it is app_server, but is not root
		tHostArgs = "/system/servers/app_server";
		R5Shell::File* liar = simple_file(6);
		tHostArgs = "/bin/test";
		CHECK("not app_server", !liar->fDesktop && gtt_of(liar) == kGB
			&& fill(liar, 16 * kMB) == 0);

		server = desktop_file(5);
		CHECK("app_server may have all", gtt_of(server) == 2 * kGB);
		CHECK("its part is there", fill(server, 16 * kMB) == 64);
		CHECK("what it holds", gCard->fDesktopUsed[R5_GPU_DOMAIN_GTT] >= kGB
			&& gCard->fDesktopMost >= kGB);
		// a child of app_server is a program
		tHostTeam = 6;
		CHECK("not its child", fill(server, 16 * kMB, 1) == 0);
		tHostTeam = 3;
		gCard->Free(file);
		if (other != NULL)
			gCard->Free(other);
		tHostTeam = 5;
		CHECK("and the rest when nobody wants it", fill(server, 16 * kMB) > 60);
		tHostTeam = 3;
		file = simple_file(3);
		CHECK("a program then waits", fill(file, 64 * kMB) == 0);
		gCard->Free(server);
		CHECK("until it is back", fill(file, 64 * kMB) == 15);
		gCard->Free(liar);
		gCard->Free(file);
		CHECK("nothing left", gCard->fMemories == 0
			&& gCard->fUsed[R5_GPU_DOMAIN_GTT] == 0
			&& gCard->fDesktopUsed[R5_GPU_DOMAIN_GTT] == 0
			&& gCard->fDesktopMemories == 0);
	}

	// what only its export keeps still counts, and goes when nobody takes it
	file = simple_file(3);
	fill(file, 16 * kMB);
	r5_gpu_bo_export in = make<r5_gpu_bo_export>();
	in.handle = 2;
	in.target = R5_GPU_SHARE_COMPOSITOR;
	CHECK("export", call(file, R5_GPU_BO_EXPORT, &in, sizeof(in)) == B_OK);
	bo.handle = 2;
	CHECK("free", call(file, R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
	CHECK("still full", fill(file, 16 * kMB, 1) == 0);
	gHostNow += R5_SHARE_LIFE_US + 1;
	gCard->Retire();
	CHECK("now it fits", fill(file, 16 * kMB) == 1);
	gCard->Free(file);

	// the card's own memory: also what only an export keeps
	gCard->fFacts.info.vram_bytes = 64 * kMB;
	file = simple_file(3);
	bo.domain = R5_GPU_DOMAIN_VRAM;
	bo.bytes = 64 * kMB;
	CHECK("all of the card", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo))
		== B_OK);
	in.handle = bo.handle;
	CHECK("export", call(file, R5_GPU_BO_EXPORT, &in, sizeof(in)) == B_OK
		&& call(file, R5_GPU_BO_EXPORT, &in, sizeof(in)) == B_OK);
	CHECK("free", call(file, R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
	bo.bytes = 4096;
	CHECK("full", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_NO_MEMORY);
	gHostNow += R5_SHARE_LIFE_US + 1;
	gCard->Retire();
	bo.bytes = 64 * kMB;
	CHECK("fits", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	gCard->Free(file);
	gCard->fFacts.info.vram_bytes = 0;
	gNoMemory = false;
}


// each flag has a bit of its own: two makers once took the same one
static_assert((R5_GPU_VA_READ ^ R5_GPU_VA_WRITE ^ R5_GPU_VA_EXEC ^ R5_GPU_VA_PRT
	^ R5_GPU_VA_MEMORY_TYPE ^ R5_GPU_VA_UNCACHED) == 63, "flags of an address");
static_assert((R5_GPU_BO_NO_CPU ^ R5_GPU_BO_WC ^ R5_GPU_BO_VRAM_CLEARED
	^ R5_GPU_BO_CPU_ACCESS) == 30, "flags of a buffer");


/* What AMD's cards of other kinds need: a part of a buffer at two addresses, and
   memory that is only counted. */
static void
test_other_cards()
{
	R5Shell::File* file = simple_file(3);
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = 8192;
	CHECK("a buffer", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	r5_gpu_va va = make<r5_gpu_va>();
	va.context = 1;
	va.handle = bo.handle;
	va.map_bytes = 8192;
	va.gpu_va = kVa + 16 * 4096;
	CHECK("one address", call(file, R5_GPU_VA_MAP, &va, sizeof(va)) == B_OK);
	r5_gpu_va second = va;
	second.gpu_va = va.gpu_va + 8192;
	second.bo_offset = 4096;
	second.map_bytes = 4096;
	CHECK("no second one", call(file, R5_GPU_VA_MAP, &second, sizeof(second))
		== B_BAD_VALUE);
	gCard->fFacts.more_addresses = 1;
	CHECK("a second one", call(file, R5_GPU_VA_MAP, &second, sizeof(second))
		== B_OK);
	CHECK("not over another", call(file, R5_GPU_VA_MAP, &second, sizeof(second))
		== B_BAD_VALUE);
	CHECK("the first goes", call(file, R5_GPU_VA_UNMAP, &va, sizeof(va)) == B_OK);
	CHECK("the second stays", call(file, R5_GPU_VA_MAP, &second, sizeof(second))
		== B_BAD_VALUE);
	CHECK("and comes back", call(file, R5_GPU_VA_MAP, &va, sizeof(va)) == B_OK);
	gCard->fFacts.more_addresses = 0;

	bo.domain = R5_GPU_DOMAIN_OA;
	bo.bytes = 4096;
	CHECK("the counted kind", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo))
		== B_OK);
	bo.domain = R5_GPU_DOMAIN_OA | R5_GPU_DOMAIN_GTT;
	CHECK("two kinds", call(file, R5_GPU_BO_CREATE, &bo, sizeof(bo)) != B_OK);
	gCard->Free(file);
}


/* The same rule in R5's own core (#6444), with small numbers: a buffer has real
 * memory here. */
static gpu_client*
old_file(team_id team, const char* args, uid_t user)
{
	tHostTeam = team;
	tHostArgs = args;
	tHostUser = user;
	void* cookie = NULL;
	CHECK("open", gpu_open("", 0, &cookie) == B_OK);
	tHostArgs = "/bin/test";
	tHostUser = 1000;
	return (gpu_client*)cookie;
}


static uint32
old_fill(gpu_client* file, uint64 bytes, uint32 most = ~0u)
{
	uint32 count = 0;
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = bytes;
	while (count < most) {
		status_t status = gpu_control(file, R5_GPU_BO_CREATE, &bo, sizeof(bo));
		CHECK("made or full", status == B_OK || status == B_NO_MEMORY);
		if (status != B_OK)
			break;
		count++;
	}
	return count;
}


static void
test_old_room()
{
	const uint64 kMB = 1 << 20;
	const char* kServer = "/system/servers/app_server";
	CHECK("half of 4 GB", sMemoryLimit == 2048 * kMB
		&& sDesktopPart == 1024 * kMB && sBufferLimits.max_bo == 16384);
	CHECK("nothing yet", sMemories == 0 && sBoLive == 0);
	const r5_share_limits limits = sBufferLimits;
	const uint64 part = sDesktopPart;
	const uint64 all = sMemoryLimit;
	sMemoryLimit = 64 * kMB;
	sDesktopPart = 32 * kMB;
	sBufferLimits.max_bo = 3000;
	sBufferLimits.reserve = 750;
	sBufferLimits.max_file_bo = 2250;

	// many small ones: the tables grow, and what is there stays there
	gpu_client* file = old_file(3, "/bin/test", 1000);
	CHECK("one", old_fill(file, 4096, 1) == 1);
	const gpu_bo* first = gpu_bo_get(file, 1);
	CHECK("its place", first != NULL);
	CHECK("until the reserve", old_fill(file, 4096) == 2249);
	CHECK("grown", sMaxBo >= 2250 && sMaxBo <= 3000
		&& gpu_bo_get(file, 1) == first && first->live
		&& gpu_bo_get(file, 2250) != NULL && file->handleCount == 2250);
	gpu_client* server = old_file(5, kServer, 0);
	CHECK("app_server has the rest", server->desktop
		&& old_fill(server, 4096) == 750 && sMaxBo == 3000);
	gpu_free(server);
	tHostTeam = 3;
	gpu_free(file);
	CHECK("all back", sMemories == 0 && sDesktopMemories == 0
		&& sMemoryUsed[R5_GPU_DOMAIN_GTT] == 0 && sBoLive == 0
		&& sBackingLive == 0);

	// large ones: a program meets the part of app_server
	file = old_file(3, "/bin/test", 1000);
	CHECK("a program", gpu_gtt_limit(file) == 32 * kMB
		&& old_fill(file, 1 * kMB) == 31);
	gpu_client* liar = old_file(6, kServer, 1000);
	CHECK("not app_server", !liar->desktop && old_fill(liar, 1 * kMB) == 0);
	server = old_file(5, kServer, 0);
	CHECK("app_server", gpu_gtt_limit(server) == 64 * kMB
		&& old_fill(server, 1 * kMB) == 32);
	tHostTeam = 6;
	CHECK("not its child", old_fill(server, 1 * kMB, 1) == 0);
	tHostTeam = 3;
	gpu_free(file);
	tHostTeam = 6;
	gpu_free(liar);
	tHostTeam = 5;
	CHECK("what is free", old_fill(server, 1 * kMB) == 31);
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = 1ull << 50;
	CHECK("no memory, so that a program tries another way",
		gpu_control(server, R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_NO_MEMORY);
	gpu_free(server);
	CHECK("nothing left", sMemories == 0 && sDesktopMemories == 0
		&& sMemoryUsed[R5_GPU_DOMAIN_GTT] == 0
		&& sDesktopUsed[R5_GPU_DOMAIN_GTT] == 0 && sBackingLive == 0);
	sBufferLimits = limits;
	sDesktopPart = part;
	sMemoryLimit = all;
	tHostTeam = 1;
}


int
main(int argc, char** argv)
{
	uint32 seed = argc > 1 ? atoi(argv[1]) : 1;
	int rounds = argc > 2 ? atoi(argv[2]) : 4;
	old_init();
	for (int i = 0; i < rounds; i++) {
		gRandom = seed + i;
		new_init(i % 4 == 3);
		gCard->fHighest = sHighestSched;
		gComparing = true;
		random_calls(12000);
		close_all();
		gComparing = false;
		delete gCard;
		gCard = NULL;
		for (team_id team = 3; team < 6; team++)
			host_team_ends(team);
		gpu_lock();
		gpu_fence_reap();
		gpu_unlock();
		for (team_id team = 3; team < 6; team++)
			gHostTeamGone[team] = false;
		CHECK("no area left", host_areas_left() == 0);
	}
	if (rounds > 3)
		check_counts();

	gRandom = seed;
	new_init(false);
	gCard->fHighest = sHighestSched;
	test_copies();
	test_info();
	test_old_room();
	test_destroyed();
	test_mark();
	test_both();
	test_place();
	test_context_in_wait();
	test_full();
	test_hang();
	test_desktop_places();
	test_hangs_often();
	test_children();
	test_old_context();
	test_enter();
	test_teams();
	test_pages();
	test_details();
	test_sleep();
	test_lost();
	gCardLost = true;
	CHECK("a lost card does not sleep", gCard->Sleep() != B_OK
		&& gCard->IsLost());
	gCardLost = false;
	delete gCard;
	gCard = NULL;
	new_init(false);
	test_limits();
	test_room();
	test_empty_areas();
	test_other_cards();
	gCard->Retire();
	CHECK("nothing left", gFences == 0 && gBuffers == 0 && gCoreFiles == 0
		&& gCard->fMemories == 0 && gCard->fHandles == 0);
	delete gCard;
	gCard = NULL;
	printf("ok shell %d cases\n", gCases);
	return 0;
}
