/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card and its open files: they come, call and go.
 */


#include "Shell.h"

#include <errno.h>
#include <new>
#include <string.h>

#include <kernel.h>
#include <KernelExport.h>
#include <team.h>


namespace R5Shell {


/*!	Rest() and the calls count in one number, so there is no moment between looking
	and coming in.
*/
bool
Card::_ComeIn()
{
	if (atomic_add(&fInside, 1) < kResting)
		return true;
	_Leave();
	return false;
}


void
Card::_Leave()
{
	atomic_add(&fInside, -1);
}


// #pragma mark - Card


Card::Card(r5_core_card* core, const r5_core_ops* ops, const Settings& settings)
	:
	fCore(core),
	fOps(ops),
	fSettings(settings),
	fTeamUses(NULL),
	fWakeUp(-1),
	fAwake(0),
	fWakes(0),
	fThread(-1),
	fQuit(0),
	fLost(false),
	fInside(0),
	fRests(false),
	fSensing(0),
	fAsleep(0),
	fAsleepSince(0),
	fSlept(0),
	fFiles(NULL),
	fParked(NULL),
	fHandles(0),
	fAllMemory(NULL),
	fMemories(0),
	fDesktopMemories(0),
	fDesktopMost(0),
	fDesktopLogged(0),
	fTokens(0),
	fHighest(0),
	fWaiters(NULL),
	fAllDirty(false)
{
	memset(&fFacts, 0, sizeof(fFacts));
	memset(fUsed, 0, sizeof(fUsed));
	memset(fDesktopUsed, 0, sizeof(fDesktopUsed));
	memset(fJobs, 0, sizeof(fJobs));
	memset(fHangs, 0, sizeof(fHangs));
	memset(fBusy, 0, sizeof(fBusy));
	memset(fBusyEdge, 0, sizeof(fBusyEdge));
	fFenceTeams = NULL;
	mutex_init(&fLock, "r5 gpu shell");
	mutex_init(&fTeamLock, "r5 gpu shell teams");
	fRoom.Init(this, "r5 gpu job");

	fOps->facts(fCore, &fFacts);
	const uint64 memory = system_memory();
	fMemoryLimit = memory / 2;
	fDesktopPart = min_c(kDesktopPart, fMemoryLimit / 2);
	fMaxMemories = (uint32)min_c(memory / 32 / kBufferCost, (uint64)INT32_MAX);

	// what the rest of the shell may count on
	r5_gpu_engine_table& engines = fFacts.engines;
	uint32 rings = min_c(engines.ring_count, R5_GPU_RING_MAX);
	engines.ring_count = 0;
	for (uint32 i = 0; i < rings; i++) {
		if (engines.ring[i].ring < R5_GPU_RING_MAX && engines.ring[i].engine > 0
			&& engines.ring[i].engine <= R5_GPU_ENGINE_MAX)
			engines.ring[engines.ring_count++] = engines.ring[i];
	}
	engines.format_count = min_c(engines.format_count,
		R5_GPU_VIDEO_FORMAT_MAX);
}


Card::~Card()
{
	atomic_set(&fQuit, 1);
	if (fThread >= 0) {
		_Wake();
		wait_for_thread(fThread, NULL);
	}

	_WaitToEnter();
	// What still runs is the core's; it stops the card after this.
	_Lock();
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (fJobs[i].live)
			_EndJob(&fJobs[i]);
	}
	_ReleaseParked();
	while (fFenceTeams != NULL)
		_DropPages(fFenceTeams);
	_Unlock();

	if (fWakeUp >= 0)
		delete_sem(fWakeUp);
	mutex_destroy(&fTeamLock);
	mutex_destroy(&fLock);
}


status_t
Card::Init()
{
	if (fMemoryLimit == 0)
		return B_ERROR;
	dprintf("%s: programs may hold %" B_PRIu64 " MB of the computer's memory, "
		"app_server %" B_PRIu64 " MB more, all %" B_PRIu32 " buffers\n",
		fSettings.driver, (fMemoryLimit - fDesktopPart) >> 20,
		fDesktopPart >> 20, fMaxMemories);
	fWakeUp = create_sem(0, "r5 gpu shell wake up");
	if (fWakeUp < 0)
		return fWakeUp;
	// as the core of R5's own drivers (kRetirePriorityDefault)
	fThread = spawn_kernel_thread(_RetireThread, "r5 gpu shell", 20, this);
	if (fThread < 0)
		return fThread;
	return resume_thread(fThread);
}


