/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * State shared by the GPU core and a vendor backend. No AMD register type,
 * and no radeon_hd header (Intel GPU plan, step I2a): a page table is the
 * vendor's, and the core holds it as an opaque pointer.
 */

#ifndef R5_GPU_INTERNAL_H
#define R5_GPU_INTERNAL_H

#include "r5_gpu.h"
#include "r5_gpu_backend.h"
#include "r5_gpu_book.h"
#include "r5_pasid.h"
#include "r5_sched.h"
#include "r5_share.h"

#include <condition_variable.h>

#include <OS.h>
#include <SupportDefs.h>

/* The GPU lock is Haiku's graphics benaphore (headers/private/graphics/
 * common), the same counter and semaphore as the lock.h of radeon_hd and
 * intel_extreme, so the core needs neither driver's header. */
#include <benaphore.h>

/* M11 step 3b (docs/APP-SERVER-COMPOSITOR.md, "Limits on buffer slots").
 * #6444: the limits follow from the memory of the computer
 * (r5_share_limits_for()). sMaxBo is the number of slots in sBo and sBacking
 * now. It grows to sBufferLimits.max_bo; 0 before r5_gpu_init(). */
extern uint32 sMaxBo;
extern r5_share_limits sBufferLimits;
static const uint32 kMaxSync = 128;
static const uint32 kMaxRange = 8;
static const uint32 kMaxJob = 64;
static const uint32 kMaxList = 8;
static const uint32 kMaxSignals = kMaxList + R5_JOB_FOLLOWERS;
/* Areas without contents, in one address space. */
static const uint32 kMaxPrt = 32;
/* Kernel audit K10: every open file costs kernel memory and page-table
 * pages in VRAM. A program of an account other than root opens at most
 * kMaxTeamFiles, and all programs of one account at most kMaxUserFiles
 * (owner's choice, 9 Dec 2026). A Vulkan or OpenGL program uses one or
 * two. Root (app_server, Sign in) has no limit. */
static const uint32 kMaxTeamFiles = 16;
static const uint32 kMaxUserFiles = 64;
static const uint64 kRoomWaitUs = 100000;
/* The same 15 s as the RADV compose fence (Compositor.cpp kFenceLimit).
 * A shorter wait here made vkQueueSubmit fail and turned GPU drawing off
 * while the compose was still inside its own limit. Lavapipe does not
 * use this ioctl. */
static const uint64 kFreeWaitUs = 15000000;
/* amdgpu.lockup_timeout for GFX is 10000 ms. Client waits do not use this. */
static const bigtime_t kWatchdogUs = 10000000;
/* The interrupt of a job that has ended, as for K1 at the start. */
static const bigtime_t kWakeInterruptUs = 200000;


struct gpu_client;
struct r5_file_tree;


/* One address space as the core sees it. vm is the vendor's page table,
 * passed back to the backend and never read here. tree is the file tree
 * that holds this space, NULL for the shared one. */
struct r5_gpu_space {
	void*			vm;
	r5_file_tree*	tree;
};

struct gpu_sync {
	bool			live;
	volatile uint64	point;
	volatile uint64	submitted;
	gpu_client*		owner;
};


struct gpu_range {
	bool		live;
	uint64		va;
	uint64		offset;
	uint64		bytes;
	/* The tree this range was mapped in. Unmap uses this, not a global. */
	r5_gpu_space*	vm;
};


struct gpu_prt {
	bool			live;
	uint64			va;
	uint64			bytes;
};


/* The page table outlives the client while a parked buffer still
 * points at it. refs is the client plus each parked buffer. */
struct r5_file_tree {
	r5_gpu_space	space;
	/* The page-table pages counted against the file (the backend's
	 * file_vm_create). */
	uint32			pagesN;
	uint32			owner;
	uint64			seen;
	uint64			tlbSeq;
	r5_file_count	count;
	r5_file_tree*	deferNext;
	uint64			deferFence;
	/* The areas without contents of this file. */
	gpu_prt			prts[kMaxPrt];
};


/* Shared buffers one job names (R5_GPU_BO_FENCE). */
static const uint32 kMaxJobUses = 32;


/* M11 step 3b: the memory of a buffer, apart from the handle. refs is
 * each live slot (also a parked one, which is how GPU work in flight is
 * counted) and each pending export. Only the last reference frees the
 * VRAM or deletes the kernel area. */
struct gpu_backing {
	bool			live;
	uint32			refs;
	uint32			domain;
	uint32			flags;
	uint64			bytes;
	uint64			vramOffset;
	area_id			kernelArea;
	void*			kernel;
	/* The framebuffer. The last reference does not free the pages. */
	bool			borrowed;
	/* BO_PRESENT_MARK: the exporter's lastOnRing[0] at its last present. */
	uint64			readySequence;
	/* BO_EXPORT: the exporter's lastOnRing then. Its jobs before the
	 * export did not name the buffer with BO_FENCE (#5586). */
	uint64			exportSequence[R5_GPU_RING_MAX];
	/* GPU sensors design (13 Dec 2026): the file that made this buffer
	 * with BO_CREATE, for GET_CLIENTS. NULL for the framebuffer, and once
	 * that file is closed. */
	struct gpu_client*	creator;
	/* The domain in which gpu_memory_count() counted it; 0 is not counted. */
	uint32			counted;
	/* app_server made it, so it may use the part that is only for that. */
	bool			desktop;
};


