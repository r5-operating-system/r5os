/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * GPU core: clients, buffers, sync objects, jobs, the per-file VMID
 * book, limits, user-memory copies, and the watchdog. Hardware goes
 * through r5_gpu_backend_ops. A null operation returns B_NOT_SUPPORTED.
 *
 * The vendor driver publishes the render node (/dev/gpu/radeon_hd/<n>
 * on AMD) and fills r5_gpu_backend_ops; this file includes no header of
 * a vendor driver (Intel GPU plan, step I2a). The vendor decides the
 * address-space IDs (VMIDs on AMD), the VA layout, the job-buffer rules,
 * the page-table pages and the log prefix. The graphics node is
 * unchanged. Without gpu_render the node only answers GET_INFO. One
 * address space is shared unless the vendor gives each file its own
 * (gfx9_vmid_per_file on AMD). A job that
 * stays in the ring past the GFX watchdog (10 seconds, the same as
 * amdgpu.lockup_timeout) is a hang. A client wait is not. The hang
 * policy is r5_hang.h: the first hang resets the GPU (mode 2) and runs
 * the fixed sequences and the self-test again; every context of that
 * moment is lost. A second hang, or a failed reset or self-test, turns
 * the GPU off until the next boot.
 */

#include "r5_gpu_internal.h"
#include "r5_gpu_checks.h"
#include "r5_defer.h"
#include "r5_hang.h"
#include "r5_log.h"
#include "r5_span.h"
#include "r5_wait.h"
#include "r5_sched.h"

#include <GraphicsDefs.h>
#include <KernelExport.h>
#include <OS.h>
#include <kernel.h>
#include <Drivers.h>

#include <driver_settings.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <vm/vm.h>


extern "C" bool team_is_valid(team_id id);
extern "C" team_id team_get_current_team_id(void);
/* src/system/kernel/util/Random.cpp (headers/private/kernel/util/Random.h). */
extern "C" unsigned int secure_random_value(void);


/* The start of every line, from the vendor driver ("radeon_hd" on AMD,
 * so the AMD log is unchanged). */
static const char*
gpu_log_prefix()
{
	if (gR5GpuOps.log_prefix != NULL) {
		const char* prefix = gR5GpuOps.log_prefix();
		if (prefix != NULL)
			return prefix;
	}
	return "r5gpu";
}