status_t
Card::Open(File** _file)
{
	if (!_ComeIn())
		return ECANCELED;
	status_t status = _Open(_file);
	_Leave();
	return status;
}


status_t
Card::_Open(File** _file)
{
	status_t status = _Enter();
	if (status != B_OK)
		return status;

	team_id team = team_get_current_team_id();
	uid_t uid = geteuid();
	File* file = new(std::nothrow) File(team, uid);
	if (file == NULL)
		return B_NO_MEMORY;
	file->fDesktop = caller_is_app_server();

	_Lock();
	uint32 ofTeam = 0;
	uint32 ofUser = 0;
	for (File* other = fFiles; other != NULL; other = other->fNext) {
		if (other->fUid != uid)
			continue;
		ofUser++;
		if (other->fTeam == team)
			ofTeam++;
	}
	if (uid != 0 && (ofTeam >= kMaxTeamFiles || ofUser >= kMaxUserFiles)) {
		_Unlock();
		delete file;
		return _Refuse("open", "files", B_NO_MORE_FDS);
	}
	file->fNext = fFiles;
	fFiles = file;
	_Unlock();

	status = _JoinTeam(file, team);
	if (status == B_OK) {
		status = to_status(fOps->file_open(fCore, &file->fCore));
		if (status != B_OK)
			_LeaveTeams(file);
	}
	if (status != B_OK) {
		_Lock();
		_Remove(file);
		_Unlock();
		delete file;
		return _Refuse("open", "core", status);
	}
	*_file = file;
	return B_OK;
}


/*!	At rest the file stays: the computer goes off, and its buffers may be on a
	screen or in a job.
*/
void
Card::Free(File* file)
{
	if (!_ComeIn())
		return;
	_Free(file);
	_Leave();
}


void
Card::_Free(File* file)
{
	_WaitToEnter();
	_Lock();
	_ClosePage(file);

	// what waits in its queue does not run any more
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (fJobs[i].live && !fJobs[i].written && fJobs[i].owner == file) {
			_SetPoints(&fJobs[i]);
			_EndJob(&fJobs[i]);
		}
	}
	_RetireJobs();
	// An object may follow the job of another file (SYNCOBJ_FENCE).
	for (uint32 i = 0; i < kMaxJobs; i++) {
		Job& job = fJobs[i];
		if (!job.live)
			continue;
		if (job.owner == file)
			job.owner = NULL;
		for (uint32 k = 0; k < job.signalCount; k++) {
			if (job.signals[k] != NULL && job.signals[k]->owner == file)
				job.signals[k] = NULL;
		}
	}

	for (uint32 i = 0; i < R5_SHARE_EXPORTS_PER_FILE; i++)
		_RemoveExport(file, i);
	// from the end, so that nothing has to move up
	if (!r5_sched_any_live_up_to(fJobs, kMaxJobs, file->fLast)) {
		for (uint32 i = file->fMappingCount; i > 0; i--)
			_RemoveMapping(file, i - 1);
	}
	for (uint32 i = 1; i <= file->fMaxHandles && file->fHandleCount > 0; i++) {
		if (file->HandleFor(i) != NULL)
			_RemoveHandle(file, i);
	}
	// The addresses go with the core's file.
	for (Handle* handle = fParked; handle != NULL; handle = handle->next) {
		if (handle->file == file) {
			handle->file = NULL;
			handle->ranges = 0;
		}
	}
	for (Memory* memory = fAllMemory; memory != NULL; memory = memory->next) {
		if (memory->creator == file)
			memory->creator = NULL;
	}
	_Remove(file);
	_WakeWaiters();
	if (file->fDesktop && fDesktopMost > 0) {
		dprintf("%s: app_server closes a file; it held %" B_PRIu64 " MB at "
			"most\n", fSettings.driver, fDesktopMost >> 20);
	}
	_Unlock();

	fOps->file_close(file->fCore);
	_LeaveTeams(file);
	delete file;
}


