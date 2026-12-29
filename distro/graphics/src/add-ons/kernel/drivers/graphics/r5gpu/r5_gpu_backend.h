/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The boundary between the GPU core and a vendor backend. The core
 * calls only this struct. A null function returns B_NOT_SUPPORTED.
 * No AMD register type appears here.
 */

#ifndef R5_GPU_BACKEND_H
#define R5_GPU_BACKEND_H

#include <stddef.h>
#include <stdint.h>

#include "r5_share.h"

/* Video decoding, step A2: one job for a ring other than ring 0. vm, owner
 * and tlb_seq are the file's address space, as as_bind takes them; pasid
 * names the file in a fault. va and dwords are the count indirect buffers. */
typedef struct r5_gpu_ring_job {
	uint32_t		ring;
	uint32_t		count;
	const uint64_t*	va;
	const uint32_t*	dwords;
	void*			vm;
	uint32_t		owner;
	uint32_t		pasid;
	uint64_t		tlb_seq;
} r5_gpu_ring_job;

/* What ring_submit returns. */
#define R5_GPU_RING_FAILED	0
#define R5_GPU_RING_WRITTEN	1
#define R5_GPU_RING_FULL	2	/* no room or no hardware ID now: later */

typedef struct r5_gpu_backend_ops {
	void*		(*device)(void);
	int			(*read_reg)(void* info, uint32_t offset, uint32_t* value);
	int			(*vram_bytes)(void* info, uint64_t* bytes);
	int			(*vram_phys)(void* info, uint64_t byteOffset, uint64_t* phys);
	int			(*vram_alloc)(uint64_t bytes, uint64_t* offset);
	void		(*vram_free)(uint64_t offset);
	uint64_t	(*encode_pte)(uint64_t physical, uint32_t flags, int system);
	int			(*vm_map)(void* vm, uint64_t va, uint64_t pte);
	int			(*vm_lookup)(void* vm, uint64_t va);
	int			(*map_prt)(void* vm, uint64_t va);
	int			(*vm_flush)(void);
	int			(*vmid_prepare)(void);
	int			(*vmid_per_file)(void);
	void*		(*shared_vm)(void);
	int			(*file_vm_init)(void* vm, void* pages, uint32_t pagesN);
	uint32_t	(*commit_dwords)(uint32_t count, int fileTree, uint32_t pasid);
	int			(*user_room)(uint32_t dwords);
	uint64_t	(*user_seen)(void);
	void		(*set_debug)(int on);
	void		(*set_job_pasid)(uint32_t pasid, uint64_t client);
	void		(*set_file_root)(uint64_t physical);
	void		(*set_shared_root)(void);
	void		(*touch_root)(void);
	int			(*user_submit)(const uint64_t* va, const uint32_t* dwords,
				const uint32_t* vmid, const uint32_t* flags, uint32_t count,
				uint64_t fenceCtx, int32_t* preamble, uint64_t* sequence);
	int			(*get_info)(void* client, void* buffer, size_t length);
	int			(*debug_switch)(void* buffer, size_t length);
	int			(*stage_p)(void* info, void* out);
	int			(*stage_u)(void* info);
	int			(*stage_r1)(void* info, uint32_t which, uint64_t x, uint64_t y,
				uint32_t* oldWord, uint32_t* newWord);
	int			(*log_state)(const char* why, char* line, uint32_t bytes);
	int			(*dump)(const char* why);
	/* 1 when gfx9_wc_gtt is on. That is the default on a release-supported
	 * GPU. gfx9_wc_gtt false turns it off. Other GPUs stay at 0. */
	int			(*gtt_wc)(void);
	int			(*fault_take)(uint32_t* pasid, uint32_t* vmid, uint64_t* addr);
	int			(*map_vram)(uint64_t offset, uint64_t bytes, void** address);
	/* One submit found the ring full and waited. */
	void		(*ring_waited)(void);
	/* waits, highest used dwords, ring length. Logging only. */
	void		(*ring_fill)(uint32_t* waits, uint32_t* maxFill,
				uint32_t* dwords);
	/* The picture on screen. A null function is "not supported".
	 * The caller is checked in the core, not here. */
	int			(*scanout)(void* info, uint32_t* width, uint32_t* height,
				uint32_t* bytesPerRow, uint32_t* format, uint64_t* vramOffset,
				uint64_t* bytes);
	/* M10 hang policy. Each returns 0 on success. reset_mode2 is the
	 * SMU mode-2 reset and restart runs the fixed start sequences again,
	 * in their contract order; both run without the GPU lock while
	 * sResetting keeps the other paths out. selftest is the kernel
	 * self-test after that restart, called with the lock. */
	int			(*reset_mode2)(void* info);
	int			(*restart)(void* info);
	int			(*selftest)(void* info);
	/* gpu_hang_test: submit one job that never finishes. */
	int			(*hang_job)(void* info, uint64_t* sequence);
	/* Read and clear the fault status of the GFX hub after a fault was
	 * taken. 0 when there is none. */
	int			(*fault_status)(uint32_t* status);
	/* GPU off: free the gpu_hang_test pages. With the GPU lock. */
	void		(*hang_release)(void);
	/* M11: deletes every area on the cache of kernelArea but kernelArea
	 * (the copies fork() made of a BO_MAP mapping). 0 when none is left.
	 * With the GPU lock, before the VRAM under it is freed. */
	int			(*drop_copies)(int32_t kernelArea);
	/* Returns all VRAM page-table pages owned by a per-file r5_vm to the
	 * backend's free pool. With the GPU lock. */
	void		(*file_vm_free)(void* vm);
	/* Allocates user VRAM without zeroing it under the GPU lock; caller
	 * zeroes *cpuOut (if non-null) after dropping sGpuLock. */
	int			(*vram_alloc_raw)(uint64_t bytes, uint64_t* offset,
				uint8_t** cpuOut);
	/* Interrupt counters (MSI and EOP) for timeout diagnostics. */
	void		(*irq_counts)(uint32_t* msi, uint32_t* eop);

	/* Intel GPU plan, step I2a: what the core used to take from AMD
	 * headers. The core is vendor-neutral from here on; the driver that
	 * fills this table decides these. Each entry may be null unless the
	 * line says otherwise. The core no longer calls file_vm_init,
	 * file_vm_free, set_file_root, set_shared_root or touch_root; the
	 * AMD backend uses them inside the entries below. The vendor driver
	 * also defines gpu_cache_log_settings() (r5_gpu_internal.h), which
	 * reads its own settings file. */

	/* The start of every line the core prints, without the colon:
	 * "radeon_hd" on AMD, so the AMD log stays the same. Null prints
	 * "r5gpu". */
	const char*	(*log_prefix)(void);
	/* 1 when [va, va + bytes) is a page-aligned range the address space
	 * may map (the vendor's VA layout and its reserved ranges). Null
	 * refuses every range. */
	int			(*va_fits)(uint64_t va, uint64_t bytes);
	/* The pages a job buffer of dwords at va covers, first and last
	 * page, under the vendor's job-buffer rules. 0 refuses the buffer. */
	int			(*ib_span)(uint64_t va, uint32_t dwords, uint64_t* first,
				uint64_t* last);
	/* Walks one job buffer the CPU wrote and calls follow once for
	 * each job buffer it chains to, until follow has returned 1 as
	 * often as the vendor allows. Only for the CPU cache flush before
	 * the submit; null flushes no chained buffer. */
	void		(*ib_children)(const uint32_t* words, uint32_t dwords,
				int (*follow)(void* cookie, uint64_t childVa,
					uint32_t childDwords),
				void* cookie);
	/* A per-file address space: the vendor allocates its page table
	 * and where those pages come from (on AMD 1024 pages, from the VRAM
	 * reserve). *pages is the number counted against the file. NULL is
	 * out of memory. destroy frees all of it. With the GPU lock. */
	void*		(*file_vm_create)(uint32_t* pages);
	void		(*file_vm_destroy)(void* vm);
	/* Page-table pages an address space uses now (GET_COUNTERS and the
	 * file's VRAM limit). */
	uint32_t	(*vm_pages)(void* vm);
	/* The hardware ID of the shared address space, for every job that
	 * does not run in a file's own address space (VMID 1 on AMD). */
	uint32_t	(*as_shared_id)(void);
	/* Makes a file's address space the one the next submit uses, and
	 * returns its hardware ID (a VMID on AMD), 0 when none is free.
	 * owner is the core's number of that file tree, retired the last
	 * sequence seen, tlbSeq the tree's count of page-table changes.
	 * After the submit, as_unbind with submitted 1 and its sequence,
	 * or with submitted 0 when the submit failed. With the GPU lock. */
	uint32_t	(*as_bind)(void* vm, uint32_t owner, uint64_t retired,
				uint64_t tlbSeq);
	void		(*as_unbind)(int submitted, uint64_t sequence);
	/* The owner's tree is gone: its IDs whose jobs retired by retired
	 * are free again. */
	void		(*as_release)(uint32_t owner, uint64_t retired);
	/* The highest sequence a job of owner still holds an ID for, 0 when
	 * none. A tree is not freed before that job retires. */
	uint64_t	(*as_busy_until)(uint32_t owner);
	/* After a GPU reset: every ID flushes on its next use. */
	void		(*as_after_reset)(void);
	/* The ring had no room for longer than the wait allows, and
	 * gpu_debug is on: the vendor logs what it sees. */
	void		(*room_debug)(void);
	/* The interrupt counters for R5_GPU_IH_COUNTS. */
	void		(*ih_counts)(uint32_t* msi, uint32_t* early, uint32_t* eop);
	/* Page-table pages an address space can hold at most, for the
	 * "page table pool full" line next to vm_pages. */
	uint32_t	(*vm_capacity)(void* vm);
	/* GPU sensors design (docs/design/GPU-SENSORS.md, 13 Dec 2026).
	 * read_sensors fills an r5_gpu_sensors (count, sensor[], throttle)
	 * that the core checked; it may sleep (a firmware mailbox), and is
	 * called without the GPU lock. Null: no sensors. */
	int			(*read_sensors)(void* info, void* sensors);
	/* Fills the card's name, PCI vendor and device in an r5_gpu_activity,
	 * and may add a firmware figure to an engine the core listed. Called
	 * without the GPU lock. Null: the core's numbers only. */
	int			(*read_activity)(void* info, void* activity);
	/* Intel boot i7 (14 Dec 2026): the vendor's buffer limits, filled
	 * over the defaults (AMD's, r5_share_limits_default) once in
	 * r5_gpu_init(). Null, or limits r5_share_limits_ok() refuses, keep
	 * the defaults. */
	void		(*buffer_limits)(r5_share_limits* limits);
	/* X1 boot i7d (14 Dec 2026): a client is about to sleep on GPU work
	 * that is not done, as Linux i915's waitboost (i915_fence_wait() ->
	 * i915_request_wait_timeout(I915_WAIT_PRIORITY) -> intel_rps_boost()).
	 * Returns non-zero if the wait was counted and must be paired with
	 * wait_boost_end(), 0 otherwise. With the GPU lock. Null: no boost. */
	int			(*wait_boost)(void);
	/* GPU performance round 1, K10: on (1) before a run of vm_map calls,
	 * off (0) after it; calls nest. Between them the vendor may leave out
	 * its per-page fence and write it once at the last off, which comes
	 * before the GPU lock is released. Null: vm_map fences each page. */
	void		(*vm_map_batch)(int on);
	/* GPU performance round 1, K11: 1 when the GPU reads command buffers
	 * through the CPU cache (a shared LLC), so the core leaves out the
	 * clflush of each indirect buffer before the doorbell, as i915 does
	 * for a cache-coherent object (i915_gem_object_set_cache_coherency(),
	 * i915_gem_clflush_object()). Null or 0: every buffer is flushed. */
	int			(*batches_coherent)(void);
	/* #5614 review: paired with wait_boost() when a counted client wait ends
	 * (Linux's intel_rps_dec_waiters()), so the vendor keeps a live waiter
	 * count and blocks DOWN while any client is waiting on submitted work.
	 * Called only when wait_boost() returned non-zero. With the GPU lock.
	 * Null: no waiter count. */
	void		(*wait_boost_end)(void);
	/* Intel audit (Dec 2026): what the engine itself says about a hang.
	 * R5_GPU_HANG_FATAL: it stopped on an error that only a reset clears,
	 * so the watchdog does not wait for its limit. R5_GPU_HANG_PASID:
	 * *pasid is the file whose work the engine holds (0: the kernel's
	 * own); that file is the guilty one, not the owner of the oldest job.
	 * Only for a vendor whose contexts finish out of order. With the GPU
	 * lock. Null: the watchdog's limit and the oldest job decide. */
	uint32_t	(*hang_state)(uint32_t* pasid);

	/* Video decoding, step A2 (docs/design/VIDEO-DECODE.md): rings next
	 * to ring 0, the graphics ring, whose entries above stay as they are.
	 * A driver without such a ring leaves all of these null; the core then
	 * refuses every other ring. A driver with one fills all of them. Each
	 * ring has its own sequence numbers, which only rise. With the GPU
	 * lock, unless the line says otherwise.
	 *
	 * engine_info, ring_seen and ring_holds can come at any time, also
	 * while rings_stop, reset_mode2 or restart runs without the lock, and
	 * while the computer sleeps. They only read the driver's own memory,
	 * never a register. The others never come during a reset or a sleep.
	 *
	 * Adds the driver's rings and video formats to an r5_gpu_engine_table
	 * that already holds ring 0. The core sets R5_GPU_RING_USABLE. */
	void		(*engine_info)(void* engines);
	/* 1 while the ring takes jobs: its engine runs. */
	int			(*ring_usable)(uint32_t ring);
	/* The job check, once at CS_SUBMIT: 1 when the ring can take these
	 * indirect buffers (alignment, size, number). The core has checked
	 * that they are mapped in the file's address space. */
	int			(*ring_check)(const r5_gpu_ring_job* job);
	/* 1 when the ring has room for a job of count indirect buffers. */
	int			(*ring_room)(uint32_t ring, uint32_t count);
	/* Writes the job to its ring in its own address space, the hardware
	 * ID and the flush of its TLB included, and gives its sequence. */
	int			(*ring_submit)(const r5_gpu_ring_job* job,
				uint64_t* sequence);
	/* The highest sequence of the ring that is done. */
	uint64_t	(*ring_seen)(uint32_t ring);
	/* 1 while a job of owner may still read or write memory on one of
	 * these rings, also after a loss. The file's page table stays until
	 * this is 0. */
	int			(*ring_holds)(uint32_t owner);
	/* Stops the engines of all these rings: before the reset after a hang,
	 * and before the GPU is turned off. 0 when none of them can reach
	 * memory any more. Otherwise a reset is not tried, the GPU stays off
	 * and the core keeps all memory that a job may use, until the computer
	 * restarts. restart starts them again. It can come for engines that
	 * already stopped. Without the GPU lock. */
	int			(*rings_stop)(void* info);
} r5_gpu_backend_ops;