/* One handle of one file. The CPU mapping stays per team. */
struct gpu_bo {
	bool			live;
	area_id			area;
	team_id			mapTeam;
	gpu_client*		owner;
	bool			parked;
	uint64			parkSequence;
	/* One hold on the file tree, taken when this buffer is parked. */
	r5_file_tree*	hold;
	gpu_backing*	backing;
	gpu_range		ranges[kMaxRange];
};


struct gpu_job {
	bool			live;
	/* CS_SUBMIT's ring. 0, the graphics ring, for the kernel's own jobs. */
	uint32			ring;
	/* The ring number, from the vendor at the ring write; 0 until then.
	 * Only the kernel sees it. Each ring counts for itself. */
	uint64			sequence;
	bigtime_t		submitted;
	uint32			count;
	/* NULL where the object is gone. */
	gpu_sync*		syncs[kMaxSignals];
	uint64			points[kMaxSignals];
	gpu_client*		owner;
	/* K14 (docs/design/GPU-SUBMIT-QUEUE.md): the scheduler number that
	 * CS_SUBMIT returned. Every number a program sees is one of these. */
	uint64			sched;
	/* On the ring (sequence is set). A live job that is not written waits
	 * in its file's queue for that ring. */
	bool			written;
	/* When it was queued, and when it first found the ring full. */
	bigtime_t		queued;
	bigtime_t		roomSince;
	/* What the ring write needs, copied in at CS_SUBMIT. */
	uint32			ibCount;
	r5_gpu_ib		ibs[kMaxList];
	uint32			waitCount;
	r5_gpu_cs_sync	waits[kMaxList];
	/* A binary wait: the point the syncobj must reach, from CS_SUBMIT
	 * time (its submitted then, or one past its point when it had no
	 * fence), so this job's own signals do not count. */
	uint64			waitAt[kMaxList];
	/* BO_FENCE SET (#5586): the shared buffers this job uses, as indices
	 * into sBacking. With more than fit, usesAny: every buffer counts. A
	 * slot is not reused while the job lives: its buffer is parked until
	 * the file's last job is done. */
	uint32			useCount;
	bool			usesAny;
	uint32			uses[kMaxJobUses];
};


/* The indirect buffer flushed on the last submit of this file. The next
 * submit flushes those lines only, after checking the range is still the
 * one that was remembered. A miss walks the handles once and remembers
 * the new one. */
struct gpu_ib_cpu {
	bool		valid;
	uint64		va;
	uint64		bytes;
	void*		cpu;
	uint32		handleIndex;
	uint32		range;
};


static const uint32 kMaxIbCache = 32;

struct gpu_client {
	void*			info;
	/* Room for handleRoom handles; grows in gpu_slot_take(). */
	uint32*			handles;
	uint32			handleRoom;
	uint32			handleCount;
	/* Kernel audit K2: BO_CREATE drops the GPU lock while it clears VRAM.
	 * A handle it will add is counted here until then, so a second
	 * thread of the same file cannot pass the per-file limit as well. */
	uint32			handlesPending;
	/* Kernel audit K10: who opened this file, for the open limits. */
	team_id			team;
	uid_t			uid;
	/* app_server opened it (gpu_caller_is_app_server()). */
	bool			desktop;
	int32			contexts;
	/* K14: the scheduler number of this file's last submit. */
	uint64			lastSequence;
	/* The last job when this file's last context went. A job up to this one
	 * says nothing about the context that the file has now. */
	uint64			oldContext;
	/* The same per ring: the last job on one ring says nothing about the
	 * jobs on another. */
	uint64			lastOnRing[R5_GPU_RING_MAX];
	/* K14: a submit with struct version 1 was refused and logged. */
	bool			oldVersionLogged;
	/* Linux amdgpu_ctx.preamble_presented, for this client's one context. */
	int32			preamblePresented;
	/* Handed out at CTX create. 0 means there is no live context. */
	uint64			fenceCtx;
	uint32			pasid;
	/* Own page table when gfx9_vmid_per_file is on. Off leaves this empty. */
	r5_file_tree*	tree;
	/* Set by the retire thread when this file's PASID faults. */
	bool			faulted;
	/* This file had a context when the GPU hung. Its submits and waits
	 * fail until it destroys that context (M10 hang policy). */
	bool			lost;
	/* A job of this file was the one that hung. */
	bool			guilty;
	gpu_client*		next;
	gpu_sync		syncs[kMaxSync];
	/* M11 step 3b: this file's exports not imported yet. */
	r5_share_export	exports[R5_SHARE_EXPORTS_PER_FILE];
	/* "buffer limit <n> reached" was logged for this file. */
	bool			limitLogged;
	/* The "buffers: a file ... holds" lines so far (gpu_slot_take()). */
	uint32			countSteps;
	gpu_ib_cpu		ibCpu[kMaxIbCache];
	uint32			ibCpuNext;
	/* R5_GPU_FENCE_PAGE: this file's block in its team's fence area,
	 * NULL until the file asks. The block is written when the GPU lock
	 * is released and fenceDirty is set (or every block is dirty). */
	struct gpu_fence_team*	fenceTeam;
	uint32			fenceBlock;
	bool			fenceDirty;
	/* The highest sequence of this file's jobs that r5_gpu_eop retired. */
	uint64			finished;
	/* The fence page's retired: every job of this file up to it is done
	 * (r5_sched_retired). */
	uint64			retired;
	/* GPU sensors design: the time this file's jobs were on each ring, in
	 * microseconds, counted when they retire (GET_CLIENTS). */
	uint64			busyUs[R5_GPU_RING_MAX];
};