status_t
Card::Control(File* file, uint32 op, void* buffer, size_t length)
{
	if (!_ComeIn())
		return ECANCELED;
	status_t status = _Control(file, op, buffer, length);
	_Leave();
	return status;
}


status_t
Card::_Control(File* file, uint32 op, void* buffer, size_t length)
{
	status_t status = _Enter();
	if (status != B_OK)
		return status;

	// a child that got the file with fork()
	const team_id team = team_get_current_team_id();
	if (team != file->fTeam) {
		status = _JoinTeam(file, team);
		if (status != B_OK)
			return status;
	}

	switch (op) {
		case R5_GPU_GET_INFO:
			return _Info(file, buffer, length);
		case R5_GPU_GET_COUNTERS:
			return _Counters(file, buffer, length);
		case R5_GPU_RING_FILL:
			return _RingFill(buffer, length);
		case R5_GPU_IH_COUNTS:
			return _InterruptCounts(buffer, length);
		case R5_GPU_GET_SENSORS:
		case R5_GPU_GET_ACTIVITY:
		case R5_GPU_GET_CLIENTS:
			return _SensorControl(op, buffer, length);
	}
	if (!fSettings.render)
		return B_NOT_ALLOWED;

	switch (op) {
		// these need no lock, or not all of the time
		case R5_GPU_READ_REG:
			return _ReadRegister(buffer, length);
		case R5_GPU_BO_CREATE:
			return _CreateBuffer(file, buffer, length);
		case R5_GPU_SCANOUT_BO:
			return _Scanout(file, buffer, length);
	}
	_Lock();
	status = _Dispatch(file, op, buffer, length);
	_Unlock();
	return status;
}


status_t
Card::SensorControl(uint32 op, void* buffer, size_t length)
{
	if (!_ComeIn())
		return ECANCELED;
	status_t status = _SensorControl(op, buffer, length);
	_Leave();
	return status;
}


status_t
Card::_SensorControl(uint32 op, void* buffer, size_t length)
{
	if (!fSettings.sensors)
		return B_NOT_ALLOWED;
	// Sleep() waits for those that are in the core
	_Lock();
	const bool rests = fRests;
	if (!rests)
		fSensing++;
	_Unlock();
	if (rests)
		return B_BUSY;
	status_t status = _Enter();
	if (status == B_OK) {
		switch (op) {
			case R5_GPU_GET_SENSORS:
				status = _Sensors(buffer, length);
				break;
			case R5_GPU_GET_ACTIVITY:
				status = _Activity(buffer, length);
				break;
			case R5_GPU_GET_CLIENTS:
				status = _Clients(buffer, length);
				break;
			default:
				status = B_NOT_ALLOWED;
		}
	}
	_Lock();
	fSensing--;
	_Unlock();
	return status;
}


status_t
Card::Rest(bigtime_t end)
{
	atomic_add(&fInside, kResting);
	status_t status = _Enter();
	if (status != B_OK)
		return status;
	// Whoever has the lock may be in the core.
	status = mutex_lock_with_timeout(&fLock, B_ABSOLUTE_TIMEOUT, end);
	if (status != B_OK)
		return status;
	// Every call that waits hears that the card is gone.
	if (!fLost)
		_LoseCard();
	_Unlock();
	while (atomic_get(&fInside) > kResting) {
		if (system_time() >= end)
			return B_TIMED_OUT;
		snooze(1000);
	}
	return B_OK;
}


bigtime_t
Card::Retire()
{
	if (!_ComeIn())
		return B_INFINITE_TIMEOUT;
	bigtime_t again = _Retire();
	_Leave();
	return again;
}


