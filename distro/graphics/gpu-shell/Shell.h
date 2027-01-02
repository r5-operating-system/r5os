/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The outside of a graphics driver whose inside is another project's code: the
 * R5 GPU interface (r5_gpu.h) and nothing else (docs/design/GPU-LINUX-CORE.md,
 * section 7). It answers as r5_gpu_core.cpp does; scripts/test-r5-shell.cpp asks
 * both the same.
 */
#ifndef R5_SHELL_H
#define R5_SHELL_H


#include <condition_variable.h>
#include <lock.h>
#include <OS.h>

#include "r5_core.h"
#include "r5_gpu.h"
#include "r5_gpu_book.h"
#include "r5_sched.h"
#include "r5_share.h"
#include "r5_span.h"


namespace R5Shell {


class File;


// The same limits as r5_gpu_internal.h.
static const uint32 kMaxSync = R5_GPU_FENCE_SLOTS;
/*	Places for jobs that wait or run. Ring 0 has 64 for all programs, each other
	ring R5_RING_JOBS, and app_server 16 more on ring 0. Mesa takes a CS_SUBMIT that
	was refused for a lost card and never uses its device again, so the desktop must
	find a place whatever the programs do. */
static const uint32 kProgramJobs = 64;
static const uint32 kDesktopJobs = 16;
static const uint32 kMaxJobs = kProgramJobs
	+ (R5_GPU_RING_MAX - 1) * R5_RING_JOBS + kDesktopJobs;
static const uint32 kMaxList = 8;
static const uint32 kDomains = R5_GPU_DOMAIN_OA + 1;
static const uint32 kMaxSignals = kMaxList + R5_JOB_FOLLOWERS;
static const uint32 kMaxRanges = 8;		// per buffer
static const uint32 kMaxEmptyRanges = 32;	// per file, without a buffer
static const uint32 kMaxQueued = 16;		// per file and ring
static const uint32 kMaxTeamQueued = 32;	// per team and ring
/*	A program whose jobs hung this often, each time within kHangTime of the one
	before, gets no new context until that time has passed. Each hang holds up the
	desktop for seconds. */
static const uint32 kMaxHangs = 3;
static const bigtime_t kHangTime = 120000000;
static const uint32 kHangTeams = 32;
static const uint32 kMaxTeamFiles = 16;
static const uint32 kMaxUserFiles = 64;
static const uint32 kMaxUses = 32;
// next to R5_GPU_WAIT_*: until the point itself is there, whatever still runs
static const uint32 kWaitForPoint = 1u << 31;
/*	What a buffer costs the kernel next to its memory, the shell's part and the
	core's. With i915 that is 5635 bytes for a buffer of one page that a job used
	(scripts/linux-layer-test/i915_shell.cpp), and here two pages. All buffers
	together may cost 1/32 of the memory, so that a program with a fault cannot
	fill the kernel with tiny ones: 8 GB / 32 / 8 KB = 32768 buffers, of which a
	quarter is only for app_server. */
static const uint64 kBufferCost = 8192;
/*	The most that is measured of app_server is 679 MB, with five programs on a
	screen of 1920x1080 (#6383). That and half as much again. With less than 4 GB
	of memory it is a quarter of all. */
static const uint64 kDesktopPart = 1024ull * 1024 * 1024;
static const uint64 kDesktopLogStep = 64ull * 1024 * 1024;
static const bigtime_t kFreeWait = 15000000;
static const bigtime_t kRoomWait = 100000;
static const bigtime_t kSleepWait = 5000000;


struct Settings {
	const char*	driver;			// R5's name of it, for the log
	bool		render;
	bool		available;		// R5_GPU_CAP_AVAILABLE
	bool		release;		// R5_GPU_CAP_RELEASE
	bool		sensors;
	bool		debug;			// every refusal in the log
};


struct SyncObject {
	bool		live;
	uint64		point;
	uint64		submitted;
	File*		owner;
};


// The memory of a buffer. A handle, a parked handle and an export not taken yet
// each have one reference.
struct Memory {
	Memory*		next;			// of all
	Memory**	link;			// to this one
	uint32		refs;
	r5_core_bo*	bo;
	uint32		domain;
	uint32		flags;
	uint64		bytes;
	uint64		ready;						// BO_PRESENT_MARK, ring 0's job
	uint64		exported[R5_GPU_RING_MAX];	// the exporter's last jobs then
	File*		creator;					// NULL when that is closed
	uint32		creatorHandles;				// of that file, not parked
	bool		desktop;					// app_server made it
};


struct Handle {
	Handle*		next;			// of the parked ones
	File*		file;			// NULL when that is closed
	Memory*		memory;
	uint32		ranges;			// where it is mapped
	uint64		firstVa;		// and none of them is before this
	area_id		area;
	team_id		areaTeam;
	uint64		parkedFor;		// a job
};


struct Job {
	bool			live;
	bool			written;		// the core has it
	bool			ended;			// _RetireJobs() found it done
	uint32			ring;
	uint64			sched;
	File*			owner;			// NULL when that is closed
	r5_core_fence*	fence;
	bigtime_t		queued;			// this and the next in _AwakeTime()
	bigtime_t		roomSince;
	bigtime_t		submitted;