#define R5_GPU_HANG_FATAL	1u
#define R5_GPU_HANG_PASID	2u

extern r5_gpu_backend_ops gR5GpuOps;

/* M10, "Which path is used". The vendor driver sets the support level
 * of the device's table row and the opt-out ("gpu false") once, before
 * it publishes anything. r5_gpu_switch_named reads one switch from an
 * open settings handle (NULL is no file): its value when named,
 * otherwise the default from r5_gpu_checks.h. After the GPU start the
 * vendor driver reports what it found; the core writes the one line
 * (r5_gpu_check_reason) and sets R5_GPU_CAP_AVAILABLE. A failed check
 * on a release-supported GPU turns it off for this boot, as after a
 * second hang, without that log line. */
extern "C" void r5_gpu_set_level(uint32_t level, int optOut);
extern "C" int r5_gpu_switch_named(void* settings, const char* name);
extern "C" void r5_gpu_report_checks(int switchedOff, int firmwareOk,
	int selftestOk);

/* GPU sensors design (docs/design/GPU-SENSORS.md, 13 Dec 2026). The vendor
 * driver publishes /dev/sensors/gpu/<driver>/<n> with the core's
 * gR5GpuSensorHooks (declared by the driver, like gR5GpuHooks) after
 * r5_gpu_init(), unless the settings say "gpu_sensors false"; then it
 * calls r5_gpu_set_sensors(0), and GET_SENSORS, GET_ACTIVITY and
 * GET_CLIENTS answer B_NOT_ALLOWED on the render node too. */
extern "C" void r5_gpu_set_sensors(int on);

#endif