bigtime_t
Card::_Retire()
{
	atomic_add(&fWakes, 1);
	_Lock();
	if (atomic_get(&fAsleep) != 0) {
		_Unlock();
		return B_INFINITE_TIMEOUT;
	}
	if (!fLost && fOps->lost(fCore) != 0) {
		dprintf("%s: the card is off until the next start\n", fSettings.driver);
		_LoseCard();
	}
	_RetireJobs();
	if (_Pump() > 0)
		_RetireJobs();
	_ReleaseParked();
	bool exports = _PurgeExports(system_time());

	bigtime_t again = exports ? 1000000 : B_INFINITE_TIMEOUT;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (!fJobs[i].live)
			continue;
		// It may wait for room, which nobody says; or for too long.
		if (!fJobs[i].written) {
			again = 2000;
			break;
		}
		// A card that is gone does not say so either.
		again = 1000000;
	}
	_Unlock();
	return again;
}


status_t
Card::Sleep()
{
	status_t status = _Enter();
	if (status != B_OK)
		return status;
	_Lock();
	fRests = true;
	_Unlock();

	const bigtime_t end = system_time() + kSleepWait;
	while (true) {
		Retire();
		_Lock();
		bool runs = fSensing > 0;
		for (uint32 i = 0; i < kMaxJobs; i++)
			runs = runs || (fJobs[i].live && fJobs[i].written);
		const bool lost = fLost;
		if (!runs && !lost) {
			atomic_set(&fAsleep, 1);
			fAsleepSince = system_time();
		}
		_Unlock();
		if (!runs && !lost)
			return B_OK;
		if (lost || system_time() > end) {
			dprintf("%s: no sleep, %s\n", fSettings.driver, lost
				? "the card is off" : "a job or a sensor call still runs");
			WakeUp();
			return lost ? B_ERROR : B_BUSY;
		}
		snooze(1000);
	}
}


void
Card::WakeUp()
{
	_Lock();
	fRests = false;
	if (atomic_get(&fAsleep) != 0) {
		fSlept += system_time() - fAsleepSince;
		atomic_set(&fAsleep, 0);
	}
	_Unlock();
	_Wake();
}


/*!	The clock may go on while the computer sleeps, and a program could not do then
	what its job waits for. So the limits of those waits leave a sleep out.
*/
bigtime_t
Card::_AwakeTime() const
{
	return system_time() - fSlept;
}


bool
Card::IsLost()
{
	_Lock();
	const bool lost = fLost;
	_Unlock();
	return lost;
}


//! Before a thread calls the core, which may have to make something for it.
status_t
Card::_Enter()
{
	return fOps->enter != NULL ? to_status(fOps->enter(fCore)) : B_OK;
}


//! The same where the caller cannot hear that there is no memory.
void
Card::_WaitToEnter()
{
	while (_Enter() != B_OK)
		snooze(10000);
}


void
Card::_Lock()
{
	mutex_lock(&fLock);
}


/*!	Before anybody else can have the lock, every fence page shows what it leaves
	behind.
*/
void
Card::_Unlock()
{
	for (File* file = fFiles; file != NULL; file = file->fNext) {
		if (file->fFenceTeam == NULL || (!fAllDirty && !file->fDirty))
			continue;
		file->fDirty = false;
		_PublishPage(file);
	}
	fAllDirty = false;
	mutex_unlock(&fLock);
}


/*! From anywhere, also with interrupts off. */
void
Card::_Wake()
{
	if (atomic_get_and_set(&fAwake, 1) == 0)
		release_sem_etc(fWakeUp, 1, B_DO_NOT_RESCHEDULE);
}


/*static*/ void
Card::_FenceHook(void* cookie)
{
	((Card*)cookie)->_Wake();
}


/*static*/ status_t
Card::_RetireThread(void* data)
{
	Card* card = (Card*)data;
	card->_WaitToEnter();
	bigtime_t timeout = 0;
	while (atomic_get(&card->fQuit) == 0) {
		acquire_sem_etc(card->fWakeUp, 1, B_RELATIVE_TIMEOUT, timeout);
		// before it looks: what is done from now on wakes it again
		atomic_set(&card->fAwake, 0);
		if (atomic_get(&card->fQuit) == 0)
			timeout = card->Retire();
	}
	return B_OK;
}


status_t
Card::_Refuse(const char* call, const char* why, status_t status)
{
	if (fSettings.debug) {
		dprintf("%s: %s refused, %s: %s\n", fSettings.driver, call, why,
			strerror(status));
	}
	return status;
}