	uint32			signalCount;
	SyncObject*		signals[kMaxSignals];	// NULL when it was destroyed
	uint64			points[kMaxSignals];

	uint32			ibCount;
	r5_gpu_ib		ibs[kMaxList];

	uint32			waitCount;
	struct {
		SyncObject*	sync;		// NULL when it was destroyed
		uint64		point;		// then: the job it stood for, or 0
		bool		binary;
	} waits[kMaxList];

	uint32			useCount;	// BO_FENCE
	bool			usesAny;
	const Memory*	uses[kMaxUses];
};


// A call that waits: for a job, or for sync objects.
struct Waiter {
	ConditionVariable	condition;
	Waiter*				next;
	File*				file;
	uint32				count;		// 0: for the job "sequence"
	uint64				sequence;
	uint32				flags;		// R5_GPU_WAIT_*, kWaitForPoint
	SyncObject**		syncs;
	const uint64*		points;
};


// A team that calls the core through a file: who opened it, and a child that got
// it with fork().
struct TeamUse {
	TeamUse*	next;
	File*		file;
	team_id		team;
};


// A team whose jobs hung, and when the last one did.
struct TeamHangs {
	team_id		team;
	uint32		count;
	bigtime_t	last;
};


struct FenceTeam {
	FenceTeam*	next;
	team_id		team;
	uid_t		uid;
	area_id		kernelArea;
	area_id		userArea;
	uint8*		pages;
	uint32		used;
};


class Card {
public:
								Card(r5_core_card* core, const r5_core_ops* ops,
									const Settings& settings);
	// All files are closed by then.
								~Card();

			status_t			Init();

	// The hooks of /dev/gpu/<driver>/<n>
			status_t			Open(File** _file);
			void				Free(File* file);
			status_t			Control(File* file, uint32 op, void* buffer,
									size_t length);
	// The same without a file, for /dev/sensors/gpu/<driver>/<n>
			status_t			SensorControl(uint32 op, void* buffer,
									size_t length);

	// The computer restarts or goes off, and programs still run. From here on
	// every call is refused and every wait ends. B_OK: no call is in the core any
	// more, and none comes. What the files have stays as it is.
			status_t			Rest(bigtime_t end);

	// Looks at all jobs. Answers after how much time it has to again; before
	// that the core says so. The card's own thread does this.
			bigtime_t			Retire();