extern int sErrorLines;
extern int sOnceBits;
extern int sDebugOn;
extern int sSelftestOn;
extern int sSubmitLogOn;
extern int sTraceOn;
extern int sRenderOn;
extern int sDeferred;
/* GPU performance round 1, P3 (docs/design/GPU-PERF-ROUND-1.md). Read by
 * r5_gpu_core_settings(), which each vendor calls with its settings file
 * (NULL: none). gpu_retire_priority (K5): the retire thread's priority,
 * B_NORMAL_PRIORITY unless the file names one. */
extern int sRetirePriority;
void r5_gpu_core_settings(void* settings);
extern gpu_bo* sBo;
extern gpu_backing* sBacking;
extern gpu_job sJobs[kMaxJob];
extern uint64 sHighestSequence;
extern uint64 sLastIbVa;
extern uint64 sLastIbList[8];
extern uint32 sLastIbDw[8];
extern uint32 sLastIbN;
extern void* sInfo;
extern benaphore sGpuLock;
extern ConditionVariable sEop;
extern bool sReady;
extern bool sLost;
extern gpu_client* sGuilty;
extern int32 sContexts;
extern r5_pasid_ida sPasids;
extern gpu_client* sClientList;
/* M10: the GPU is off until the next boot, and a reset is running. */
extern bool sGpuOff;
extern bool sResetting;
extern bool sSleeping;
/* Around a sleep in S0ix (r5_gpu_core.cpp). */
extern "C" status_t r5_gpu_sleep(void);
extern "C" void r5_gpu_sleep_cancel(void);
extern "C" status_t r5_gpu_wake(bool answers, bool interrupts);
/* M10: the four checks at boot passed (R5_GPU_CAP_AVAILABLE). */
extern bool sAvailable;
/* gpu_hang_test <n> from the radeon_hd settings. 0 is off. */
extern uint32 sHangTest;


/* The device, or this file's context, is gone. */
static inline bool
gpu_gone(const gpu_client* client)
{
	return sLost || (client != NULL && client->lost);
}

void gpu_cache_log_settings();
bool gpu_debug_enabled();
bool gpu_submit_log_enabled();
bool gpu_trace_enabled();
void gpu_log_submit(uint64 va, uint32 dwords, uint32 flags);
void gpu_log_va_map(uint64 va, uint64 bytes, uint32 domain);
void gpu_log_bo(uint32 domain, uint32 requested, uint32 used, uint64 bytes,
	int snooped);
void gpu_log_cu(uint32 cc, uint32 user, uint32 active, uint32 bitmap);
bool gpu_dump_begin();
bool gpu_dump_line();
// The computer's memory that this file may hold in buffers, also what GET_INFO
// reports as gtt_bytes. 0 when the size of the memory is unknown.
uint64 gpu_gtt_limit(const gpu_client* client);
bool gpu_render_enabled();
bool gpu_selftest_enabled();
void gpu_lock();
void gpu_unlock();
// For a shutdown hook: the lock only when it is free, tried every 10 ms
// until timeout. It never waits on the semaphore, so giving up leaves the
// benaphore as it was. Release with gpu_unlock().
bool gpu_try_lock(bigtime_t timeout);
void gpu_wait_reset();
void gpu_detach_clients();
bool gpu_wait_reset_timeout(bigtime_t timeout);
void gpu_hang_trigger(const char* why);
void gpu_engine_stopped();
void gpu_lost(void* info, const char* why);
status_t gpu_refuse(const char* op, const char* why, status_t status,
	uint32 handle, uint32 domain, uint64 bytes, uint64 va, uint64 offset,
	uint64 mapBytes, uint32 flags);
status_t gpu_copy_in(void* buffer, size_t length, void* local, size_t bytes);
status_t gpu_copy_out(void* buffer, size_t length, const void* local,
	size_t bytes);
void gpu_defer_stamp(uint64 sequence);
// The end of GET_INFO's answer: r5_gpu_engine_table at offset, when the
// caller's buffer has room for it. Takes the GPU lock.
status_t gpu_engine_info_out(void* buffer, size_t length, size_t offset);
gpu_bo* gpu_bo_get(gpu_client* client, uint32 handle);
void gpu_bo_hold_tree(gpu_bo* bo);
void gpu_bo_release(gpu_bo* bo);
void r5_file_tree_drop(r5_file_tree* tree);
uint32 gpu_known_dw(uint64 va);

#endif