bool
Card::_Gone(const File* file) const
{
	return fLost || file->fLost;
}


/*! An older R5 DRM library would read our numbers as something else. */
bool
Card::_OldVersion(File* file, const char* call, uint32 version)
{
	if (r5_sched_version_ok(version, R5_GPU_SEQUENCE_VERSION))
		return false;
	if (!file->fVersionLogged) {
		file->fVersionLogged = true;
		dprintf("%s: %s version %" B_PRIu32 " of an older R5 DRM library "
			"refused\n", fSettings.driver, call, version);
	}
	return true;
}


status_t
Card::_Dispatch(File* file, uint32 op, void* buffer, size_t length)
{
	switch (op) {
		case R5_GPU_BO_FREE:
			return _FreeBuffer(file, buffer, length);
		case R5_GPU_BO_MAP:
			return _MapBuffer(file, buffer, length);
		case R5_GPU_VA_MAP:
			return _MapCall(file, buffer, length);
		case R5_GPU_VA_UNMAP:
			return _UnmapCall(file, buffer, length);
		case R5_GPU_VA_REPLACE:
			return _ReplaceCall(file, buffer, length, false);
		case R5_GPU_VA_CLEAR:
			return _ReplaceCall(file, buffer, length, true);
		case R5_GPU_BO_EXPORT:
			return _Export(file, buffer, length);
		case R5_GPU_BO_IMPORT:
			return _Import(file, buffer, length);
		case R5_GPU_BO_PRESENT_MARK:
			return _Mark(file, buffer, length);
		case R5_GPU_BO_FENCE:
			return _BufferFence(file, buffer, length);
	}

	// the others may change what is on its fence page
	file->fDirty = true;
	switch (op) {
		case R5_GPU_CTX_CREATE:
			return _CreateContext(file, buffer, length);
		case R5_GPU_CTX_DESTROY:
			return _DestroyContext(file, buffer, length);
		case R5_GPU_CS_SUBMIT:
			return _Submit(file, buffer, length);
		case R5_GPU_FENCE_WAIT:
			return _WaitFence(file, buffer, length);
		case R5_GPU_FENCE_PAGE:
			return _FencePage(file, buffer, length);
		case R5_GPU_SYNCOBJ_CREATE:
		case R5_GPU_SYNCOBJ_DESTROY:
		case R5_GPU_SYNCOBJ_WAIT:
		case R5_GPU_SYNCOBJ_SIGNAL:
		case R5_GPU_SYNCOBJ_RESET:
		case R5_GPU_SYNCOBJ_QUERY:
			return _SyncCall(file, op, buffer, length);
		case R5_GPU_SYNCOBJ_WAIT_LIST:
			return _WaitList(file, buffer, length);
		case R5_GPU_SYNCOBJ_BATCH:
			return _SyncBatch(file, buffer, length);
		case R5_GPU_SYNCOBJ_TRANSFER:
			return _Transfer(file, buffer, length);
		case R5_GPU_SYNCOBJ_FENCE:
			return _SyncFence(file, buffer, length);

		// These look inside R5's own drivers.
		case R5_GPU_SELFTEST:
		case R5_GPU_STAGE_P:
		case R5_GPU_STAGE_R1:
		case R5_GPU_DEBUG_SWITCH:
		case R5_GPU_LOG_REGS:
			return B_NOT_SUPPORTED;
	}
	return B_UNSUPPORTED;
}


void
Card::_Remove(File* file)
{
	File** link = &fFiles;
	while (*link != file)
		link = &(*link)->fNext;
	*link = file->fNext;
}


/*!	From now on team_gone() is not for this team before the file is closed, or a
	child has ended.
*/
status_t
Card::_JoinTeam(File* file, team_id team)
{
	if (fOps->team_gone == NULL)
		return B_OK;
	status_t status = B_OK;
	mutex_lock(&fTeamLock);
	TeamUse* use = fTeamUses;
	while (use != NULL && (use->file != file || use->team != team))
		use = use->next;
	if (use == NULL) {
		_ReapTeams();
		use = new(std::nothrow) TeamUse;
		if (use != NULL) {
			use->next = fTeamUses;
			use->file = file;
			use->team = team;
			fTeamUses = use;
		} else
			status = B_NO_MEMORY;
	}
	mutex_unlock(&fTeamLock);
	return status;
}