	// Around sleep, while the programs are stopped. Sleep() waits until the core
	// has no job left; after it the core is not called before WakeUp(). The jobs
	// that wait stay in their queues.
			status_t			Sleep();
			void				WakeUp();
			bool				IsLost();

private:
	// Whether it may go to the core. If so, _Leave() afterwards.
			bool				_ComeIn();
			void				_Leave();
	// what the calls above do then
			status_t			_Open(File** _file);
			void				_Free(File* file);
			status_t			_Control(File* file, uint32 op, void* buffer,
									size_t length);
			status_t			_SensorControl(uint32 op, void* buffer,
									size_t length);
			bigtime_t			_Retire();
			status_t			_Enter();
			bigtime_t			_AwakeTime() const;
			void				_WaitToEnter();
			void				_Lock();
			void				_Unlock();
			void				_Wake();
	static	void				_FenceHook(void* cookie);
	static	status_t			_RetireThread(void* data);
			status_t			_Refuse(const char* call, const char* why,
									status_t status);
			bool				_Gone(const File* file) const;
			bool				_OldVersion(File* file, const char* call,
									uint32 version);
			status_t			_Dispatch(File* file, uint32 op, void* buffer,
									size_t length);
			void				_Remove(File* file);
			status_t			_JoinTeam(File* file, team_id team);
			void				_LeaveTeams(File* file);
			void				_ReapTeams();
			void				_EndUse(TeamUse* use);
			void				_CountHang(team_id team);
			bool				_HangsTooOften(team_id team) const;
			void				_Renew(File* file);
			status_t			_CreateContext(File* file, void* buffer,
									size_t length);
			status_t			_DestroyContext(File* file, void* buffer,
									size_t length);

	// Buffers.cpp: buffers and addresses
			status_t			_CreateBuffer(File* file, void* buffer,
									size_t length);
	// for a screen when there is a picture; then it says how large it is.
	// B_OK: with the lock
			status_t			_MakeBuffer(File* file, const char* call,
									uint32 domain, uint32* flags, uint64* _bytes,
									r5_core_picture* picture, bool own,
									uint32* _number);
			status_t			_Scanout(File* file, void* buffer,
									size_t length);
			status_t			_FreeBuffer(File* file, void* buffer,
									size_t length);
			status_t			_CheckRoom(File* file, const Memory* memory);
			void				_Count(const Memory* memory, bool add);
			status_t			_AddHandle(File* file, Memory* memory,
									uint32* _number);
			void				_RemoveHandle(File* file, uint32 number);
			void				_ReleaseHandle(Handle* handle);
			void				_ReleaseParked();
			void				_PutMemory(Memory* memory);
			status_t			_MapBuffer(File* file, void* buffer,
									size_t length);
			bool				_AddressFits(uint64 va, uint64 bytes) const;
			bool				_TypeFits(const r5_gpu_va& in) const;
			bool				_MapsWhole(const File* file,
									const Handle* handle, const r5_gpu_va& in,
									bool replaces) const;
			status_t			_MapAddress(File* file, const r5_gpu_va& in,
									const char* call, bool replaces);
			status_t			_MapEmpty(File* file, const r5_gpu_va& in,
									const char* call);
			status_t			_MapCall(File* file, void* buffer,
									size_t length);
			status_t			_ReplaceCall(File* file, void* buffer,
									size_t length, bool clearOnly);
			status_t			_UnmapCall(File* file, void* buffer,
									size_t length);
			void				_RemoveMapping(File* file, uint32 index);

	// Buffers.cpp: sharing them
			void				_RemoveExport(File* file, uint32 index);
			bool				_PurgeExports(bigtime_t now);
			status_t			_Export(File* file, void* buffer, size_t length);
			status_t			_Import(File* file, void* buffer, size_t length);
			status_t			_Mark(File* file, void* buffer, size_t length);
			status_t			_BufferFence(File* file, void* buffer,
									size_t length);

	// Jobs.cpp
			status_t			_Submit(File* file, void* buffer, size_t length);
			status_t			_CheckJob(File* file, uint32 ring,
									const r5_gpu_ib* ibs, uint32 ibCount);
			status_t			_WaitForPlace(File* file, uint32 ring,
									Job** _job);
			const r5_gpu_ring*	_Ring(uint32 ring) const;
			bool				_RingUsable(uint32 ring) const;
			bool				_Works(const File* file, uint32 ring) const;
			bool				_WaitMet(const Job* job, uint32 index,
									r5_core_fence** fences, uint32* _count) const;
			status_t			_WriteJob(Job* job, const char** _why);
			uint32				_Pump();
			void				_FindEnded();
			void				_RetireJobs();
			void				_UpdateRetired(File* file);
			void				_CountBusy(uint32 ring);
			uint64				_BusyNow(uint32 ring, bigtime_t now) const;
			void				_SetPoints(Job* job);
			void				_EndJob(Job* job);
			void				_EndQueue(File* file, uint64 last);
			void				_LoseFile(File* file, bool guilty,
									const char* why);
			bool				_OldJobsRun(const File* file) const;
			void				_LoseCard();
			bool				_JobDone(const Job* job) const;
			bool				_Done(uint64 sequence) const;
			Job*				_JobOf(uint64 sequence);
			void				_Engines(r5_gpu_engine_table* table) const;