#define gpu_dprintf(format, ...) \
	dprintf("%s: " format, gpu_log_prefix(), ##__VA_ARGS__)

/* R5_GPU_FENCE_PAGE: written when the GPU lock is released. */
static bool sFenceAllDirty = false;
static void gpu_fence_flush();
static void gpu_fence_release(gpu_client* client);
static void gpu_fence_free_all();
static status_t gpu_fence_page_map(gpu_client* client, void* buffer,
	size_t length);

static void r5_gpu_eop();
static status_t gpu_sensor_op(uint32 op, void* buffer, size_t length);
static void gpu_fault_retire();
static status_t gpu_wait_value(gpu_client* client, volatile uint64* value,
	uint64 target, uint64 timeoutUs);
static status_t gpu_bo_map(gpu_client* client, void* buffer, size_t length);
static status_t gpu_free(void* cookie);
static status_t gpu_read(void* cookie, off_t position, void* buffer, size_t* numBytes);
static status_t gpu_write(void* cookie, off_t position, const void* buffer,
	size_t* numBytes);


int sErrorLines;
int sOnceBits;
int sDebugOn = -1;
int sSelftestOn = -1;
int sSubmitLogOn = -1;
int sTraceOn = -1;
int sRenderOn = -1;
int sDeferred = 0;
int sRetirePriority = B_NORMAL_PRIORITY;
/* One deferred VRAM free per backing at most (sMaxBo rows).
 * Overflow entries beyond sMaxBo are chained on the heap so no VRAM
 * offset is ever dropped from the allocator. */
static r5_defer* sDefer = NULL;
struct gpu_defer_overflow {
	r5_defer			entry;
	gpu_defer_overflow*	next;
};
static gpu_defer_overflow* sDeferOverflow = NULL;
static r5_file_tree* sDeferTrees = NULL;
static bool sVmFlushPending = false;
static void gpu_va_mark_dirty(r5_gpu_space* vm);

struct gpu_fence_waiter {
	ConditionVariable		cv;
	volatile uint64*		value;
	uint64					target;
	gpu_client*				client;
	gpu_fence_waiter*		next;
};
static gpu_fence_waiter* sFenceWaiters = NULL;
static int32 sEopWaiters = 0;
/* GPU performance round 1, K12: a sync-object list wait has its own
 * condition variable. With gpu_sync_wake_exact the waker checks the
 * waiter's condition first (Linux drm_syncobj wakes per callback), so an
 * end of pipe that ends nothing a waiter needs does not wake it. A reset,
 * a loss, and the switch off wake every waiter, as sEop did. */
struct gpu_sync_waiter {
	ConditionVariable		cv;
	gpu_client*				client;
	gpu_sync* const*		syncs;
	const uint64*			points;
	uint32					count;
	uint32					flags;
	gpu_sync_waiter*		next;
};
static gpu_sync_waiter* sSyncWaiters = NULL;
static int sSyncWakeExact = 0;
/* GPU performance round 1, K7 (gpu_lock_split): read-only calls leave the
 * fence block clean; area deletions wait until the lock is released; a
 * GTT buffer is made, and its memory type set, without the lock on every
 * vendor. Linux creates, maps and frees GEM objects without a submission
 * lock. Off: as before. */
static int sLockSplit = 0;
static const uint32 kDeadAreas = 64;
static area_id sDeadKernelAreas[kDeadAreas];
static uint32 sDeadKernelCount = 0;
static team_id sDeadTeam[kDeadAreas];
static area_id sDeadTeamAreas[kDeadAreas];
static uint32 sDeadTeamCount = 0;
static bigtime_t sLockTakenAt = 0;
static bigtime_t sLockStatsStart = 0;
static uint32 sLockStatsCount = 0;
static bigtime_t sLockHoldSum = 0;
static bigtime_t sLockHoldMax = 0;
static bigtime_t sLockWaitSum = 0;
static bigtime_t sLockWaitMax = 0;
static const char* gpu_ring_name(uint32 ring);
static void gpu_wake_sync_waiters(bool all);
static void gpu_wake_fence_waiters(uint64 seen);
/* K14 (docs/design/GPU-SUBMIT-QUEUE.md) */
static bool gpu_sched_done(uint64 sched);
static bool gpu_park_needed(uint64 sched);
static bool gpu_queue_waiting();
static uint32 gpu_queue_pump();
static void gpu_queue_stats(bool force);
static void gpu_queue_end_all(const char* why);
static void gpu_queue_end_client(gpu_client* client);
static bool gpu_old_version(gpu_client* client, const char* call,
	uint32 version);

/* The slot tables. They grow (gpu_tables_grow()) and do not move: a pointer
 * to a slot stays good while the GPU lock is free. */
gpu_bo* sBo = NULL;
gpu_backing* sBacking = NULL;
uint32 sMaxBo = 0;
r5_share_limits sBufferLimits = {
	R5_SHARE_MAX_BO, R5_SHARE_MAX_FILE_BO, R5_SHARE_RESERVE, 0,
	R5_SHARE_MAX_IMAGE_BYTES
};
/* #6444: what all files may hold of the computer's memory, and the last part
 * of that, only for app_server. 0 when the size of the memory is unknown. */
static uint64 sMemoryLimit = 0;
static uint64 sDesktopPart = 0;
/* What the buffers hold per domain, and app_server's share of it
 * (gpu_memory_count()). */
static uint64 sMemoryUsed[R5_GPU_DOMAIN_GTT + 1];
static uint64 sDesktopUsed[R5_GPU_DOMAIN_GTT + 1];
static uint32 sMemories = 0;
static uint32 sDesktopMemories = 0;
static uint64 sDesktopLogged = 0;
static const uint64 kDesktopLogStep = 64ull * 1024 * 1024;
/* M11 step 3b: the export counter. Only goes up; 0 is never handed out. */
static uint64 sShareCounter = 0;
gpu_job sJobs[kMaxJob];
/* GPU sensors design (13 Dec 2026): the time at least one job was on each
 * ring, in microseconds, and the time up to which it is counted. Both are
 * changed only in gpu_busy_account(), with the GPU lock. */
static uint64 sBusyUs[R5_GPU_RING_MAX];
static bigtime_t sBusyEdge[R5_GPU_RING_MAX];
/* The areas without contents of the shared address space. A file with one of
 * its own has them there (r5_file_tree). */
static gpu_prt sSharedPrts[kMaxPrt];
uint64 sHighestSequence;
/* K14 (docs/design/GPU-SUBMIT-QUEUE.md): the highest scheduler number
 * handed out. sHighestSequence above stays ring 0's. */
static uint64 sHighestSched = 0;
/* K14: at most this many jobs of one file wait in its queue for a ring. */
static const uint32 kMaxQueuedPerFile = 16;
uint64 sLastIbVa;
uint64 sLastIbList[8];
uint32 sLastIbDw[8];
uint32 sLastIbN;
/* The shared address space as the core sees it (gpu_hw_shared). */
static r5_gpu_space sSharedSpace;
static uint32 sNextFileOwner = 1;
static bool sReplacing;
benaphore sGpuLock;
ConditionVariable sEop;
bool sReady = false;
bool sLost = false;
gpu_client* sGuilty = NULL;
bool sGpuOff = false;
bool sResetting = false;
/* The computer sleeps in S0ix: like sResetting, no path reaches the chip
 * (gpu_wait_reset). Changed under the GPU lock. */
bool sSleeping = false;
uint32 sHangTest = 0;
static r5_hang sHang;
static bool sHangTestArmed = false;
static uint32 sHangTestJobs = 0;
static bigtime_t sFaultLineAt = 0;
/* The last mode-2 reset worked: the CP no longer reads old buffers, and
 * the engines of the other rings were stopped before it. */
static bool sCpStopped = false;
/* An engine of another ring did not stop (rings_stop), or nobody could tell.
 * It may still reach memory, so nothing is given back until the restart. */
static bool sRingsStuck = false;
int32 sContexts = 0;
static r5_ctx_counter sCtxCounter;
r5_pasid_ida sPasids;
gpu_client* sClientList;
void* sInfo;
static sem_id sRetireSem = -1;
static thread_id sRetireThread = -1;


bool gpu_selftest_enabled();
static bool gpu_job_blocks(const gpu_sync* sync, uint64 target, bool binary,
	uint64 before);
static void gpu_sync_host(gpu_sync* sync);
static void gpu_release_parked(uint64 seen);


/* M11 review: the device is lost and a reset stopped the CP, so nothing
 * it was given can be fetched any more. Lost without a stopped CP (the
 * hang before its reset, a second hang, a failed reset): it still may. */
static inline bool
gpu_cp_stopped_after_loss()
{
	return sLost && sCpStopped;
}
static void gpu_watchdog();
static status_t gpu_file_root(gpu_client* client);
static void gpu_defer_reclaim(uint64 seen);
static void gpu_hang_test_step();
static bool gpu_caller_is_app_server();
static bool gpu_caller_is_selftest();
static status_t gpu_bo_fill(gpu_client* client, gpu_bo* bo, r5_gpu_bo* request,
	uint64 bytes);
static void gpu_share_purge(bigtime_t now);



/* The vendor's page table of an address space. NULL stays NULL. */
static inline void*
gpu_space_vm(r5_gpu_space* space)
{
	return space != NULL ? space->vm : NULL;
}


static bool
gpu_hw_map(r5_gpu_space* vm, uint64 va, uint64 pte)
{
	if (gR5GpuOps.vm_map == NULL)
		return false;
	return gR5GpuOps.vm_map(gpu_space_vm(vm), va, pte) != 0;
}


/* K10: one vendor fence for every vm_map of a call; see vm_map_batch.
 * gpu_debug adds the call's time per MiB to the 10 s line. */
static bigtime_t sVaStatsStart = 0;
static uint64 sVaStatsBytes = 0;
static bigtime_t sVaStatsTime = 0;
static uint32 sVaStatsCalls = 0;


struct GpuMapBatch {
	GpuMapBatch(uint64 bytes)
		:
		fBytes(bytes),
		fStart(sDebugOn > 0 ? system_time() : 0)
	{
		if (gR5GpuOps.vm_map_batch != NULL)
			gR5GpuOps.vm_map_batch(1);
	}

	~GpuMapBatch()
	{
		if (gR5GpuOps.vm_map_batch != NULL)
			gR5GpuOps.vm_map_batch(0);
		if (sDebugOn <= 0 || fStart == 0)
			return;
		bigtime_t now = system_time();
		sVaStatsCalls++;
		sVaStatsBytes += fBytes;
		sVaStatsTime += now - fStart;
		if (sVaStatsStart == 0)
			sVaStatsStart = now;
		if (now - sVaStatsStart < 10000000)
			return;
		uint64 mib = sVaStatsBytes >> 20;
		gpu_dprintf("10 s va_map %lu calls %llu MiB us per MiB %lld\n",
			(unsigned long)sVaStatsCalls, (unsigned long long)mib,
			mib != 0 ? (long long)(sVaStatsTime / (bigtime_t)mib) : 0LL);
		sVaStatsStart = now;
		sVaStatsBytes = 0;
		sVaStatsTime = 0;
		sVaStatsCalls = 0;
	}

	uint64		fBytes;
	bigtime_t	fStart;
};


static bool
gpu_hw_lookup(r5_gpu_space* vm, uint64 va)
{
	if (gR5GpuOps.vm_lookup == NULL)
		return false;
	return gR5GpuOps.vm_lookup(gpu_space_vm(vm), va) != 0;
}


static bool
gpu_hw_prt(r5_gpu_space* vm, uint64 va)
{
	if (gR5GpuOps.map_prt == NULL)
		return false;
	return gR5GpuOps.map_prt(gpu_space_vm(vm), va) != 0;
}


/* Page-table pages the address space uses now. */
static uint32
gpu_hw_vm_pages(r5_gpu_space* vm)
{
	if (vm == NULL || gR5GpuOps.vm_pages == NULL)
		return 0;
	return gR5GpuOps.vm_pages(vm->vm);
}


static uint32
gpu_hw_vm_capacity(r5_gpu_space* vm)
{
	if (vm == NULL || gR5GpuOps.vm_capacity == NULL)
		return 0;
	return gR5GpuOps.vm_capacity(vm->vm);
}


static bool
gpu_hw_flush()
{
	if (gR5GpuOps.vm_flush == NULL)
		return false;
	return gR5GpuOps.vm_flush() != 0;
}


static bool
gpu_hw_prepare()
{
	if (gR5GpuOps.vmid_prepare == NULL)
		return false;
	return gR5GpuOps.vmid_prepare() != 0;
}


static int
gpu_hw_per_file()
{
	if (gR5GpuOps.vmid_per_file == NULL)
		return -1;
	return gR5GpuOps.vmid_per_file() ? 1 : 0;
}


static r5_gpu_space*
gpu_hw_shared()
{
	if (gR5GpuOps.shared_vm == NULL)
		return NULL;
	void* vm = gR5GpuOps.shared_vm();
	if (vm == NULL)
		return NULL;
	sSharedSpace.vm = vm;
	sSharedSpace.tree = NULL;
	return &sSharedSpace;
}


static uint64
gpu_hw_seen()
{
	if (gR5GpuOps.user_seen == NULL)
		return 0;
	return gR5GpuOps.user_seen();
}


/* Video decoding, step A2: the rings next to ring 0. A driver has all of
 * these entries or none (r5_gpu_backend.h). */
static inline bool
gpu_rings_offered()
{
	return gR5GpuOps.engine_info != NULL && gR5GpuOps.ring_usable != NULL
		&& gR5GpuOps.ring_check != NULL && gR5GpuOps.ring_room != NULL
		&& gR5GpuOps.ring_submit != NULL && gR5GpuOps.ring_seen != NULL
		&& gR5GpuOps.ring_holds != NULL && gR5GpuOps.rings_stop != NULL;
}


/* Whether CS_SUBMIT takes jobs for a ring other than ring 0. During a reset
 * and a sleep it does not, and the driver is not asked: it may read a
 * register. */
static bool
gpu_ring_usable(uint32 ring)
{
	return ring != 0 && ring < R5_GPU_RING_MAX && gpu_rings_offered()
		&& !sResetting && !sSleeping && gR5GpuOps.ring_usable(ring) != 0;
}


/* The highest sequence of each ring that is done. */
struct gpu_rings_seen {
	uint64			ring[R5_GPU_RING_MAX];
};


static gpu_rings_seen
gpu_hw_rings_seen()
{
	gpu_rings_seen seen;
	seen.ring[0] = gpu_hw_seen();
	bool offered = gpu_rings_offered();
	for (uint32 i = 1; i < R5_GPU_RING_MAX; i++)
		seen.ring[i] = offered ? gR5GpuOps.ring_seen(i) : 0;
	return seen;
}


/* The job went to its ring, and that ring is past it. */
static inline bool
gpu_job_passed(const gpu_job* job, const gpu_rings_seen& seen)
{
	return job->written && job->sequence <= seen.ring[job->ring];
}


/* Stops the engines of the rings next to ring 0. Drops the GPU lock, so with
 * sResetting set. False: one of them may still reach memory. */
static bool
gpu_rings_stop()
{
	if (!gpu_rings_offered())
		return true;
	if (!sRingsStuck) {
		gpu_unlock();
		bool stopped = gR5GpuOps.rings_stop(sInfo) == 0;
		gpu_lock();
		if (!stopped) {
			sRingsStuck = true;
			gpu_dprintf("gpu: another ring did not stop\n");
		}
	}
	return !sRingsStuck;
}


/* A job of this file tree may still use its page table on a ring other than
 * ring 0. Ring 0's jobs are as_busy_until's. After a stop that failed, the
 * driver is not asked: the table stays until the restart. */
static bool
gpu_rings_hold(const r5_file_tree* tree)
{
	return tree->owner != 0 && gpu_rings_offered()
		&& (sRingsStuck || gR5GpuOps.ring_holds(tree->owner) != 0);
}


static void
gpu_hw_vram_free(uint64 offset)
{
	if (gR5GpuOps.vram_free != NULL)
		gR5GpuOps.vram_free(offset);
}


static void
gpu_hw_dump(const char* why)
{
	if (gR5GpuOps.dump != NULL)
		gR5GpuOps.dump(why);
}


bool
gpu_debug_enabled()
{
	if (sDebugOn < 0)
		gpu_cache_log_settings();
	return sDebugOn != 0;
}


bool
gpu_submit_log_enabled()
{
	if (sSubmitLogOn < 0)
		gpu_cache_log_settings();
	return sSubmitLogOn != 0;
}


bool
gpu_dump_begin()
{
	return r5_log_allow(0, 0, R5_LOG_DUMP, &sErrorLines, &sOnceBits, -1) != 0;
}


bool
gpu_dump_line()
{
	return r5_log_allow(0, 0, R5_LOG_DUMP, &sErrorLines, &sOnceBits, 0) != 0;
}


static bool
gpu_error_line()
{
	return r5_log_allow(0, 0, R5_LOG_ERROR, &sErrorLines, &sOnceBits, 0) != 0;
}


bool
r5_gpu_log_error()
{
	return gpu_error_line();
}

bool
gpu_trace_enabled()
{
	if (sTraceOn < 0)
		gpu_cache_log_settings();
	return sTraceOn != 0;
}


/* The four lines that filled stick 62. The first 20 of each kind stay
 * in full. After that, one line every 10 s, the same interval app_server
 * already uses for its gpu_debug report (kReportInterval). gpu_trace
 * prints every call and does not summarize. */
static const int32 kGpuLogFull = 20;
static const bigtime_t kGpuLogInterval = 10000000;
static const int kGpuLogSubmit = 0;
static const int kGpuLogVa = 1;
static const int kGpuLogBo = 2;
static const int kGpuLogCu = 3;
static const int kGpuLogKinds = 4;

static int32 sLogFull[kGpuLogKinds];
static int32 sLogCount[kGpuLogKinds];
static int32 sLogDwMax;
static int32 sLogGtt;
static int32 sLogVram;
static int32 sLogWc;
static bigtime_t sLogWindow;
static int32 sLogFlush;


static bool
gpu_log_watched(int kind)
{
	if (gpu_trace_enabled() || gpu_debug_enabled())
		return true;
	return kind == kGpuLogBo && gpu_selftest_enabled();
}


static bool
gpu_log_full(int kind)
{
	if (gpu_trace_enabled())
		return true;
	return atomic_add(&sLogFull[kind], 1) < kGpuLogFull;
}


static void
gpu_log_summary(bigtime_t now)
{
	if (gpu_trace_enabled())
		return;
	if (sLogWindow == 0) {
		sLogWindow = now;
		return;
	}
	if (now - sLogWindow < kGpuLogInterval)
		return;
	if (atomic_add(&sLogFlush, 1) != 0) {
		atomic_add(&sLogFlush, -1);
		return;
	}
	if (now - sLogWindow < kGpuLogInterval) {
		atomic_add(&sLogFlush, -1);
		return;
	}
	int32 submits = atomic_get(&sLogCount[kGpuLogSubmit]);
	int32 maps = atomic_get(&sLogCount[kGpuLogVa]);
	int32 creates = atomic_get(&sLogCount[kGpuLogBo]);
	int32 cus = atomic_get(&sLogCount[kGpuLogCu]);
	int32 dwMax = atomic_get(&sLogDwMax);
	int32 gtt = atomic_get(&sLogGtt);
	int32 vram = atomic_get(&sLogVram);
	int32 wc = atomic_get(&sLogWc);
	atomic_set(&sLogCount[kGpuLogSubmit], 0);
	atomic_set(&sLogCount[kGpuLogVa], 0);
	atomic_set(&sLogCount[kGpuLogBo], 0);
	atomic_set(&sLogCount[kGpuLogCu], 0);
	atomic_set(&sLogDwMax, 0);
	atomic_set(&sLogGtt, 0);
	atomic_set(&sLogVram, 0);
	atomic_set(&sLogWc, 0);
	sLogWindow = now;
	atomic_add(&sLogFlush, -1);
	if (submits == 0 && maps == 0 && creates == 0 && cus == 0)
		return;
	gpu_dprintf("10 s submits %lu dw max %lu va maps %lu "
		"bo creates %lu (gtt %lu vram %lu, wc %lu) cu %lu\n",
		(unsigned long)submits, (unsigned long)dwMax, (unsigned long)maps,
		(unsigned long)creates, (unsigned long)gtt, (unsigned long)vram,
		(unsigned long)wc, (unsigned long)cus);
}


static void
gpu_log_bump(int kind, bigtime_t now)
{
	atomic_add(&sLogCount[kind], 1);
	gpu_log_summary(now);
}


void
gpu_log_submit(uint64 va, uint32 dwords, uint32 flags)
{
	if (!gpu_log_watched(kGpuLogSubmit))
		return;
	bigtime_t now = system_time();
	if (gpu_log_full(kGpuLogSubmit)) {
		gpu_dprintf("t %lld submit ib va %016llx dw %lu flags %lu\n",
			(long long)now, (unsigned long long)va,
			(unsigned long)dwords, (unsigned long)flags);
	}
	if (gpu_trace_enabled())
		return;
	if ((int32)dwords > atomic_get(&sLogDwMax))
		atomic_set(&sLogDwMax, (int32)dwords);
	gpu_log_bump(kGpuLogSubmit, now);
}


void
gpu_log_va_map(uint64 va, uint64 bytes, uint32 domain)
{
	if (!gpu_log_watched(kGpuLogVa))
		return;
	bigtime_t now = system_time();
	if (gpu_log_full(kGpuLogVa)) {
		gpu_dprintf("t %lld va map %016llx bytes %llu domain %lu\n",
			(long long)now, (unsigned long long)va,
			(unsigned long long)bytes, (unsigned long)domain);
	}
	if (gpu_trace_enabled())
		return;
	gpu_log_bump(kGpuLogVa, now);
}


void
gpu_log_bo(uint32 domain, uint32 requested, uint32 used, uint64 bytes,
	int snooped)
{
	if (!gpu_log_watched(kGpuLogBo))
		return;
	if (gpu_log_full(kGpuLogBo)) {
		gpu_dprintf("bo domain %lu requested %08lx used %08lx "
			"bytes %llu snooped %d\n",
			(unsigned long)domain, (unsigned long)requested,
			(unsigned long)used, (unsigned long long)bytes, snooped);
	}
	if (gpu_trace_enabled())
		return;
	if (domain == R5_GPU_DOMAIN_GTT)
		atomic_add(&sLogGtt, 1);
	else if (domain == R5_GPU_DOMAIN_VRAM)
		atomic_add(&sLogVram, 1);
	if ((used & R5_GPU_BO_WC) != 0)
		atomic_add(&sLogWc, 1);
	gpu_log_bump(kGpuLogBo, system_time());
}


void
gpu_log_cu(uint32 cc, uint32 user, uint32 active, uint32 bitmap)
{
	if (!gpu_log_watched(kGpuLogCu))
		return;
	bigtime_t now = system_time();
	if (gpu_log_full(kGpuLogCu)) {
		gpu_dprintf("t %lld gfx9 cu cc %08lx user %08lx "
			"active %lu bitmap %08lx\n",
			(long long)now, (unsigned long)cc, (unsigned long)user,
			(unsigned long)active, (unsigned long)bitmap);
	}
	if (gpu_trace_enabled())
		return;
	gpu_log_bump(kGpuLogCu, now);
}



/* The first 32 refusals in a boot. Later ones still return the status. */
status_t
gpu_refuse(const char* op, const char* why, status_t status, uint32 handle,
	uint32 domain, uint64 bytes, uint64 va, uint64 offset, uint64 mapBytes,
	uint32 flags)
{
	if (gpu_error_line()) {
		gpu_dprintf("refuse %s %s status %#x handle %lu domain %lu "
			"bytes %llu va %#llx offset %llu map %llu flags %#lx\n",
			op, why, (unsigned)status, (unsigned long)handle,
			(unsigned long)domain, (unsigned long long)bytes,
			(unsigned long long)va, (unsigned long long)offset,
			(unsigned long long)mapBytes, (unsigned long)flags);
	}
	return status;
}


/* VRAM full (the file's limit or the pool). The R5 DRM library makes the
 * buffer in GTT then, as Linux amdgpu_gem_create_ioctl() does, so this
 * is printed once per boot and does not use up the 32 error lines. */
static status_t
gpu_refuse_vram_full(uint64 bytes, uint32 flags)
{
	if (r5_log_allow(0, 0, R5_LOG_ONCE, &sErrorLines, &sOnceBits,
			R5_ONCE_VRAM_FULL)) {
		gpu_dprintf("refuse BO_CREATE vram full bytes %llu flags %#lx; "
			"later ones are not printed\n", (unsigned long long)bytes,
			(unsigned long)flags);
	}
	return B_NO_MEMORY;
}


/* What this file may hold of the computer's memory: app_server all of what
 * GPU buffers may lock, a program that without the part for app_server
 * (docs/GPU-ARCHITECTURE.md, "Memory limits per address space"). 0 when the
 * size of the memory is unknown. */
uint64
gpu_gtt_limit(const gpu_client* client)
{
	return sMemoryLimit - (client->desktop ? 0 : sDesktopPart);
}


bool
gpu_render_enabled()
{
	if (sRenderOn < 0)
		gpu_cache_log_settings();
	return sRenderOn != 0;
}


// #pragma mark - M10 which path is used


static uint32 sLevel = R5_GPU_LEVEL_NONE;
/* K5's retire thread priority on a release-supported GPU (stick 1 of
 * GPU performance round 1, 15 Dec 2026). */
static const int kRetirePriorityDefault = 20;
static int sOptOut = 0;
bool sAvailable = false;


extern "C" void
r5_gpu_set_level(uint32_t level, int optOut)
{
	sLevel = level;
	sOptOut = optOut ? 1 : 0;
	/* r5_gpu_init read the cached switches before the level was known. */
	gpu_cache_log_settings();
}


extern "C" int
r5_gpu_switch_named(void* settings, const char* name)
{
	int named = -1;
	if (settings != NULL) {
		/* Named when the two possible defaults give different answers. */
		bool ifOff = get_driver_boolean_parameter(settings, name, false, true);
		bool ifOn = get_driver_boolean_parameter(settings, name, true, true);
		if (ifOff == ifOn)
			named = ifOn ? 1 : 0;
	}
	return r5_gpu_switch(sLevel, sOptOut, named);
}


/* GPU performance round 1, P3: the core's own switches. A vendor calls
 * this from gpu_cache_log_settings() with its settings file, or NULL.
 * Stick 1 of round 1 (15 Dec 2026) made all three default on for a
 * release-supported GPU, like the ring switches (r5_gpu_switch_named());
 * "false", or a priority, in the settings still wins. Every other GPU
 * keeps them off until the settings name them. r5_gpu_set_level() calls
 * the vendor's gpu_cache_log_settings() again once the level is known. */
void
r5_gpu_core_settings(void* settings)
{
	int priority = B_NORMAL_PRIORITY;
	/* K5: Linux retires in the end-of-pipe interrupt
	 * (amdgpu_fence_process); here a thread does, at the priority
	 * named, from 1 to B_REAL_TIME_DISPLAY_PRIORITY. Stick 1 ran 20. */
	if (r5_gpu_switch(sLevel, sOptOut, -1))
		priority = kRetirePriorityDefault;
	if (settings != NULL) {
		const char* value = get_driver_parameter(settings,
			"gpu_retire_priority", NULL, NULL);
		if (value != NULL) {
			/* "false" (or off, no, 0) is the opt-out, as for the other
			 * switches: back to B_NORMAL_PRIORITY. */
			if (!get_driver_boolean_parameter(settings,
					"gpu_retire_priority", true, true))
				priority = B_NORMAL_PRIORITY;
			else {
				long asked = strtol(value, NULL, 10);
				if (asked >= 1 && asked <= B_REAL_TIME_DISPLAY_PRIORITY)
					priority = (int)asked;
			}
		}
	}
	sRetirePriority = priority;
	/* r5_gpu_init() starts the retire thread before the vendor knows the
	 * level; the second read, from r5_gpu_set_level(), moves it. */
	if (sRetireThread >= 0)
		set_thread_priority(sRetireThread, priority);
	/* K12: wake a sync-object list wait only when its condition holds
	 * (off: every end of pipe wakes every waiter, as before). */
	sSyncWakeExact = r5_gpu_switch_named(settings, "gpu_sync_wake_exact");
	/* K7: area work outside the GPU lock, a clean block on reads. */
	sLockSplit = r5_gpu_switch_named(settings, "gpu_lock_split");
}


extern "C" void
r5_gpu_report_checks(int switchedOff, int firmwareOk, int selftestOk)
{
	const char* reason = r5_gpu_check_reason(sLevel, sOptOut, switchedOff,
		firmwareOk, selftestOk);
	gpu_lock();
	sAvailable = reason == NULL && !sGpuOff;
	/* Refuse new contexts and submits, as after a second hang. A GPU
	 * that was never release-supported keeps its development path. */
	if (reason != NULL && sLevel == R5_GPU_LEVEL_RELEASE)
		sGpuOff = true;
	gpu_unlock();
	if (reason == NULL)
		gpu_dprintf("gpu available\n");
	else
		gpu_dprintf("gpu not available: %s\n", reason);
}


void
gpu_lock()
{
	if (sDebugOn <= 0) {
		ACQUIRE_BEN(sGpuLock);
		return;
	}
	bigtime_t asked = system_time();
	ACQUIRE_BEN(sGpuLock);
	sLockTakenAt = system_time();
	bigtime_t waited = sLockTakenAt - asked;
	sLockWaitSum += waited;
	if (waited > sLockWaitMax)
		sLockWaitMax = waited;
}


/* K7: a kernel area is deleted after the lock is released; when the list
 * is full, at once, as before. Called with the lock held. */
static void
gpu_delete_area_later(area_id area)
{
	if (area < 0)
		return;
	if (sLockSplit <= 0 || sDeadKernelCount >= kDeadAreas) {
		delete_area(area);
		return;
	}
	sDeadKernelAreas[sDeadKernelCount++] = area;
}


/* K7: the same for a user clone in a team. */
static void
gpu_delete_team_area_later(team_id team, area_id area)
{
	if (area < 0)
		return;
	if (sLockSplit <= 0 || sDeadTeamCount >= kDeadAreas) {
		if (team_is_valid(team))
			vm_delete_area(team, area, true);
		return;
	}
	sDeadTeam[sDeadTeamCount] = team;
	sDeadTeamAreas[sDeadTeamCount++] = area;
}


bool
gpu_try_lock(bigtime_t timeout)
{
	bigtime_t end = system_time() + timeout;
	for (;;) {
		if (atomic_test_and_set(&sGpuLock.ben, 1, 0) == 0)
			return true;
		if (system_time() >= end)
			return false;
		snooze(10000);
	}
}


void
gpu_unlock()
{
	/* Every fence block shows the state this release leaves, before any
	 * other thread can take the lock (R5_GPU_FENCE_PAGE). */
	gpu_fence_flush();
	area_id kernelAreas[kDeadAreas];
	team_id teams[kDeadAreas];
	area_id teamAreas[kDeadAreas];
	uint32 kernelCount = sDeadKernelCount;
	uint32 teamCount = sDeadTeamCount;
	if (kernelCount != 0)
		memcpy(kernelAreas, sDeadKernelAreas, kernelCount * sizeof(area_id));
	if (teamCount != 0) {
		memcpy(teams, sDeadTeam, teamCount * sizeof(team_id));
		memcpy(teamAreas, sDeadTeamAreas, teamCount * sizeof(area_id));
	}
	sDeadKernelCount = 0;
	sDeadTeamCount = 0;
	bool report = false;
	uint32 count = 0;
	bigtime_t holdAvg = 0;
	bigtime_t holdMax = 0;
	bigtime_t waitAvg = 0;
	bigtime_t waitMax = 0;
	if (sDebugOn > 0 && sLockTakenAt != 0) {
		bigtime_t now = system_time();
		bigtime_t held = now - sLockTakenAt;
		sLockTakenAt = 0;
		sLockStatsCount++;
		sLockHoldSum += held;
		if (held > sLockHoldMax)
			sLockHoldMax = held;
		if (sLockStatsStart == 0)
			sLockStatsStart = now;
		if (now - sLockStatsStart >= 10000000) {
			report = true;
			count = sLockStatsCount;
			holdAvg = sLockHoldSum / sLockStatsCount;
			holdMax = sLockHoldMax;
			waitAvg = sLockWaitSum / sLockStatsCount;
			waitMax = sLockWaitMax;
			sLockStatsStart = now;
			sLockStatsCount = 0;
			sLockHoldSum = 0;
			sLockHoldMax = 0;
			sLockWaitSum = 0;
			sLockWaitMax = 0;
		}
	}
	RELEASE_BEN(sGpuLock);
	for (uint32 i = 0; i < kernelCount; i++)
		delete_area(kernelAreas[i]);
	for (uint32 i = 0; i < teamCount; i++) {
		if (team_is_valid(teams[i]))
			vm_delete_area(teams[i], teamAreas[i], true);
	}
	if (report) {
		gpu_dprintf("10 s gpu lock %lu hold us avg %lld max %lld wait us "
			"avg %lld max %lld split %d\n", (unsigned long)count,
			(long long)holdAvg, (long long)holdMax, (long long)waitAvg,
			(long long)waitMax, sLockSplit > 0 ? 1 : 0);
	}
}


void
gpu_detach_clients()
{
	sFenceAllDirty = true;
	for (gpu_client* client = sClientList; client != NULL;
			client = client->next) {
		client->lost = true;
	}
	for (uint32 i = 0; i < kMaxJob; i++)
		sJobs[i].live = false;
	gpu_wake_fence_waiters(0);
	sEop.NotifyAll();
	gpu_wake_sync_waiters(true);
}


void
gpu_lost(void* info, const char* why)
{
	if (sLost)
		return;
	sLost = true;
	sFenceAllDirty = true;
	(void)info;
	for (uint32 i = 0; i < kMaxJob; i++)
		sJobs[i].live = false;
	gpu_wake_fence_waiters(gpu_hw_seen());
	sEop.NotifyAll();
	gpu_wake_sync_waiters(true);
	gpu_hw_dump(why);
}


status_t
gpu_copy_in(void* buffer, size_t length, void* local, size_t bytes)
{
	if (buffer == NULL || bytes < 8 || length < bytes)
		return B_BAD_VALUE;
	if (!is_user_address_range(buffer, bytes))
		return B_BAD_ADDRESS;
	if (user_memcpy(local, buffer, bytes) != B_OK)
		return B_BAD_ADDRESS;
	uint32 size = *(uint32*)local;
	if (size != (uint32)bytes || size > length)
		return B_BAD_VALUE;
	return B_OK;
}


status_t
gpu_copy_out(void* buffer, size_t length, const void* local, size_t bytes)
{
	if (!is_user_address_range(buffer, bytes) || length < bytes)
		return B_BAD_ADDRESS;
	if (user_memcpy(buffer, local, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


static status_t
gpu_copy_user(void* local, uint64 address, size_t bytes)
{
	if (bytes == 0)
		return B_OK;
	const void* user = (const void*)(addr_t)address;
	if (!is_user_address_range(user, bytes))
		return B_BAD_ADDRESS;
	if (user_memcpy(local, user, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


/* The other way: a user array named by a 64-bit address inside a request.
 * user_memcpy itself does not check where it writes (kernel audit K1). */
static status_t
gpu_copy_to_user(uint64 address, const void* local, size_t bytes)
{
	if (bytes == 0)
		return B_OK;
	void* user = (void*)(addr_t)address;
	if (!is_user_address_range(user, bytes))
		return B_BAD_ADDRESS;
	if (user_memcpy(user, local, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


static bool
gpu_retire_has_work()
{
	if (sHangTest != 0 && sHangTestArmed)
		return true;
	/* Any live job still needs r5_gpu_eop() to retire it and signal its
	 * syncobjs, even if the hardware fence already landed. Mirrors Linux
	 * amdgpu_fence_schedule_fallback keeping the fallback timer armed while
	 * unretired fences remain on the ring. */
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (sJobs[i].live)
			return true;
	}
	/* A closed file's page table that another ring may still use: no job
	 * and no interrupt says when that ends, so look once a second. Not once
	 * the GPU is off: then it may never end. */
	return sDeferTrees != NULL && gpu_rings_offered() && !sGpuOff;
}


/* GPU performance round 1, K5: the time from a wake (the end-of-pipe
 * interrupt) to the retire pass, every 10 s under gpu_debug. */
static int64 sRetireWakeAt = 0;
static bigtime_t sRetireStatsStart = 0;
static uint32 sRetireStatsCount = 0;
static bigtime_t sRetireStatsSum = 0;
static bigtime_t sRetireStatsMax = 0;


static void
gpu_retire_note(status_t got)
{
	if (sDebugOn <= 0)
		return;
	bigtime_t now = system_time();
	int64 at = atomic_get_and_set64(&sRetireWakeAt, 0);
	if (got == B_OK && at > 0 && now >= at) {
		bigtime_t late = now - at;
		sRetireStatsCount++;
		sRetireStatsSum += late;
		if (late > sRetireStatsMax)
			sRetireStatsMax = late;
	}
	if (sRetireStatsStart == 0)
		sRetireStatsStart = now;
	if (now - sRetireStatsStart < 10000000)
		return;
	gpu_dprintf("10 s retire wakes %lu late us avg %lld max %lld "
		"priority %d\n", (unsigned long)sRetireStatsCount,
		sRetireStatsCount != 0
			? (long long)(sRetireStatsSum / sRetireStatsCount) : 0LL,
		(long long)sRetireStatsMax, sRetirePriority);
	sRetireStatsStart = now;
	sRetireStatsCount = 0;
	sRetireStatsSum = 0;
	sRetireStatsMax = 0;
}


static status_t
gpu_retire_thread(void* data)
{
	(void)data;
	/* GPU performance round 1, K5: the lock once per pass. Whether jobs are
	 * still in flight is read at the end of the pass, under that lock. */
	gpu_lock();
	bool busy = gpu_retire_has_work();
	gpu_unlock();
	while (sReady) {
		/* K14: while a job waits in a queue, look again soon; without the
		 * interrupt nothing else says the ring has room. */
		status_t got = busy
			? acquire_sem_etc(sRetireSem, 1, B_RELATIVE_TIMEOUT,
				gpu_queue_waiting() ? 2000 : 1000000)
			: acquire_sem(sRetireSem);
		if (!sReady)
			break;
		if (got != B_OK && got != B_TIMED_OUT)
			break;
		gpu_retire_note(got);
		gpu_lock();
		gpu_wait_reset();
		if (!sReady) {
			gpu_unlock();
			break;
		}
		/* The one-second timeout is active only while jobs are in flight.
		 * Retire from the user fence first, then look at what is left. */
		r5_gpu_eop();
		gpu_fault_retire();
		gpu_release_parked(gpu_hw_seen());
		gpu_hw_dump(NULL);
		gpu_watchdog();
		gpu_hang_test_step();
		/* K14: write what waits in the queues, then retire what that
		 * already finished. */
		if (gpu_queue_pump() > 0)
			r5_gpu_eop();
		gpu_queue_stats(false);
		busy = gpu_retire_has_work();
		gpu_unlock();
	}
	return B_OK;
}


static int32 sRetireWakes = 0;


extern "C" void
r5_gpu_retire_wake()
{
	atomic_add(&sRetireWakes, 1);
	if (sDebugOn > 0)
		atomic_test_and_set64(&sRetireWakeAt, system_time(), 0);
	if (sRetireSem >= 0)
		release_sem_etc(sRetireSem, 1, B_DO_NOT_RESCHEDULE);
}


extern "C" uint32
r5_gpu_retire_wakes()
{
	return (uint32)sRetireWakes;
}


/* The slot tables reserve the addresses for all slots that the limits allow
 * and get memory for some at a time, as the kernel's table of semaphores. */
static const uint32 kSlotStep = 1024;

struct gpu_table {
	const char*	name;
	void**		base;
	size_t		slotSize;
	size_t		backed;
};

static gpu_table sTables[] = {
	{ "r5 gpu buffers", (void**)&sBo, sizeof(gpu_bo), 0 },
	{ "r5 gpu backings", (void**)&sBacking, sizeof(gpu_backing), 0 },
	{ "r5 gpu deferred", (void**)&sDefer, sizeof(r5_defer), 0 }
};


static size_t
gpu_table_bytes(const gpu_table& table, uint32 slots)
{
	return (table.slotSize * slots + B_PAGE_SIZE - 1)
		& ~(size_t)(B_PAGE_SIZE - 1);
}


/* Memory for kSlotStep more slots. The new part is cleared, which is a free
 * slot. It does not wait for memory: the caller has the GPU lock. What one
 * table got stays when the next one gets nothing. */
static bool
gpu_tables_grow()
{
	uint32 slots = sBufferLimits.max_bo - sMaxBo;
	if (slots == 0)
		return false;
	slots = sMaxBo + (slots < kSlotStep ? slots : kSlotStep);
	for (uint32 i = 0; i < B_COUNT_OF(sTables); i++) {
		gpu_table& table = sTables[i];
		size_t bytes = gpu_table_bytes(table, slots);
		if (bytes <= table.backed)
			continue;
		virtual_address_restrictions where = {};
		where.address = (uint8*)*table.base + table.backed;
		where.address_specification = B_EXACT_ADDRESS;
		physical_address_restrictions physical = {};
		void* address = NULL;
		area_id area = create_area_etc(B_SYSTEM_TEAM, table.name,
			bytes - table.backed, B_FULL_LOCK,
			B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, CREATE_AREA_DONT_WAIT,
			0, &where, &physical, &address);
		if (area < 0)
			return false;
		table.backed = bytes;
	}
	sMaxBo = slots;
	return true;
}


/* Once. The tables stay for the life of the driver. */
static bool
gpu_tables_init()
{
	if (sMaxBo != 0)
		return true;
	system_info info;
	uint64 memory = 0;
	if (get_system_info(&info) == B_OK)
		memory = (uint64)info.max_pages * B_PAGE_SIZE;
	r5_share_limits_for(&sBufferLimits, memory);
	sMemoryLimit = r5_share_memory_limit(memory);
	sDesktopPart = r5_share_desktop_part(memory);
	for (uint32 i = 0; i < B_COUNT_OF(sTables); i++) {
		gpu_table& table = sTables[i];
		if (*table.base != NULL)
			continue;
		void* base = NULL;
		if (vm_reserve_address_range(B_SYSTEM_TEAM, &base,
				B_ANY_KERNEL_ADDRESS,
				gpu_table_bytes(table, sBufferLimits.max_bo), 0) != B_OK)
			return false;
		*table.base = base;
	}
	if (!gpu_tables_grow())
		return false;
	gpu_dprintf("programs may hold %llu MB of the computer's memory, "
		"app_server %llu MB more, all %lu buffers\n",
		(unsigned long long)((sMemoryLimit - sDesktopPart) >> 20),
		(unsigned long long)(sDesktopPart >> 20),
		(unsigned long)sBufferLimits.max_bo);
	return true;
}


extern "C" void
r5_gpu_init()
{
	if (sReady)
		return;
	gpu_cache_log_settings();
	if (!gpu_tables_init())
		return;
	(void)INIT_BEN(sGpuLock, r5 gpu);
	sEop.Init(&sEop, "r5 gpu eop");
	sRetireSem = create_sem(0, "r5 gpu retire");
	sReady = true;
	if (sRetireSem >= 0) {
		sRetireThread = spawn_kernel_thread(gpu_retire_thread,
			"r5 gpu retire", sRetirePriority, NULL);
		if (sRetireThread >= 0)
			resume_thread(sRetireThread);
	}
}


extern "C" void
r5_gpu_uninit()
{
	if (sReady) {
		gpu_lock();
		/* K14: jobs still in a queue are not written any more; before the
		 * vendor's stop, which does not change. */
		gpu_queue_end_all("stop");
		gpu_fence_free_all();
		gpu_unlock();
	}
	sReady = false;
	if (sRetireSem >= 0)
		release_sem(sRetireSem);
	if (sRetireThread >= 0) {
		status_t result = B_OK;
		wait_for_thread(sRetireThread, &result);
		sRetireThread = -1;
	}
	if (sRetireSem >= 0) {
		delete_sem(sRetireSem);
		sRetireSem = -1;
	}
}


static r5_gpu_space*
gpu_vm(gpu_client* client)
{
	if (client != NULL && client->tree != NULL)
		return &client->tree->space;
	return gpu_hw_shared();
}


static r5_file_tree*
gpu_tree_of(r5_gpu_space* vm)
{
	if (vm == NULL || vm == gpu_hw_shared())
		return NULL;
	return vm->tree;
}


static void
r5_file_tree_destroy(r5_file_tree* tree, uint64 seen)
{
	if (tree->owner != 0 && gR5GpuOps.as_release != NULL)
		gR5GpuOps.as_release(tree->owner, seen);
	if (gR5GpuOps.file_vm_destroy != NULL)
		gR5GpuOps.file_vm_destroy(tree->space.vm);
	free(tree);
}


static void
r5_file_tree_free(r5_file_tree* tree)
{
	uint64 seen = gpu_cp_stopped_after_loss() ? ~0ull : gpu_hw_seen();
	if (seen != ~0ull && tree->seen > seen)
		seen = tree->seen;
	uint64 busyFence = 0;
	if (tree->owner != 0 && seen != ~0ull) {
		busyFence = gR5GpuOps.as_busy_until != NULL
			? gR5GpuOps.as_busy_until(tree->owner) : 0;
		if (busyFence <= seen)
			busyFence = 0;
	}
	if (busyFence != 0 || gpu_rings_hold(tree)) {
		tree->deferFence = busyFence;
		tree->deferNext = sDeferTrees;
		sDeferTrees = tree;
		/* The thread may sleep without a time limit (gpu_retire_has_work). */
		r5_gpu_retire_wake();
		return;
	}
	r5_file_tree_destroy(tree, seen);
}


void
r5_file_tree_drop(r5_file_tree* tree)
{
	if (tree == NULL)
		return;
	if (r5_file_count_drop(&tree->count, (int32)tree->pagesN))
		r5_file_tree_free(tree);
}


void
gpu_bo_hold_tree(gpu_bo* bo)
{
	if (bo->hold != NULL)
		return;
	for (uint32 i = 0; i < kMaxRange; i++) {
		if (!bo->ranges[i].live)
			continue;
		r5_file_tree* tree = gpu_tree_of(bo->ranges[i].vm);
		if (tree == NULL)
			continue;
		r5_file_count_hold(&tree->count);
		bo->hold = tree;
		return;
	}
}


static void
gpu_bo_unmap(gpu_bo* bo)
{
	bool any = false;
	for (uint32 i = 0; i < kMaxRange; i++) {
		gpu_range* range = &bo->ranges[i];
		if (!range->live)
			continue;
		r5_gpu_space* vm = range->vm != NULL ? range->vm : gpu_hw_shared();
		for (uint64 page = 0; page < range->bytes; page += 4096)
			gpu_hw_map(vm, range->va + page, 0);
		if (range->bytes != 0) {
			gpu_va_mark_dirty(vm);
			any = true;
		}
		range->live = false;
		range->vm = NULL;
	}
	if (any) {
		if (gpu_hw_flush())
			sVmFlushPending = false;
	}
}


/* GPU performance round 1, K9: live counts and the lowest slot that may
 * be free, kept where a slot's live changes, so a create does not scan
 * every slot (Linux keeps GEM handles in an IDR, drm_gem.c). The slot
 * chosen is the same as before: the lowest free one. gpu_debug checks
 * the counts against a full scan and prints the time of a create and of
 * a release pass every 10 s. */
static uint32 sBoLive = 0;
static uint32 sBackingLive = 0;
static uint32 sBoFreeHint = 0;
static uint32 sBackingFreeHint = 0;
static uint32 sParked = 0;
static bool sCountsLogged = false;
static bigtime_t sBoStatsStart = 0;
static uint32 sBoCreates = 0;
static bigtime_t sBoCreateSum = 0;
static bigtime_t sBoCreateMax = 0;
static uint32 sParkPasses = 0;
static bigtime_t sParkPassMax = 0;


static void
gpu_bo_set_live(gpu_bo* bo, bool live)
{
	if (bo->live != live) {
		if (live)
			sBoLive++;
		else {
			sBoLive--;
			uint32 index = (uint32)(bo - sBo);
			if (index < sBoFreeHint)
				sBoFreeHint = index;
		}
	}
	bo->live = live;
}


static void
gpu_backing_set_live(gpu_backing* backing, bool live)
{
	if (backing->live != live) {
		if (live)
			sBackingLive++;
		else {
			sBackingLive--;
			uint32 index = (uint32)(backing - sBacking);
			if (index < sBackingFreeHint)
				sBackingFreeHint = index;
		}
	}
	backing->live = live;
}


static void
gpu_bo_park(gpu_bo* bo, uint64 sequence)
{
	if (!bo->parked)
		sParked++;
	bo->owner = NULL;
	bo->parked = true;
	bo->parkSequence = sequence;
}


/* gpu_debug: the counts against a full scan, once a mismatch. */
static void
gpu_bo_check_counts()
{
	if (sDebugOn <= 0 || sCountsLogged)
		return;
	uint32 live = 0;
	uint32 backings = 0;
	uint32 parked = 0;
	uint32 firstBo = sMaxBo;
	uint32 firstBacking = sMaxBo;
	for (uint32 i = 0; i < sMaxBo; i++) {
		if (sBo[i].live) {
			live++;
			if (sBo[i].parked)
				parked++;
		} else if (firstBo == sMaxBo)
			firstBo = i;
		if (sBacking[i].live)
			backings++;
		else if (firstBacking == sMaxBo)
			firstBacking = i;
	}
	if (live == sBoLive && backings == sBackingLive && parked <= sParked
		&& firstBo >= sBoFreeHint && firstBacking >= sBackingFreeHint)
		return;
	sCountsLogged = true;
	gpu_dprintf("bo counts differ: live %lu/%lu backings %lu/%lu parked "
		"%lu/%lu hint %lu/%lu %lu/%lu\n", (unsigned long)live,
		(unsigned long)sBoLive, (unsigned long)backings,
		(unsigned long)sBackingLive, (unsigned long)parked,
		(unsigned long)sParked, (unsigned long)firstBo,
		(unsigned long)sBoFreeHint, (unsigned long)firstBacking,
		(unsigned long)sBackingFreeHint);
}


static void
gpu_bo_stats(bigtime_t create, bigtime_t parkPass)
{
	if (sDebugOn <= 0)
		return;
	bigtime_t now = system_time();
	if (create >= 0) {
		sBoCreates++;
		sBoCreateSum += create;
		if (create > sBoCreateMax)
			sBoCreateMax = create;
	}
	if (parkPass >= 0) {
		sParkPasses++;
		if (parkPass > sParkPassMax)
			sParkPassMax = parkPass;
	}
	if (sBoStatsStart == 0)
		sBoStatsStart = now;
	if (now - sBoStatsStart < 10000000)
		return;
	gpu_dprintf("10 s bo_create %lu us avg %lld max %lld release_parked "
		"%lu us max %lld, %lu live %lu parked\n", (unsigned long)sBoCreates,
		sBoCreates != 0 ? (long long)(sBoCreateSum / sBoCreates) : 0LL,
		(long long)sBoCreateMax, (unsigned long)sParkPasses,
		(long long)sParkPassMax, (unsigned long)sBoLive,
		(unsigned long)sParked);
	sBoStatsStart = now;
	sBoCreates = 0;
	sBoCreateSum = 0;
	sBoCreateMax = 0;
	sParkPasses = 0;
	sParkPassMax = 0;
}


static bigtime_t sSubmitStatsStart = 0;
static uint32 sSubmitStatsCount = 0;
static bigtime_t sSubmitStatsSum = 0;
static bigtime_t sSubmitStatsMax = 0;


static void
gpu_submit_stats(bigtime_t took)
{
	bigtime_t now = system_time();
	sSubmitStatsCount++;
	sSubmitStatsSum += took;
	if (took > sSubmitStatsMax)
		sSubmitStatsMax = took;
	if (sSubmitStatsStart == 0)
		sSubmitStatsStart = now;
	if (now - sSubmitStatsStart < 10000000)
		return;
	gpu_dprintf("10 s cs_submit %lu us avg %lld max %lld batches %s\n",
		(unsigned long)sSubmitStatsCount,
		(long long)(sSubmitStatsSum / sSubmitStatsCount),
		(long long)sSubmitStatsMax,
		gR5GpuOps.batches_coherent != NULL
			&& gR5GpuOps.batches_coherent() != 0 ? "coherent" : "flushed");
	sSubmitStatsStart = now;
	sSubmitStatsCount = 0;
	sSubmitStatsSum = 0;
	sSubmitStatsMax = 0;
}


/* M11 step 3b: a new backing with one reference, for the slot that
 * creates it. NULL when the table is full. */
static gpu_backing*
gpu_backing_take()
{
	for (uint32 i = sBackingFreeHint; i < sMaxBo; i++) {
		gpu_backing* backing = &sBacking[i];
		if (backing->live)
			continue;
		sBackingFreeHint = i + 1;
		memset(backing, 0, sizeof(*backing));
		gpu_backing_set_live(backing, true);
		backing->refs = 1;
		backing->kernelArea = -1;
		return backing;
	}
	return NULL;
}


/* Counts a buffer's memory, from before it is allocated without the lock,
 * so that another file cannot take the same room. */
static void
gpu_memory_count(gpu_backing* backing, uint32 domain)
{
	backing->counted = domain;
	sMemoryUsed[domain] += backing->bytes;
	sMemories++;
	if (!backing->desktop)
		return;
	sDesktopUsed[domain] += backing->bytes;
	sDesktopMemories++;
	uint64 now = sDesktopUsed[R5_GPU_DOMAIN_VRAM]
		+ sDesktopUsed[R5_GPU_DOMAIN_GTT];
	if (now < sDesktopLogged + kDesktopLogStep)
		return;
	sDesktopLogged = now;
	gpu_dprintf("app_server holds %llu MB of the computer and %llu MB of the "
		"card, in %lu buffers\n",
		(unsigned long long)(sDesktopUsed[R5_GPU_DOMAIN_GTT] >> 20),
		(unsigned long long)(sDesktopUsed[R5_GPU_DOMAIN_VRAM] >> 20),
		(unsigned long)sDesktopMemories);
}


static void
gpu_memory_uncount(gpu_backing* backing)
{
	uint32 domain = backing->counted;
	if (domain == 0)
		return;
	backing->counted = 0;
	sMemoryUsed[domain] -= backing->bytes;
	sMemories--;
	if (backing->desktop) {
		sDesktopUsed[domain] -= backing->bytes;
		sDesktopMemories--;
	}
}


/* Drops one reference. The last one frees the VRAM (not the borrowed
 * framebuffer) and deletes the kernel area. Every user clone of that
 * area is gone by then: each slot deletes its own before it drops. */
static void
gpu_backing_drop(gpu_backing* backing)
{
	if (backing == NULL || !backing->live)
		return;
	if (!r5_share_ref_drop(&backing->refs))
		return;
	gpu_memory_uncount(backing);
	/* M11 third review: a copy fork() made of the program's mapping goes
	 * first. If one stays, the page is kept out of the allocator. */
	bool copies = false;
	if (backing->domain == R5_GPU_DOMAIN_VRAM && !backing->borrowed
		&& backing->kernelArea >= 0 && gR5GpuOps.drop_copies != NULL
		&& gR5GpuOps.drop_copies(backing->kernelArea) != 0) {
		copies = true;
		static bool sCopiesLogged = false;
		if (!sCopiesLogged) {
			sCopiesLogged = true;
			gpu_dprintf("vram mapping copies left, vram page %llx "
				"kept\n", (unsigned long long)backing->vramOffset);
		}
	}
	if (backing->domain == R5_GPU_DOMAIN_VRAM && !backing->borrowed
		&& !copies) {
		if (!sDeferred)
			gpu_hw_vram_free(backing->vramOffset);
		else if (!r5_defer_add(sDefer, sMaxBo, backing->vramOffset)) {
			// Review (M11 step 3b): a full list must not free the page at
			// once, the GPU may still point at it. First give back what
			// is done, then try again; if every row still waits for a VM
			// flush, the page is kept out of the allocator (only with
			// deferred frees on: gfx9_deferred_free true on AMD).
			gpu_defer_reclaim(gpu_hw_seen());
			if (!r5_defer_add(sDefer, sMaxBo, backing->vramOffset)) {
				gpu_defer_overflow* node = (gpu_defer_overflow*)malloc(
					sizeof(gpu_defer_overflow));
				if (node != NULL) {
					node->entry.page = backing->vramOffset;
					node->entry.seq = 0;
					node->entry.state = 1;
					node->next = sDeferOverflow;
					sDeferOverflow = node;
				} else if (gpu_cp_stopped_after_loss()) {
					gpu_hw_vram_free(backing->vramOffset);
				} else {
					static bool sLogged = false;
					if (!sLogged) {
						sLogged = true;
						gpu_dprintf("deferred free list full and OOM, "
							"vram page %llx kept\n",
							(unsigned long long)backing->vramOffset);
					}
				}
			}
		}
	}
	if (backing->kernelArea >= 0)
		gpu_delete_area_later(backing->kernelArea);
	backing->kernelArea = -1;
	backing->kernel = NULL;
	gpu_backing_set_live(backing, false);
}


void
gpu_bo_release(gpu_bo* bo)
{
	if (!bo->live)
		return;
	gpu_bo_unmap(bo);
	/* The user clone belongs to mapTeam. A team that has already ended
	 * took its areas with it. team_is_valid is the check; do not delete
	 * an id in a team that is gone.
	 */
	if (bo->area >= 0 && team_is_valid(bo->mapTeam))
		gpu_delete_team_area_later(bo->mapTeam, bo->area);
	gpu_backing* backing = bo->backing;
	bo->backing = NULL;
	gpu_backing_drop(backing);
	gpu_bo_set_live(bo, false);
	bo->owner = NULL;
	if (bo->parked && sParked > 0)
		sParked--;
	bo->parked = false;
	bo->parkSequence = 0;
	if (bo->hold != NULL) {
		r5_file_tree* tree = bo->hold;
		bo->hold = NULL;
		r5_file_tree_drop(tree);
	}
	bo->area = -1;
	bo->mapTeam = -1;
}


/* app_server asks, through a file that it opened. A program that app_server
 * started has the file too, and is a program. */
static bool
gpu_is_desktop(const gpu_client* client)
{
	return client->desktop && client->team == team_get_current_team_id();
}


/* Room in the file's list for one more handle, besides those pending. */
static bool
gpu_handle_room(gpu_client* client)
{
	uint32 needed = client->handleCount + client->handlesPending + 1;
	if (needed <= client->handleRoom)
		return true;
	uint32 room = client->handleRoom != 0 ? client->handleRoom * 2 : 128;
	uint32* handles
		= (uint32*)realloc(client->handles, room * sizeof(uint32));
	if (handles == NULL)
		return false;
	client->handles = handles;
	client->handleRoom = room;
	return true;
}


/* M11 step 3b: a free slot for one more handle of this file, or -1.
 * The limits are r5_share_slot_check_in; a refusal logs one line per file
 * (docs/APP-SERVER-COMPOSITOR.md, "Limits on buffer slots"). */
static int
gpu_slot_take(gpu_client* client, int* reason)
{
	gpu_bo_check_counts();
	uint32 live = sBoLive;
	uint32 backings = sBackingLive;
	/* Some slots before the last: when there is no free memory just then, the
	 * next buffer tries again. */
	if ((live > backings ? live : backings) + kSlotStep / 4 >= sMaxBo)
		gpu_tables_grow();
	int slot = -1;
	for (uint32 i = sBoFreeHint; i < sMaxBo; i++) {
		if (!sBo[i].live) {
			slot = (int)i;
			break;
		}
	}
	/* Every slot below the hint is live. */
	sBoFreeHint = slot >= 0 ? (uint32)slot : sMaxBo;
	/* M11 review: an export of a freed buffer keeps its backing for
	 * R5_SHARE_LIFE_US without a slot. Count the larger of the two, so
	 * the app_server reserve also holds for backings. */
	if (backings > live)
		live = backings;
	int appServer = live >= sBufferLimits.max_bo - sBufferLimits.reserve
		&& gpu_is_desktop(client) ? 1 : 0;
	*reason = r5_share_slot_check_in(&sBufferLimits, live,
		client->handleCount + client->handlesPending, appServer);
	if (*reason == R5_SHARE_OK && slot >= 0 && gpu_handle_room(client)) {
		/* #6383, #6385: how many buffers a file came to hold, at 128, 256,
		 * 512 and so on, so the log of a normal run shows the margin. */
		uint32 holds = client->handleCount + client->handlesPending + 1;
		if (holds >= 128u << client->countSteps) {
			client->countSteps++;
			gpu_dprintf("buffers: a file of team %ld holds %lu of %lu\n",
				(long)team_get_current_team_id(), (unsigned long)holds,
				(unsigned long)sBufferLimits.max_file_bo);
		}
		return slot;
	}
	if (*reason == R5_SHARE_OK)
		*reason = R5_SHARE_SYSTEM;
	if (!client->limitLogged) {
		client->limitLogged = true;
		gpu_dprintf("buffer limit %lu reached, team %ld\n",
			(unsigned long)r5_share_limit_of_in(&sBufferLimits, *reason),
			(long)team_get_current_team_id());
		/* Intel boot i7: what the file holds, so a leak (many buffers of
		 * one size) shows apart from real use. Once per file. */
		uint32 small = 0;
		uint32 medium = 0;
		uint32 large = 0;
		uint64 held = 0;
		for (uint32 i = 0; i < sMaxBo; i++) {
			if (!sBo[i].live || sBo[i].owner != client
				|| sBo[i].backing == NULL)
				continue;
			uint64 bytes = sBo[i].backing->bytes;
			held += bytes;
			if (bytes <= 65536)
				small++;
			else if (bytes <= 4ull * 1024 * 1024)
				medium++;
			else
				large++;
		}
		gpu_dprintf("buffer limit: file holds %lu handles, %llu KB; "
			"up to 64 KB %lu, up to 4 MB %lu, larger %lu; %lu slots live "
			"in the system\n", (unsigned long)client->handleCount,
			(unsigned long long)(held >> 10), (unsigned long)small,
			(unsigned long)medium, (unsigned long)large, (unsigned long)live);
	}
	return -1;
}


static void gpu_bo_detach(gpu_client* client, gpu_bo* bo, uint32 handle);


static status_t
gpu_bo_create(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_bo in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("BO_CREATE", "copy", status, 0, 0, 0, 0, 0, 0, 0);
	if (in.bytes == 0 || in.bytes > ~0ull - 4095ull)
		return gpu_refuse("BO_CREATE", "size", B_BAD_VALUE, 0, in.domain,
			in.bytes, 0, 0, 0, in.flags);
	if (in.domain != R5_GPU_DOMAIN_VRAM && in.domain != R5_GPU_DOMAIN_GTT)
		return gpu_refuse("BO_CREATE", "domain", B_BAD_VALUE, 0, in.domain,
			in.bytes, 0, 0, 0, in.flags);
	uint64 bytes = (in.bytes + 4095ull) & ~4095ull;
	/* No memory, and not a wrong size: then Mesa tries another way. */
	if (bytes > sBufferLimits.max_bo_bytes)
		return gpu_refuse("BO_CREATE", "size", B_NO_MEMORY, 0, in.domain,
			bytes, 0, 0, 0, in.flags);
	int reason = R5_SHARE_OK;
	int slot = gpu_slot_take(client, &reason);
	if (slot < 0)
		return gpu_refuse("BO_CREATE", r5_share_reason(reason), B_NO_MEMORY,
			0, in.domain, bytes, 0, 0, 0, in.flags);
	gpu_backing* backing = gpu_backing_take();
	if (backing == NULL)
		return gpu_refuse("BO_CREATE", "slots", B_NO_MEMORY, 0, in.domain,
			bytes, 0, 0, 0, in.flags);
	backing->creator = client;
	backing->desktop = gpu_is_desktop(client);
	/* Until the slot is live, a refusal below gives the backing back. */
	gpu_bo* bo = &sBo[slot];
	memset(bo, 0, sizeof(*bo));
	bo->area = -1;
	bo->mapTeam = -1;
	bo->backing = backing;
	backing->bytes = bytes;
	/* Kernel audit K2: gpu_bo_fill may drop the lock; the handle is
	 * counted from here, so another thread of this file sees it. */
	client->handlesPending++;
	status = gpu_bo_fill(client, bo, &in, bytes);
	client->handlesPending--;
	if (status != B_OK) {
		bo->backing = NULL;
		gpu_backing_drop(backing);
		return status;
	}
	/* M11 review: set only now. A refusal before the VRAM allocation
	 * would otherwise free offset 0, and in.flags are the flags that
	 * were used (WC cleared when it is not allowed): BO_MAP and
	 * BO_IMPORT must not report or map WC over a cached page. */
	backing->domain = in.domain;
	backing->flags = in.flags;
	gpu_bo_set_live(bo, true);
	bo->owner = client;
	client->handles[client->handleCount++] = (uint32)slot + 1u;
	in.handle = (uint32)slot + 1u;
	in.area = bo->area;
	in.bytes = bytes;
	status = gpu_copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK) {
		/* External review: the program never learns the handle, so the
		 * buffer goes again, as in BO_IMPORT and SCANOUT_BO. */
		gpu_bo_detach(client, bo, in.handle);
		return gpu_refuse("BO_CREATE", "copy", status, in.handle, in.domain,
			bytes, 0, 0, 0, in.flags);
	}
	return B_OK;
}


/* M11 review: the VRAM this file still holds only through pending exports
 * (the buffer itself was freed), so the file's limit counts it. */
static uint64
gpu_export_only(gpu_client* client)
{
	uint64 bytes = 0;
	for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++) {
		const r5_share_export* record = &client->exports[i];
		if (!record->live || record->backing >= sMaxBo)
			continue;
		const gpu_backing* backing = &sBacking[record->backing];
		if (!backing->live || backing->domain != R5_GPU_DOMAIN_VRAM)
			continue;
		bool slot = false;
		for (uint32 n = 0; n < sMaxBo && !slot; n++) {
			slot = sBo[n].live && sBo[n].owner == client
				&& sBo[n].backing == backing;
		}
		/* Two exports of one freed buffer count it once. */
		for (uint32 n = 0; n < i && !slot; n++) {
			slot = client->exports[n].live
				&& client->exports[n].backing == record->backing;
		}
		if (!slot)
			bytes += backing->bytes;
	}
	return bytes;
}


/* Whether a new buffer fits: locked is what it takes of the computer's memory,
 * 0 for VRAM. Memory is what limits a program, not a number of buffers. The
 * same rule as in the shell of a maker's driver (Card::_CheckRoom()). */
static status_t
gpu_memory_room(gpu_client* client, const r5_gpu_bo& in,
	const gpu_backing* backing, uint64 locked)
{
	if (sMemoryLimit == 0)
		return B_OK;
	const uint64 all = sMemoryUsed[R5_GPU_DOMAIN_GTT]
		+ sMemories * R5_SHARE_BUFFER_COST;
	const uint64 desktop = sDesktopUsed[R5_GPU_DOMAIN_GTT]
		+ sDesktopMemories * R5_SHARE_BUFFER_COST;
	/* No overflow: BO_CREATE refused more than max_bo_bytes. */
	const uint64 add = locked + R5_SHARE_BUFFER_COST;
	if (r5_gtt_fits(sMemoryLimit, all, add)
		&& (backing->desktop
			|| r5_gtt_fits(sMemoryLimit - sDesktopPart, all - desktop, add)))
		return B_OK;
	if (!client->limitLogged) {
		client->limitLogged = true;
		gpu_dprintf("no room for %llu KB of team %ld: all programs hold "
			"%llu MB in %lu buffers, app_server %llu MB of it\n",
			(unsigned long long)(backing->bytes >> 10),
			(long)team_get_current_team_id(),
			(unsigned long long)(sMemoryUsed[R5_GPU_DOMAIN_GTT] >> 20),
			(unsigned long)sMemories,
			(unsigned long long)(sDesktopUsed[R5_GPU_DOMAIN_GTT] >> 20));
	}
	return gpu_refuse("BO_CREATE", "gtt limit", B_NO_MEMORY, 0, in.domain,
		backing->bytes, 0, 0, 0, in.flags);
}


/* The memory of a new backing. A refusal leaves nothing allocated. */
static status_t
gpu_bo_fill(gpu_client* client, gpu_bo* bo, r5_gpu_bo* request, uint64 bytes)
{
	r5_gpu_bo& in = *request;
	bool wcTried = false;
	bool wcDone = false;
	status_t room = gpu_memory_room(client, in, bo->backing,
		in.domain == R5_GPU_DOMAIN_GTT ? bytes : 0);
	if (room != B_OK)
		return room;
	if (in.domain == R5_GPU_DOMAIN_VRAM) {
		uint64 offset = 0;
		if (client->tree != NULL) {
			if (gR5GpuOps.vram_bytes == NULL)
				return gpu_refuse("BO_CREATE", "vram", B_NOT_SUPPORTED, 0,
					in.domain, bytes, 0, 0, 0, in.flags);
			uint64 limit = 0;
			if (gR5GpuOps.vram_bytes(client->info, &limit) == B_OK) {
			uint64 held = 0;
			for (uint32 i = 0; i < sMaxBo; i++) {
				if (sBo[i].live && sBo[i].owner == client
					&& sBo[i].backing->domain == R5_GPU_DOMAIN_VRAM)
					held += sBo[i].backing->bytes;
			}
			held += gpu_export_only(client);
			if (!r5_vram_fits(limit, held,
					gpu_hw_vm_pages(&client->tree->space), bytes))
				return gpu_refuse_vram_full(bytes, in.flags);
			}
		}
		/* New VRAM is always cleared (#5248). The library reports DRM
		 * 3.59, and from that version Mesa assumes it and no longer
		 * clears a new buffer itself; VRAM that is not cleared can hold
		 * another program's pixels. Only the raw allocation gives a CPU
		 * address to clear through. Without one the block is given back
		 * and VRAM is refused like a full VRAM, so the R5 DRM library
		 * makes a GTT buffer instead; GTT pages are cleared by the kernel.
		 * The old vram_alloc path, which returns no address, is not used
		 * for user buffers any more. */
		if (gR5GpuOps.vram_alloc_raw == NULL)
			return gpu_refuse_vram_full(bytes, in.flags);
		uint8* cpu = NULL;
		if (gR5GpuOps.vram_alloc_raw(bytes, &offset, &cpu) != B_OK)
			return gpu_refuse_vram_full(bytes, in.flags);
		if (cpu == NULL) {
			gpu_hw_vram_free(offset);
			return gpu_refuse_vram_full(bytes, in.flags);
		}
		/* Keep bo slot reserved (live=true, owner=NULL) while
		 * zeroing WC VRAM outside sGpuLock. */
		gpu_memory_count(bo->backing, R5_GPU_DOMAIN_VRAM);
		gpu_bo_set_live(bo, true);
		gpu_unlock();
		memset(cpu, 0, (size_t)bytes);
		gpu_lock();
		gpu_wait_reset();
		gpu_bo_set_live(bo, false);
		bo->backing->vramOffset = offset;
	} else {
		void* kernel = NULL;
		/* Not B_CLONEABLE_AREA. The user mapping is vm_clone_area below,
		 * with kernel true, so the source does not have to be cloneable.
		 * A cloneable id would let any program map this buffer.
		 * A buffer of 2 MB or more is rounded up to a multiple of 2 MB
		 * so the full-lock path can use 2 MB pages. The size told to the
		 * client stays the 4 KB rounding. amd64_large_pages false maps
		 * the same area with 4 KB pages. If the larger area cannot be
		 * made, the 4 KB size is tried.
		 */
		const uint64 kLarge = 2ull * 1024ull * 1024ull;
		size_t areaBytes = (size_t)bytes;
		if (bytes >= kLarge) {
			uint64 rounded = (bytes + kLarge - 1) & ~(kLarge - 1);
			areaBytes = (size_t)rounded;
		}
		/* Review of boot i7d: the locked, cleared pages are made without
		 * the GPU lock, as the VRAM clear above: create_area() with
		 * B_FULL_LOCK may wait for free pages, and every submit, fence
		 * wait and retire pass waited with it (Linux makes a GEM object
		 * without a device-wide lock). The slot stays reserved (live,
		 * owner NULL, not parked), and its memory is counted before.
		 * Review of #5570 (16 Dec 2026): on every vendor. Before, AMD kept
		 * the lock unless gpu_lock_split was on; with a buffer as large as
		 * what a file may hold one create could clear
		 * gigabytes while every submit, fence wait and retire waited.
		 * This path already ran on AMD with gpu_lock_split (#5580). */
		gpu_memory_count(bo->backing, R5_GPU_DOMAIN_GTT);
		gpu_bo_set_live(bo, true);
		bo->backing->domain = R5_GPU_DOMAIN_GTT;
		gpu_unlock();
		area_id area = create_area("r5 gpu gtt", &kernel,
			B_ANY_KERNEL_ADDRESS, areaBytes, B_FULL_LOCK,
			B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
		if ((area < 0 || kernel == NULL) && areaBytes != (size_t)bytes) {
			kernel = NULL;
			areaBytes = (size_t)bytes;
			area = create_area("r5 gpu gtt", &kernel, B_ANY_KERNEL_ADDRESS,
				areaBytes, B_FULL_LOCK,
				B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
		}
		/* K7: the memory type is set here too, while the lock is free. */
		if (area >= 0 && kernel != NULL
			&& (in.flags & R5_GPU_BO_WC) != 0) {
			wcTried = true;
			wcDone = gR5GpuOps.gtt_wc != NULL && gR5GpuOps.gtt_wc() != 0
				&& vm_set_area_page_memory_type(area,
					B_WRITE_COMBINING_MEMORY) == B_OK;
		}
		gpu_lock();
		gpu_wait_reset();
		gpu_bo_set_live(bo, false);
		if (area < 0 || kernel == NULL) {
			if (area >= 0)
				delete_area(area);
			return gpu_refuse("BO_CREATE", "gtt", area < 0 ? area : B_NO_MEMORY,
				0, in.domain, bytes, 0, 0, 0, in.flags);
		}
		bo->backing->kernelArea = area;
		bo->backing->kernel = kernel;
	}
	/* The reply carries the flags that were used. Write-combined GTT
	 * follows the backend's gtt_wc (gfx9_wc_gtt on AMD). If that is off,
	 * or the direct map cannot be changed, the page stays cached and
	 * snooped. */
	{
		uint32 used = in.flags;
		if ((used & R5_GPU_BO_WC) != 0) {
			int allow = in.domain == R5_GPU_DOMAIN_GTT
				&& gR5GpuOps.gtt_wc != NULL && gR5GpuOps.gtt_wc() != 0;
			if (wcTried) {
				if (!wcDone)
					used &= ~R5_GPU_BO_WC;
			} else if (!allow || vm_set_area_page_memory_type(
					bo->backing->kernelArea, B_WRITE_COMBINING_MEMORY) != B_OK)
				used &= ~R5_GPU_BO_WC;
		}
		gpu_log_bo(in.domain, in.flags, used, bytes,
			in.domain == R5_GPU_DOMAIN_GTT && (used & R5_GPU_BO_WC) == 0
				? 1 : 0);
		in.flags = used;
	}
	return B_OK;
}


gpu_bo*
gpu_bo_get(gpu_client* client, uint32 handle)
{
	if (handle == 0 || handle > sMaxBo)
		return NULL;
	gpu_bo* bo = &sBo[handle - 1u];
	if (!bo->live || bo->owner != client)
		return NULL;
	return bo;
}


void
gpu_defer_stamp(uint64 sequence)
{
	r5_defer_stamp(sDefer, sMaxBo, sequence);
	for (gpu_defer_overflow* node = sDeferOverflow; node != NULL;
			node = node->next) {
		r5_defer_stamp(&node->entry, 1, sequence);
	}
}


static void
gpu_defer_reclaim(uint64 seen)
{
	uint64 page = 0;
	while (r5_defer_take(sDefer, sMaxBo, seen, &page)) {
		gpu_dprintf("deferred page %llx reused\n",
			(unsigned long long)page);
		gpu_hw_vram_free(page);
	}
	gpu_defer_overflow** link = &sDeferOverflow;
	while (*link != NULL) {
		gpu_defer_overflow* node = *link;
		if (r5_defer_take(&node->entry, 1, seen, &page)) {
			*link = node->next;
			free(node);
			gpu_dprintf("deferred page %llx reused\n",
				(unsigned long long)page);
			gpu_hw_vram_free(page);
		} else {
			link = &node->next;
		}
	}
	r5_file_tree** treeLink = &sDeferTrees;
	while (*treeLink != NULL) {
		r5_file_tree* tree = *treeLink;
		if ((seen == ~0ull || tree->deferFence <= seen)
			&& !gpu_rings_hold(tree)) {
			*treeLink = tree->deferNext;
			tree->deferNext = NULL;
			r5_file_tree_destroy(tree, seen);
		} else {
			treeLink = &tree->deferNext;
		}
	}
}


/* Called with the GPU lock, from every path except the thread
 * that runs the reset. Returns with the lock once no reset runs and the
 * computer does not sleep. The end of a reset (REOPEN or OFF) and the end
 * of a sleep notify sEop. */
void
gpu_wait_reset()
{
	while (sResetting || sSleeping) {
		ConditionVariableEntry entry;
		sEop.Add(&entry);
		sEopWaiters++;
		gpu_unlock();
		entry.Wait(B_RELATIVE_TIMEOUT, 100000);
		gpu_lock();
		sEopWaiters--;
	}
}


/* Bounded variant for shutdown hooks: called with the GPU lock. Returns
 * true if no reset is running (still holding the lock), false if timeout
 * expired while a reset is still in progress (still holding the lock). */
bool
gpu_wait_reset_timeout(bigtime_t timeout)
{
	bigtime_t deadline = system_time() + timeout;
	while (sResetting) {
		bigtime_t left = deadline - system_time();
		if (left <= 0)
			return false;
		ConditionVariableEntry entry;
		sEop.Add(&entry);
		sEopWaiters++;
		gpu_unlock();
		entry.Wait(B_RELATIVE_TIMEOUT, left < 100000 ? left : 100000);
		gpu_lock();
		sEopWaiters--;
	}
	return true;
}


static void
gpu_release_parked(uint64 seen)
{
	/* A lost device never retires the fence. Its parked buffers and the
	 * file trees they hold are released only once a reset stopped the
	 * CP; before that it may still fetch them (M11 review). */
	if (gpu_cp_stopped_after_loss())
		seen = ~0ull;
	gpu_defer_reclaim(seen);
	/* K9: nothing parked, nothing to scan. */
	if (sParked == 0)
		return;
	bigtime_t start = sDebugOn > 0 ? system_time() : 0;
	uint32 still = 0;
	for (uint32 i = 0; i < sMaxBo; i++) {
		gpu_bo* bo = &sBo[i];
		if (!bo->live || !bo->parked)
			continue;
		/* K14: parkSequence is the file's scheduler number. */
		if (seen != ~0ull && gpu_park_needed(bo->parkSequence)) {
			still++;
			continue;
		}
		gpu_bo_release(bo);
	}
	/* The scan saw them all: the count is exact again. */
	sParked = still;
	if (sDebugOn > 0)
		gpu_bo_stats(-1, system_time() - start);
}


/* The actions of r5_hang_step, in order. LOG and LOSE were done by the
 * caller, in the retire thread. sResetting keeps every other path that
 * may reach the chip out (gpu_wait_reset), so the lock is dropped
 * while the reset and the restart run; the self-test drops it while it
 * polls. */
static void
gpu_hang_run(uint32 actions)
{
	while (actions != 0) {
		uint32 next = 0;
		/* Each step changes sResetting, sLost or the jobs: every fence
		 * block is written at the next release of the lock. */
		sFenceAllDirty = true;
		if ((actions & R5_HANG_ACT_RESET) != 0) {
			sResetting = true;
			/* After the reset the core gives memory back, so an engine
			 * of another ring must have stopped before it. */
			bool stopped = gpu_rings_stop();
			gpu_unlock();
			bool ok = stopped && gR5GpuOps.reset_mode2 != NULL
				&& gR5GpuOps.reset_mode2(sInfo) == B_OK;
			gpu_lock();
			if (!stopped)
				gpu_dprintf("gpu reset not tried\n");
			gpu_dprintf("gpu reset mode2 %s\n", ok ? "ok" : "failed");
			sCpStopped = ok;
			next = r5_hang_step(&sHang, ok ? R5_HANG_EV_RESET_OK
				: R5_HANG_EV_RESET_FAILED, &sHang);
		} else if ((actions & R5_HANG_ACT_SELFTEST) != 0) {
			gpu_unlock();
			bool restarted = gR5GpuOps.restart != NULL
				&& gR5GpuOps.restart(sInfo) == B_OK;
			gpu_lock();
			bool ok = restarted;
			if (ok) {
				/* The CP is stopped and the hub is programmed again,
				 * so the page-table writes of a release reach it. */
				gpu_release_parked(~0ull);
				/* Every job of before is gone. The fence now reads the
				 * last sequence (restart), so nothing parked is left. */
				for (uint32 i = 0; i < kMaxJob; i++)
					sJobs[i].live = false;
				/* The CP runs again: a later loss (a failed self-test,
				 * a STAGE_P error) has not stopped it, so parked
				 * buffers stay until the next reset that stops it. */
				sCpStopped = false;
				sLost = false;
				ok = gR5GpuOps.selftest != NULL
					&& gR5GpuOps.selftest(sInfo) == B_OK && !sLost;
			}
			/* A restart that failed is part of the reset; no self-test
			 * ran, so there is no self-test line. */
			if (!restarted) {
				next = r5_hang_step(&sHang, R5_HANG_EV_RESET_FAILED, &sHang);
			} else {
				gpu_dprintf("gpu selftest after reset %s\n",
					ok ? "ok" : "failed");
				next = r5_hang_step(&sHang, ok ? R5_HANG_EV_SELFTEST_OK
					: R5_HANG_EV_SELFTEST_FAILED, &sHang);
			}
		} else if ((actions & R5_HANG_ACT_OFF) != 0) {
			/* A second hang comes here without a reset, and a restart
			 * may have started the other engines before it failed. */
			if (gpu_rings_offered()) {
				sResetting = true;
				if (!gpu_rings_stop())
					sCpStopped = false;
			}
			sGpuOff = true;
			gpu_lost(sInfo, "gpu off");
			/* Without a reset that worked (a second hang, a failed
			 * reset) the CP may still reach parked buffers, so they
			 * stay allocated until reboot, unless hang_release stops
			 * the engine and says so (gpu_engine_stopped()). */
			if (sCpStopped)
				gpu_release_parked(~0ull);
			if (gR5GpuOps.hang_release != NULL)
				gR5GpuOps.hang_release();
			sResetting = false;
			gpu_dprintf("gpu off until reboot: %s\n",
				r5_hang_why(sHang.why));
			gpu_wake_fence_waiters(gpu_hw_seen());
			sEop.NotifyAll();
			gpu_wake_sync_waiters(true);
		} else if ((actions & R5_HANG_ACT_REOPEN) != 0) {
			/* Owners stay, so a lost file that frees its tree later
			 * releases only its own slots; every slot flushes on its
			 * next use. */
			if (gR5GpuOps.as_after_reset != NULL)
				gR5GpuOps.as_after_reset();
			/* The guilty file keeps its own flag while it is lost. */
			sGuilty = NULL;
			sLost = false;
			sResetting = false;
			gpu_wake_fence_waiters(gpu_hw_seen());
			sEop.NotifyAll();
			gpu_wake_sync_waiters(true);
		}
		actions = next;
	}
}


/* From a backend's hang_release, with the GPU lock: it reset the engine
 * while the GPU was turned off, so nothing fetches a parked buffer any more.
 * Linux: __intel_gt_set_wedged() resets every engine as well. The AMD
 * backend does not call this. */
void
gpu_engine_stopped()
{
	/* The backend speaks of ring 0's engine. */
	if (!sGpuOff || !sLost || sRingsStuck)
		return;
	sCpStopped = true;
	gpu_release_parked(~0ull);
}


/* answers false: the chip does not answer at all, only after a sleep
 * (r5_gpu_wake). Then the reset counts as failed without being tried: it
 * would write to a chip that is gone. The policy itself stays the same. */
static void
gpu_hang_start(gpu_client* guilty, const char* why, bool answers = true)
{
	uint32 actions = r5_hang_step(&sHang, R5_HANG_EV_HANG, &sHang);
	sCpStopped = false;
	sFenceAllDirty = true;
	if ((actions & R5_HANG_ACT_LOSE) != 0) {
		if (sGuilty == NULL)
			sGuilty = guilty;
		/* Per file, so the file of a second hang is guilty as well. */
		if (guilty != NULL)
			guilty->guilty = true;
		for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
			if (scan->contexts > 0)
				scan->lost = true;
		}
		gpu_lost(sInfo, why);
	}
	/* Nobody can tell whether the other engines stopped. */
	if (!answers && gpu_rings_offered())
		sRingsStuck = true;
	if (!answers && (actions & R5_HANG_ACT_RESET) != 0) {
		gpu_dprintf("gpu reset not tried: no answer\n");
		actions = r5_hang_step(&sHang, R5_HANG_EV_RESET_FAILED, &sHang);
	}
	gpu_hang_run(actions & ~(R5_HANG_ACT_LOG | R5_HANG_ACT_LOSE));
}


/* A hang on another ring takes the same way as one on ring 0, the reset of
 * the whole GPU, until step A6 resets an engine alone. */
static void
gpu_hang(gpu_job* job, gpu_client* guilty, bigtime_t now)
{
	gpu_dprintf("gpu hang ring %s seq %llu after %lld ms\n",
		gpu_ring_name(job->ring), (unsigned long long)job->sequence,
		(long long)((now - job->submitted) / 1000));
	gpu_hang_start(guilty, "gpu lost watchdog");
}


/* Before a sleep in S0ix: waits until the GPU did everything it was given,
 * with the watchdog's limit, and keeps new work away until r5_gpu_wake(). A
 * job that is still in a queue, because it waits for a program that is
 * stopped now, stays there. An error: nothing changed. */
extern "C" status_t
r5_gpu_sleep(void)
{
	if (!sReady || sInfo == NULL)
		return B_NO_INIT;
	status_t status = B_OK;
	bigtime_t deadline = system_time() + kWatchdogUs;
	gpu_lock();
	while (true) {
		bigtime_t left = deadline - system_time();
		if (!gpu_wait_reset_timeout(left)) {
			status = B_TIMED_OUT;
			break;
		}
		if (sSleeping || sLost || sGpuOff) {
			status = sSleeping ? B_BUSY : B_ERROR;
			break;
		}
		r5_gpu_eop();
		bool busy = false;
		for (uint32 i = 0; i < kMaxJob && !busy; i++)
			busy = sJobs[i].live && sJobs[i].written;
		if (!busy)
			break;
		if (left <= 0) {
			status = B_TIMED_OUT;
			break;
		}
		ConditionVariableEntry entry;
		sEop.Add(&entry);
		sEopWaiters++;
		gpu_unlock();
		entry.Wait(B_RELATIVE_TIMEOUT, 10000);
		gpu_lock();
		sEopWaiters--;
	}
	if (status == B_OK)
		sSleeping = true;
	gpu_unlock();
	return status;
}


/* The sleep did not happen: everything goes on, nothing is tried. */
extern "C" void
r5_gpu_sleep_cancel(void)
{
	gpu_lock();
	sSleeping = false;
	sEop.NotifyAll();
	gpu_unlock();
	r5_gpu_retire_wake();
}


/* After the wake, with the registers back: one job of the kernel shows
 * whether the GPU works, and with interrupts whether they come. If not, the
 * hang policy decides, as for a job that never ends. answers: the chip can be
 * read at all; if not, there is no reset either. An error: the GPU is off until
 * the next start. */
extern "C" status_t
r5_gpu_wake(bool answers, bool interrupts)
{
	gpu_lock();
	if (!sSleeping) {
		gpu_unlock();
		return B_OK;
	}
	uint32 msi = 0;
	uint32 early = 0;
	uint32 before = 0;
	interrupts = interrupts && gR5GpuOps.ih_counts != NULL;
	if (interrupts)
		gR5GpuOps.ih_counts(&msi, &early, &before);
	bool landed = answers && gR5GpuOps.selftest != NULL
		&& gR5GpuOps.selftest(sInfo) == B_OK && !sLost;
	bool interrupted = !interrupts;
	bigtime_t deadline = system_time() + kWakeInterruptUs;
	while (landed && !interrupted) {
		uint32 now = 0;
		gR5GpuOps.ih_counts(&msi, &early, &now);
		interrupted = now != before;
		if (interrupted || system_time() >= deadline)
			break;
		gpu_unlock();
		snooze(1000);
		gpu_lock();
	}
	gpu_dprintf("gpu after sleep: %s\n", !answers ? "does not answer"
		: !landed ? "the job did not end"
		: !interrupted ? "no interrupt" : "ok");
	/* The lock stays taken up to sResetting (gpu_hang_run). */
	sSleeping = false;
	if (!landed || !interrupted)
		gpu_hang_start(NULL, "gpu lost sleep", answers);
	sFenceAllDirty = true;
	sEop.NotifyAll();
	status_t status = sGpuOff ? B_ERROR : B_OK;
	gpu_unlock();
	r5_gpu_retire_wake();
	return status;
}


/* Trigger the hang-policy reset path from a backend (e.g. Intel stage P
 * timeout) with the GPU lock held. */
void
gpu_hang_trigger(const char* why)
{
	if (sResetting || sGpuOff || sLost || sInfo == NULL)
		return;
	gpu_hang_start(NULL, why);
}


static void
gpu_watchdog()
{
	/* M11 step 3b: exports not imported within five seconds go. */
	if (!sResetting)
		gpu_share_purge(system_time());
	if (sLost || sGpuOff || sResetting || sInfo == NULL)
		return;
	bigtime_t now = system_time();
	const gpu_rings_seen seen = gpu_hw_rings_seen();
	gpu_job* oldest = NULL;
	gpu_job* oldestGfx = NULL;
	for (uint32 i = 0; i < kMaxJob; i++) {
		gpu_job* job = &sJobs[i];
		if (!job->live || !job->written
			|| r5_fence_reached(seen.ring[job->ring], job->sequence)
			|| job->submitted == 0)
			continue;
		if (oldest == NULL || job->submitted < oldest->submitted)
			oldest = job;
		if (job->ring == 0 && (oldestGfx == NULL
				|| job->submitted < oldestGfx->submitted))
			oldestGfx = job;
	}
	if (oldest == NULL)
		return;
	uint32 pasid = 0;
	uint32 state = gR5GpuOps.hang_state != NULL
		? gR5GpuOps.hang_state(&pasid) : 0;
	/* hang_state speaks of ring 0's engine. A fatal error there is the
	 * fault of a job of ring 0, however long another ring's job runs. */
	if ((state & R5_GPU_HANG_FATAL) != 0) {
		if (oldestGfx != NULL)
			oldest = oldestGfx;
		else
			state = 0;
	}
	if ((state & R5_GPU_HANG_FATAL) == 0
		&& !r5_job_hung(seen.ring[oldest->ring], oldest->sequence,
			now - oldest->submitted, kWatchdogUs))
		return;
	gpu_client* guilty = oldest->owner;
	if ((state & R5_GPU_HANG_PASID) != 0 && oldest->ring == 0) {
		guilty = NULL;
		for (gpu_client* scan = sClientList; scan != NULL && pasid != 0;
				scan = scan->next) {
			if (scan->pasid == pasid) {
				guilty = scan;
				break;
			}
		}
	}
	gpu_hang(oldest, guilty, now);
}


/* gpu_hang_test <n>: armed by the last call of the sign-in self-test.
 * One job at a time; the next one only after the GPU came back. */
static void
gpu_hang_test_step()
{
	if (sHangTest == 0 || !sHangTestArmed || sHangTestJobs >= sHangTest
		|| sHangTestJobs > sHang.hangs)
		return;
	if (sLost || sGpuOff || sResetting || sInfo == NULL
		|| sHang.state != R5_HANG_RUNNING || gR5GpuOps.hang_job == NULL)
		return;
	uint64 sequence = 0;
	status_t status = gR5GpuOps.hang_job(sInfo, &sequence);
	if (status != B_OK) {
		gpu_dprintf("gpu hang test refused %ld\n", (long)status);
		sHangTest = 0;
		return;
	}
	sHangTestJobs++;
	gpu_dprintf("gpu hang test job %lu of %lu seq %llu\n",
		(unsigned long)sHangTestJobs, (unsigned long)sHangTest,
		(unsigned long long)sequence);
}


static void
gpu_bo_detach(gpu_client* client, gpu_bo* bo, uint32 handle)
{
	for (uint32 i = 0; i < client->handleCount; i++) {
		if (client->handles[i] != handle)
			continue;
		client->handles[i] = client->handles[client->handleCount - 1];
		client->handleCount--;
		break;
	}
	/* K14: the file's last scheduler number. The buffer stays parked while
	 * any job up to it is live, on whichever ring. */
	uint64 sequence = client->lastSequence;
	if (gpu_park_needed(sequence)) {
		gpu_bo_park(bo, sequence);
		gpu_bo_hold_tree(bo);
		return;
	}
	gpu_bo_release(bo);
}


static status_t
gpu_bo_free(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_bo in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	gpu_bo* bo = gpu_bo_get(client, in.handle);
	if (bo == NULL)
		return B_BAD_VALUE;
	gpu_bo_detach(client, bo, in.handle);
	return B_OK;
}


/* The vendor's VA layout. */
static bool
gpu_va_fits(uint64 va, uint64 bytes)
{
	if (gR5GpuOps.va_fits == NULL)
		return false;
	return gR5GpuOps.va_fits(va, bytes) != 0;
}


static void
gpu_va_clear(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	if (vm == NULL)
		vm = gpu_hw_shared();
	{
		/* The fence is written when the batch ends, before the flush. */
		GpuMapBatch batch(0);
		for (uint64 page = 0; page < bytes; page += 4096)
			gpu_hw_map(vm, va + page, 0);
	}
	if (bytes != 0) {
		gpu_va_mark_dirty(vm);
		if (gpu_hw_flush())
			sVmFlushPending = false;
	}
}


static bool
gpu_span_inside(uint64 innerVa, uint64 innerBytes, uint64 va, uint64 bytes)
{
	uint64 innerEnd = innerVa + innerBytes;
	uint64 end = va + bytes;
	return innerBytes != 0 && innerEnd >= innerVa && end >= va
		&& innerVa >= va && innerEnd <= end;
}


static bool
gpu_same_vm(r5_gpu_space* rangeVm, r5_gpu_space* vm)
{
	if (rangeVm == NULL)
		rangeVm = gpu_hw_shared();
	if (vm == NULL)
		vm = gpu_hw_shared();
	return rangeVm == vm;
}


static bool
gpu_bo_partial(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	for (uint32 b = 0; b < sMaxBo; b++) {
		if (!sBo[b].live)
			continue;
		for (uint32 i = 0; i < kMaxRange; i++) {
			gpu_range* range = &sBo[b].ranges[i];
			if (!range->live || !gpu_same_vm(range->vm, vm))
				continue;
			if (!r5_range_overlap(va, bytes, range->va, range->bytes))
				continue;
			if (!gpu_span_inside(range->va, range->bytes, va, bytes))
				return true;
		}
	}
	return false;
}


static bool
gpu_va_bo_overlap(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	for (uint32 b = 0; b < sMaxBo; b++) {
		if (!sBo[b].live)
			continue;
		for (uint32 i = 0; i < kMaxRange; i++) {
			gpu_range* range = &sBo[b].ranges[i];
			if (range->live && gpu_same_vm(range->vm, vm)
				&& r5_range_overlap(va, bytes, range->va, range->bytes))
				return true;
		}
	}
	return false;
}


static gpu_prt*
gpu_prt_table(r5_gpu_space* vm)
{
	r5_file_tree* tree = gpu_tree_of(vm);
	return tree != NULL ? tree->prts : sSharedPrts;
}


static bool
gpu_prt_overlaps(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	const gpu_prt* prts = gpu_prt_table(vm);
	for (uint32 i = 0; i < kMaxPrt; i++) {
		if (prts[i].live
			&& r5_range_overlap(va, bytes, prts[i].va, prts[i].bytes))
			return true;
	}
	return false;
}


static bool
gpu_prt_covers(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	const gpu_prt* prts = gpu_prt_table(vm);
	for (uint32 i = 0; i < kMaxPrt; i++) {
		if (prts[i].live
			&& gpu_span_inside(va, bytes, prts[i].va, prts[i].bytes))
			return true;
	}
	return false;
}


static void
gpu_ranges_drop_contained(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	for (uint32 b = 0; b < sMaxBo; b++) {
		for (uint32 i = 0; i < kMaxRange; i++) {
			gpu_range* range = &sBo[b].ranges[i];
			if (range->live && gpu_same_vm(range->vm, vm)
				&& gpu_span_inside(range->va, range->bytes, va, bytes))
				range->live = false;
		}
	}
}


static status_t
gpu_prt_add(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	if (gpu_prt_covers(vm, va, bytes))
		return B_OK;
	gpu_prt* prts = gpu_prt_table(vm);
	for (uint32 i = 0; i < kMaxPrt; i++) {
		if (prts[i].live)
			continue;
		prts[i].live = true;
		prts[i].va = va;
		prts[i].bytes = bytes;
		return B_OK;
	}
	return B_NO_MEMORY;
}


/* Takes this range out of the areas without contents. Areas can lie in each
 * other. What they leave in front of the range all ends where it begins, so the
 * longest of those covers the others; behind it the same. Without room for the
 * two nothing changes. */
static bool
gpu_prt_cut(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	gpu_prt* prts = gpu_prt_table(vm);
	uint32 room = 0;
	uint64 front = 0;
	uint64 back = 0;
	for (uint32 i = 0; i < kMaxPrt; i++) {
		const gpu_prt* prt = &prts[i];
		if (!prt->live) {
			room++;
			continue;
		}
		if (!r5_range_overlap(va, bytes, prt->va, prt->bytes))
			continue;
		room++;
		uint64 before = 0;
		uint64 after = 0;
		r5_range_cut(prt->va, prt->bytes, va, bytes, &before, &after);
		front = max_c(front, before);
		back = max_c(back, after);
	}
	/* An area that this range does not touch may cover one of them. */
	for (uint32 i = 0; i < kMaxPrt; i++) {
		const gpu_prt* prt = &prts[i];
		if (!prt->live
			|| r5_range_overlap(va, bytes, prt->va, prt->bytes))
			continue;
		if (gpu_span_inside(va - front, front, prt->va, prt->bytes))
			front = 0;
		if (gpu_span_inside(va + bytes, back, prt->va, prt->bytes))
			back = 0;
	}
	if ((front != 0 ? 1u : 0u) + (back != 0 ? 1u : 0u) > room)
		return false;

	for (uint32 i = 0; i < kMaxPrt; i++) {
		if (prts[i].live
			&& r5_range_overlap(va, bytes, prts[i].va, prts[i].bytes))
			prts[i].live = false;
	}
	if (front != 0)
		gpu_prt_add(vm, va - front, front);
	if (back != 0)
		gpu_prt_add(vm, va + bytes, back);
	return true;
}


static void
gpu_va_mark_dirty(r5_gpu_space* vm)
{
	if (vm != NULL && vm != gpu_hw_shared()) {
		r5_file_tree* tree = gpu_tree_of(vm);
		if (tree != NULL)
			tree->tlbSeq++;
	} else {
		sVmFlushPending = true;
	}
}


static bool
gpu_va_flush_pending()
{
	if (!sVmFlushPending)
		return true;
	if (!gpu_hw_flush())
		return false;
	sVmFlushPending = false;
	return true;
}


static status_t
gpu_va_write_prt(r5_gpu_space* vm, uint64 va, uint64 bytes)
{
	if (gR5GpuOps.map_prt == NULL)
		return B_NOT_SUPPORTED;
	/* The backend builds the PTE of a page that is not resident (on
	 * AMD bit 51, VALID clear, no address). This path does not read or
	 * write a user address (SMAP).
	 */
	for (uint64 page = 0; page < bytes; page += 4096) {
		if (!gpu_hw_prt(vm, va + page)) {
			gpu_va_clear(vm, va, page);
			return B_NO_MEMORY;
		}
	}
	if (gR5GpuOps.vm_flush == NULL)
		return B_NOT_SUPPORTED;
	gpu_va_mark_dirty(vm);
	return B_OK;
}


static status_t
gpu_va_map_copied(gpu_client* client, const r5_gpu_va* copied)
{
	r5_gpu_va in = *copied;
	status_t status = B_OK;
	GpuMapBatch batch(in.map_bytes);
	if (in.context != 1 || !gpu_va_fits(in.gpu_va, in.map_bytes))
		return gpu_refuse("VA_MAP", "fit", B_BAD_VALUE, in.handle, 0, 0,
			in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	if (in.handle == 0) {
		if ((in.flags & R5_GPU_VA_PRT) == 0 || in.bo_offset != 0)
			return gpu_refuse("VA_MAP", "bo", B_BAD_VALUE, in.handle, 0, 0,
				in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
		if (gpu_prt_overlaps(gpu_vm(client), in.gpu_va, in.map_bytes)
			|| gpu_va_bo_overlap(gpu_vm(client), in.gpu_va, in.map_bytes))
			return gpu_refuse("VA_MAP", "overlap", B_BAD_VALUE, in.handle, 0, 0,
				in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
		if (gR5GpuOps.vmid_prepare == NULL)
			return gpu_refuse("VA_MAP", "vmid", B_NOT_SUPPORTED, in.handle, 0, 0,
				in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
		if (!gpu_hw_prepare())
			return gpu_refuse("VA_MAP", "vmid", B_NO_INIT, in.handle, 0, 0,
				in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
		for (uint64 page = 0; page < in.map_bytes; page += 4096) {
			if (gpu_hw_lookup(gpu_vm(client), in.gpu_va + page)) {
				gpu_va_clear(gpu_vm(client), in.gpu_va, page);
				return gpu_refuse("VA_MAP", "mapped", B_BAD_VALUE, in.handle, 0,
					0, in.gpu_va + page, in.bo_offset, in.map_bytes, in.flags);
			}
		}
		status = gpu_va_write_prt(gpu_vm(client), in.gpu_va, in.map_bytes);
		if (status != B_OK)
			return gpu_refuse("VA_MAP", "prt", status, in.handle, 0, 0,
				in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
		status = gpu_prt_add(gpu_vm(client), in.gpu_va, in.map_bytes);
		if (status != B_OK) {
			gpu_va_clear(gpu_vm(client), in.gpu_va, in.map_bytes);
			return gpu_refuse("VA_MAP", "prt", status, in.handle, 0, 0,
				in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
		}
		return B_OK;
	}
	if (!sReplacing && gpu_prt_overlaps(gpu_vm(client), in.gpu_va, in.map_bytes))
		return gpu_refuse("VA_MAP", "overlap", B_BAD_VALUE, in.handle, 0, 0,
			in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	gpu_bo* bo = gpu_bo_get(client, in.handle);
	if (bo == NULL)
		return gpu_refuse("VA_MAP", "bo", B_BAD_VALUE, in.handle, 0, 0,
			in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	if ((in.bo_offset & 0xfffull) != 0 || in.bo_offset > bo->backing->bytes
		|| in.map_bytes > bo->backing->bytes - in.bo_offset)
		return gpu_refuse("VA_MAP", "offset", B_BAD_VALUE, in.handle, bo->backing->domain,
			bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	for (uint32 i = 0; i < kMaxRange; i++) {
		gpu_range* range = &bo->ranges[i];
		if (!range->live)
			continue;
		if (r5_range_overlap(in.bo_offset, in.map_bytes, range->offset,
				range->bytes)
			|| r5_range_overlap(in.gpu_va, in.map_bytes, range->va,
				range->bytes))
			return gpu_refuse("VA_MAP", "overlap", B_BAD_VALUE, in.handle,
				bo->backing->domain, bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes,
				in.flags);
	}
	int slot = -1;
	for (uint32 i = 0; i < kMaxRange; i++) {
		if (!bo->ranges[i].live) {
			slot = (int)i;
			break;
		}
	}
	if (slot < 0)
		return gpu_refuse("VA_MAP", "ranges", B_NO_MEMORY, in.handle, bo->backing->domain,
			bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	if (gR5GpuOps.vmid_prepare == NULL)
		return gpu_refuse("VA_MAP", "vmid", B_NOT_SUPPORTED, in.handle,
			bo->backing->domain, bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes,
			in.flags);
	if (!gpu_hw_prepare())
		return gpu_refuse("VA_MAP", "vmid", B_NO_INIT, in.handle, bo->backing->domain,
			bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	uint32 flags = in.flags;
	if (flags == 0)
		flags = R5_GPU_VA_READ | R5_GPU_VA_WRITE;
	if (bo->backing->domain == R5_GPU_DOMAIN_VRAM) {
		if (gR5GpuOps.vram_phys == NULL || gR5GpuOps.encode_pte == NULL)
			return gpu_refuse("VA_MAP", "pte", B_NOT_SUPPORTED, in.handle,
				bo->backing->domain, bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes,
				in.flags);
		uint64 phys = 0;
		if (gR5GpuOps.vram_phys(client->info,
				bo->backing->vramOffset + in.bo_offset, &phys) != B_OK)
			return gpu_refuse("VA_MAP", "pte", B_NOT_SUPPORTED, in.handle,
				bo->backing->domain, bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes,
				in.flags);
		uint64 pte = gR5GpuOps.encode_pte(phys, flags, 0);
		for (uint64 page = 0; page < in.map_bytes; page += 4096) {
			if (gpu_hw_lookup(gpu_vm(client), in.gpu_va + page)) {
				gpu_va_clear(gpu_vm(client), in.gpu_va, page);
				return gpu_refuse("VA_MAP", "mapped", B_BAD_VALUE, in.handle,
					bo->backing->domain, bo->backing->bytes, in.gpu_va + page, in.bo_offset,
					in.map_bytes, in.flags);
			}
			if (!gpu_hw_map(gpu_vm(client), in.gpu_va + page, pte)) {
				gpu_dprintf("page table pool full used %" B_PRIu32 " of %"
					B_PRIu32 "\n", gpu_hw_vm_pages(gpu_vm(client)),
					gpu_hw_vm_capacity(gpu_vm(client)));
				gpu_va_clear(gpu_vm(client), in.gpu_va, page);
				return gpu_refuse("VA_MAP", "pte", B_NO_MEMORY, in.handle,
					bo->backing->domain, bo->backing->bytes, in.gpu_va + page, in.bo_offset,
					in.map_bytes, in.flags);
			}
			pte += 4096;
		}
	} else {
		/* get_memory_map() returns B_OK and a size-0 end entry, so a
		 * count taken from that return is always 0. get_memory_map_etc
		 * writes the count. The address is the kernel area, never the
		 * user clone, so this does not touch user pages (SMAP). A kernel
		 * address selects the kernel address space inside that call.
		 * More than 256 physical pieces continues after B_BUFFER_OVERFLOW.
		 */
		if (bo->backing->kernel == NULL)
			return gpu_refuse("VA_MAP", "gtt", B_NO_INIT, in.handle, bo->backing->domain,
				bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
		uint8* cursor = (uint8*)bo->backing->kernel + in.bo_offset;
		uint64 filled = 0;
		while (filled < in.map_bytes) {
			physical_entry entries[256];
			uint32 count = 256;
			status_t mapped = get_memory_map_etc(B_CURRENT_TEAM, cursor,
				(size_t)(in.map_bytes - filled), entries, &count);
			if (mapped != B_OK && mapped != B_BUFFER_OVERFLOW) {
				gpu_va_clear(gpu_vm(client), in.gpu_va, filled);
				return gpu_refuse("VA_MAP", "phys", mapped, in.handle,
					bo->backing->domain, bo->backing->bytes, in.gpu_va, in.bo_offset, filled,
					in.flags);
			}
			uint64 step = 0;
			for (uint32 entry = 0; entry < count && filled < in.map_bytes;
				entry++) {
				uint64 address = entries[entry].address;
				uint64 bytes = entries[entry].size;
				while (bytes >= 4096 && filled < in.map_bytes) {
					if (gpu_hw_lookup(gpu_vm(client), in.gpu_va + filled)) {
						gpu_va_clear(gpu_vm(client), in.gpu_va, filled);
						return gpu_refuse("VA_MAP", "mapped", B_BAD_VALUE,
							in.handle, bo->backing->domain, bo->backing->bytes,
							in.gpu_va + filled, in.bo_offset, in.map_bytes,
							in.flags);
					}
					if (gR5GpuOps.encode_pte == NULL)
						return gpu_refuse("VA_MAP", "pte", B_NOT_SUPPORTED,
							in.handle, bo->backing->domain, bo->backing->bytes,
							in.gpu_va + filled, in.bo_offset, in.map_bytes,
							in.flags);
					uint64 pte = gR5GpuOps.encode_pte(address, flags, 1);
					if (!gpu_hw_map(gpu_vm(client), in.gpu_va + filled, pte)) {
						gpu_dprintf("page table pool full used %" B_PRIu32
							" of %" B_PRIu32 "\n",
							gpu_hw_vm_pages(gpu_vm(client)),
							gpu_hw_vm_capacity(gpu_vm(client)));
						gpu_va_clear(gpu_vm(client), in.gpu_va, filled);
						return gpu_refuse("VA_MAP", "pte", B_NO_MEMORY,
							in.handle, bo->backing->domain, bo->backing->bytes,
							in.gpu_va + filled, in.bo_offset, in.map_bytes,
							in.flags);
					}
					address += 4096;
					bytes -= 4096;
					filled += 4096;
					step += 4096;
				}
			}
			if (step == 0 || mapped == B_OK)
				break;
			cursor += step;
		}
		if (filled != in.map_bytes) {
			gpu_va_clear(gpu_vm(client), in.gpu_va, filled);
			return gpu_refuse("VA_MAP", "short", B_BAD_DATA, in.handle,
				bo->backing->domain, bo->backing->bytes, in.gpu_va, in.bo_offset, filled,
				in.flags);
		}
	}
	if (gR5GpuOps.vm_flush == NULL || gR5GpuOps.vm_map == NULL)
		return gpu_refuse("VA_MAP", "flush", B_NOT_SUPPORTED, in.handle,
			bo->backing->domain, bo->backing->bytes, in.gpu_va, in.bo_offset, in.map_bytes,
			in.flags);
	gpu_va_mark_dirty(gpu_vm(client));
	bo->ranges[slot].live = true;
	bo->ranges[slot].va = in.gpu_va;
	bo->ranges[slot].offset = in.bo_offset;
	bo->ranges[slot].bytes = in.map_bytes;
	bo->ranges[slot].vm = gpu_vm(client);
	gpu_log_va_map(in.gpu_va, in.map_bytes, bo->backing->domain);
	return B_OK;
}


static status_t
gpu_va_map(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_va in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("VA_MAP", "copy", status, 0, 0, 0, 0, 0, 0, 0);
	return gpu_va_map_copied(client, &in);
}


static status_t
gpu_va_replace(gpu_client* client, void* buffer, size_t length, bool clearOnly)
{
	const char* op = clearOnly ? "VA_CLEAR" : "VA_REPLACE";
	r5_gpu_va in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse(op, "copy", status, 0, 0, 0, 0, 0, 0, 0);
	if (in.context != 1 || !gpu_va_fits(in.gpu_va, in.map_bytes))
		return gpu_refuse(op, "fit", B_BAD_VALUE, in.handle, 0, 0, in.gpu_va,
			in.bo_offset, in.map_bytes, in.flags);
	if (!clearOnly && in.handle == 0 && (in.flags & R5_GPU_VA_PRT) == 0)
		return gpu_refuse(op, "bo", B_BAD_VALUE, in.handle, 0, 0, in.gpu_va,
			in.bo_offset, in.map_bytes, in.flags);
	if (!clearOnly && in.handle != 0 && gpu_bo_get(client, in.handle) == NULL)
		return gpu_refuse(op, "bo", B_BAD_VALUE, in.handle, 0, 0, in.gpu_va,
			in.bo_offset, in.map_bytes, in.flags);
	if (gpu_bo_partial(gpu_vm(client), in.gpu_va, in.map_bytes))
		return gpu_refuse(op, "overlap", B_BAD_VALUE, in.handle, 0, 0,
			in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	if (gR5GpuOps.vmid_prepare == NULL || gR5GpuOps.vm_map == NULL
		|| gR5GpuOps.vm_flush == NULL)
		return gpu_refuse(op, "vmid", B_NOT_SUPPORTED, in.handle, 0, 0,
			in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	if (!gpu_hw_prepare())
		return gpu_refuse(op, "vmid", B_NO_INIT, in.handle, 0, 0, in.gpu_va,
			in.bo_offset, in.map_bytes, in.flags);
	if (clearOnly && !gpu_prt_cut(gpu_vm(client), in.gpu_va, in.map_bytes))
		return gpu_refuse(op, "prt", B_NO_MEMORY, in.handle, 0, 0, in.gpu_va,
			in.bo_offset, in.map_bytes, in.flags);
	gpu_va_clear(gpu_vm(client), in.gpu_va, in.map_bytes);
	gpu_ranges_drop_contained(gpu_vm(client), in.gpu_va, in.map_bytes);
	if (clearOnly)
		return B_OK;
	if (in.handle == 0) {
		status = gpu_va_write_prt(gpu_vm(client), in.gpu_va, in.map_bytes);
		if (status != B_OK)
			return gpu_refuse(op, "prt", status, in.handle, 0, 0, in.gpu_va,
				in.bo_offset, in.map_bytes, in.flags);
		status = gpu_prt_add(gpu_vm(client), in.gpu_va, in.map_bytes);
		if (status != B_OK) {
			gpu_va_clear(gpu_vm(client), in.gpu_va, in.map_bytes);
			return gpu_refuse(op, "prt", status, in.handle, 0, 0, in.gpu_va,
				in.bo_offset, in.map_bytes, in.flags);
		}
		return B_OK;
	}
	sReplacing = true;
	status = gpu_va_map_copied(client, &in);
	sReplacing = false;
	return status;
}


static status_t
gpu_va_unmap(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_va in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("VA_UNMAP", "copy", status, 0, 0, 0, 0, 0, 0, 0);
	gpu_bo* bo = gpu_bo_get(client, in.handle);
	if (bo == NULL || in.context != 1)
		return gpu_refuse("VA_UNMAP", "bo", B_BAD_VALUE, in.handle, 0, 0,
			in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	if (gR5GpuOps.vm_map == NULL || gR5GpuOps.vm_flush == NULL
		|| gR5GpuOps.shared_vm == NULL)
		return gpu_refuse("VA_UNMAP", "pte", B_NOT_SUPPORTED, in.handle,
			0, 0, in.gpu_va, in.bo_offset, in.map_bytes, in.flags);
	for (uint32 i = 0; i < kMaxRange; i++) {
		gpu_range* range = &bo->ranges[i];
		if (!range->live || range->va != in.gpu_va
			|| range->offset != in.bo_offset || range->bytes != in.map_bytes)
			continue;
		r5_gpu_space* vm = range->vm != NULL ? range->vm : gpu_hw_shared();
		{
			/* K10: one fence when the batch ends, before the flush. */
			GpuMapBatch batch(range->bytes);
			for (uint64 page = 0; page < range->bytes; page += 4096) {
				if (!gpu_hw_map(vm, range->va + page, 0))
					return gpu_refuse("VA_UNMAP", "pte", B_BAD_ADDRESS,
						in.handle, bo->backing->domain, bo->backing->bytes,
						range->va + page, in.bo_offset, in.map_bytes, in.flags);
			}
		}
		gpu_va_mark_dirty(vm);
		if (!gpu_hw_flush())
			return gpu_refuse("VA_UNMAP", "flush", B_ERROR, in.handle,
				bo->backing->domain, bo->backing->bytes, in.gpu_va,
				in.bo_offset, in.map_bytes, in.flags);
		sVmFlushPending = false;
		range->live = false;
		range->vm = NULL;
		return B_OK;
	}
	return gpu_refuse("VA_UNMAP", "range", B_BAD_VALUE, in.handle,
		bo != NULL ? bo->backing->domain : 0, bo != NULL ? bo->backing->bytes : 0, in.gpu_va,
		in.bo_offset, in.map_bytes, in.flags);
}


static bool
gpu_ib_mapped(gpu_client* client, uint64 va, uint32 dwords)
{
	r5_gpu_space* vm = gpu_vm(client);
	uint64 first = 0;
	uint64 last = 0;
	if (gR5GpuOps.ib_span == NULL
		|| !gR5GpuOps.ib_span(va, dwords, &first, &last))
		return false;
	for (uint64 page = first; ; page += 4096) {
		if (!gpu_hw_lookup(vm, page))
			return false;
		if (page == last)
			break;
	}
	return true;
}


/* The sync wait and the ring-room wait drop the lock. An unmap in that
 * window must fail the submit before the cache flush and the doorbell. */
static status_t
gpu_ibs_mapped(gpu_client* client, const r5_gpu_ib* ibs, uint32 count,
	uint32 ring)
{
	if (gR5GpuOps.vm_lookup == NULL)
		return B_NOT_SUPPORTED;
	for (uint32 i = 0; i < count; i++) {
		if (!gpu_ib_mapped(client, ibs[i].gpu_va, ibs[i].dwords))
			return gpu_refuse("CS_SUBMIT", "mapped", B_BAD_ADDRESS,
				1, 0, ibs[i].dwords, ibs[i].gpu_va, 0, ring, ibs[i].flags);
	}
	return B_OK;
}


static bool
gpu_sync_signalled(uint64 value, uint64 submitted, uint64 target, bool binary)
{
	if (binary)
		return submitted > 0 && value >= submitted;
	return value >= target;
}


/* K14: wait n of a queued job. Only jobs submitted before it block it, and
 * a binary wait compares with the point it had at CS_SUBMIT, so a job that
 * waits for and signals the same syncobj does not wait for itself. */
static bool
gpu_wait_ready(const gpu_job* job, uint32 n)
{
	const r5_gpu_cs_sync* wait = &job->waits[n];
	const gpu_sync* sync = &job->owner->syncs[wait->handle - 1u];
	bool binary = (wait->flags & R5_GPU_CS_SYNC_BINARY) != 0
		|| wait->point == 0;
	if (gpu_job_blocks(sync, wait->point, binary, job->sched))
		return false;
	if (binary)
		return sync->point >= job->waitAt[n];
	return sync->point >= wait->point;
}


static bool
gpu_clflushopt()
{
	static int cached = -1;
	if (cached >= 0)
		return cached == 1;
	uint32 eax = 0;
	uint32 ebx = 0;
	uint32 ecx = 0;
	uint32 edx = 0;
	asm volatile("cpuid"
		: "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
		: "a"(0));
	if (eax < 7) {
		cached = 0;
		return false;
	}
	eax = 7;
	ecx = 0;
	asm volatile("cpuid"
		: "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
	/* IA32_FEATURE_CLFLUSHOPT, leaf 7 ebx bit 23. */
	cached = (ebx & (1u << 23)) != 0 ? 1 : 0;
	return cached == 1;
}


static void
gpu_flush_lines(void* cpu, uint64 bytes)
{
	uintptr_t start = (uintptr_t)cpu & ~(uintptr_t)63;
	uintptr_t end = ((uintptr_t)cpu + (uintptr_t)bytes + 63) & ~(uintptr_t)63;
	for (uintptr_t line = start; line < end; line += 64) {
		if (gpu_clflushopt())
			asm volatile("clflushopt (%0)" :: "r"((void*)line) : "memory");
		else
			asm volatile("clflush (%0)" :: "r"((void*)line) : "memory");
	}
}


/*!	The kernel pointer of this indirect buffer. The remembered one is used
	when that range is still mapped there; otherwise the handles are walked
	once and the pointer is remembered.
*/
static uint8*
gpu_ib_pointer(gpu_client* client, uint64 va, uint64 bytes)
{
	for (uint32 n = 0; n < kMaxIbCache; n++) {
		struct gpu_ib_cpu* known = &client->ibCpu[n];
		if (!known->valid || known->va != va || known->bytes != bytes)
			continue;
		if (known->handleIndex >= client->handleCount
			|| known->range >= kMaxRange)
			continue;
		gpu_bo* bo = gpu_bo_get(client, client->handles[known->handleIndex]);
		if (bo == NULL || bo->backing == NULL || bo->backing->kernel == NULL)
			continue;
		gpu_range* range = &bo->ranges[known->range];
		if (!range->live || va < range->va
			|| va + bytes > range->va + range->bytes)
			continue;
		uint8* cpu = (uint8*)bo->backing->kernel + range->offset
			+ (va - range->va);
		if (cpu != known->cpu)
			continue;
		return cpu;
	}
	for (uint32 h = 0; h < client->handleCount; h++) {
		gpu_bo* bo = gpu_bo_get(client, client->handles[h]);
		/* GTT is cached. VRAM is the write-combined BAR, and only after
		 * the first map. Both are pushed before the doorbell. A buffer
		 * with no kernel pointer is skipped. */
		if (bo == NULL || bo->backing == NULL || bo->backing->kernel == NULL)
			continue;
		for (uint32 r = 0; r < kMaxRange; r++) {
			gpu_range* range = &bo->ranges[r];
			if (!range->live || va < range->va
				|| va + bytes > range->va + range->bytes)
				continue;
			uint8* cpu = (uint8*)bo->backing->kernel + range->offset
				+ (va - range->va);
			struct gpu_ib_cpu* slot = NULL;
			for (uint32 n = 0; n < kMaxIbCache; n++) {
				if (!client->ibCpu[n].valid) {
					slot = &client->ibCpu[n];
					break;
				}
			}
			if (slot == NULL) {
				slot = &client->ibCpu[client->ibCpuNext % kMaxIbCache];
				client->ibCpuNext = (client->ibCpuNext + 1u) % kMaxIbCache;
			}
			slot->valid = true;
			slot->va = va;
			slot->bytes = bytes;
			slot->cpu = cpu;
			slot->handleIndex = h;
			slot->range = r;
			return cpu;
		}
	}
	return NULL;
}


struct gpu_chain_walk {
	gpu_client*	client;
	uint8*		cpu;
};


/* One chained job buffer the vendor found: flush it when this file
 * maps it and it is not the buffer itself. 1 when it was flushed. */
static int
gpu_flush_child(void* cookie, uint64 va, uint32 dwords)
{
	gpu_chain_walk* walk = (gpu_chain_walk*)cookie;
	uint8* childCpu = gpu_ib_pointer(walk->client, va, (uint64)dwords * 4u);
	if (childCpu == NULL || childCpu == walk->cpu)
		return 0;
	gpu_flush_lines(childCpu, (uint64)dwords * 4u);
	return 1;
}


/* What a ring entry of the backend gets about a job. vas and dws have
 * kMaxList places and live as long as job is used. */
static void
gpu_ring_job_fill(gpu_client* client, const r5_gpu_ib* ibs, uint32 count,
	uint32 ring, uint64* vas, uint32* dws, r5_gpu_ring_job* job)
{
	for (uint32 i = 0; i < count; i++) {
		vas[i] = ibs[i].gpu_va;
		dws[i] = ibs[i].dwords;
	}
	memset(job, 0, sizeof(*job));
	job->ring = ring;
	job->count = count;
	job->va = vas;
	job->dwords = dws;
	job->vm = client->tree->space.vm;
	job->owner = client->tree->owner;
	job->pasid = client->pasid;
	job->tlb_seq = client->tree->tlbSeq;
}


/* One level: the vendor reads the packets (ib_children), the core finds
 * and flushes each chained buffer. */
static void
gpu_flush_chain(gpu_client* client, uint8* cpu, uint32 dwords)
{
	if (cpu == NULL || dwords < 4 || gR5GpuOps.ib_children == NULL)
		return;
	gpu_chain_walk walk = { client, cpu };
	gR5GpuOps.ib_children((const uint32*)cpu, dwords, gpu_flush_child,
		&walk);
}


/* The vendor's look at a job for a ring other than ring 0. */
static bool
gpu_ring_takes(gpu_client* client, const r5_gpu_ib* ibs, uint32 count,
	uint32 ring)
{
	uint64 vas[kMaxList];
	uint32 dws[kMaxList];
	r5_gpu_ring_job job;
	gpu_ring_job_fill(client, ibs, count, ring, vas, dws, &job);
	return gR5GpuOps.ring_check(&job) != 0;
}


static status_t
gpu_submit(gpu_client* client, void* buffer, size_t length)
{
	if (gpu_gone(client))
		return gpu_refuse("CS_SUBMIT", "lost", ECANCELED, 0, 0, 0, 0, 0, 0, 0);
	r5_gpu_cs in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("CS_SUBMIT", "copy", status, 0, 0, 0, 0, 0, 0, 0);
	if (gpu_old_version(client, "CS_SUBMIT", in.version))
		return B_MISMATCHED_VALUES;
	/* Another ring than ring 0 needs a driver that offers it, and a file
	 * with an address space of its own. */
	if (in.context != 1
		|| (in.ring != 0
			&& (client->tree == NULL || !gpu_ring_usable(in.ring))))
		return gpu_refuse("CS_SUBMIT", "context", B_BAD_VALUE, in.context, 0,
			in.ib_count, 0, 0, in.ring, 0);
	if (in.ib_count == 0 || in.ib_count > kMaxList
		|| in.wait_count > kMaxList || in.signal_count > kMaxList)
		return gpu_refuse("CS_SUBMIT", "count", B_BAD_VALUE, in.context, 0,
			in.ib_count, 0, 0, in.ring, 0);
	r5_gpu_ib ibs[kMaxList];
	r5_gpu_cs_sync waits[kMaxList];
	r5_gpu_cs_sync signals[kMaxList];
	status = gpu_copy_user(ibs, in.ibs, sizeof(r5_gpu_ib) * in.ib_count);
	if (status != B_OK)
		return gpu_refuse("CS_SUBMIT", "ib", status, in.context, 0, in.ib_count,
			0, 0, in.ring, 0);
	status = gpu_copy_user(waits, in.waits, sizeof(r5_gpu_cs_sync) * in.wait_count);
	if (status != B_OK)
		return gpu_refuse("CS_SUBMIT", "wait", status, in.context, 0, in.ib_count,
			0, 0, in.ring, 0);
	status = gpu_copy_user(signals, in.signals,
		sizeof(r5_gpu_cs_sync) * in.signal_count);
	if (status != B_OK)
		return gpu_refuse("CS_SUBMIT", "signal", status, in.context, 0,
			in.ib_count, 0, 0, in.ring, 0);
	for (uint32 i = 0; i < in.ib_count; i++) {
		if (ibs[i].flags != 0)
			return gpu_refuse("CS_SUBMIT", "flags", B_BAD_VALUE, in.context, 0,
				in.ib_count, ibs[i].gpu_va, 0, in.ring, ibs[i].flags);
	}
	status = gpu_ibs_mapped(client, ibs, in.ib_count, in.ring);
	if (status != B_OK)
		return status;
	if (in.ring != 0 && !gpu_ring_takes(client, ibs, in.ib_count, in.ring))
		return gpu_refuse("CS_SUBMIT", "ring", B_BAD_VALUE, in.context, 0,
			in.ib_count, ibs[0].gpu_va, 0, in.ring, 0);
	for (uint32 i = 0; i < in.wait_count; i++) {
		if (waits[i].handle == 0 || waits[i].handle > kMaxSync)
			return gpu_refuse("CS_SUBMIT", "sync", B_BAD_VALUE, in.context, 0,
				in.ib_count, 0, waits[i].handle, in.ring, waits[i].flags);
		if (!client->syncs[waits[i].handle - 1u].live)
			return gpu_refuse("CS_SUBMIT", "sync", B_BAD_VALUE, in.context, 0,
				in.ib_count, 0, waits[i].handle, in.ring, waits[i].flags);
	}
	uint32 signalFlags[kMaxList];
	memset(signalFlags, 0, sizeof(signalFlags));
	for (uint32 i = 0; i < in.signal_count; i++) {
		if (signals[i].handle == 0 || signals[i].handle > kMaxSync)
			return gpu_refuse("CS_SUBMIT", "sync", B_BAD_VALUE, in.context, 0,
				in.ib_count, 0, signals[i].handle, in.ring, signals[i].flags);
		if (!client->syncs[signals[i].handle - 1u].live)
			return gpu_refuse("CS_SUBMIT", "sync", B_BAD_VALUE, in.context, 0,
				in.ib_count, 0, signals[i].handle, in.ring, signals[i].flags);
		signalFlags[i] = signals[i].flags;
	}
	if (client->contexts <= 0 || client->fenceCtx == 0)
		return gpu_refuse("CS_SUBMIT", "context", B_BAD_VALUE, in.context, 0,
			in.ib_count, 0, 0, in.ring, 0);
	const uint64 fenceCtx = client->fenceCtx;

	/* K14 (docs/design/GPU-SUBMIT-QUEUE.md): a free job slot, one of this
	 * ring's (r5_ring_job_limit), and room in this file's queue for the
	 * ring. The only wait left in CS_SUBMIT: the dependencies and the ring
	 * room are waited for by the queue. */
	bigtime_t deadline = system_time() + (bigtime_t)kFreeWaitUs;
	gpu_job* job = NULL;
	while (true) {
		uint32 queued = 0;
		job = NULL;
		for (uint32 i = 0; i < kMaxJob; i++) {
			if (!sJobs[i].live) {
				if (job == NULL)
					job = &sJobs[i];
			} else if (!sJobs[i].written && sJobs[i].owner == client
				&& sJobs[i].ring == in.ring)
				queued++;
		}
		uint32 others = 0;
		for (uint32 i = 1; i < R5_GPU_RING_MAX; i++) {
			if (gpu_ring_usable(i))
				others++;
		}
		if (job != NULL && queued < kMaxQueuedPerFile
			&& r5_ring_jobs(sJobs, kMaxJob, in.ring)
				< r5_ring_job_limit(in.ring, others, kMaxJob))
			break;
		bigtime_t now = system_time();
		if (now >= deadline)
			return gpu_refuse("CS_SUBMIT", "job", B_BUSY, in.context, 0,
				in.ib_count, 0, 0, in.ring, 0);
		ConditionVariableEntry entry;
		sEop.Add(&entry);
		sEopWaiters++;
		gpu_unlock();
		status_t waited = entry.Wait(B_CAN_INTERRUPT | B_RELATIVE_TIMEOUT,
			deadline - now);
		gpu_lock();
		sEopWaiters--;
		gpu_wait_reset();
		if (gpu_gone(client))
			return gpu_refuse("CS_SUBMIT", "lost", ECANCELED, in.context, 0,
				in.ib_count, 0, 0, in.ring, 0);
		if (waited == B_INTERRUPTED)
			return gpu_refuse("CS_SUBMIT", "job", waited, in.context, 0,
				in.ib_count, 0, 0, in.ring, 0);
		/* The lock was dropped: what was checked may have changed. */
		if (in.ring != 0 && !gpu_ring_usable(in.ring))
			return gpu_refuse("CS_SUBMIT", "ring", B_BAD_VALUE, in.context,
				0, in.ib_count, 0, 0, in.ring, 0);
		status = gpu_ibs_mapped(client, ibs, in.ib_count, in.ring);
		if (status != B_OK)
			return status;
		for (uint32 i = 0; i < in.wait_count; i++) {
			if (!client->syncs[waits[i].handle - 1u].live)
				return gpu_refuse("CS_SUBMIT", "sync", B_BAD_VALUE, in.context,
					0, in.ib_count, 0, waits[i].handle, in.ring, waits[i].flags);
		}
		for (uint32 i = 0; i < in.signal_count; i++) {
			if (!client->syncs[signals[i].handle - 1u].live)
				return gpu_refuse("CS_SUBMIT", "sync", B_BAD_VALUE, in.context,
					0, in.ib_count, 0, signals[i].handle, in.ring,
					signals[i].flags);
		}
		/* The job was given for the context of before the wait. */
		if (client->contexts <= 0 || client->fenceCtx != fenceCtx)
			return gpu_refuse("CS_SUBMIT", "context", B_BAD_VALUE, in.context,
				0, in.ib_count, 0, 0, in.ring, 0);
	}

	memset(job, 0, sizeof(*job));
	job->owner = client;
	job->ring = in.ring;
	job->sched = ++sHighestSched;
	job->queued = system_time();
	job->ibCount = in.ib_count;
	memcpy(job->ibs, ibs, sizeof(r5_gpu_ib) * in.ib_count);
	job->waitCount = in.wait_count;
	memcpy(job->waits, waits, sizeof(r5_gpu_cs_sync) * in.wait_count);
	/* Before this job's own signals raise submitted below. */
	for (uint32 i = 0; i < in.wait_count; i++) {
		const gpu_sync* sync = &client->syncs[waits[i].handle - 1u];
		job->waitAt[i] = r5_wait_at(sync->submitted, sync->point);
	}
	for (uint32 i = 0; i < in.signal_count; i++) {
		gpu_sync* sync = &client->syncs[signals[i].handle - 1u];
		job->syncs[i] = sync;
		/* RADV's queue syncobj is signaled with timeline point 0. That
		 * is this job's number, the same as a binary signal. submitted
		 * moves here; point moves when the job is done. */
		job->points[i] = signals[i].point;
		if ((signalFlags[i] & R5_GPU_CS_SYNC_BINARY) != 0
			|| job->points[i] == 0)
			job->points[i] = job->sched;
		if (job->points[i] > sync->submitted)
			sync->submitted = job->points[i];
	}
	job->count = in.signal_count;
	job->live = true;
	client->lastSequence = job->sched;
	client->lastOnRing[job->ring] = job->sched;
	/* An empty queue with its waits met and room on the ring writes now,
	 * in this thread, as before the queue. */
	gpu_queue_pump();
	if (job->live && gpu_job_passed(job, gpu_hw_rings_seen()))
		r5_gpu_eop();
	r5_gpu_retire_wake();
	in.sequence = job->sched;
	status = gpu_copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("CS_SUBMIT", "copy", status, in.context, 0, in.ib_count,
			ibs[0].gpu_va, 0, in.ring, 0);
	return B_OK;
}


/* K14: struct version 1 is the meaning before the queue (ring numbers). It
 * is refused, once in the log per file, so an older R5 DRM library cannot
 * misread a number. */
static bool
gpu_old_version(gpu_client* client, const char* call, uint32 version)
{
	if (r5_sched_version_ok(version, R5_GPU_SEQUENCE_VERSION))
		return false;
	if (client != NULL && !client->oldVersionLogged) {
		client->oldVersionLogged = true;
		dprintf("r5 gpu: %s version %lu from an older R5 DRM library "
			"refused\n", call, (unsigned long)version);
	}
	return true;
}


/* K14: whether scheduler number sched is done: it was handed out, and no
 * live job carries it (it retired from the ring, or it ended). At most
 * kMaxJob jobs are live. */
static bool
gpu_sched_done(uint64 sched)
{
	return r5_sched_done(sJobs, kMaxJob, sched, sHighestSched);
}


/* K14: whether a buffer last used by job sched must stay parked. After a
 * loss the jobs are gone but the CP may still reach the buffer until a
 * reset stops it, so it stays, as the ring number kept it before. Keep
 * the buffer parked while any job at or before sched is still live, so
 * cancelling a newer queued job cannot free a buffer still in use by an
 * earlier ring job (#5630). */
static bool
gpu_park_needed(uint64 sched)
{
	if (sched == 0 || gpu_cp_stopped_after_loss())
		return false;
	if (sLost)
		return true;
	return r5_sched_any_live_up_to(sJobs, kMaxJob, sched);
}


static bool
gpu_queue_waiting()
{
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (sJobs[i].live && !sJobs[i].written)
			return true;
	}
	return false;
}


/* K14, gpu_debug: every 10 s, how many submits were written at once and
 * how many waited in a queue, how long they waited, and the deepest
 * queue. */
static bigtime_t sQueueStatsStart = 0;
static uint32 sQueueDirect = 0;
static uint32 sQueueLater = 0;
static uint32 sQueueFailed = 0;
static uint32 sQueueDepthMax = 0;
static bigtime_t sQueueWaitSum = 0;
static bigtime_t sQueueWaitMax = 0;


static void
gpu_queue_stats(bool force)
{
	if (sDebugOn <= 0)
		return;
	bigtime_t now = system_time();
	if (sQueueStatsStart == 0)
		sQueueStatsStart = now;
	if (!force && now - sQueueStatsStart < 10000000)
		return;
	if (sQueueDirect + sQueueLater + sQueueFailed != 0) {
		gpu_dprintf("10 s submit direct %lu queued %lu failed %lu queue depth "
			"max %lu queue to ring us avg %lld max %lld\n",
			(unsigned long)sQueueDirect, (unsigned long)sQueueLater,
			(unsigned long)sQueueFailed, (unsigned long)sQueueDepthMax,
			sQueueLater != 0 ? (long long)(sQueueWaitSum / sQueueLater) : 0LL,
			(long long)sQueueWaitMax);
	}
	sQueueStatsStart = now;
	sQueueDirect = 0;
	sQueueLater = 0;
	sQueueFailed = 0;
	sQueueDepthMax = 0;
	sQueueWaitSum = 0;
	sQueueWaitMax = 0;
}


/* K14: a job that leaves without running. Its signal points are set, so
 * no waiter hangs on it; with a reason, its file is lost, as after a hang,
 * and Mesa reports the device lost. Not when the job's context is gone: that
 * is what makes a lost file work again. With the GPU lock. */
static void
gpu_job_end(gpu_job* job, const char* why)
{
	gpu_client* client = job->owner;
	for (uint32 n = 0; n < job->count; n++) {
		gpu_sync* sync = job->syncs[n];
		if (sync != NULL && sync->live && job->points[n] > sync->point)
			sync->point = job->points[n];
		if (sync != NULL && sync->owner != NULL)
			sync->owner->fenceDirty = true;
	}
	if (why != NULL) {
		dprintf("r5 gpu: queued job %llu failed: %s\n",
			(unsigned long long)job->sched, why);
		sQueueFailed++;
		if (client != NULL && job->sched > client->oldContext) {
			client->lost = true;
			client->fenceDirty = true;
		}
	}
	/* It is done, also for the number on the fence page. */
	if (client != NULL && job->sched > client->finished)
		client->finished = job->sched;
	job->live = false;
}


/* The highest number of each file with nothing older still live, when the jobs
 * that ended are off the list. */
static void
gpu_retired_update()
{
	for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
		if (scan->finished <= scan->retired)
			continue;
		uint64 retired = r5_sched_retired(sJobs, kMaxJob, scan,
			scan->finished);
		if (retired > scan->retired) {
			scan->retired = retired;
			scan->fenceDirty = true;
		}
	}
}


static void
gpu_queue_wake()
{
	gpu_retired_update();
	gpu_wake_fence_waiters(gpu_hw_seen());
	if (sEopWaiters > 0)
		sEop.NotifyAll();
	gpu_wake_sync_waiters(true);
}


static void
gpu_queue_end_client(gpu_client* client)
{
	bool ended = false;
	for (uint32 i = 0; i < kMaxJob; i++) {
		gpu_job* job = &sJobs[i];
		if (job->live && !job->written && job->owner == client) {
			gpu_job_end(job, NULL);
			ended = true;
		}
	}
	if (ended)
		gpu_queue_wake();
}


static void
gpu_queue_end_all(const char* why)
{
	bool ended = false;
	for (uint32 i = 0; i < kMaxJob; i++) {
		gpu_job* job = &sJobs[i];
		if (job->live && !job->written) {
			gpu_job_end(job, why);
			ended = true;
		}
	}
	if (ended)
		gpu_queue_wake();
}


/* K14: the job fails, and so does the rest of its file's queues. For a job
 * whose context is gone: the rest of what that context left there. */
static void
gpu_job_fail(gpu_job* job, const char* why)
{
	gpu_client* client = job->owner;
	const uint64 last = client != NULL && job->sched <= client->oldContext
		? client->oldContext : ~0ull;
	gpu_job_end(job, why);
	for (uint32 i = 0; client != NULL && i < kMaxJob; i++) {
		gpu_job* other = &sJobs[i];
		if (other->live && !other->written && other->owner == client
			&& other->sched <= last)
			gpu_job_end(other, "lost");
	}
	gpu_queue_wake();
}


/* The CPU cache lines of a job's indirect buffers, before the ring write.
 * chains: also one level of the buffers that ring 0's packets chain to. */
static void
gpu_job_flush(gpu_job* job, bool chains)
{
	gpu_client* client = job->owner;
	/* K11: not on a vendor whose GPU snoops the CPU cache for them. */
	bool coherent = gR5GpuOps.batches_coherent != NULL
		&& gR5GpuOps.batches_coherent() != 0;
	for (uint32 i = 0; !coherent && i < job->ibCount; i++) {
		uint64 bytes = (uint64)job->ibs[i].dwords * 4;
		uint8* cpu = gpu_ib_pointer(client, job->ibs[i].gpu_va, bytes);
		if (cpu == NULL)
			continue;
		gpu_flush_lines(cpu, bytes);
		if (chains)
			gpu_flush_chain(client, cpu, job->ibs[i].dwords);
	}
	/* The fence stays: the ring and doorbell writes below follow every
	 * store to the buffers. */
	if (gpu_clflushopt())
		asm volatile("sfence" ::: "memory");
	else
		asm volatile("mfence" ::: "memory");
}


/* Video decoding, step A2: the ring write of a job for a ring other than
 * ring 0, once its waits are met. The results of gpu_job_write(). The
 * vendor picks the hardware ID and flushes its TLB in ring_submit. */
static status_t
gpu_job_write_ring(gpu_job* job, bigtime_t now, const char** why)
{
	gpu_client* client = job->owner;
	*why = "ring";
	if (client->tree == NULL || !gpu_ring_usable(job->ring))
		return B_NOT_SUPPORTED;
	uint64 sequence = 0;
	int result = R5_GPU_RING_FULL;
	if (gR5GpuOps.ring_room(job->ring, job->ibCount) != 0) {
		*why = "mapped";
		status_t status = gpu_ibs_mapped(client, job->ibs, job->ibCount,
			job->ring);
		if (status != B_OK)
			return status;
		*why = "ring";
		gpu_job_flush(job, false);
		uint64 vas[kMaxList];
		uint32 dws[kMaxList];
		r5_gpu_ring_job ringJob;
		gpu_ring_job_fill(client, job->ibs, job->ibCount, job->ring, vas,
			dws, &ringJob);
		result = gR5GpuOps.ring_submit(&ringJob, &sequence);
	}
	if (result == R5_GPU_RING_FULL) {
		if (r5_queue_step(true, false, now, job->queued, &job->roomSince,
				kFreeWaitUs, kRoomWaitUs) == R5_QUEUE_FAIL_ROOM) {
			*why = "room";
			return B_BUSY;
		}
		return B_WOULD_BLOCK;
	}
	if (result != R5_GPU_RING_WRITTEN)
		return B_ERROR;
	job->sequence = sequence;
	job->written = true;
	job->submitted = system_time();
	*why = NULL;
	return B_OK;
}


/* K14: the ring write of one queued job: the code CS_SUBMIT ran before the
 * queue, unchanged in what it writes and in its order. B_OK when the job
 * is on the ring, B_WOULD_BLOCK when its waits are not met or the ring has
 * no room yet, any other status when it failed (why says where). With the
 * GPU lock. */
static status_t
gpu_job_write(gpu_job* job, const char** why)
{
	gpu_client* client = job->owner;
	*why = "lost";
	if (client == NULL || gpu_gone(client))
		return ECANCELED;
	bigtime_t now = system_time();
	bool waitsReady = true;
	for (uint32 i = 0; i < job->waitCount && waitsReady; i++) {
		gpu_sync* sync = &client->syncs[job->waits[i].handle - 1u];
		if (!sync->live) {
			*why = "sync";
			return B_BAD_VALUE;
		}
		waitsReady = gpu_wait_ready(job, i);
	}
	if (!waitsReady) {
		*why = "wait";
		return r5_queue_step(false, false, now, job->queued, &job->roomSince,
			kFreeWaitUs, kRoomWaitUs) == R5_QUEUE_FAIL_WAIT
			? B_TIMED_OUT : B_WOULD_BLOCK;
	}
	if (job->ring != 0)
		return gpu_job_write_ring(job, now, why);
	*why = "ring";
	if (gR5GpuOps.commit_dwords == NULL || gR5GpuOps.user_room == NULL
		|| gR5GpuOps.set_debug == NULL || gR5GpuOps.set_job_pasid == NULL
		|| gR5GpuOps.user_submit == NULL || gR5GpuOps.user_seen == NULL
		|| gR5GpuOps.as_shared_id == NULL
		|| (client->tree != NULL && (gR5GpuOps.as_bind == NULL
			|| gR5GpuOps.as_unbind == NULL)))
		return B_NOT_SUPPORTED;
	/* The file's page-table base is written with the job, so the count
	 * includes one VM flush that touch() will make due. */
	uint32 dwords = gR5GpuOps.commit_dwords(job->ibCount,
		client->tree != NULL ? 1 : 0, client->pasid);
	if (!gR5GpuOps.user_room(dwords)) {
		/* The first time: a ring wait, as gpu_wait_room() counted it. */
		if (job->roomSince == 0 && gR5GpuOps.ring_waited != NULL)
			gR5GpuOps.ring_waited();
		if (r5_queue_step(true, false, now, job->queued, &job->roomSince,
				kFreeWaitUs, kRoomWaitUs) == R5_QUEUE_FAIL_ROOM) {
			/* What the ring is waiting for, from the vendor driver. */
			if (gpu_debug_enabled() && gR5GpuOps.room_debug != NULL)
				gR5GpuOps.room_debug();
			*why = "room";
			return B_BUSY;
		}
		return B_WOULD_BLOCK;
	}
	*why = "mapped";
	status_t status = gpu_ibs_mapped(client, job->ibs, job->ibCount, 0);
	if (status != B_OK)
		return status;
	*why = "flush";
	if (client->tree == NULL && !gpu_va_flush_pending())
		return B_ERROR;
	/* A GTT indirect buffer is MTYPE_NC and snooped. The PTE flags stay
	 * as they are. The lines of the remembered buffer are flushed, then
	 * one chained buffer found in it, then one fence, before the
	 * doorbell. clflushopt and sfence when the CPU has them, otherwise
	 * clflush and mfence. The pointer is the kernel area, never the
	 * user clone (SMAP). A second chain is not flushed.
	 */
	gpu_job_flush(job, true);
	uint64 vas[kMaxList];
	uint32 dws[kMaxList];
	uint32 vmids[kMaxList];
	uint32 ibFlags[kMaxList];
	for (uint32 i = 0; i < job->ibCount; i++) {
		vas[i] = job->ibs[i].gpu_va;
		dws[i] = job->ibs[i].dwords;
		vmids[i] = gR5GpuOps.as_shared_id();
		ibFlags[i] = job->ibs[i].flags;
	}
	/* The same order as before the queue: debug and PASID, then the ID,
	 * then the ring. */
	gR5GpuOps.set_debug(gpu_submit_log_enabled() ? 1 : 0);
	gR5GpuOps.set_job_pasid(client->pasid, (uint64)(addr_t)client);
	int fileHeld = 0;
	if (client->tree != NULL) {
		/* The vendor picks the ID (a VMID on AMD) and points it at this
		 * file's page table. None free: wait as for ring room. */
		uint32 fileVmid = gR5GpuOps.as_bind(client->tree->space.vm,
			client->tree->owner, gpu_hw_seen(), client->tree->tlbSeq);
		if (fileVmid == 0) {
			if (r5_queue_step(true, false, now, job->queued, &job->roomSince,
					kFreeWaitUs, kRoomWaitUs) == R5_QUEUE_FAIL_ROOM) {
				*why = "vmid";
				return B_BUSY;
			}
			return B_WOULD_BLOCK;
		}
		fileHeld = 1;
		for (uint32 i = 0; i < job->ibCount; i++)
			vmids[i] = fileVmid;
	}
	if (gpu_debug_enabled() || gpu_trace_enabled()) {
		for (uint32 i = 0; i < job->ibCount; i++)
			gpu_log_submit(job->ibs[i].gpu_va, job->ibs[i].dwords,
				job->ibs[i].flags);
	}
	uint64 sequence = 0;
	if (!gR5GpuOps.user_submit(vas, dws, vmids, ibFlags, job->ibCount,
			client->fenceCtx, &client->preamblePresented, &sequence)) {
		if (fileHeld)
			gR5GpuOps.as_unbind(0, 0);
		*why = "ring";
		return B_ERROR;
	}
	if (fileHeld)
		gR5GpuOps.as_unbind(1, sequence);
	job->sequence = sequence;
	job->written = true;
	job->submitted = system_time();
	sLastIbVa = job->ibs[0].gpu_va;
	sLastIbN = job->ibCount > 8 ? 8 : job->ibCount;
	for (uint32 i = 0; i < sLastIbN; i++) {
		sLastIbList[i] = job->ibs[i].gpu_va;
		sLastIbDw[i] = job->ibs[i].dwords;
	}
	if (sequence > sHighestSequence)
		sHighestSequence = sequence;
	*why = NULL;
	return B_OK;
}


/* One look at a file's queue for one ring. False when its oldest job has to
 * wait, or there is none. */
static bool
gpu_queue_write(gpu_client* client, uint32 ring, uint32* written)
{
	int32 index = r5_queue_head(sJobs, kMaxJob, client, ring);
	if (index < 0)
		return false;
	gpu_job* head = &sJobs[index];
	const char* why = NULL;
	status_t status = gpu_job_write(head, &why);
	if (status == B_WOULD_BLOCK)
		return false;
	if (status != B_OK) {
		gpu_job_fail(head, why != NULL ? why : "ring");
		return true;
	}
	(*written)++;
	bigtime_t waited = head->submitted - head->queued;
	if (waited < 1000)
		sQueueDirect++;
	else {
		sQueueLater++;
		sQueueWaitSum += waited;
		if (waited > sQueueWaitMax)
			sQueueWaitMax = waited;
	}
	return true;
}


/* K14: writes what the queues hold, each file's oldest job for each ring
 * first, as long as something gets written. Files take turns. Returns how
 * many jobs were written. With the GPU lock; not during a reset or a sleep,
 * or after a loss. */
static uint32
gpu_queue_pump()
{
	if (!sReady || sResetting || sSleeping || sLost || sGpuOff)
		return 0;
	uint32 written = 0;
	uint32 depth = 0;
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (sJobs[i].live && !sJobs[i].written)
			depth++;
	}
	if (depth > sQueueDepthMax)
		sQueueDepthMax = depth;
	const uint32 rings = gpu_rings_offered() ? R5_GPU_RING_MAX : 1;
	bool progress = true;
	for (uint32 pass = 0; progress && pass < kMaxJob; pass++) {
		progress = false;
		for (gpu_client* client = sClientList; client != NULL;
				client = client->next) {
			for (uint32 ring = 0; ring < rings; ring++) {
				if (gpu_queue_write(client, ring, &written))
					progress = true;
			}
		}
	}
	return written;
}


static status_t
gpu_fence_wait(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_fence in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (gpu_old_version(client, "FENCE_WAIT", in.version))
		return B_MISMATCHED_VALUES;
	status = gpu_wait_value(client, NULL, in.sequence, in.timeout_us);
	if (status == B_TIMED_OUT && in.timeout_us != 0)
		gpu_hw_dump("fence timeout");
	return status;
}


static gpu_sync*
gpu_sync_get(gpu_client* client, uint32 handle)
{
	if (handle == 0 || handle > kMaxSync)
		return NULL;
	gpu_sync* sync = &client->syncs[handle - 1u];
	if (!sync->live || sync->owner != client)
		return NULL;
	return sync;
}


static status_t
gpu_sync_create(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	int slot = -1;
	for (uint32 i = 0; i < kMaxSync; i++) {
		if (!client->syncs[i].live) {
			slot = (int)i;
			break;
		}
	}
	if (slot < 0) {
		if (gpu_error_line())
			gpu_dprintf("syncobj limit\n");
		return B_NO_MEMORY;
	}
	client->syncs[slot].live = true;
	client->syncs[slot].point = (in.flags & R5_GPU_SYNCOBJ_SIGNALED) != 0
		? 1 : 0;
	client->syncs[slot].submitted = client->syncs[slot].point;
	client->syncs[slot].owner = client;
	in.handle = (uint32)slot + 1u;
	return gpu_copy_out(buffer, length, &in, sizeof(in));
}


static status_t
gpu_sync_destroy(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	gpu_sync* sync = gpu_sync_get(client, in.handle);
	if (sync == NULL)
		return B_BAD_VALUE;
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (!sJobs[i].live)
			continue;
		for (uint32 n = 0; n < sJobs[i].count; n++) {
			if (sJobs[i].syncs[n] == sync)
				sJobs[i].syncs[n] = NULL;
		}
	}
	sync->live = false;
	sync->owner = NULL;
	return B_OK;
}


static status_t
gpu_sync_wait(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	gpu_sync* sync = gpu_sync_get(client, in.handle);
	if (sync == NULL)
		return B_BAD_VALUE;
	if ((in.flags & R5_GPU_SYNCOBJ_BINARY) != 0) {
		if (sync->submitted == 0)
			return B_TIMED_OUT;
		status = gpu_wait_value(client, &sync->point, sync->submitted,
			in.timeout_us);
	} else
		status = gpu_wait_value(client, &sync->point, in.point,
			in.timeout_us);
	if (status == B_TIMED_OUT && in.timeout_us != 0)
		gpu_hw_dump("sync wait");
	return status;
}


/* K14: before, when not 0, counts only jobs submitted before that
 * scheduler number: a queued job waits for what came before it, never for
 * itself or for a later job. */
static bool
gpu_job_blocks(const gpu_sync* sync, uint64 target, bool binary,
	uint64 before)
{
	const gpu_rings_seen seen = gpu_hw_rings_seen();
	for (uint32 i = 0; i < kMaxJob; i++) {
		gpu_job* job = &sJobs[i];
		/* K14: a queued job has no ring number yet and still blocks. */
		if (!job->live || gpu_job_passed(job, seen))
			continue;
		if (before != 0 && job->sched >= before)
			continue;
		for (uint32 n = 0; n < job->count; n++) {
			if (job->syncs[n] != sync)
				continue;
			if (binary)
				return true;
			if (job->points[n] >= target && sync->point < target)
				return true;
		}
	}
	return false;
}


static bool
gpu_list_ready(const gpu_sync* sync, uint64 target, uint32 flags)
{
	bool binary = (flags & R5_GPU_WAIT_BINARY) != 0 || target == 0;
	bool available = (flags & R5_GPU_WAIT_AVAILABLE) != 0;
	if (!available && gpu_job_blocks(sync, target, binary, 0))
		return false;
	uint64 value = available ? sync->submitted : sync->point;
	return gpu_sync_signalled(value, sync->submitted, target, binary);
}


static bool
gpu_list_submitted(const gpu_sync* sync, uint64 target, uint32 flags)
{
	if ((flags & R5_GPU_WAIT_BINARY) != 0 || target == 0)
		return sync->submitted > 0;
	return sync->submitted >= target;
}


static bigtime_t
gpu_deadline(bigtime_t now, uint64 timeoutUs)
{
	if (timeoutUs >= (uint64)B_INFINITE_TIMEOUT
		|| now >= B_INFINITE_TIMEOUT - (bigtime_t)timeoutUs)
		return B_INFINITE_TIMEOUT;
	return now + (bigtime_t)timeoutUs;
}


/* K12: true when the waiter's own loop would return now: the condition
 * holds, a sync object went away, or the file is gone. */
static bool
gpu_sync_waiter_due(const gpu_sync_waiter* waiter)
{
	if (gpu_gone(waiter->client))
		return true;
	uint32 met = 0;
	for (uint32 i = 0; i < waiter->count; i++) {
		if (!waiter->syncs[i]->live)
			return true;
		if (!gpu_list_ready(waiter->syncs[i], waiter->points[i],
				waiter->flags))
			continue;
		if ((waiter->flags & R5_GPU_WAIT_ALL) == 0)
			return true;
		met++;
	}
	return (waiter->flags & R5_GPU_WAIT_ALL) != 0 && met == waiter->count;
}


static void
gpu_wake_sync_waiters(bool all)
{
	for (gpu_sync_waiter* w = sSyncWaiters; w != NULL; w = w->next) {
		if (all || sSyncWakeExact <= 0 || gpu_sync_waiter_due(w))
			w->cv.NotifyOne();
	}
}


static bigtime_t sSyncWakeStart = 0;
static uint32 sSyncWakes = 0;
static uint32 sSyncSpurious = 0;


/* K12: every 10 s under gpu_debug, the wakes of list waits and how many
 * found nothing to return. */
static void
gpu_sync_wake_note(bool spurious)
{
	if (sDebugOn <= 0)
		return;
	bigtime_t now = system_time();
	sSyncWakes++;
	if (spurious)
		sSyncSpurious++;
	if (sSyncWakeStart == 0)
		sSyncWakeStart = now;
	if (now - sSyncWakeStart < 10000000)
		return;
	gpu_dprintf("10 s syncwait wakes %lu spurious %lu exact %d\n",
		(unsigned long)sSyncWakes, (unsigned long)sSyncSpurious,
		sSyncWakeExact > 0 ? 1 : 0);
	sSyncWakeStart = now;
	sSyncWakes = 0;
	sSyncSpurious = 0;
}


static bigtime_t sSyncListTimeoutStart = 0;
static bigtime_t sSyncListLastLog = 0;
static bool sSyncListDumped = false;


/* Rate-limited diagnostics on syncobj-list wait timeouts (issue #4768).
 * Called with sGpuLock held; reads only kernel-stack copies and globals. */
static void
gpu_log_sync_list_timeout(const uint32* handles, gpu_sync* const* syncs,
	const uint64* points, uint32 count, uint32 flags, bigtime_t now)
{
	if (sSyncListTimeoutStart == 0 || now - sSyncListLastLog > 5000000) {
		sSyncListTimeoutStart = now;
		sSyncListDumped = false;
	}
	if (sSyncListLastLog == 0 || now - sSyncListLastLog >= 1000000) {
		uint32 idx = 0;
		for (uint32 i = 0; i < count; i++) {
			if (!gpu_list_ready(syncs[i], points[i], flags)) {
				idx = i;
				break;
			}
		}
		const gpu_sync* sync = syncs[idx];
		int jobIdx = -1;
		uint64 jobSeq = 0;
		bigtime_t jobAgeMs = 0;
		for (uint32 i = 0; i < kMaxJob; i++) {
			if (!sJobs[i].live)
				continue;
			for (uint32 n = 0; n < sJobs[i].count; n++) {
				if (sJobs[i].syncs[n] == sync) {
					jobIdx = (int)i;
					jobSeq = sJobs[i].sequence;
					if (sJobs[i].submitted != 0)
						jobAgeMs = (now - sJobs[i].submitted) / 1000;
					break;
				}
			}
			if (jobIdx >= 0)
				break;
		}
		uint32 msi = 0;
		uint32 eop = 0;
		if (gR5GpuOps.irq_counts != NULL)
			gR5GpuOps.irq_counts(&msi, &eop);
		gpu_dprintf("sync list timeout handle %lu sub %llu pt %llu "
			"flags 0x%lx seen %llu hi %llu wakes %lu msi %lu eop %lu "
			"job %d seq %llu age %lld ms\n",
			(unsigned long)handles[idx],
			(unsigned long long)sync->submitted,
			(unsigned long long)sync->point,
			(unsigned long)flags,
			(unsigned long long)gpu_hw_seen(),
			(unsigned long long)sHighestSequence,
			(unsigned long)r5_gpu_retire_wakes(),
			(unsigned long)msi,
			(unsigned long)eop,
			jobIdx,
			(unsigned long long)jobSeq,
			(long long)jobAgeMs);
		sSyncListLastLog = now;
	}
	if (!sSyncListDumped && now - sSyncListTimeoutStart >= 2000000) {
		sSyncListDumped = true;
		gpu_hw_dump("sync list timeout");
	}
}


class GpuWaitBoostGuard {
public:
	GpuWaitBoostGuard()
		:
		fActive(false)
	{
	}

	void Start()
	{
		if (!fActive && gR5GpuOps.wait_boost != NULL)
			fActive = gR5GpuOps.wait_boost() != 0;
	}

	~GpuWaitBoostGuard()
	{
		if (fActive && gR5GpuOps.wait_boost_end != NULL)
			gR5GpuOps.wait_boost_end();
	}

private:
	bool	fActive;
};


static status_t
gpu_sync_wait_list(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj_wait in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.count == 0 || in.count > kMaxSync)
		return B_BAD_VALUE;
	uint32 handles[kMaxSync];
	uint64 points[kMaxSync];
	memset(handles, 0, sizeof(handles));
	memset(points, 0, sizeof(points));
	status = gpu_copy_user(handles, in.handles, sizeof(uint32) * in.count);
	if (status != B_OK)
		return status;
	if (in.points != 0) {
		status = gpu_copy_user(points, in.points, sizeof(uint64) * in.count);
		if (status != B_OK)
			return status;
	}
	gpu_sync* syncs[kMaxSync];
	for (uint32 i = 0; i < in.count; i++) {
		syncs[i] = gpu_sync_get(client, handles[i]);
		if (syncs[i] == NULL)
			return B_BAD_VALUE;
	}
	/* Once, over every handle, before any signalled handle can end the
	 * scan. Linux drm_syncobj_array_wait_timeout does the same. A reset
	 * during the wait is a timeout, not a second EINVAL.
	 */
	if ((in.flags & R5_GPU_WAIT_FOR_SUBMIT) == 0) {
		for (uint32 i = 0; i < in.count; i++) {
			if (!gpu_list_submitted(syncs[i], points[i], in.flags))
				return B_BAD_VALUE;
		}
	}
	bigtime_t deadline = gpu_deadline(system_time(), in.timeout_us);
	GpuWaitBoostGuard boostGuard;
	gpu_sync_waiter waiter;
	waiter.cv.Init(&waiter, "r5 gpu syncwait");
	waiter.client = client;
	waiter.syncs = syncs;
	waiter.points = points;
	waiter.count = in.count;
	waiter.flags = in.flags;
	waiter.next = NULL;
	while (true) {
		int32 first = -1;
		uint32 met = 0;
		bool hasSubmitted = false;
		for (uint32 i = 0; i < in.count; i++) {
			if (!syncs[i]->live)
				return B_BAD_VALUE;
			if (!gpu_list_ready(syncs[i], points[i], in.flags)) {
				if (gpu_list_submitted(syncs[i], points[i], in.flags))
					hasSubmitted = true;
				continue;
			}
			met++;
			if (first < 0)
				first = (int32)i;
			if ((in.flags & R5_GPU_WAIT_ALL) == 0)
				break;
		}
		if ((in.flags & R5_GPU_WAIT_ALL) != 0 && met == in.count) {
			in.first_signaled = 0;
			return gpu_copy_out(buffer, length, &in, sizeof(in));
		}
		if ((in.flags & R5_GPU_WAIT_ALL) == 0 && first >= 0) {
			in.first_signaled = (uint32)first;
			return gpu_copy_out(buffer, length, &in, sizeof(in));
		}
		bigtime_t now = system_time();
		if (gpu_gone(client))
			return ECANCELED;
		if (in.timeout_us == 0 || now >= deadline) {
			if (in.timeout_us >= 50000) {
				gpu_log_sync_list_timeout(handles, syncs, points, in.count,
					in.flags, now);
			}
			return B_TIMED_OUT;
		}
		/* Review of boot i7d: the vendor may raise the clock, once per
		 * wait, before the client sleeps (gpu_wait_value() does the same).
		 * Linux boosts in i915_request_wait() (GEM_WAIT, the display's
		 * flip), not in a drm_syncobj wait; on R5 the compositor's frame
		 * and ANV's fences are sync object waits, so they boost here,
		 * only when at least one unready point has been submitted. */
		if (hasSubmitted)
			boostGuard.Start();
		ConditionVariableEntry entry;
		waiter.cv.Add(&entry);
		waiter.next = sSyncWaiters;
		sSyncWaiters = &waiter;
		gpu_unlock();
		status_t waited = entry.Wait(B_CAN_INTERRUPT | B_RELATIVE_TIMEOUT,
			deadline - now);
		gpu_lock();
		gpu_sync_waiter** link = &sSyncWaiters;
		while (*link != NULL && *link != &waiter)
			link = &(*link)->next;
		if (*link == &waiter)
			*link = waiter.next;
		waiter.next = NULL;
		gpu_wait_reset();
		if (waited == B_OK)
			gpu_sync_wake_note(!gpu_sync_waiter_due(&waiter));
		if (waited == B_INTERRUPTED || waited == B_WOULD_BLOCK)
			return waited;
	}
}


static status_t
gpu_sync_batch(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj_batch in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.count == 0 || in.count > kMaxSync || in.handles == 0)
		return B_BAD_VALUE;
	uint32 handles[kMaxSync];
	uint64 points[kMaxSync];
	status = gpu_copy_user(handles, in.handles, sizeof(uint32) * in.count);
	if (status != B_OK)
		return status;
	bool needPoints = (in.op == R5_GPU_SYNCOBJ_OP_QUERY)
		|| (in.op == R5_GPU_SYNCOBJ_OP_SIGNAL
			&& (in.flags & R5_GPU_SYNCOBJ_BINARY) == 0);
	if (needPoints) {
		if (in.points == 0)
			return B_BAD_VALUE;
		if (in.op == R5_GPU_SYNCOBJ_OP_SIGNAL) {
			status = gpu_copy_user(points, in.points, sizeof(uint64) * in.count);
			if (status != B_OK)
				return status;
		}
	}
	gpu_sync* syncs[kMaxSync];
	for (uint32 i = 0; i < in.count; i++) {
		syncs[i] = gpu_sync_get(client, handles[i]);
		if (syncs[i] == NULL)
			return B_BAD_VALUE;
	}
	if (in.op == R5_GPU_SYNCOBJ_OP_RESET) {
		for (uint32 i = 0; i < in.count; i++) {
			syncs[i]->point = 0;
			syncs[i]->submitted = 0;
		}
		return B_OK;
	}
	if (in.op == R5_GPU_SYNCOBJ_OP_SIGNAL) {
		bool binary = (in.flags & R5_GPU_SYNCOBJ_BINARY) != 0;
		for (uint32 i = 0; i < in.count; i++) {
			if (binary) {
				uint64 stamp = syncs[i]->submitted;
				if (syncs[i]->point > stamp)
					stamp = syncs[i]->point;
				/* K14: points are scheduler numbers. */
				uint64 high = sHighestSched == 0 ? 1 : sHighestSched;
				if (high > stamp)
					stamp = high;
				syncs[i]->submitted = stamp;
				syncs[i]->point = stamp;
			} else {
				if (points[i] > syncs[i]->submitted)
					syncs[i]->submitted = points[i];
				if (points[i] > syncs[i]->point)
					syncs[i]->point = points[i];
			}
		}
		for (gpu_fence_waiter* w = sFenceWaiters; w != NULL; w = w->next) {
			if (w->value != NULL && *w->value >= w->target)
				w->cv.NotifyOne();
		}
		if (sEopWaiters > 0)
			sEop.NotifyAll();
		gpu_wake_sync_waiters(false);
		return B_OK;
	}
	if (in.op == R5_GPU_SYNCOBJ_OP_QUERY) {
		for (uint32 i = 0; i < in.count; i++)
			points[i] = syncs[i]->point;
		return gpu_copy_to_user(in.points, points, sizeof(uint64) * in.count);
	}
	return B_BAD_VALUE;
}


static void
gpu_sync_set(gpu_sync* sync, uint64 point)
{
	if (point > sync->submitted)
		sync->submitted = point;
	if (point > sync->point)
		sync->point = point;
	for (gpu_fence_waiter* w = sFenceWaiters; w != NULL; w = w->next) {
		if (w->value == &sync->point && sync->point >= w->target)
			w->cv.NotifyOne();
	}
	if (sEopWaiters > 0)
		sEop.NotifyAll();
	gpu_wake_sync_waiters(false);
}


static status_t
gpu_sync_signal(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	gpu_sync* sync = gpu_sync_get(client, in.handle);
	if (sync == NULL)
		return B_BAD_VALUE;
	if ((in.flags & R5_GPU_SYNCOBJ_BINARY) != 0) {
		gpu_sync_host(sync);
		return B_OK;
	}
	gpu_sync_set(sync, in.point);
	return B_OK;
}


static bool
gpu_src_reached(const gpu_sync* sync, uint64 srcPoint)
{
	bool binary = srcPoint == 0;
	if (gpu_job_blocks(sync, srcPoint, binary, 0))
		return false;
	return gpu_sync_signalled(sync->point, sync->submitted, srcPoint, binary);
}


static void
gpu_sync_host(gpu_sync* sync)
{
	uint64 stamp = sync->submitted;
	if (sync->point > stamp)
		stamp = sync->point;
	/* K14: points are scheduler numbers. */
	uint64 high = sHighestSched == 0 ? 1 : sHighestSched;
	if (high > stamp)
		stamp = high;
	sync->submitted = stamp;
	sync->point = stamp;
	for (gpu_fence_waiter* w = sFenceWaiters; w != NULL; w = w->next) {
		if (w->value == &sync->point && sync->point >= w->target)
			w->cv.NotifyOne();
	}
	if (sEopWaiters > 0)
		sEop.NotifyAll();
	gpu_wake_sync_waiters(false);
	/* K14: a queued job may have waited for this */
	r5_gpu_retire_wake();
}


/* sync signals point as well when this live job is done. */
static status_t
gpu_sync_follow(gpu_job* job, gpu_sync* sync, uint64 point)
{
	int32 place = r5_sync_place(job->syncs, job->count, kMaxSignals, sync,
		sync->owner == job->owner);
	if (place < 0)
		return B_NO_MEMORY;
	if ((uint32)place == job->count)
		job->count++;
	if (job->syncs[place] != sync) {
		job->syncs[place] = sync;
		job->points[place] = point;
	} else if (point > job->points[place])
		job->points[place] = point;
	if (point > sync->submitted)
		sync->submitted = point;
	return B_OK;
}


static status_t
gpu_sync_transfer(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj_transfer in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.flags != 0)
		return B_BAD_VALUE;
	gpu_sync* src = gpu_sync_get(client, in.src_handle);
	gpu_sync* dst = gpu_sync_get(client, in.dst_handle);
	if (src == NULL || dst == NULL)
		return B_ENTRY_NOT_FOUND;
	bool srcBinary = in.src_point == 0;
	bool dstBinary = in.dst_point == 0;
	if (srcBinary && src->submitted == 0)
		return B_BAD_VALUE;
	if (!gpu_src_reached(src, in.src_point) && gpu_gone(client))
		return ECANCELED;
	if (gpu_src_reached(src, in.src_point)) {
		if (dstBinary)
			gpu_sync_host(dst);
		else
			gpu_sync_set(dst, in.dst_point);
		return B_OK;
	}
	gpu_job* job = NULL;
	uint64 lowest = 0;
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (!sJobs[i].live)
			continue;
		for (uint32 n = 0; n < sJobs[i].count; n++) {
			if (sJobs[i].syncs[n] != src)
				continue;
			if (srcBinary) {
				if (sJobs[i].points[n] == src->submitted)
					job = &sJobs[i];
			} else if (sJobs[i].points[n] >= in.src_point
				&& (job == NULL || sJobs[i].points[n] < lowest)) {
				job = &sJobs[i];
				lowest = sJobs[i].points[n];
			}
		}
	}
	if (job == NULL)
		return B_BAD_VALUE;
	return gpu_sync_follow(job, dst, dstBinary ? job->sched : in.dst_point);
}


/*!	R5_GPU_SYNCOBJ_FENCE (step I3d): the scheduler number of a syncobj
	point (GET), or a syncobj point that follows a scheduler number (SET).
	Sync files of the R5 DRM library carry those numbers, which belong to
	the device, not to one file or one ring. */
static status_t
gpu_sync_fence(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_syncobj_fence in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.flags != 0 || in._pad != 0
		|| (in.op != R5_GPU_SYNC_FENCE_GET && in.op != R5_GPU_SYNC_FENCE_SET))
		return B_BAD_VALUE;
	gpu_sync* sync = gpu_sync_get(client, in.handle);
	if (sync == NULL)
		return B_ENTRY_NOT_FOUND;
	bool binary = in.point == 0;
	const gpu_rings_seen seen = gpu_hw_rings_seen();

	if (in.op == R5_GPU_SYNC_FENCE_GET) {
		// Linux: no fence for that point is EINVAL.
		if (binary && sync->submitted == 0)
			return B_BAD_VALUE;
		if (gpu_src_reached(sync, in.point)) {
			in.sequence = 0;
			return gpu_copy_out(buffer, length, &in, sizeof(in));
		}
		// Review of boot i7d: as gpu_sync_transfer(), a point a lost GPU
		// or context did not reach is ECANCELED, not "no fence"
		if (gpu_gone(client))
			return ECANCELED;
		// Binary: the last job that lists it, as gpu_job_blocks waits
		// for. Timeline: the first job that reaches the point. One that is
		// done and not retired yet counts as "signalled now" (0).
		uint64 sequence = 0;
		uint64 lowest = 0;
		bool reached = false;
		const uint64 target = binary ? sync->submitted : in.point;
		for (uint32 i = 0; i < kMaxJob; i++) {
			gpu_job* job = &sJobs[i];
			/* K14: sync files carry scheduler numbers; a queued job
			 * counts. */
			if (!job->live)
				continue;
			const bool passed = gpu_job_passed(job, seen);
			for (uint32 n = 0; n < job->count; n++) {
				if (job->syncs[n] != sync)
					continue;
				if (passed) {
					if (job->points[n] >= target)
						reached = true;
				} else if (binary) {
					if (job->sched > sequence)
						sequence = job->sched;
				} else if (job->points[n] >= in.point
					&& (sequence == 0 || job->points[n] < lowest
						|| (job->points[n] == lowest
							&& job->sched < sequence))) {
					sequence = job->sched;
					lowest = job->points[n];
				}
			}
		}
		if (reached && !binary)
			sequence = 0;
		if (sequence == 0 && !reached)
			return B_BAD_VALUE;
		in.sequence = sequence;
		return gpu_copy_out(buffer, length, &in, sizeof(in));
	}

	/* K14: a scheduler number. */
	if (in.sequence > sHighestSched)
		return B_BAD_VALUE;
	gpu_job* job = NULL;
	for (uint32 i = 0; in.sequence != 0 && i < kMaxJob && job == NULL; i++) {
		if (sJobs[i].live && sJobs[i].sched == in.sequence)
			job = &sJobs[i];
	}
	// Review of boot i7d: a reset ends every job (gpu_lost()), so a lost
	// GPU or context gets ECANCELED, as gpu_sync_transfer(), not a
	// signalled point
	if (job == NULL && gpu_gone(client))
		return ECANCELED;
	if (job == NULL) {
		// Retired (or 0): signalled now.
		if (binary)
			gpu_sync_host(sync);
		else
			gpu_sync_set(sync, in.point);
		return B_OK;
	}
	return gpu_sync_follow(job, sync, binary ? job->sched : in.point);
}


bool
gpu_selftest_enabled()
{
	if (sSelftestOn < 0)
		gpu_cache_log_settings();
	return sSelftestOn != 0;
}


uint32
gpu_known_dw(uint64 va)
{
	for (uint32 i = 0; i < sLastIbN && i < 8; i++) {
		if (sLastIbList[i] == va && sLastIbDw[i] != 0)
			return sLastIbDw[i];
	}
	return 0;
}


/* A file's state and its handles. */
static void
gpu_client_free(gpu_client* client)
{
	if (client == NULL)
		return;
	free(client->handles);
	free(client);
}


static status_t
gpu_open(const char* name, uint32 flags, void** cookie)
{
	(void)name;
	(void)flags;
	if (gR5GpuOps.device == NULL)
		return B_NOT_SUPPORTED;
	void* device = gR5GpuOps.device();
	if (!sReady || device == NULL)
		return B_ERROR;
	gpu_client* client = (gpu_client*)malloc(sizeof(gpu_client));
	if (client == NULL)
		return B_NO_MEMORY;
	memset(client, 0, sizeof(*client));
	client->info = device;
	client->team = team_get_current_team_id();
	client->uid = geteuid();
	client->desktop = gpu_caller_is_app_server();
	gpu_lock();
	gpu_wait_reset();
	if (!sReady || gR5GpuOps.device == NULL || gR5GpuOps.device() == NULL) {
		gpu_unlock();
		gpu_client_free(client);
		return B_ERROR;
	}
	if (client->uid != 0) {
		uint32 teamFiles = 0;
		uint32 userFiles = 0;
		for (gpu_client* other = sClientList; other != NULL;
				other = other->next) {
			if (other->uid != client->uid)
				continue;
			userFiles++;
			if (other->team == client->team)
				teamFiles++;
		}
		if (teamFiles >= kMaxTeamFiles || userFiles >= kMaxUserFiles) {
			/* One line per team that reaches it, not one per open. */
			static team_id sLimitLogged = -1;
			bool log = sLimitLogged != client->team;
			sLimitLogged = client->team;
			gpu_unlock();
			if (log) {
				gpu_dprintf("open limit reached, team %ld uid %ld\n",
					(long)client->team, (long)client->uid);
			}
			gpu_client_free(client);
			return B_NO_MORE_FDS;
		}
	}
	int pasid = r5_pasid_alloc(&sPasids, 16);
	if (pasid < 0) {
		gpu_unlock();
		gpu_client_free(client);
		return B_NO_MEMORY;
	}
	client->pasid = (uint32)pasid;
	client->next = sClientList;
	sClientList = client;
	/* The file tree is published before the cookie leaves the lock. */
	status_t root = gpu_file_root(client);
	if (root != B_OK) {
		sClientList = client->next;
		r5_pasid_free(&sPasids, client->pasid);
		gpu_unlock();
		gpu_client_free(client);
		return root;
	}
	gpu_unlock();
	*cookie = client;
	return B_OK;
}


static status_t
gpu_close(void* cookie)
{
	(void)cookie;
	return B_OK;
}


static status_t
gpu_file_root(gpu_client* client)
{
	int perFile = gpu_hw_per_file();
	if (perFile < 0 || gR5GpuOps.vmid_prepare == NULL
		|| gR5GpuOps.file_vm_create == NULL)
		return B_NOT_SUPPORTED;
	if (!perFile || client == NULL)
		return B_OK;
	if (client->tree != NULL)
		return B_OK;
	if (!gpu_hw_prepare())
		return B_NO_INIT;
	r5_file_tree* tree = (r5_file_tree*)malloc(sizeof(r5_file_tree));
	if (tree == NULL)
		return B_NO_MEMORY;
	memset(tree, 0, sizeof(*tree));
	// The vendor decides how many table pages a file gets and where they
	// come from (on AMD 1024, from the VRAM reserve).
	tree->space.vm = gR5GpuOps.file_vm_create(&tree->pagesN);
	if (tree->space.vm == NULL) {
		free(tree);
		return B_NO_MEMORY;
	}
	tree->space.tree = tree;
	tree->owner = sNextFileOwner;
	sNextFileOwner++;
	if (sNextFileOwner == 0)
		sNextFileOwner = 1;
	r5_file_count_open(&tree->count, (int32)tree->pagesN);
	client->tree = tree;
	return B_OK;
}


static status_t
gpu_get_counters(gpu_client* client, void* buffer, size_t length)
{
	if (client == NULL || buffer == NULL || length < sizeof(r5_gpu_counters))
		return B_BAD_VALUE;
	if (!is_user_address_range(buffer, sizeof(r5_gpu_counters)))
		return B_BAD_ADDRESS;
	r5_gpu_counters out;
	memset(&out, 0, sizeof(out));
	out.size = (uint32)sizeof(out);
	out.version = 1;
	if (gR5GpuOps.shared_vm == NULL)
		return B_NOT_SUPPORTED;
	gpu_lock();
	uint32 sharedPages = gpu_hw_vm_pages(gpu_hw_shared());
	uint32 trees = 0;
	uint32 treePages = 0;
	uint32 treeUsed = 0;
	for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
		if (scan->tree == NULL)
			continue;
		trees++;
		treePages += scan->tree->pagesN;
		treeUsed += gpu_hw_vm_pages(&scan->tree->space);
	}
	for (uint32 i = 0; i < sMaxBo; i++) {
		if (!sBo[i].live)
			continue;
		out.bo_count++;
		if (sBo[i].owner == client)
			out.bo_count_space++;
	}
	out.pt_pages = sharedPages + treeUsed;
	out.vmids = 1u + trees;
	out.trees = trees;
	out.tree_pages = treePages;
	if (client->tree != NULL) {
		out.pt_pages_space = gpu_hw_vm_pages(&client->tree->space);
		out.vmids_space = 1;
		out.trees_space = 1;
		out.tree_pages_space = client->tree->pagesN;
	} else
		out.pt_pages_space = sharedPages;
	gpu_unlock();
	if (user_memcpy(buffer, &out, sizeof(out)) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


static int sRingLogged = 0;


static status_t
gpu_ring_fill(void* buffer, size_t length)
{
	r5_gpu_ring_fill out;
	status_t status = gpu_copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != 1)
		return B_BAD_VALUE;
	out.waits = 0;
	out.max_fill = 0;
	out.dwords = 1024;
	if (gR5GpuOps.ring_fill != NULL)
		gR5GpuOps.ring_fill(&out.waits, &out.max_fill, &out.dwords);
	if (!sRingLogged) {
		sRingLogged = 1;
		gpu_dprintf("ring waits %lu max %lu of %lu\n",
			(unsigned long)out.waits, (unsigned long)out.max_fill,
			(unsigned long)out.dwords);
	}
	return gpu_copy_out(buffer, length, &out, sizeof(out));
}


static status_t
gpu_ih_counts(void* buffer, size_t length)
{
	r5_gpu_ih_counts out;
	status_t status = gpu_copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != 1)
		return B_BAD_VALUE;
	out.msi = 0;
	out.early = 0;
	out.eop = 0;
	if (gR5GpuOps.ih_counts != NULL)
		gR5GpuOps.ih_counts(&out.msi, &out.early, &out.eop);
	out.wake = r5_gpu_retire_wakes();
	return gpu_copy_out(buffer, length, &out, sizeof(out));
}


/* The path is the one load_image stored in the team info. It is not a
 * value from the ioctl.
 * M11 step 3b: that path is argv[0], which any program
 * sets with execv; so the calling team must also have effective uid 0
 * (r5_share_compositor_caller, host-tested). R5_GPU_SCANOUT_BO had the
 * same hole since M8. */
static bool
gpu_caller_is_app_server()
{
	team_info info;
	if (_get_team_info(B_CURRENT_TEAM, &info, sizeof(info)) != B_OK)
		return false;
	return r5_share_compositor_caller((uint32)geteuid(), info.args) != 0;
}


/*!	argv[0] is r5-gpu-selftest (Login starts it as the session user). */
static bool
gpu_caller_is_selftest()
{
	team_info info;
	if (_get_team_info(B_CURRENT_TEAM, &info, sizeof(info)) != B_OK)
		return false;
	static const char* kPaths[] = {
		"/system/bin/r5-gpu-selftest",
		"/boot/system/bin/r5-gpu-selftest"
	};
	for (uint32 i = 0; i < sizeof(kPaths) / sizeof(kPaths[0]); i++) {
		size_t length = strlen(kPaths[i]);
		if (strncmp(info.args, kPaths[i], length) == 0
			&& (info.args[length] == '\0' || info.args[length] == ' '))
			return true;
	}
	return false;
}


/* Maps a scanout buffer (bo, live and owned by client) read and write in
 * context 1, at the first free 64 MiB step from 4 GiB, and counts its
 * handle. On a refusal the buffer goes again. */
static status_t
gpu_scanout_map(gpu_client* client, gpu_bo* bo, int slot, uint64 bytes,
	uint64* _va)
{
	uint64 va = 0x100000000ull;
	bool freeVa = false;
	for (int n = 0; n < 16; n++) {
		/* Version 2 hands out several buffers: the last page must be
		 * free as well as the first. */
		if (gpu_va_fits(va, bytes) && !gpu_hw_lookup(gpu_vm(client), va)
			&& !gpu_hw_lookup(gpu_vm(client), va + bytes - 4096)) {
			freeVa = true;
			break;
		}
		va += 0x4000000ull;
	}
	if (!freeVa) {
		gpu_bo_release(bo);
		return B_NO_MEMORY;
	}
	r5_gpu_va map;
	memset(&map, 0, sizeof(map));
	map.size = sizeof(map);
	map.version = 1;
	map.context = 1;
	map.handle = (uint32)slot + 1u;
	map.gpu_va = va;
	map.map_bytes = bytes;
	map.flags = R5_GPU_VA_READ | R5_GPU_VA_WRITE;
	status_t status = gpu_va_map_copied(client, &map);
	if (status != B_OK) {
		gpu_bo_release(bo);
		return status;
	}
	client->handles[client->handleCount++] = map.handle;
	*_va = va;
	return B_OK;
}


/* The picture on screen (R5_GPU_SCANOUT_MAIN): the
 * framebuffer the driver already shows, borrowed, never freed here. */
static status_t
gpu_scanout_main(gpu_client* client, uint32* handle, uint32* width,
	uint32* height, uint32* pitch, uint32* format, uint64* va, uint64* bytes,
	uint64* offset)
{
	if (gR5GpuOps.scanout == NULL)
		return B_NOT_SUPPORTED;
	if (gR5GpuOps.scanout(client->info, width, height, pitch, format,
			offset, bytes) != B_OK)
		return B_ERROR;
	int reason = R5_SHARE_OK;
	int slot = gpu_slot_take(client, &reason);
	if (slot < 0)
		return B_NO_MEMORY;
	gpu_backing* backing = gpu_backing_take();
	if (backing == NULL)
		return B_NO_MEMORY;
	gpu_bo* bo = &sBo[slot];
	memset(bo, 0, sizeof(*bo));
	bo->area = -1;
	bo->mapTeam = -1;
	bo->backing = backing;
	backing->domain = R5_GPU_DOMAIN_VRAM;
	backing->bytes = *bytes;
	backing->vramOffset = *offset;
	backing->borrowed = true;
	gpu_bo_set_live(bo, true);
	bo->owner = client;
	status_t status = gpu_scanout_map(client, bo, slot, *bytes, va);
	if (status == B_OK)
		*handle = (uint32)slot + 1u;
	return status;
}


/* R5_GPU_SCANOUT_NEW (A2/A3 of GPU performance round 1): a
 * cleared VRAM buffer of this file, made as BO_CREATE makes one, that the
 * accelerant may show. Linux pins a scanout BO linear and page-aligned
 * (amdgpu_display_get_fb / amdgpu_bo_pin); the VRAM allocator here hands
 * out whole 4 KiB pages, and DCN reads a linear surface from any 256-byte
 * address (DCSURF_PRIMARY_SURFACE_ADDRESS). */
static status_t
gpu_scanout_new(gpu_client* client, r5_gpu_scanout* in)
{
	if (in->width == 0 || in->height == 0 || in->width > 16384
		|| in->height > 16384 || in->bytes_per_row < in->width * 4u
		|| (in->bytes_per_row % R5_GPU_SCANOUT_PITCH_ALIGN) != 0)
		return B_BAD_VALUE;
	// R5's own screen code shows no other (r5_screens_can_hdr())
	if (in->format != 0 && in->format != B_RGB32)
		return B_NOT_SUPPORTED;
	uint64 picture = (uint64)in->bytes_per_row * in->height;
	if (picture > R5_GPU_SCANOUT_MAX_BYTES)
		return B_BAD_VALUE;
	uint64 bytes = (picture + 4095ull) & ~4095ull;
	r5_gpu_bo request;
	memset(&request, 0, sizeof(request));
	request.size = sizeof(request);
	request.version = 1;
	request.domain = R5_GPU_DOMAIN_VRAM;
	request.bytes = bytes;
	int reason = R5_SHARE_OK;
	int slot = gpu_slot_take(client, &reason);
	if (slot < 0)
		return B_NO_MEMORY;
	gpu_backing* backing = gpu_backing_take();
	if (backing == NULL)
		return B_NO_MEMORY;
	backing->creator = client;
	backing->desktop = gpu_is_desktop(client);
	gpu_bo* bo = &sBo[slot];
	memset(bo, 0, sizeof(*bo));
	bo->area = -1;
	bo->mapTeam = -1;
	bo->backing = backing;
	backing->bytes = bytes;
	client->handlesPending++;
	status_t status = gpu_bo_fill(client, bo, &request, bytes);
	client->handlesPending--;
	if (status != B_OK) {
		bo->backing = NULL;
		gpu_backing_drop(backing);
		return status;
	}
	backing->domain = R5_GPU_DOMAIN_VRAM;
	backing->flags = request.flags;
	gpu_bo_set_live(bo, true);
	bo->owner = client;
	uint64 va = 0;
	status = gpu_scanout_map(client, bo, slot, bytes, &va);
	if (status != B_OK)
		return status;
	in->handle = (uint32)slot + 1u;
	in->gpu_va = va;
	in->bytes = bytes;
	in->display_offset = backing->vramOffset;
	gpu_dprintf("scanout new %lu x %lu pitch %lu vram+0x%llx\n",
		(unsigned long)in->width, (unsigned long)in->height,
		(unsigned long)in->bytes_per_row,
		(unsigned long long)backing->vramOffset);
	return B_OK;
}


/* Gives back a scanout buffer the program never learned of (the copy out
 * failed), as BO_CREATE does. */
static void
gpu_scanout_drop(gpu_client* client, uint32 handle)
{
	gpu_bo* bo = gpu_bo_get(client, handle);
	if (bo != NULL)
		gpu_bo_detach(client, bo, handle);
}


static status_t
gpu_scanout(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_scanout in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.flags != 0
		|| (in.which != R5_GPU_SCANOUT_MAIN && in.which != R5_GPU_SCANOUT_NEW))
		return B_BAD_VALUE;
	if (!gpu_caller_is_app_server())
		return B_NOT_ALLOWED;
	if (in.which == R5_GPU_SCANOUT_MAIN) {
		status = gpu_scanout_main(client, &in.handle, &in.width, &in.height,
			&in.bytes_per_row, &in.format, &in.gpu_va, &in.bytes,
			&in.display_offset);
	} else
		status = gpu_scanout_new(client, &in);
	if (status != B_OK)
		return status;
	status = gpu_copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		gpu_scanout_drop(client, in.handle);
	return status;
}


/* The Haiku status of a refusal (r5_share_error, host-tested). */
static status_t
gpu_share_status(int reason)
{
	switch (r5_share_error(reason)) {
		case R5_SHARE_E_OK:
			return B_OK;
		case R5_SHARE_E_NOT_ALLOWED:
			return B_NOT_ALLOWED;
		case R5_SHARE_E_NO_MEMORY:
			return B_NO_MEMORY;
		case R5_SHARE_E_CANCELED:
			return ECANCELED;
	}
	return B_BAD_VALUE;
}


/* M11 step 3b (docs/APP-SERVER-COMPOSITOR.md, "Zero-copy design").
 * Removes one pending export and the reference it holds. */
static void
gpu_share_remove(r5_share_export* record)
{
	if (!record->live)
		return;
	record->live = 0;
	if (record->backing < sMaxBo)
		gpu_backing_drop(&sBacking[record->backing]);
	memset(record, 0, sizeof(*record));
}


/* Removes every pending export older than five seconds. Called at each
 * export and import and from the watchdog, with the GPU lock. */
static void
gpu_share_purge(bigtime_t now)
{
	for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
		for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++) {
			r5_share_export* record = &scan->exports[i];
			if (record->live && r5_share_expired(now, record->made))
				gpu_share_remove(record);
		}
	}
}


/* R5_GPU_BO_EXPORT (+ 17). Any file may export its own buffer to the
 * compositor. The calling team is pinned in the record. */
static status_t
gpu_bo_export(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_bo_export in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("BO_EXPORT", "copy", status, 0, 0, 0, 0, 0, 0, 0);
	if (in.version != 1)
		return gpu_refuse("BO_EXPORT", "version", B_BAD_VALUE, in.handle, 0, 0,
			0, 0, 0, in.flags);
	gpu_bo* bo = gpu_bo_get(client, in.handle);
	if (bo == NULL)
		return gpu_refuse("BO_EXPORT", "bo", B_BAD_VALUE, in.handle, 0, 0, 0,
			0, 0, in.flags);
	bigtime_t now = system_time();
	gpu_share_purge(now);
	uint32 pending = r5_share_pending(client->exports,
		R5_SHARE_EXPORTS_PER_FILE);
	int reason = r5_share_check_export(in.target, R5_GPU_SHARE_COMPOSITOR,
		in.target_team, in.flags, pending);
	if (reason != R5_SHARE_OK) {
		return gpu_refuse("BO_EXPORT", r5_share_reason(reason),
			gpu_share_status(reason), in.handle, bo->backing->domain,
			bo->backing->bytes, 0, 0, 0, in.flags);
	}
	r5_share_export* record = NULL;
	for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++) {
		if (!client->exports[i].live) {
			record = &client->exports[i];
			break;
		}
	}
	if (record == NULL)
		return B_NO_MEMORY;
	sShareCounter++;
	memset(record, 0, sizeof(*record));
	r5_share_make_token(sShareCounter, secure_random_value(),
		secure_random_value(), record->token);
	record->backing = (uint32)(bo->backing - sBacking);
	record->team = team_get_current_team_id();
	record->made = now;
	record->target = in.target;
	record->live = 1;
	r5_share_ref_hold(&bo->backing->refs);
	memcpy(bo->backing->exportSequence, client->lastOnRing,
		sizeof(client->lastOnRing));
	in.bytes = bo->backing->bytes;
	memcpy(in.token, record->token, sizeof(in.token));
	status = gpu_copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		gpu_share_remove(record);
	return status;
}


/* R5_GPU_BO_FENCE (+ 39, #5586). SET: one of the caller's jobs uses these
 * buffers. GET: the last job of any file that still uses this one. */
static status_t
gpu_bo_fence(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_bo_fence in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.version != 1 || in.count == 0
		|| in.count > R5_GPU_BO_FENCE_HANDLES || in.up_to > sHighestSched)
		return B_BAD_VALUE;
	for (uint32 i = 0; i < in.count; i++) {
		if (gpu_bo_get(client, in.handles[i]) == NULL)
			return B_ENTRY_NOT_FOUND;
	}

	if (in.op == R5_GPU_BO_FENCE_SET) {
		if (in.sequence == 0 || in.sequence > sHighestSched || in.up_to != 0)
			return B_BAD_VALUE;
		for (uint32 i = 0; i < kMaxJob; i++) {
			gpu_job* job = &sJobs[i];
			if (!job->live || job->owner != client
				|| job->sched != in.sequence)
				continue;
			for (uint32 n = 0; n < in.count; n++) {
				if (job->useCount == kMaxJobUses) {
					job->usesAny = true;
					break;
				}
				job->uses[job->useCount++] = (uint32)(gpu_bo_get(client,
					in.handles[n])->backing - sBacking);
			}
			break;
		}
		return B_OK;
	}
	if (in.op != R5_GPU_BO_FENCE_GET || in.count != 1)
		return B_BAD_VALUE;

	const gpu_backing* backing = gpu_bo_get(client, in.handles[0])->backing;
	const uint32 index = (uint32)(backing - sBacking);
	if (in.up_to == 0)
		in.up_to = sHighestSched;
	in.sequence = 0;
	for (uint32 i = 0; i < R5_GPU_RING_MAX; i++) {
		uint64 exported = backing->exportSequence[i];
		if (exported > in.sequence && exported <= in.up_to
			&& !gpu_sched_done(exported))
			in.sequence = exported;
	}
	for (uint32 i = 0; i < kMaxJob; i++) {
		const gpu_job* job = &sJobs[i];
		if (!job->live || job->sched > in.up_to || job->sched <= in.sequence)
			continue;
		bool uses = job->usesAny;
		for (uint32 n = 0; n < job->useCount && !uses; n++)
			uses = job->uses[n] == index;
		if (uses)
			in.sequence = job->sched;
	}
	return gpu_copy_out(buffer, length, &in, sizeof(in));
}


/* R5_GPU_BO_IMPORT (+ 18). Only app_server, for the team it names, once,
 * within five seconds. A refused number stays where it was: a forwarded
 * number does not take the window of the team that exported it. */
static status_t
gpu_bo_import(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_bo_import in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("BO_IMPORT", "copy", status, 0, 0, 0, 0, 0, 0, 0);
	if (in.version != 1)
		return gpu_refuse("BO_IMPORT", "version", B_BAD_VALUE, 0, 0, 0, 0, 0,
			0, in.flags);
	int appServer = gpu_caller_is_app_server() ? 1 : 0;
	bigtime_t now = system_time();
	r5_share_export* record = NULL;
	gpu_client* exporter = NULL;
	if (appServer) {
		/* The match is read before the purge, so a number that just
		 * expired says "expired", not "token". */
		for (gpu_client* scan = sClientList; scan != NULL && record == NULL;
				scan = scan->next) {
			int found = r5_share_find(scan->exports,
				R5_SHARE_EXPORTS_PER_FILE, in.token);
			if (found >= 0) {
				record = &scan->exports[found];
				exporter = scan;
			}
		}
	}
	int reason = r5_share_check_import(appServer, in.flags, record,
		in.client_team, now, exporter != NULL && gpu_gone(exporter));
	if (reason == R5_SHARE_EXPIRED)
		gpu_share_remove(record);
	gpu_share_purge(now);
	if (reason != R5_SHARE_OK) {
		return gpu_refuse("BO_IMPORT", r5_share_reason(reason),
			gpu_share_status(reason), 0, 0, 0, 0, 0, 0, in.flags);
	}
	int slotReason = R5_SHARE_OK;
	int slot = gpu_slot_take(client, &slotReason);
	if (slot < 0 || record->backing >= sMaxBo) {
		return gpu_refuse("BO_IMPORT", r5_share_reason(slotReason),
			B_NO_MEMORY, 0, 0, 0, 0, 0, 0, in.flags);
	}
	gpu_backing* backing = &sBacking[record->backing];
	/* The record's reference becomes the reference of the new slot. */
	record->live = 0;
	memset(record, 0, sizeof(*record));
	gpu_bo* bo = &sBo[slot];
	memset(bo, 0, sizeof(*bo));
	bo->area = -1;
	bo->mapTeam = -1;
	bo->backing = backing;
	gpu_bo_set_live(bo, true);
	bo->owner = client;
	client->handles[client->handleCount++] = (uint32)slot + 1u;
	in.handle = (uint32)slot + 1u;
	in.domain = backing->domain;
	in.bo_flags = backing->flags;
	in._pad = 0;
	in.bytes = backing->bytes;
	status = gpu_copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		gpu_bo_detach(client, bo, in.handle);
	return status;
}


/* R5_GPU_BO_PRESENT_MARK (+ 32). SET records the calling file's last
 * submit on ring 0, on its own buffer; the program cannot give a number.
 * GET reads it, for app_server's FENCE_WAIT with timeout 0. Everything that
 * is shown is drawn on ring 0, and a job there starts after the jobs that
 * it waits for. The last job on another ring can be for a later picture: a
 * video decoder works ahead (video decoding, step A7). */
static status_t
gpu_bo_mark(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_bo_mark in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.version != 1)
		return B_BAD_VALUE;
	gpu_bo* bo = gpu_bo_get(client, in.handle);
	if (bo == NULL)
		return B_BAD_VALUE;
	if (in.op == R5_GPU_MARK_SET)
		bo->backing->readySequence = client->lastOnRing[0];
	else if (in.op != R5_GPU_MARK_GET)
		return B_BAD_VALUE;
	in.sequence = bo->backing->readySequence;
	return gpu_copy_out(buffer, length, &in, sizeof(in));
}


static status_t
gpu_control(void* cookie, uint32 op, void* buffer, size_t length)
{
	gpu_client* client = (gpu_client*)cookie;
	if (client == NULL || client->info == NULL)
		return B_BAD_VALUE;
	if (op == R5_GPU_GET_INFO) {
		if (gR5GpuOps.get_info == NULL)
			return B_NOT_SUPPORTED;
		return gR5GpuOps.get_info(client, buffer, length);
	}
	if (op == R5_GPU_GET_COUNTERS)
		return gpu_get_counters(client, buffer, length);
	if (op == R5_GPU_RING_FILL)
		return gpu_ring_fill(buffer, length);
	if (op == R5_GPU_IH_COUNTS) {
		/* The last call of r5-gpu-selftest. gpu_hang_test starts after
		 * it, from the retire thread. */
		gpu_lock();
		/* M11 review: only r5-gpu-selftest arms it, not the first
		 * program that asks for the counts. argv[0] can be set by any
		 * program; gpu_hang_test is a test switch, so this guards
		 * against an accidental start, it is not a security check. */
		if (sHangTest != 0 && !sHangTestArmed && gpu_caller_is_selftest()) {
			sHangTestArmed = true;
			sInfo = client->info;
			gpu_dprintf("gpu hang test armed %lu\n",
				(unsigned long)sHangTest);
			r5_gpu_retire_wake();
		}
		gpu_unlock();
		return gpu_ih_counts(buffer, length);
	}
	/* GPU sensors design: read-only, the same as on the sensor node. */
	if (op == R5_GPU_GET_SENSORS || op == R5_GPU_GET_ACTIVITY
		|| op == R5_GPU_GET_CLIENTS)
		return gpu_sensor_op(op, buffer, length);
	if (!gpu_render_enabled())
		return B_NOT_ALLOWED;

	gpu_lock();
	gpu_wait_reset();
	/* Buffer and address calls leave syncobjs and jobs alone. Every other
	 * call may change this file's fence block. */
	if (op != R5_GPU_BO_CREATE && op != R5_GPU_BO_FREE && op != R5_GPU_BO_MAP
		&& op != R5_GPU_VA_MAP && op != R5_GPU_VA_UNMAP
		&& op != R5_GPU_VA_REPLACE && op != R5_GPU_VA_CLEAR
		&& op != R5_GPU_READ_REG && op != R5_GPU_BO_EXPORT
		&& op != R5_GPU_BO_IMPORT && op != R5_GPU_BO_PRESENT_MARK
		&& op != R5_GPU_SCANOUT_BO
		/* K7: waits and queries change nothing in the block; the retire
		 * pass and a reset mark what they change themselves. */
		&& (sLockSplit <= 0 || (op != R5_GPU_FENCE_WAIT
			&& op != R5_GPU_SYNCOBJ_WAIT && op != R5_GPU_SYNCOBJ_WAIT_LIST
			&& op != R5_GPU_SYNCOBJ_QUERY && op != R5_GPU_LOG_REGS)))
		client->fenceDirty = true;
	sInfo = client->info;
	int perFile = gpu_hw_per_file();
	if (perFile < 0) {
		gpu_unlock();
		return B_NOT_SUPPORTED;
	}
	if (perFile) {
		status_t root = gpu_file_root(client);
		if (root != B_OK) {
			gpu_unlock();
			return root;
		}
	}
	status_t status = B_BAD_VALUE;
	if (op == R5_GPU_READ_REG) {
		r5_gpu_read_reg in;
		status = gpu_copy_in(buffer, length, &in, sizeof(in));
		if (status != B_OK)
			;
		else if (gR5GpuOps.read_reg == NULL)
			status = B_NOT_SUPPORTED;
		else {
			status = gR5GpuOps.read_reg(client->info, in.offset, &in.value);
			if (status == B_OK)
				status = gpu_copy_out(buffer, length, &in, sizeof(in));
		}
	} else if (op == R5_GPU_CTX_CREATE) {
		r5_gpu_ctx in;
		status = gpu_copy_in(buffer, length, &in, sizeof(in));
		if (status != B_OK)
			;
		else if (gR5GpuOps.vmid_prepare == NULL)
			status = B_NOT_SUPPORTED;
		else if (sGpuOff || client->lost)
			status = ECANCELED;
		else if (!gpu_hw_prepare())
			status = B_NO_INIT;
		else {
			if (sContexts > 0)
				if (gpu_debug_enabled())
				gpu_dprintf("t %lld vmid1 reused, clients %ld\n",
					(long long)system_time(), (long)sContexts);
			sContexts++;
			if (client->contexts == 0)
				client->fenceCtx = r5_ctx_handout(&sCtxCounter);
			client->contexts++;
			in.context = 1;
			status = gpu_copy_out(buffer, length, &in, sizeof(in));
		}
	} else if (op == R5_GPU_CTX_DESTROY) {
		r5_gpu_ctx in;
		status = gpu_copy_in(buffer, length, &in, sizeof(in));
		if (status != B_OK)
			;
		else if (in.context != 1 || client->contexts <= 0)
			status = B_BAD_VALUE;
		else {
			client->contexts--;
			sContexts--;
			/* The lost context is gone. A new one on this file works. */
			if (client->contexts == 0 && client->lost) {
				client->lost = false;
				client->guilty = false;
				if (sGuilty == client)
					sGuilty = NULL;
			}
			if (client->contexts == 0)
				client->oldContext = client->lastSequence;
			status = B_OK;
		}
	} else if (op == R5_GPU_CS_SUBMIT && sDebugOn > 0) {
		/* K11: the time of a submit, every 10 s under gpu_debug. */
		bigtime_t start = system_time();
		status = gpu_submit(client, buffer, length);
		gpu_submit_stats(system_time() - start);
	} else if (op == R5_GPU_BO_CREATE) {
		bigtime_t start = sDebugOn > 0 ? system_time() : 0;
		status = gpu_bo_create(client, buffer, length);
		if (sDebugOn > 0)
			gpu_bo_stats(system_time() - start, -1);
	} else if (op == R5_GPU_SCANOUT_BO)
		status = gpu_scanout(client, buffer, length);
	else if (op == R5_GPU_BO_EXPORT)
		status = gpu_bo_export(client, buffer, length);
	else if (op == R5_GPU_BO_IMPORT)
		status = gpu_bo_import(client, buffer, length);
	else if (op == R5_GPU_BO_PRESENT_MARK)
		status = gpu_bo_mark(client, buffer, length);
	else if (op == R5_GPU_BO_FREE)
		status = gpu_bo_free(client, buffer, length);
	else if (op == R5_GPU_BO_MAP)
		status = gpu_bo_map(client, buffer, length);
	else if (op == R5_GPU_VA_MAP)
		status = gpu_va_map(client, buffer, length);
	else if (op == R5_GPU_VA_UNMAP)
		status = gpu_va_unmap(client, buffer, length);
	else if (op == R5_GPU_VA_REPLACE)
		status = gpu_va_replace(client, buffer, length, false);
	else if (op == R5_GPU_STAGE_P) {
		r5_gpu_stage_p in;
		status = gpu_copy_in(buffer, length, &in, sizeof(in));
		if (status == B_OK) {
			if (gR5GpuOps.stage_p == NULL)
				status = B_NOT_SUPPORTED;
			else
				status = gR5GpuOps.stage_p(client->info, &in);
			status_t copied = gpu_copy_out(buffer, length, &in, sizeof(in));
			if (copied != B_OK)
				status = copied;
		}
	} else if (op == R5_GPU_DEBUG_SWITCH) {
		if (gR5GpuOps.debug_switch == NULL)
			status = B_NOT_SUPPORTED;
		else
			status = gR5GpuOps.debug_switch(buffer, length);
	}
	else if (op == R5_GPU_LOG_REGS) {
		r5_gpu_log_regs in;
		status = gpu_copy_in(buffer, length, &in, sizeof(in));
		if (status != B_OK)
			;
		else if (in.version != 1)
			status = B_BAD_VALUE;
		else if (!gpu_selftest_enabled() && !gpu_debug_enabled()) {
			/* It writes a line in the log of the system. */
			status = B_NOT_ALLOWED;
		} else {
			if (gR5GpuOps.log_state == NULL)
				status = B_NOT_SUPPORTED;
			else {
				gR5GpuOps.log_state("selftest", in.line, sizeof(in.line));
				in.length = (uint32)strlen(in.line);
				status = gpu_copy_out(buffer, length, &in, sizeof(in));
			}
		}
	} else if (op == R5_GPU_STAGE_R1) {
		r5_gpu_stage_r1 in;
		status = gpu_copy_in(buffer, length, &in, sizeof(in));
		if (status != B_OK)
			;
		else if (in.version != 1
			|| (in.which != R5_GPU_R1_AB && in.which != R5_GPU_R1_C)
			|| !gpu_va_fits(in.x, 4096)
			|| in.y != in.x + 0x1000ull
			|| !gpu_va_fits(in.y, 4096))
			status = B_BAD_VALUE;
		else if (gpu_gone(client)) {
			gpu_dprintf("skipped, gpu lost\n");
			status = ECANCELED;
		} else if (!gpu_render_enabled() || !gpu_selftest_enabled())
			status = B_NOT_ALLOWED;
		else if (gR5GpuOps.vmid_prepare == NULL || gR5GpuOps.stage_r1 == NULL) {
			status = B_NOT_SUPPORTED;
		} else if (!gpu_hw_prepare()) {
			gpu_dprintf("r1 skip vmid\n");
			status = B_NO_INIT;
		} else {
			gpu_va_flush_pending();
			gR5GpuOps.stage_r1(client->info, in.which, in.x, in.y,
				&in.old_word, &in.new_word);
			status = sLost ? ECANCELED : B_OK;
			status_t copied = gpu_copy_out(buffer, length, &in, sizeof(in));
			if (copied != B_OK)
				status = copied;
		}
	}
	else if (op == R5_GPU_SELFTEST) {
		if (gpu_gone(client)) {
			gpu_dprintf("skipped, gpu lost\n");
			status = ECANCELED;
		} else if (!gpu_selftest_enabled())
			status = B_NOT_ALLOWED;
		else
			if (gR5GpuOps.stage_u == NULL)
				status = B_NOT_SUPPORTED;
			else {
				gpu_va_flush_pending();
				status = gR5GpuOps.stage_u(client->info);
			}
	} else if (op == R5_GPU_VA_CLEAR)
		status = gpu_va_replace(client, buffer, length, true);
	else if (op == R5_GPU_CS_SUBMIT)
		status = gpu_submit(client, buffer, length);
	else if (op == R5_GPU_FENCE_WAIT)
		status = gpu_fence_wait(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_CREATE)
		status = gpu_sync_create(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_DESTROY)
		status = gpu_sync_destroy(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_WAIT)
		status = gpu_sync_wait(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_WAIT_LIST)
		status = gpu_sync_wait_list(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_SIGNAL)
		status = gpu_sync_signal(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_TRANSFER)
		status = gpu_sync_transfer(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_BATCH)
		status = gpu_sync_batch(client, buffer, length);
	else if (op == R5_GPU_FENCE_PAGE)
		status = gpu_fence_page_map(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_FENCE)
		status = gpu_sync_fence(client, buffer, length);
	else if (op == R5_GPU_BO_FENCE)
		status = gpu_bo_fence(client, buffer, length);
	else if (op == R5_GPU_SYNCOBJ_RESET || op == R5_GPU_SYNCOBJ_QUERY) {
		r5_gpu_syncobj in;
		status = gpu_copy_in(buffer, length, &in, sizeof(in));
		if (status == B_OK) {
			gpu_sync* sync = gpu_sync_get(client, in.handle);
			if (sync == NULL)
				status = B_BAD_VALUE;
			else if (op == R5_GPU_SYNCOBJ_RESET) {
				sync->point = 0;
				sync->submitted = 0;
				status = B_OK;
			} else {
				in.point = sync->point;
				status = gpu_copy_out(buffer, length, &in, sizeof(in));
			}
		}
	} 	else
		status = B_UNSUPPORTED;
	gpu_unlock();
	return status;
}



/* vm.h pulls thread types in before the mutex type. These are the calls
 * the vendor driver already resolves from the kernel, same as
 * vm_set_area_memory_type.
 */
extern "C" area_id vm_clone_area(team_id team, const char* name, void** address,
	uint32 addressSpec, uint32 protection, uint32 mapping, area_id sourceArea,
	bool kernel);
extern "C" team_id team_get_current_team_id(void);

/* headers/private/system/vm_defs.h: REGION_NO_PRIVATE_MAP = 0. */
static const uint32 kRegionNoPrivateMap = 0;
/* headers/private/system/vm_defs.h: the program can neither write,
 * reprotect, unmap nor delete an area with this bit (vm.cpp). */
static const uint32 kKernelAreaBit = 1u << 14;


//	#pragma mark - R5_GPU_FENCE_PAGE


/* One area per team, kFenceBlocks blocks, one per open file of that team.
 * The area is never unmapped while the team lives: a block that a closed
 * file leaves says CLOSED and gets a new generation, and a program that
 * still holds the old pointer reads that, not a fault. */
static const uint32 kFenceBlocks = 4;
/* The programs of one account other than root have at most as many entries as
 * files (kMaxUserFiles), so an account never uses up those of another. */
static const uint32 kMaxUserFenceTeams = kMaxUserFiles;

struct gpu_fence_team {
	gpu_fence_team*	next;
	team_id		team;
	uid_t		uid;
	area_id		kernelArea;
	area_id		userArea;
	uint8*		kernel;
	uint32		used;
};

static gpu_fence_team* sFenceTeams;
/* One count for all teams: a program can lose its entry and get another, and an
 * old file must not pass for a new one then (r5_drm_file_key()). */
static uint32 sFenceGeneration;
/* With the GPU lock: the one writer. */
static r5_gpu_fence_slot sFenceScratch[kMaxSync];

static_assert(sizeof(r5_gpu_fence_page) <= R5_GPU_FENCE_BLOCK_BYTES,
	"fence block");
static_assert(R5_GPU_FENCE_BLOCK_BYTES % B_PAGE_SIZE == 0, "fence block");
static_assert(R5_GPU_FENCE_SLOTS == kMaxSync, "fence slots");
static_assert(kFenceBlocks <= 32, "fence used bits");


static r5_gpu_fence_page*
gpu_fence_block(gpu_fence_team* team, uint32 block)
{
	return (r5_gpu_fence_page*)(team->kernel
		+ (size_t)block * R5_GPU_FENCE_BLOCK_BYTES);
}


/* Linux write_seqcount_begin/end: seq odd, then the data, then seq even.
 * A release fence keeps each pair of stores in order (a compiler barrier
 * on x86, a store barrier elsewhere). */
static void
gpu_fence_write_begin(r5_gpu_fence_page* page)
{
	uint32 seq = __atomic_load_n(&page->seq, __ATOMIC_RELAXED);
	__atomic_store_n(&page->seq, seq + 1, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);
}


static void
gpu_fence_write_end(r5_gpu_fence_page* page)
{
	uint32 seq = __atomic_load_n(&page->seq, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);
	__atomic_store_n(&page->seq, seq + 1, __ATOMIC_RELAXED);
}


static uint32
gpu_fence_next_generation()
{
	if (++sFenceGeneration == 0)
		sFenceGeneration = 1;
	return sFenceGeneration;
}


/*!	Writes this file's block from the kernel's own state: the syncobjs, a
	PENDING bit for every syncobj that a live job lists, the highest
	retired sequence, and GONE. Only what changed is written, and seq
	moves only then. With the GPU lock.
*/
static void
gpu_fence_publish(gpu_client* client)
{
	gpu_fence_team* team = client->fenceTeam;
	if (team == NULL)
		return;
	r5_gpu_fence_page* page = gpu_fence_block(team, client->fenceBlock);
	uint32 pending[kMaxSync / 32];
	memset(pending, 0, sizeof(pending));
	/* Every live job, also one the ring has passed but the retire thread
	 * has not seen: the kernel's wait looks at the ring's fence for those,
	 * the block cannot, so it leaves them to the kernel. */
	for (uint32 i = 0; i < kMaxJob; i++) {
		const gpu_job* job = &sJobs[i];
		if (!job->live)
			continue;
		for (uint32 n = 0; n < job->count; n++) {
			const gpu_sync* sync = job->syncs[n];
			if (sync == NULL || sync->owner != client)
				continue;
			uint32 index = (uint32)(sync - client->syncs);
			if (index < kMaxSync)
				pending[index / 32] |= 1u << (index % 32);
		}
	}
	uint32 flags = (gpu_gone(client) || sResetting || sGpuOff)
		? R5_GPU_FENCE_GONE : 0;
	bool changed = page->flags != flags || page->retired != client->retired;
	for (uint32 i = 0; i < kMaxSync; i++) {
		const gpu_sync* sync = &client->syncs[i];
		r5_gpu_fence_slot* next = &sFenceScratch[i];
		memset(next, 0, sizeof(*next));
		if (sync->live && sync->owner == client) {
			next->point = sync->point;
			next->submitted = sync->submitted;
			next->flags = R5_GPU_FENCE_SLOT_LIVE;
			if ((pending[i / 32] & (1u << (i % 32))) != 0)
				next->flags |= R5_GPU_FENCE_SLOT_PENDING;
		}
		const r5_gpu_fence_slot* old = &page->slot[i];
		if (old->point != next->point || old->submitted != next->submitted
			|| old->flags != next->flags)
			changed = true;
	}
	if (!changed)
		return;
	gpu_fence_write_begin(page);
	page->flags = flags;
	page->retired = client->retired;
	for (uint32 i = 0; i < kMaxSync; i++) {
		r5_gpu_fence_slot* old = &page->slot[i];
		const r5_gpu_fence_slot* next = &sFenceScratch[i];
		if (old->point != next->point || old->submitted != next->submitted
			|| old->flags != next->flags) {
			old->point = next->point;
			old->submitted = next->submitted;
			old->flags = next->flags;
		}
	}
	gpu_fence_write_end(page);
}


/* Called by gpu_unlock(), with the lock. */
static void
gpu_fence_flush()
{
	bool all = sFenceAllDirty;
	sFenceAllDirty = false;
	for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
		if (scan->fenceTeam == NULL || (!all && !scan->fenceDirty))
			continue;
		scan->fenceDirty = false;
		gpu_fence_publish(scan);
	}
}


/* A team that still lives keeps its own mapping, which holds the pages on the
 * cache: a reader with an old pointer reads CLOSED, never a fault. */
static void
gpu_fence_drop(gpu_fence_team* team)
{
	gpu_fence_team** link = &sFenceTeams;
	while (*link != team)
		link = &(*link)->next;
	*link = team->next;
	delete_area(team->kernelArea);
	free(team);
}


/* A team without an open file keeps its entry and its pages while it lives.
 * Its next file gets a block in them, not one more mapping in the program. */
static void
gpu_fence_reap()
{
	gpu_fence_team* next;
	for (gpu_fence_team* team = sFenceTeams; team != NULL; team = next) {
		next = team->next;
		if (team->used == 0 && !team_is_valid(team->team))
			gpu_fence_drop(team);
	}
}


/* Room for one more entry of this account. At the limit, the entry of one of
 * its teams without an open file goes; a later file of that team gets a new
 * mapping. */
static bool
gpu_fence_make_room(uid_t uid)
{
	if (uid == 0)
		return true;
	uint32 count = 0;
	gpu_fence_team* unused = NULL;
	for (gpu_fence_team* team = sFenceTeams; team != NULL; team = team->next) {
		if (team->uid != uid)
			continue;
		count++;
		if (team->used == 0)
			unused = team;
	}
	if (count < kMaxUserFenceTeams)
		return true;
	if (unused == NULL)
		return false;
	gpu_fence_drop(unused);
	return true;
}


/* Not after exec(), which takes every area of the team. */
static bool
gpu_fence_user_has_area(const gpu_fence_team* team)
{
	area_info info;
	return team->userArea >= 0
		&& get_area_info(team->userArea, &info) == B_OK
		&& info.team == team->team;
}


/* A new mapping after exec() shows the same blocks: they are on the kernel
 * area's cache. */
static status_t
gpu_fence_map_user(gpu_fence_team* team)
{
	if (gpu_fence_user_has_area(team))
		return B_OK;
	void* user = NULL;
	area_id area = vm_clone_area(team->team, "r5 gpu fence page", &user,
		B_ANY_ADDRESS, B_READ_AREA | kKernelAreaBit, kRegionNoPrivateMap,
		team->kernelArea, true);
	if (area < 0)
		return area;
	team->userArea = area;
	return B_OK;
}


static status_t
gpu_fence_attach(gpu_client* client, team_id teamID)
{
	gpu_fence_reap();
	gpu_fence_team* team = sFenceTeams;
	while (team != NULL && team->team != teamID)
		team = team->next;
	/* After exec() a child of the old program can still read its pages. The new
	 * program gets others, unless a file from before is still open. */
	if (team != NULL && team->used == 0 && !gpu_fence_user_has_area(team)) {
		gpu_fence_drop(team);
		team = NULL;
	}
	if (team == NULL) {
		if (!gpu_fence_make_room(client->uid))
			return B_NO_MEMORY;
		team = (gpu_fence_team*)malloc(sizeof(gpu_fence_team));
		if (team == NULL)
			return B_NO_MEMORY;
		void* kernel = NULL;
		area_id kernelArea = create_area("r5 gpu fence pages", &kernel,
			B_ANY_KERNEL_ADDRESS, kFenceBlocks * R5_GPU_FENCE_BLOCK_BYTES,
			B_FULL_LOCK, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
		if (kernelArea < 0) {
			free(team);
			return kernelArea;
		}
		memset(kernel, 0, kFenceBlocks * R5_GPU_FENCE_BLOCK_BYTES);
		team->next = sFenceTeams;
		sFenceTeams = team;
		team->team = teamID;
		team->uid = client->uid;
		team->kernelArea = kernelArea;
		team->userArea = -1;
		team->kernel = (uint8*)kernel;
		team->used = 0;
	}
	status_t status = gpu_fence_map_user(team);
	if (status != B_OK) {
		if (team->used == 0)
			gpu_fence_drop(team);
		return status;
	}
	uint32 block = kFenceBlocks;
	for (uint32 i = 0; i < kFenceBlocks && block == kFenceBlocks; i++) {
		if ((team->used & (1u << i)) == 0)
			block = i;
	}
	if (block == kFenceBlocks)
		return B_BUSY;
	r5_gpu_fence_page* page = gpu_fence_block(team, block);
	gpu_fence_write_begin(page);
	page->magic = R5_GPU_FENCE_MAGIC;
	page->version = R5_GPU_FENCE_VERSION;
	/* GONE until gpu_fence_publish writes the slots, at this call's end. */
	page->flags = R5_GPU_FENCE_GONE;
	page->generation = gpu_fence_next_generation();
	page->slot_count = R5_GPU_FENCE_SLOTS;
	page->retired = 0;
	memset(page->_reserved, 0, sizeof(page->_reserved));
	memset(page->slot, 0, sizeof(page->slot));
	gpu_fence_write_end(page);
	team->used |= 1u << block;
	client->fenceTeam = team;
	client->fenceBlock = block;
	client->fenceDirty = true;
	return B_OK;
}


/*!	R5_GPU_FENCE_PAGE. The calling team gets its read-only area and this
	file's block in it. A file answers only the team that first asked; a
	fork child that shares the file keeps reading the parent's block
	through its copy of the mapping, and gets B_NOT_ALLOWED here. That
	copy is the parent's whole area: the child also sees the blocks of
	files the parent opens after the fork (data the child's copy of the
	parent's memory had anyway, never another team's).
*/
static status_t
gpu_fence_page_map(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_fence_page_map in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	team_id teamID = team_get_current_team_id();
	if (client->fenceTeam == NULL)
		status = gpu_fence_attach(client, teamID);
	else if (client->fenceTeam->team != teamID)
		status = B_NOT_ALLOWED;
	else
		status = gpu_fence_map_user(client->fenceTeam);
	if (status != B_OK)
		return status;
	gpu_fence_team* team = client->fenceTeam;
	in.area = team->userArea;
	in.offset = client->fenceBlock * R5_GPU_FENCE_BLOCK_BYTES;
	in.generation = gpu_fence_block(team, client->fenceBlock)->generation;
	in._pad = 0;
	return gpu_copy_out(buffer, length, &in, sizeof(in));
}


static void
gpu_fence_release(gpu_client* client)
{
	gpu_fence_team* team = client->fenceTeam;
	if (team == NULL)
		return;
	client->fenceTeam = NULL;
	r5_gpu_fence_page* page = gpu_fence_block(team, client->fenceBlock);
	gpu_fence_write_begin(page);
	page->flags = R5_GPU_FENCE_GONE | R5_GPU_FENCE_CLOSED;
	page->generation = gpu_fence_next_generation();
	page->retired = 0;
	memset(page->slot, 0, sizeof(page->slot));
	gpu_fence_write_end(page);
	team->used &= ~(1u << client->fenceBlock);
	gpu_fence_reap();
}


/* r5_gpu_uninit: no file is open any more. */
static void
gpu_fence_free_all()
{
	for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next)
		gpu_fence_release(scan);
	while (sFenceTeams != NULL)
		gpu_fence_drop(sFenceTeams);
}


static void
gpu_wake_fence_waiters(uint64 seen)
{
	for (gpu_fence_waiter* w = sFenceWaiters; w != NULL; w = w->next) {
		bool wake = sLost || (w->client != NULL && w->client->lost);
		if (!wake) {
			/* K14: FENCE_WAIT waits for a scheduler number. */
			(void)seen;
			wake = w->value == NULL ? gpu_sched_done(w->target)
				: *w->value >= w->target;
		}
		if (wake)
			w->cv.NotifyOne();
	}
}


/* GPU sensors design: the busy time of the jobs of one ring that retire
 * now, up to its sequence seen. The ring runs its jobs in order,
 * so a job is on the GPU from the later of its
 * submit and the end of the job before it, until it retires. Jobs that
 * retire in one pass are taken in sequence order, and each ends at the
 * next one's submit at the latest, so the files' times add up to the
 * GPU's busy time. One system_time() per pass that retires something; the
 * submit path is unchanged. With the GPU lock. */
static void
gpu_busy_account(uint32 ring, uint64 seen)
{
	gpu_job* retiring[kMaxJob];
	uint32 count = 0;
	for (uint32 i = 0; i < kMaxJob; i++) {
		gpu_job* job = &sJobs[i];
		if (!job->live || !job->written || job->ring != ring
			|| job->sequence > seen || job->submitted == 0)
			continue;
		/* Insertion by sequence; at most kMaxJob entries. */
		uint32 at = count;
		while (at > 0 && retiring[at - 1]->sequence > job->sequence) {
			retiring[at] = retiring[at - 1];
			at--;
		}
		retiring[at] = job;
		count++;
	}
	if (count == 0)
		return;
	bigtime_t now = system_time();
	bigtime_t cursor = sBusyEdge[ring];
	for (uint32 k = 0; k < count; k++) {
		gpu_job* job = retiring[k];
		bigtime_t start = job->submitted > cursor ? job->submitted : cursor;
		bigtime_t end = now;
		if (k + 1 < count && retiring[k + 1]->submitted < end)
			end = retiring[k + 1]->submitted;
		if (end < start)
			end = start;
		uint64 spent = (uint64)(end - start);
		sBusyUs[ring] += spent;
		if (job->owner != NULL)
			job->owner->busyUs[ring] += spent;
		cursor = end;
	}
	if (now > sBusyEdge[ring])
		sBusyEdge[ring] = now;
}


static void
r5_gpu_eop()
{
	if (!sReady)
		return;
	const gpu_rings_seen seen = gpu_hw_rings_seen();
	const uint32 rings = gpu_rings_offered() ? R5_GPU_RING_MAX : 1;
	for (uint32 ring = 0; ring < rings; ring++)
		gpu_busy_account(ring, seen.ring[ring]);
	bool finished = false;
	for (uint32 i = 0; i < kMaxJob; i++) {
		gpu_job* job = &sJobs[i];
		/* K14: a queued job has not run. */
		if (!job->live || !gpu_job_passed(job, seen))
			continue;
		for (uint32 n = 0; n < job->count; n++) {
			gpu_sync* sync = job->syncs[n];
			if (sync != NULL && sync->live && job->points[n] > sync->point)
				sync->point = job->points[n];
			/* point and PENDING of that file's block change */
			if (sync != NULL && sync->owner != NULL)
				sync->owner->fenceDirty = true;
		}
		if (job->owner != NULL) {
			if (job->sched > job->owner->finished)
				job->owner->finished = job->sched;
			job->owner->fenceDirty = true;
			finished = true;
		}
		job->live = false;
	}
	/* After the loop, when every job that retires now is off the list. */
	if (finished)
		gpu_retired_update();
	gpu_wake_fence_waiters(seen.ring[0]);
	if (sEopWaiters > 0)
		sEop.NotifyAll();
	gpu_wake_sync_waiters(false);
}


/* K14: without a value, target is a scheduler number; it is reached once
 * that job is done. */
static uint64
gpu_counter(volatile uint64* value, uint64 target)
{
	if (value == NULL)
		return gpu_sched_done(target) ? target : 0;
	return *value;
}


static status_t
gpu_wait_value(gpu_client* client, volatile uint64* value, uint64 target,
	uint64 timeoutUs)
{
	/* A lost context gets no result, also not for a job that the reset
	 * counted as retired. */
	if (client != NULL && client->lost)
		return ECANCELED;
	int step = r5_wait_step(gpu_counter(value, target), target, timeoutUs, 0);
	if (step == R5_WAIT_DONE)
		return B_OK;
	if (sLost)
		return ECANCELED;
	if (step == R5_WAIT_POLL)
		return B_TIMED_OUT;
	/* X1 boot i7d: the vendor may raise the clock before the client
	 * sleeps, as Linux's waitboost */
	GpuWaitBoostGuard boostGuard;
	boostGuard.Start();
	gpu_fence_waiter waiter;
	waiter.cv.Init(&waiter, "r5 gpu fence");
	waiter.value = value;
	waiter.target = target;
	waiter.client = client;
	waiter.next = sFenceWaiters;
	sFenceWaiters = &waiter;
	bigtime_t deadline = gpu_deadline(system_time(), timeoutUs);
	status_t result = B_OK;
	while (true) {
		ConditionVariableEntry entry;
		waiter.cv.Add(&entry);
		bigtime_t now = system_time();
		step = r5_wait_step(gpu_counter(value, target), target, timeoutUs,
			now >= deadline);
		if (step == R5_WAIT_DONE) {
			result = B_OK;
			break;
		}
		if (gpu_gone(client)) {
			result = ECANCELED;
			break;
		}
		if (step == R5_WAIT_TIMEOUT) {
			result = B_TIMED_OUT;
			break;
		}
		bigtime_t left = deadline - now;
		gpu_unlock();
		entry.Wait(B_RELATIVE_TIMEOUT, left);
		gpu_lock();
		gpu_wait_reset();
	}
	gpu_fence_waiter** link = &sFenceWaiters;
	while (*link != NULL) {
		if (*link == &waiter) {
			*link = waiter.next;
			break;
		}
		link = &(*link)->next;
	}
	return result;
}


static void
gpu_fault_retire()
{
	uint32 pasid = 0;
	uint32 vmid = 0;
	uint64 addr = 0;
	while (gR5GpuOps.fault_take != NULL
		&& gR5GpuOps.fault_take(&pasid, &vmid, &addr)) {
		gpu_client* found = NULL;
		for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
			if (scan->pasid != 0 && scan->pasid == pasid) {
				found = scan;
				break;
			}
		}
		/* AFTER-M8 item 11: the fixed line, with the hub status that
		 * gmc_v9_0_process_interrupt reads and clears. At most one
		 * status line per second; the M5 pasid lines stay one per
		 * fault, because check-user reads them per VMID. The status is
		 * read and cleared once per line; it latches the first fault
		 * since the last clear. */
		bigtime_t now = system_time();
		bool line = sFaultLineAt == 0 || now - sFaultLineAt >= 1000000;
		if (line) {
			uint32 status = 0;
			if (gR5GpuOps.fault_status != NULL)
				gR5GpuOps.fault_status(&status);
			sFaultLineAt = now;
			gpu_dprintf("vm fault vmid %lu addr %016llx status %08lx\n",
				(unsigned long)vmid, (unsigned long long)addr,
				(unsigned long)status);
		}
		if (found == NULL) {
			gpu_dprintf("vm fault pasid %lu unknown addr %016llx\n",
				(unsigned long)pasid, (unsigned long long)addr);
			continue;
		}
		found->faulted = true;
		if (sGuilty == NULL)
			sGuilty = found;
		gpu_dprintf("vm fault pasid %lu vmid %lu addr %016llx\n",
			(unsigned long)pasid, (unsigned long)vmid,
			(unsigned long long)addr);
	}
}


static status_t
gpu_bo_map(gpu_client* client, void* buffer, size_t length)
{
	r5_gpu_bo in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("BO_MAP", "copy", status, 0, 0, 0, 0, 0, 0, 0);
	gpu_bo* bo = gpu_bo_get(client, in.handle);
	if (bo == NULL)
		return gpu_refuse("BO_MAP", "bo", B_BAD_VALUE, in.handle, 0, 0, 0, 0, 0,
			0);
	/* Another team does not get a clone until M5. The same team gets
	 * the clone it already has. clone_area() would put user pages in the
	 * kernel address space and add the kernel bits (SMAP). vm_clone_area
	 * with kernel true puts only the user bits in this team. The kernel
	 * does not read or write through that clone.
	 */
	team_id team = team_get_current_team_id();
	/* M11 fourth review: the mapping is the program's own area now, so it
	 * may have deleted it (RADV does at vkUnmapMemory). Area ids are not
	 * reused; a gone id is cloned again. */
	if (bo->area >= 0 && bo->mapTeam == team) {
		area_info gone;
		if (get_area_info(bo->area, &gone) != B_OK || gone.team != team)
			bo->area = -1;
	}
	if (bo->area >= 0) {
		if (bo->mapTeam != team)
			return gpu_refuse("BO_MAP", "team", B_NOT_ALLOWED, in.handle,
				bo->backing->domain, bo->backing->bytes, 0, bo->backing->vramOffset, 0, bo->backing->flags);
		in.area = bo->area;
		return gpu_copy_out(buffer, length, &in, sizeof(in));
	}
	/* M11 step 3b: the kernel area belongs to the backing. A second
	 * slot of the same backing (an import) clones the one that exists. */
	if (bo->backing->domain == R5_GPU_DOMAIN_VRAM
		&& bo->backing->kernelArea < 0) {
		void* kernel = NULL;
		if (gR5GpuOps.map_vram == NULL)
			return gpu_refuse("BO_MAP", "vram", B_NOT_SUPPORTED, in.handle,
				bo->backing->domain, bo->backing->bytes, 0, bo->backing->vramOffset, 0, bo->backing->flags);
		area_id kernelArea = gR5GpuOps.map_vram(bo->backing->vramOffset, bo->backing->bytes,
			&kernel);
		if (kernelArea < 0 || kernel == NULL)
			return gpu_refuse("BO_MAP", "vram", kernelArea, in.handle, bo->backing->domain,
				bo->backing->bytes, 0, bo->backing->vramOffset, 0, bo->backing->flags);
		bo->backing->kernelArea = kernelArea;
		bo->backing->kernel = kernel;
	}
	void* user = NULL;
	/* M11 third review: not B_KERNEL_AREA (RADV deletes this area when it
	 * unmaps a buffer, and fork() copied it anyway). A clone, a transfer or
	 * a fork copy of this mapping is on the same cache; gpu_backing_drop
	 * deletes them all before the VRAM is freed (drop_copies), so a
	 * mapping must not be shared by area id: shares use BO_EXPORT. The
	 * kernel's vm_resize_area refuses a team the shrink of a cache that a
	 * kernel area also maps, so the program cannot shrink a GTT buffer
	 * under the GPU. */
	area_id area = vm_clone_area(team, "r5 gpu bo", &user, B_ANY_ADDRESS,
		B_READ_AREA | B_WRITE_AREA, kRegionNoPrivateMap,
		bo->backing->kernelArea,
		true);
	if (area < 0)
		return gpu_refuse("BO_MAP", "clone", area, in.handle, bo->backing->domain,
			bo->backing->bytes, 0, bo->backing->vramOffset, 0, bo->backing->flags);
	/* vm_clone_area() copies the memory type for device areas only.
	 * A GTT buffer is RAM, so the program's mapping stays write-back
	 * until this call. */
	if ((bo->backing->flags & R5_GPU_BO_WC) != 0
		&& vm_set_area_page_memory_type(area, B_WRITE_COMBINING_MEMORY)
			!= B_OK) {
		vm_delete_area(team, area, true);
		return gpu_refuse("BO_MAP", "wc", B_NOT_SUPPORTED, in.handle,
			bo->backing->domain, bo->backing->bytes, 0, bo->backing->vramOffset, 0, bo->backing->flags);
	}
	bo->area = area;
	bo->mapTeam = team;
	in.area = area;
	status = gpu_copy_out(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return gpu_refuse("BO_MAP", "copy", status, in.handle, bo->backing->domain,
			bo->backing->bytes, 0, bo->backing->vramOffset, 0, bo->backing->flags);
	return B_OK;
}


static status_t
gpu_free(void* cookie)
{
	gpu_client* client = (gpu_client*)cookie;
	if (client == NULL)
		return B_OK;
	gpu_lock();
	/* Freeing buffers writes page tables and flushes the TLB. */
	gpu_wait_reset();
	/* The block says CLOSED with a new generation; the area stays mapped
	 * in the team, so a reader that still holds it never faults. */
	gpu_fence_release(client);
	status_t status = B_OK;
	/* K14: this file's jobs still in its queue are not written now. */
	gpu_queue_end_client(client);
	uint64 seen = gpu_hw_seen();
	r5_gpu_eop();
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (!sJobs[i].live)
			continue;
		for (uint32 n = 0; n < sJobs[i].count; n++) {
			gpu_sync* sync = sJobs[i].syncs[n];
			if (sync != NULL && sync->owner == client)
				sJobs[i].syncs[n] = NULL;
		}
		/* The watchdog reads the owner of a job that hangs later. */
		if (sJobs[i].owner == client)
			sJobs[i].owner = NULL;
	}
	/* M11 step 3b: exports not imported yet go with their file. */
	for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++)
		gpu_share_remove(&client->exports[i]);
	/* GPU sensors design: a buffer that outlives its maker counts for no
	 * team. */
	for (uint32 i = 0; i < sMaxBo; i++) {
		if (sBacking[i].creator == client)
			sBacking[i].creator = NULL;
	}
	for (uint32 i = 0; i < client->handleCount; i++) {
		uint32 handle = client->handles[i];
		if (handle == 0 || handle > sMaxBo)
			continue;
		gpu_bo* bo = &sBo[handle - 1u];
		if (!bo->live || bo->owner != client)
			continue;
		/* K14: a scheduler number, as in gpu_bo_detach() */
		uint64 sequence = client->lastSequence;
		if (gpu_park_needed(sequence)) {
			gpu_bo_park(bo, sequence);
			gpu_bo_hold_tree(bo);
		} else
			gpu_bo_release(bo);
	}
	for (uint32 i = 0; i < kMaxSync; i++) {
		client->syncs[i].live = false;
		client->syncs[i].owner = NULL;
	}
	if (client->pasid != 0)
		r5_pasid_free(&sPasids, client->pasid);
	if (client->tree != NULL) {
		r5_file_tree* tree = client->tree;
		client->tree = NULL;
		tree->seen = seen;
		r5_file_tree_drop(tree);
	}
	if (sClientList == client)
		sClientList = client->next;
	else {
		for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
			if (scan->next == client) {
				scan->next = client->next;
				break;
			}
		}
	}
	if (client->contexts > 0) {
		sContexts -= client->contexts;
		if (sContexts < 0)
			sContexts = 0;
	}
	if (sGuilty == client)
		sGuilty = NULL;
	gpu_unlock();
	gpu_client_free(client);
	return status;
}


static status_t
gpu_read(void* cookie, off_t position, void* buffer, size_t* numBytes)
{
	(void)cookie;
	(void)position;
	(void)buffer;
	*numBytes = 0;
	return B_ERROR;
}


static status_t
gpu_write(void* cookie, off_t position, const void* buffer, size_t* numBytes)
{
	(void)cookie;
	(void)position;
	(void)buffer;
	*numBytes = 0;
	return B_ERROR;
}


device_hooks gR5GpuHooks = {
	gpu_open,
	gpu_close,
	gpu_free,
	gpu_control,
	gpu_read,
	gpu_write,
	NULL,
	NULL,
	NULL,
	NULL
};


// #pragma mark - GPU sensors design (docs/design/GPU-SENSORS.md)


/* "gpu_sensors false" in the driver settings: no sensor node, and these
 * three calls answer B_NOT_ALLOWED. The vendor driver reads the switch. */
static int32 sSensorsOn = 1;
static int32 sLastThrottle = 0;


extern "C" void
r5_gpu_set_sensors(int on)
{
	atomic_set(&sSensorsOn, on ? 1 : 0);
}


/* The rings the core knows now: ring 0 and what the driver adds, with the
 * driver's video formats. With the GPU lock. */
static void
gpu_engine_table(r5_gpu_engine_table* out)
{
	memset(out, 0, sizeof(*out));
	out->ring_count = 1;
	out->ring[0].engine = R5_GPU_ENGINE_3D;
	/* ib_span of both drivers: whole dwords. */
	out->ring[0].address_align = 4;
	out->ring[0].size_align = 4;
	if (gpu_rings_offered())
		gR5GpuOps.engine_info(out);
	out->size = (uint32)sizeof(*out);
	out->version = R5_GPU_ENGINE_INFO_VERSION;
	if (out->ring_count > R5_GPU_RING_MAX)
		out->ring_count = R5_GPU_RING_MAX;
	if (out->format_count > R5_GPU_VIDEO_FORMAT_MAX)
		out->format_count = R5_GPU_VIDEO_FORMAT_MAX;
	for (uint32 i = 0; i < out->ring_count; i++) {
		r5_gpu_ring* row = &out->ring[i];
		bool usable = !sGpuOff && !sLost
			&& (row->ring == 0 || gpu_ring_usable(row->ring));
		row->flags = usable ? R5_GPU_RING_USABLE : 0;
	}
}


/* For the log. */
static const char*
gpu_ring_name(uint32 ring)
{
	if (ring == 0)
		return "gfx";
	r5_gpu_engine_table engines;
	gpu_engine_table(&engines);
	for (uint32 i = 0; i < engines.ring_count; i++) {
		if (engines.ring[i].ring == ring
			&& engines.ring[i].engine == R5_GPU_ENGINE_VIDEO_DEC)
			return "video";
	}
	return "other";
}


status_t
gpu_engine_info_out(void* buffer, size_t length, size_t offset)
{
	r5_gpu_engine_table engines;
	if (length < offset || length - offset < sizeof(engines))
		return B_OK;
	bool render = gpu_render_enabled();
	gpu_lock();
	gpu_engine_table(&engines);
	gpu_unlock();
	/* As CS_SUBMIT: nothing without gpu_render. */
	for (uint32 i = 0; !render && i < engines.ring_count; i++)
		engines.ring[i].flags = 0;
	return gpu_copy_out((uint8*)buffer + offset, length - offset, &engines,
		sizeof(engines));
}


/* The busy time of one ring's engine up to now: the retired jobs, plus the
 * job on the ring from where the count stopped. With the GPU lock. */
static uint64
gpu_busy_now_us(uint32 ring, bigtime_t now)
{
	bigtime_t oldest = 0;
	const gpu_rings_seen seen = gpu_hw_rings_seen();
	for (uint32 i = 0; i < kMaxJob; i++) {
		const gpu_job* job = &sJobs[i];
		if (!job->live || !job->written || job->ring != ring
			|| gpu_job_passed(job, seen) || job->submitted == 0)
			continue;
		if (oldest == 0 || job->submitted < oldest)
			oldest = job->submitted;
	}
	uint64 busy = sBusyUs[ring];
	if (oldest != 0) {
		bigtime_t start = oldest > sBusyEdge[ring] ? oldest : sBusyEdge[ring];
		if (now > start)
			busy += (uint64)(now - start);
	}
	return busy;
}


/* GPU sensors design: the first call of each kind, and each refusal, once
 * per boot in the syslog, so a boot shows whether a program reached the
 * node and what it got, without a line per read. */
static int32 sSensorCallLogged = 0;


static bool
gpu_sensor_log_once(int32 bit)
{
	return (atomic_or(&sSensorCallLogged, bit) & bit) == 0;
}


static status_t
gpu_get_sensors(void* device, void* buffer, size_t length)
{
	r5_gpu_sensors out;
	status_t status = gpu_copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != R5_GPU_SENSORS_VERSION)
		return B_BAD_VALUE;
	memset(&out, 0, sizeof(out));
	out.size = (uint32)sizeof(out);
	out.version = R5_GPU_SENSORS_VERSION;
	/* The backend may wait for a firmware mailbox: no GPU lock here. */
	if (gR5GpuOps.read_sensors != NULL)
		gR5GpuOps.read_sensors(device, &out);
	if (out.count > R5_GPU_SENSOR_MAX)
		out.count = R5_GPU_SENSOR_MAX;
	out.size = (uint32)sizeof(out);
	out.version = R5_GPU_SENSORS_VERSION;
	if (out.time == 0)
		out.time = (uint64)system_time();
	int32 throttle = (int32)out.throttle;
	int32 before = atomic_get_and_set(&sLastThrottle, throttle);
	if (before != throttle) {
		dprintf("r5_gpu: throttle %#lx (was %#lx)\n", (unsigned long)throttle,
			(unsigned long)before);
	}
	if (gpu_sensor_log_once(1 << 0)) {
		dprintf("r5_gpu: sensors: first GET_SENSORS from team %" B_PRId32
			": %" B_PRIu32 " sensors, throttle %#" B_PRIx32 "\n",
			team_get_current_team_id(), out.count, out.throttle);
	}
	return gpu_copy_out(buffer, length, &out, sizeof(out));
}


static status_t
gpu_get_activity(void* device, void* buffer, size_t length)
{
	r5_gpu_activity out;
	status_t status = gpu_copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != R5_GPU_ACTIVITY_VERSION)
		return B_BAD_VALUE;
	memset(&out, 0, sizeof(out));
	out.size = (uint32)sizeof(out);
	out.version = R5_GPU_ACTIVITY_VERSION;
	bigtime_t now = system_time();
	bool render = gpu_render_enabled();
	gpu_lock();
	out.time = (uint64)now;
	/* The device's state, as GET_INFO gives it without a file. */
	if (render && !sGpuOff)
		out.capabilities |= R5_GPU_CAP_RENDER;
	if (sLost || sGpuOff)
		out.capabilities |= R5_GPU_CAP_LOST;
	if (sAvailable && !sGpuOff)
		out.capabilities |= R5_GPU_CAP_AVAILABLE;
	/* One row per ring. Compute work of RADV goes to ring 0, the 3D
	 * (graphics) ring (docs/GPU-ARCHITECTURE.md). */
	r5_gpu_engine_table engines;
	gpu_engine_table(&engines);
	out.engine_count = engines.ring_count;
	for (uint32 i = 0; i < engines.ring_count; i++) {
		uint32 ring = engines.ring[i].ring;
		out.engine[i].engine = engines.ring[i].engine;
		out.engine[i].flags = R5_GPU_ACTIVITY_MEASURED;
		out.engine[i].busy_ns = ring < R5_GPU_RING_MAX
			? gpu_busy_now_us(ring, now) * 1000ull : 0;
		out.engine[i].percent_x100 = -1;
	}
	/* The same sums as GET_INFO: a shared buffer is counted once. */
	for (uint32 i = 0; i < sMaxBo; i++) {
		if (!sBacking[i].live)
			continue;
		if (sBacking[i].domain == R5_GPU_DOMAIN_VRAM)
			out.vram_used += sBacking[i].bytes;
		else if (sBacking[i].domain == R5_GPU_DOMAIN_GTT)
			out.shared_used += sBacking[i].bytes;
	}
	gpu_unlock();
	out.shared_total = sMemoryLimit;
	if (gR5GpuOps.vram_bytes != NULL)
		gR5GpuOps.vram_bytes(device, &out.vram_total);
	/* The name, the PCI ids, and a firmware figure if the card has one. */
	if (gR5GpuOps.read_activity != NULL)
		gR5GpuOps.read_activity(device, &out);
	if (out.engine_count > R5_GPU_ENGINE_MAX)
		out.engine_count = R5_GPU_ENGINE_MAX;
	out.name[sizeof(out.name) - 1] = '\0';
	out.size = (uint32)sizeof(out);
	out.version = R5_GPU_ACTIVITY_VERSION;
	if (gpu_sensor_log_once(1 << 1)) {
		dprintf("r5_gpu: sensors: first GET_ACTIVITY from team %" B_PRId32
			": capabilities %#" B_PRIx32 ", %" B_PRIu32 " engines, \"%s\"\n",
			team_get_current_team_id(), out.capabilities, out.engine_count,
			out.name);
	}
	return gpu_copy_out(buffer, length, &out, sizeof(out));
}


/* The next team, by team id, that has the render node open. cookie is the
 * team id to search from, so a file that opens or closes between two
 * calls does not make the walk skip or repeat a team. */
static status_t
gpu_get_clients(void* buffer, size_t length)
{
	r5_gpu_client out;
	status_t status = gpu_copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != R5_GPU_CLIENT_VERSION || out.cookie < 0)
		return B_BAD_VALUE;
	int32 from = out.cookie;
	memset(&out, 0, sizeof(out));
	out.size = (uint32)sizeof(out);
	out.version = R5_GPU_CLIENT_VERSION;
	gpu_lock();
	team_id team = -1;
	for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
		if (scan->team >= from && (team < 0 || scan->team < team))
			team = scan->team;
	}
	if (team < 0) {
		gpu_unlock();
		return B_BAD_VALUE;
	}
	out.team = team;
	out.cookie = team + 1;
	r5_gpu_engine_table engines;
	gpu_engine_table(&engines);
	for (gpu_client* scan = sClientList; scan != NULL; scan = scan->next) {
		if (scan->team != team)
			continue;
		out.files++;
		out.uid = (uint32)scan->uid;
		for (uint32 i = 0; i < engines.ring_count; i++) {
			uint32 ring = engines.ring[i].ring;
			uint32 engine = engines.ring[i].engine;
			if (ring < R5_GPU_RING_MAX && engine > 0
				&& engine <= R5_GPU_ENGINE_MAX)
				out.busy_ns[engine - 1] += scan->busyUs[ring] * 1000ull;
		}
	}
	/* A buffer counts for the team that made it (owner's choice 15). */
	for (uint32 i = 0; i < sMaxBo; i++) {
		const gpu_backing* backing = &sBacking[i];
		if (!backing->live || backing->creator == NULL
			|| backing->creator->team != team)
			continue;
		if (backing->domain == R5_GPU_DOMAIN_VRAM)
			out.vram_bytes += backing->bytes;
		else if (backing->domain == R5_GPU_DOMAIN_GTT)
			out.shared_bytes += backing->bytes;
	}
	gpu_unlock();
	return gpu_copy_out(buffer, length, &out, sizeof(out));
}


static status_t
gpu_sensor_op(uint32 op, void* buffer, size_t length)
{
	if (atomic_get(&sSensorsOn) == 0) {
		if (gpu_sensor_log_once(1 << 2))
			dprintf("r5_gpu: sensors: refused, gpu_sensors is false\n");
		return B_NOT_ALLOWED;
	}
	void* device = sReady && gR5GpuOps.device != NULL
		? gR5GpuOps.device() : NULL;
	if (device == NULL) {
		if (gpu_sensor_log_once(1 << 3)) {
			dprintf("r5_gpu: sensors: refused, the GPU core is not ready"
				" (ready %d)\n", sReady ? 1 : 0);
		}
		return B_NO_INIT;
	}
	if (op == R5_GPU_GET_SENSORS)
		return gpu_get_sensors(device, buffer, length);
	if (op == R5_GPU_GET_ACTIVITY)
		return gpu_get_activity(device, buffer, length);
	if (op == R5_GPU_GET_CLIENTS)
		return gpu_get_clients(buffer, length);
	return B_BAD_VALUE;
}


/* The read-only sensor node. Its cookie is no client: nothing is allocated,
 * no PASID is taken, and the open limits of the render node do not count
 * it. */
static int32 sSensorCookie;


static status_t
gpu_sensor_open(const char* name, uint32 flags, void** cookie)
{
	(void)name;
	if ((flags & O_ACCMODE) != O_RDONLY)
		return B_NOT_ALLOWED;
	if (!sReady || atomic_get(&sSensorsOn) == 0) {
		if (gpu_sensor_log_once(1 << 4)) {
			dprintf("r5_gpu: sensors: node open refused (ready %d, on %d)\n",
				sReady ? 1 : 0, (int)atomic_get(&sSensorsOn));
		}
		return B_NO_INIT;
	}
	*cookie = &sSensorCookie;
	return B_OK;
}


static status_t
gpu_sensor_close(void* cookie)
{
	(void)cookie;
	return B_OK;
}


static status_t
gpu_sensor_free(void* cookie)
{
	(void)cookie;
	return B_OK;
}


static status_t
gpu_sensor_control(void* cookie, uint32 op, void* buffer, size_t length)
{
	if (cookie != &sSensorCookie)
		return B_BAD_VALUE;
	if (op == R5_GPU_GET_SENSORS || op == R5_GPU_GET_ACTIVITY
		|| op == R5_GPU_GET_CLIENTS)
		return gpu_sensor_op(op, buffer, length);
	return B_NOT_ALLOWED;
}


static status_t
gpu_sensor_read(void* cookie, off_t position, void* buffer, size_t* numBytes)
{
	(void)cookie;
	(void)position;
	(void)buffer;
	*numBytes = 0;
	return B_NOT_ALLOWED;
}


static status_t
gpu_sensor_write(void* cookie, off_t position, const void* buffer,
	size_t* numBytes)
{
	(void)cookie;
	(void)position;
	(void)buffer;
	*numBytes = 0;
	return B_NOT_ALLOWED;
}


device_hooks gR5GpuSensorHooks = {
	gpu_sensor_open,
	gpu_sensor_close,
	gpu_sensor_free,
	gpu_sensor_control,
	gpu_sensor_read,
	gpu_sensor_write,
	NULL,
	NULL,
	NULL,
	NULL
};