/*!	The file is closed for the core. The lock stays until the core has forgotten
	the teams that have no other one, so none of them can come back meanwhile.
*/
void
Card::_LeaveTeams(File* file)
{
	mutex_lock(&fTeamLock);
	TeamUse** link = &fTeamUses;
	while (*link != NULL) {
		TeamUse* use = *link;
		if (use->file != file) {
			link = &use->next;
			continue;
		}
		*link = use->next;
		_EndUse(use);
	}
	mutex_unlock(&fTeamLock);
}


/*!	Forgets the children that used a file and have ended, or a program that starts
	one after the other would have one more of them for each. A team with a file of
	its own stays until that is closed. With fTeamLock.
*/
void
Card::_ReapTeams()
{
	TeamUse** link = &fTeamUses;
	while (*link != NULL) {
		TeamUse* use = *link;
		if (use->team == use->file->fTeam || team_is_valid(use->team)) {
			link = &use->next;
			continue;
		}
		*link = use->next;
		_EndUse(use);
	}
}


//! When it is off the list, and with fTeamLock.
void
Card::_EndUse(TeamUse* use)
{
	const TeamUse* other = fTeamUses;
	while (other != NULL && other->team != use->team)
		other = other->next;
	if (other == NULL)
		fOps->team_gone(fCore, use->team);
	delete use;
}


/*!	A job of this team hung. That stays known when the file is closed, because the
	program can open another one.
*/
void
Card::_CountHang(team_id team)
{
	TeamHangs* hangs = &fHangs[0];
	for (uint32 i = 0; i < kHangTeams; i++) {
		if (fHangs[i].count != 0 && fHangs[i].team == team) {
			hangs = &fHangs[i];
			break;
		}
		if (fHangs[i].last < hangs->last)
			hangs = &fHangs[i];
	}
	const bigtime_t now = system_time();
	if (hangs->team != team || now - hangs->last >= kHangTime)
		hangs->count = 0;
	hangs->team = team;
	hangs->last = now;
	if (++hangs->count == kMaxHangs) {
		dprintf("%s: %" B_PRIu32 " jobs of team %" B_PRId32 " hung, it gets no "
			"context for %" B_PRId64 " seconds\n", fSettings.driver, kMaxHangs,
			team, kHangTime / 1000000);
	}
}


bool
Card::_HangsTooOften(team_id team) const
{
	for (uint32 i = 0; i < kHangTeams; i++) {
		if (fHangs[i].team == team && fHangs[i].count >= kMaxHangs)
			return system_time() - fHangs[i].last < kHangTime;
	}
	return false;
}


/*! A lost file without a context works again, when the core can do that. */
void
Card::_Renew(File* file)
{
	if (fLost || fOps->file_renew(file->fCore) != R5_CORE_OK)
		return;
	file->fLost = false;
	file->fGuilty = false;
	file->fStale = false;
}


status_t
Card::_CreateContext(File* file, void* buffer, size_t length)
{
	r5_gpu_ctx in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (file->fLost && file->fContexts == 0)
		_Renew(file);
	if (_Gone(file))
		return ECANCELED;
	// app_server has its own steps after a hang, which end with the processor
	if (!file->fDesktop && _HangsTooOften(file->fTeam))
		return _Refuse("CTX_CREATE", "hangs", ECANCELED);
	in.context = 1;
	status = copy_out(buffer, length, &in, sizeof(in));
	if (status == B_OK && file->fContexts++ == 0)
		file->fContextNumber++;
	return status;
}


/*!	A file that was lost works again after its last context is gone. */
status_t
Card::_DestroyContext(File* file, void* buffer, size_t length)
{
	r5_gpu_ctx in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.context != 1 || file->fContexts <= 0)
		return B_BAD_VALUE;

	file->fContexts--;
	if (file->fContexts == 0) {
		file->fOldContext = file->fLast;
		if (file->fLost)
			_Renew(file);
	}
	return B_OK;
}


}	// namespace R5Shell