	// Sync.cpp: sync objects
			bool				_Blocked(const SyncObject* sync, uint64 target,
									bool binary) const;
			bool				_Reached(const SyncObject* sync,
									uint64 target) const;
			bool				_WaitReady(const SyncObject* sync, uint64 target,
									uint32 flags) const;
			status_t			_WaiterState(const Waiter* waiter,
									uint32* _first) const;
			void				_WakeWaiters();
			status_t			_WaitFor(Waiter* waiter, uint64 timeout,
									uint32 waitFlags, uint32* _first);
			void				_Hurry(const Waiter* waiter);
			void				_SetPoint(SyncObject* sync, uint64 point);
			void				_SetNow(SyncObject* sync);
			status_t			_Follow(Job* job, SyncObject* sync,
									uint64 point);
			void				_ForgetSync(SyncObject* sync);
			status_t			_WaitFence(File* file, void* buffer,
									size_t length);
			status_t			_SyncCall(File* file, uint32 op, void* buffer,
									size_t length);
			status_t			_WaitList(File* file, void* buffer,
									size_t length);
			status_t			_SyncBatch(File* file, void* buffer,
									size_t length);
			status_t			_Transfer(File* file, void* buffer,
									size_t length);
			status_t			_SyncFence(File* file, void* buffer,
									size_t length);

	// FencePage.cpp
			status_t			_FencePage(File* file, void* buffer,
									size_t length);
			status_t			_AttachPage(File* file, team_id team);
			bool				_HasArea(const FenceTeam* team) const;
			status_t			_ShowPages(FenceTeam* team);
			void				_PublishPage(File* file);
			void				_ClosePage(File* file);
			void				_ReapPages();
			void				_DropPages(FenceTeam* team);
			bool				_MakeFenceRoom(uid_t uid);

	// Info.cpp: what it says about itself
			status_t			_Info(File* file, void* buffer, size_t length);
			status_t			_Counters(File* file, void* buffer, size_t length);
			status_t			_RingFill(void* buffer, size_t length);
			status_t			_InterruptCounts(void* buffer, size_t length);
			status_t			_ReadRegister(void* buffer, size_t length);
			status_t			_Sensors(void* buffer, size_t length);
			status_t			_Activity(void* buffer, size_t length);
			status_t			_Clients(void* buffer, size_t length);

private:
	// of one account other than root: as many as it has files
	static	const uint32		kMaxUserFenceTeams = kMaxUserFiles;
	static	const uint32		kFenceBlocks = 4;
	// in fInside when the card is at rest, above any number of calls
	static	const int32			kResting = 1 << 30;

			r5_core_card*		fCore;
			const r5_core_ops*	fOps;
			Settings			fSettings;
			r5_core_facts		fFacts;
	// of the computer: for all programs, the part of it for app_server, and the
	// number of buffers that is never needed
			uint64				fMemoryLimit;
			uint64				fDesktopPart;
			uint32				fMaxMemories;

			mutex				fLock;
	// while a team comes or goes; never together with fLock
			mutex				fTeamLock;
			TeamUse*			fTeamUses;
			sem_id				fWakeUp;
			int32				fAwake;
			int32				fWakes;
			thread_id			fThread;
			int32				fQuit;
			bool				fLost;
			int32				fInside;		// calls that may use the core
			bool				fRests;		// no job goes to the core
			uint32				fSensing;	// calls for sensors, under fLock
			int32				fAsleep;	// nothing does
			bigtime_t			fAsleepSince;
			bigtime_t			fSlept;		// in all

