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


// #pragma mark - copying


status_t
copy_in(void* buffer, size_t length, void* local, size_t bytes)
{
	if (buffer == NULL || length < bytes)
		return B_BAD_VALUE;
	if (!is_user_address_range(buffer, bytes)
		|| user_memcpy(local, buffer, bytes) != B_OK)
		return B_BAD_ADDRESS;
	// every call starts with its size
	uint32 size;
	memcpy(&size, local, sizeof(size));
	return size == bytes ? B_OK : B_BAD_VALUE;
}


status_t
copy_out(void* buffer, size_t length, const void* local, size_t bytes)
{
	if (length < bytes || !is_user_address_range(buffer, bytes)
		|| user_memcpy(buffer, local, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


status_t
copy_list_in(void* local, uint64 address, size_t bytes)
{
	const void* from = (const void*)(addr_t)address;
	if (bytes == 0)
		return B_OK;
	if (!is_user_address_range(from, bytes)
		|| user_memcpy(local, from, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


status_t
copy_list_out(uint64 address, const void* local, size_t bytes)
{
	void* to = (void*)(addr_t)address;
	if (bytes == 0)
		return B_OK;
	if (!is_user_address_range(to, bytes)
		|| user_memcpy(to, local, bytes) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


status_t
to_status(int answer)
{
	switch (answer) {
		case R5_CORE_OK:
			return B_OK;
		case R5_CORE_NO_MEMORY:
			return B_NO_MEMORY;
		case R5_CORE_BAD_VALUE:
			return B_BAD_VALUE;
		case R5_CORE_BUSY:
			return B_BUSY;
		case R5_CORE_NOT_SUPPORTED:
			return B_NOT_SUPPORTED;
		case R5_CORE_LOST:
			return ECANCELED;
	}
	return B_ERROR;
}


/*!	Its first argument is a path that any program can choose, so the team must
	be root's as well (r5_share_compositor_caller()).
*/
bool
caller_is_app_server()
{
	team_info info;
	if (_get_team_info(B_CURRENT_TEAM, &info, sizeof(info)) != B_OK)
		return false;
	return r5_share_compositor_caller((uint32)geteuid(), info.args) != 0;
}


uint64
file_memory_limit()
{
	system_info info;
	if (get_system_info(&info) != B_OK)
		return 0;
	return (uint64)info.max_pages * B_PAGE_SIZE / 4;
}


// #pragma mark - File


File::File(team_id team, uid_t uid)
	:
	fNext(NULL),
	fCore(NULL),
	fTeam(team),
	fUid(uid),
	fContexts(0),
	fContextNumber(0),
	fLost(false),
	fGuilty(false),
	fLimitLogged(false),
	fVersionLogged(false),
	fHandles(NULL),
	fMaxHandles(0),
	fHandleCount(0),
	fFreeNumber(1),
	fPending(0),
	fMappings(NULL),
	fMappingCount(0),
	fMappingRoom(0),
	fLast(0),
	fOldContext(0),
	fStale(false),
	fFinished(0),
	fRetired(0),
	fFenceTeam(NULL),
	fFenceBlock(0),
	fDirty(false)
{
	memset(fHeld, 0, sizeof(fHeld));
	memset(fMade, 0, sizeof(fMade));
	memset(fExports, 0, sizeof(fExports));
	memset(fExported, 0, sizeof(fExported));
	memset(fEmpty, 0, sizeof(fEmpty));
	memset(fSyncs, 0, sizeof(fSyncs));
	memset(fLastOnRing, 0, sizeof(fLastOnRing));
	memset(fBusy, 0, sizeof(fBusy));
}


File::~File()
{
	free(fMappings);
	free(fHandles);
}


status_t
File::Init(uint32 maxHandles)
{
	fHandles = (Handle**)calloc(maxHandles, sizeof(Handle*));
	if (fHandles == NULL)
		return B_NO_MEMORY;
	fMaxHandles = maxHandles;
	return B_OK;
}


Handle*
File::HandleFor(uint32 number) const
{
	if (number == 0 || number > fMaxHandles)
		return NULL;
	return fHandles[number - 1];
}


SyncObject*
File::SyncFor(uint32 number)
{
	if (number == 0 || number > kMaxSync || !fSyncs[number - 1].live)
		return NULL;
	return fSyncs + number - 1;
}


uint32
File::FirstAfter(uint64 va) const
{
	uint32 low = 0;
	uint32 high = fMappingCount;
	while (low < high) {
		uint32 middle = (low + high) / 2;
		if (fMappings[middle].va + fMappings[middle].bytes > va)
			high = middle;
		else
			low = middle + 1;
	}
	return low;
}


bool
File::Overlaps(uint64 va, uint64 bytes) const
{
	uint32 index = FirstAfter(va);
	return index < fMappingCount && fMappings[index].va < va + bytes;
}


bool
File::Cuts(uint64 va, uint64 bytes) const
{
	uint64 end = va + bytes;
	for (uint32 i = FirstAfter(va); i < fMappingCount; i++) {
		const r5_core_mapping& mapping = fMappings[i];
		if (mapping.va >= end)
			break;
		if (mapping.va < va || mapping.va + mapping.bytes > end)
			return true;
	}
	return false;
}


bool
File::Covers(uint64 va, uint64 bytes) const
{
	uint64 end = va + bytes;
	for (uint32 i = FirstAfter(va); i < fMappingCount; i++) {
		if (fMappings[i].va > va)
			return false;
		va = fMappings[i].va + fMappings[i].bytes;
		if (va >= end)
			return true;
	}
	return false;
}


status_t
File::Insert(const r5_core_mapping& mapping)
{
	if (fMappingCount == fMappingRoom) {
		uint32 room = fMappingRoom == 0 ? 64 : fMappingRoom * 2;
		void* mappings = realloc(fMappings, room * sizeof(r5_core_mapping));
		if (mappings == NULL)
			return B_NO_MEMORY;
		fMappings = (r5_core_mapping*)mappings;
		fMappingRoom = room;
	}
	uint32 index = FirstAfter(mapping.va);
	memmove(&fMappings[index + 1], &fMappings[index],
		(fMappingCount - index) * sizeof(r5_core_mapping));
	fMappings[index] = mapping;
	fMappingCount++;
	return B_OK;
}


void
File::Remove(uint32 index)
{
	fMappingCount--;
	memmove(&fMappings[index], &fMappings[index + 1],
		(fMappingCount - index) * sizeof(r5_core_mapping));
}


bool
File::OverlapsEmpty(uint64 va, uint64 bytes) const
{
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (fEmpty[i].bytes != 0 && fEmpty[i].va < va + bytes
			&& va < fEmpty[i].va + fEmpty[i].bytes)
			return true;
	}
	return false;
}


status_t
File::AddEmpty(uint64 va, uint64 bytes)
{
	int32 free = -1;
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (fEmpty[i].bytes == 0)
			free = free < 0 ? (int32)i : free;
		else if (fEmpty[i].va <= va
			&& va + bytes <= fEmpty[i].va + fEmpty[i].bytes)
			return B_OK;
	}
	if (free < 0)
		return B_NO_MEMORY;
	fEmpty[free].va = va;
	fEmpty[free].bytes = bytes;
	return B_OK;
}


/*!	Ranges can lie in each other. What they leave in front of this one all ends
	where it begins, so the longest of those covers the others; behind it the same.
	Without room for the two nothing changes.
*/
bool
File::RemoveEmpty(uint64 va, uint64 bytes)
{
	uint32 room = 0;
	uint64 front = 0;
	uint64 back = 0;
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (fEmpty[i].bytes == 0) {
			room++;
			continue;
		}
		if (!r5_range_overlap(va, bytes, fEmpty[i].va, fEmpty[i].bytes))
			continue;
		room++;
		uint64 before = 0;
		uint64 after = 0;
		r5_range_cut(fEmpty[i].va, fEmpty[i].bytes, va, bytes, &before, &after);
		front = max_c(front, before);
		back = max_c(back, after);
	}
	// a range that this one does not touch may cover one of them
	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		const uint64 start = fEmpty[i].va;
		const uint64 end = start + fEmpty[i].bytes;
		if (start == end || (start < va + bytes && va < end))
			continue;
		if (start <= va - front && end >= va)
			front = 0;
		if (start <= va + bytes && end >= va + bytes + back)
			back = 0;
	}
	if ((front != 0 ? 1u : 0u) + (back != 0 ? 1u : 0u) > room)
		return false;

	for (uint32 i = 0; i < kMaxEmptyRanges; i++) {
		if (r5_range_overlap(va, bytes, fEmpty[i].va, fEmpty[i].bytes))
			fEmpty[i].bytes = 0;
	}
	if (front != 0)
		AddEmpty(va - front, front);
	if (back != 0)
		AddEmpty(va + bytes, back);
	return true;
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
	fFiles(NULL),
	fParked(NULL),
	fHandles(0),
	fAllMemory(NULL),
	fMemories(0),
	fTokens(0),
	fHighest(0),
	fWaiters(NULL),
	fAllDirty(false)
{
	memset(&fFacts, 0, sizeof(fFacts));
	memset(fUsed, 0, sizeof(fUsed));
	memset(fJobs, 0, sizeof(fJobs));
	memset(fBusy, 0, sizeof(fBusy));
	memset(fBusyEdge, 0, sizeof(fBusyEdge));
	memset(fFenceTeams, 0, sizeof(fFenceTeams));
	mutex_init(&fLock, "r5 gpu shell");
	mutex_init(&fTeamLock, "r5 gpu shell teams");
	fRoom.Init(this, "r5 gpu job");

	fOps->facts(fCore, &fFacts);
	r5_share_limits_default(&fLimits);
	r5_share_limits limits = fLimits;
	if (fFacts.max_buffers != 0)
		limits.max_bo = fFacts.max_buffers;
	if (fFacts.max_file_buffers != 0)
		limits.max_file_bo = fFacts.max_file_buffers;
	if (fFacts.max_buffer_bytes != 0)
		limits.max_bo_bytes = fFacts.max_buffer_bytes;
	if (r5_share_limits_ok(&limits))
		fLimits = limits;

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

	// What still runs is the core's; it stops the card after this.
	_Lock();
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (fJobs[i].live)
			_EndJob(&fJobs[i]);
	}
	_ReleaseParked();
	for (uint32 i = 0; i < kFenceTeams; i++) {
		if (fFenceTeams[i].live)
			_DropPages(&fFenceTeams[i]);
	}
	_Unlock();

	if (fWakeUp >= 0)
		delete_sem(fWakeUp);
	mutex_destroy(&fTeamLock);
	mutex_destroy(&fLock);
}


status_t
Card::Init()
{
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
	team_id team = team_get_current_team_id();
	uid_t uid = geteuid();
	File* file = new(std::nothrow) File(team, uid);
	if (file == NULL)
		return B_NO_MEMORY;
	status_t status = file->Init(fLimits.max_file_bo);
	if (status != B_OK) {
		delete file;
		return status;
	}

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


void
Card::Free(File* file)
{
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
	_Unlock();

	fOps->file_close(file->fCore);
	_LeaveTeams(file);
	delete file;
}


status_t
Card::Control(File* file, uint32 op, void* buffer, size_t length)
{
	// a child that got the file with fork()
	const team_id team = team_get_current_team_id();
	if (team != file->fTeam) {
		status_t status = _JoinTeam(file, team);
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
			return SensorControl(op, buffer, length);
	}
	if (!fSettings.render)
		return B_NOT_ALLOWED;

	switch (op) {
		// these need no lock, or not all of the time
		case R5_GPU_READ_REG:
			return _ReadRegister(buffer, length);
		case R5_GPU_BO_CREATE:
			return _CreateBuffer(file, buffer, length);
	}
	_Lock();
	status_t status = _Dispatch(file, op, buffer, length);
	_Unlock();
	return status;
}


status_t
Card::SensorControl(uint32 op, void* buffer, size_t length)
{
	if (!fSettings.sensors)
		return B_NOT_ALLOWED;
	switch (op) {
		case R5_GPU_GET_SENSORS:
			return _Sensors(buffer, length);
		case R5_GPU_GET_ACTIVITY:
			return _Activity(buffer, length);
		case R5_GPU_GET_CLIENTS:
			return _Clients(buffer, length);
	}
	return B_NOT_ALLOWED;
}


bigtime_t
Card::Retire()
{
	atomic_add(&fWakes, 1);
	_Lock();
	if (!fLost && fOps->lost(fCore) != 0)
		_LoseCard();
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

		// These look inside R5's own drivers, or show a picture.
		case R5_GPU_SCANOUT_BO:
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


/*! From now on team_gone() is not for this team before the file is closed. */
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
		const TeamUse* other = fTeamUses;
		while (other != NULL && other->team != use->team)
			other = other->next;
		if (other == NULL)
			fOps->team_gone(fCore, use->team);
		delete use;
	}
	mutex_unlock(&fTeamLock);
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