			File*				fFiles;
			Handle*				fParked;
			uint32				fHandles;		// with the parked ones
			Memory*				fAllMemory;
			uint32				fMemories;
			uint64				fUsed[kDomains];
	// app_server's part of both
			uint32				fDesktopMemories;
			uint64				fDesktopUsed[kDomains];
			uint64				fDesktopMost;
			uint64				fDesktopLogged;
			uint64				fTokens;

			Job					fJobs[kMaxJobs];
			TeamHangs			fHangs[kHangTeams];
			uint64				fHighest;
			ConditionVariable	fRoom;			// a place for a job came free
			Waiter*				fWaiters;
			uint64				fBusy[R5_GPU_RING_MAX];
			bigtime_t			fBusyEdge[R5_GPU_RING_MAX];

			FenceTeam*			fFenceTeams;
			bool				fAllDirty;
			r5_gpu_fence_slot	fSlots[kMaxSync];
};


// What one open file of a program has.
class File {
public:
								File(team_id team, uid_t uid);
								~File();

			bool				HasRoomFor(uint32 number);
			Handle*				HandleFor(uint32 number) const;
			SyncObject*			SyncFor(uint32 number);

	// The buffers in the address space, in the order of their addresses. The
	// first one that ends after an address, or their number:
			uint32				FirstAfter(uint64 va) const;
			bool				Overlaps(uint64 va, uint64 bytes) const;
	// whether one is only partly between these addresses
			bool				Cuts(uint64 va, uint64 bytes) const;
	// whether there is a buffer everywhere
			bool				Covers(uint64 va, uint64 bytes) const;
			status_t			Insert(const r5_core_mapping& mapping);
			void				Remove(uint32 index);
	// The same for memory without contents
			bool				OverlapsEmpty(uint64 va, uint64 bytes) const;
			status_t			AddEmpty(uint64 va, uint64 bytes);
			bool				RemoveEmpty(uint64 va, uint64 bytes);

public:
			File*				fNext;
			r5_core_file*		fCore;
			team_id				fTeam;
			uid_t				fUid;
			bool				fDesktop;		// app_server opened it
			int32				fContexts;
	// another one each time that the first context comes
			uint32				fContextNumber;
			bool				fLost;
			bool				fGuilty;
			bool				fLimitLogged;
			bool				fVersionLogged;

			Handle**			fHandles;		// by number, from 1 on
			uint32				fMaxHandles;
			uint32				fHandleCount;
			uint32				fFreeNumber;	// none below this one is free
			uint64				fHeld[kDomains];
			uint64				fMade[kDomains];
			r5_share_export		fExports[R5_SHARE_EXPORTS_PER_FILE];
			Memory*				fExported[R5_SHARE_EXPORTS_PER_FILE];

			r5_core_mapping*	fMappings;
			uint32				fMappingCount;
			uint32				fMappingRoom;
			struct {
				uint64			va;
				uint64			bytes;
			} fEmpty[kMaxEmptyRanges];

			SyncObject			fSyncs[kMaxSync];
			uint64				fLast;			// its last job
			uint64				fLastOnRing[R5_GPU_RING_MAX];
	// Its last job when its last context went. A job up to this one says
	// nothing about the context that it has now.
			uint64				fOldContext;
	// such a job had no result: the core may want a new context
			bool				fStale;
			uint64				fFinished;
			uint64				fRetired;
			uint64				fBusy[R5_GPU_RING_MAX];

			FenceTeam*			fFenceTeam;
			uint32				fFenceBlock;
			bool				fDirty;			// its fence page is old
};


// Copies a call from the program and checks its size, and copies it back.
status_t copy_in(void* buffer, size_t length, void* local, size_t bytes);
status_t copy_out(void* buffer, size_t length, const void* local, size_t bytes);
// The same for an array that a call points at.
status_t copy_list_in(void* local, uint64 address, size_t bytes);
status_t copy_list_out(uint64 address, const void* local, size_t bytes);
status_t to_status(int answer);
bool caller_is_app_server();
// all of the computer, or 0
uint64 system_memory();


}	// namespace R5Shell


#endif	// R5_SHELL_H
