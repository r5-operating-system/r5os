/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's shell (distro/graphics/gpu-shell) between programs and a card made with
 * the layer, each on threads of its own. Every program gives chains of jobs on
 * two rings, often a job before the one it waits for, and knows what its buffer
 * must hold after them. Some end in the middle of that. At the end nothing may
 * be left of any of them.
 */


#define HOST_KERNEL_AREAS
#define HOST_KERNEL_THREADS
#include "host_kernel.h"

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

extern "C" {
#include "test.h"
}

#ifdef SHELL_I915
#include "i915_programs.h"
#else

#include "shell_card.h"

#define CARD_OPS	(&kShellCard)
/* whether the card only goes when it does not come back from a hang */
#define LOST_BY_HANG	false

static const uint32 kRings = 2;
static const int kOpens = 1500;
static const uint32 kCommandPages = 1;
static const uint32 kCommandBytes = sizeof(card_command);


static inline void
be_team(team_id team)
{
	tHostTeam = team;
}


/* A program reads and writes its buffers. */
static inline uint32
get_word(const uint32* place)
{
	return *place;
}


static inline void
put_word(uint32* place, uint32 value)
{
	*place = value;
}


/* The work of one job: the word at "target" times 3, and the number added. */
static void
put_command(uint32* commands, uint32 slot, uint32 what, uint32 number,
	uint64 target, uint32 sleep)
{
	card_command* command = (card_command*)commands + slot;
	command->what = what;
	command->number = number;
	command->target = target;
	command->sleep = sleep;
}

#endif	// !SHELL_I915

#define CHECK(c) \
	do { \
		if (!(c)) { \
			snprintf(tWhat, sizeof(tWhat), "%s:%d: %s", \
				strrchr(__FILE__, '/') + 1, __LINE__, #c); \
			host_fail(tWhat); \
		} \
	} while (0)

using R5Shell::Card;
using R5Shell::File;

static const int kPrograms = 6;
static const uint32 kChain = 24;		/* jobs of one program */
/* A job may use the engine for 10 seconds, and programs that hang at the same time
 * share it. Four of them needed 45 seconds, and the rest waits behind them. */
static const bigtime_t kLongest = 120000000;
static const uint32 kShares = 32;
static const uint64 kData = CARD_VA + 4 * B_PAGE_SIZE;

/* What a program tells app_server about a buffer. */
struct Share {
	bool	full;
	uint32	token[4];
	team_id	team;
	uint32	expected;
};

static __thread char tWhat[200];
static __thread uint32 tRandom;
static Card* gCard;
static team_id gNextTeam;
static bigtime_t gUntil;
static bool gLose;
static Share gShares[kShares];
static pthread_mutex_t gShareLock = PTHREAD_MUTEX_INITIALIZER;
static int32 gChains, gKilled, gHangs, gShared, gLeft;


team_id
host_current_team()
{
	return tHostTeam;
}


int
shell_team(void)
{
	return tHostTeam;
}


/* What the shell writes in the log: files that are lost, and with LOOK in the
 * environment every call that it refuses. */
void
dprintf(const char* format, ...)
{
	if (!host_looks())
		return;
	va_list list;
	va_start(list, format);
	vfprintf(stderr, format, list);
	va_end(list);
}


extern "C" unsigned int
secure_random_value(void)
{
	static int32 value = 0x1234;
	return (uint32)atomic_add(&value, 7919) * 1664525u;
}


static bool
card_goes()
{
	return __atomic_load_n(&gLose, __ATOMIC_SEQ_CST);
}


static uint32
random_below(uint32 below)
{
	tRandom = tRandom * 1664525 + 1013904223;
	return (uint32)(((uint64)(tRandom >> 4) * below) >> 28);
}


#ifndef SHELL_I915


// #pragma mark - memory of the card


int
shell_new_memory(uint64_t bytes, void** _memory)
{
	return create_area("bo", _memory, B_ANY_KERNEL_ADDRESS, bytes, B_FULL_LOCK,
		0);
}


int
shell_show_memory(int area)
{
	void* address;
	return vm_clone_area(tHostTeam, "bo", &address, B_ANY_ADDRESS, 0, 0, area,
		true);
}


void
shell_free_memory(int area)
{
	CHECK(delete_area(area) == B_OK);
}


#endif	// !SHELL_I915


// #pragma mark - a program


template<typename Type>
static Type
make()
{
	Type in;
	memset(&in, 0, sizeof(in));
	in.size = sizeof(in);
	return in;
}


struct Program {
	File*				file;
	team_id				team;
	uint32				commands;		// buffers
	uint32				data;
	uint32*				command;
	uint32*				word;
	r5_gpu_fence_page*	page;
	uint64				last;			// number of its last job
	int32				helper;
	uint32				given;			// buffers that it gave away

	status_t
	Call(uint32 op, void* in, size_t bytes)
	{
		return gCard->Control(file, op, in, bytes);
	}

	void*				Buffer(uint32 pages, uint64 va, uint32* _handle);
	bool				Start();
	void				Stop();
	status_t			Sync(uint32 op, uint32 handle, uint64 point,
							uint64 timeout = 0);
	uint64				FreeAddress();
	status_t			Submit(uint32 ring, uint32 slot, uint64 wait,
							uint64 signal);
	bool				Chain(bool hang);
	void				GiveAway(uint32 expected);
	void				Renew();
};


/* Where a buffer that is given away goes. The one before may still be there:
 * its address is free once all jobs have ended that were there with it, also
 * those of other programs. */
uint64
Program::FreeAddress()
{
	return CARD_VA + (8 + given++ % 8) * B_PAGE_SIZE;
}


/* An address in the program where it sees the area. */
static void*
seen(area_id area, team_id team)
{
	area_info info = { -1, NULL, 0 };
	CHECK(get_area_info(area, &info) == B_OK && info.team == team);
	return info.address;
}


void*
Program::Buffer(uint32 pages, uint64 va, uint32* _handle)
{
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = pages * B_PAGE_SIZE;
	CHECK(Call(R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	r5_gpu_va in = make<r5_gpu_va>();
	in.context = 1;
	in.handle = bo.handle;
	in.gpu_va = va;
	in.map_bytes = bo.bytes;
	bigtime_t start = system_time();
	while (Call(R5_GPU_VA_MAP, &in, sizeof(in)) != B_OK) {
		CHECK(system_time() - start < kLongest);
		usleep(100);
	}
	CHECK(Call(R5_GPU_BO_MAP, &bo, sizeof(bo)) == B_OK);
	*_handle = bo.handle;
	return seen(bo.area, team);
}


/* Waits for a point that never comes, until the program ends. */
static int
helper_main(void* _program)
{
	Program* program = (Program*)_program;
	be_team(program->team);
	status_t status = program->Sync(R5_GPU_SYNCOBJ_WAIT, 3, 1, UINT64_MAX);
	CHECK(status == B_INTERRUPTED || status == ECANCELED || status == B_OK);
	return 0;
}


/* False: the card is gone. */
bool
Program::Start()
{
	team = tHostTeam;
	CHECK(gCard->Open(&file) == B_OK);
	r5_gpu_ctx context = make<r5_gpu_ctx>();
	status_t status = Call(R5_GPU_CTX_CREATE, &context, sizeof(context));
	if (status != B_OK) {
		CHECK(status == ECANCELED && card_goes());
		gCard->Free(file);
		return false;
	}
	command = (uint32*)Buffer(kCommandPages, CARD_VA, &commands);
	word = (uint32*)Buffer(2, kData, &data);
	for (uint32 i = 1; i <= 3; i++)
		CHECK(Sync(R5_GPU_SYNCOBJ_CREATE, 0, 0) == B_OK);
	r5_gpu_fence_page_map map = make<r5_gpu_fence_page_map>();
	CHECK(Call(R5_GPU_FENCE_PAGE, &map, sizeof(map)) == B_OK);
	page = (r5_gpu_fence_page*)((uint8*)seen(map.area, team) + map.offset);
	helper = lx_haiku_spawn(helper_main, "helper", 10, this);
	lx_haiku_resume(helper);
	return true;
}


void
Program::Stop()
{
	CHECK(Sync(R5_GPU_SYNCOBJ_SIGNAL, 3, 1) == B_OK);
	lx_haiku_wait_for_thread(helper);
	gCard->Free(file);
}


status_t
Program::Sync(uint32 op, uint32 handle, uint64 point, uint64 timeout)
{
	r5_gpu_syncobj in = make<r5_gpu_syncobj>();
	in.handle = handle;
	in.point = point;
	in.timeout_us = timeout;
	return Call(op, &in, sizeof(in));
}


/* The command in this slot, after point "wait" of object 1. */
status_t
Program::Submit(uint32 ring, uint32 slot, uint64 wait, uint64 signal)
{
	r5_gpu_ib ib;
	memset(&ib, 0, sizeof(ib));
	ib.gpu_va = CARD_VA + slot * kCommandBytes;
	ib.dwords = kCommandBytes / 4;
	r5_gpu_cs_sync waits = { 1, 0, wait };
	r5_gpu_cs_sync signals = { 1, 0, signal };
	r5_gpu_cs cs = make<r5_gpu_cs>();
	cs.version = R5_GPU_SEQUENCE_VERSION;
	cs.context = 1;
	cs.ring = ring;
	cs.ib_count = 1;
	cs.ibs = (uint64)(addr_t)&ib;
	cs.wait_count = 1;
	cs.waits = (uint64)(addr_t)&waits;
	cs.signal_count = 1;
	cs.signals = (uint64)(addr_t)&signals;
	status_t status = Call(R5_GPU_CS_SUBMIT, &cs, sizeof(cs));
	if (status == B_OK)
		last = max_c(last, cs.sequence);
	return status;
}


/* What the page says, read as a program must. */
static uint64
page_point(const r5_gpu_fence_page* page, uint32 handle, uint32* _flags)
{
	while (true) {
		uint32 seq = __atomic_load_n(&page->seq, __ATOMIC_ACQUIRE);
		uint64 point = __atomic_load_n(&page->slot[handle - 1].point,
			__ATOMIC_ACQUIRE);
		*_flags = __atomic_load_n(&page->flags, __ATOMIC_ACQUIRE);
		if ((seq & 1) == 0
			&& __atomic_load_n(&page->seq, __ATOMIC_ACQUIRE) == seq)
			return point;
	}
}


/* Jobs that each wait for the one before. False: the file was lost. */
bool
Program::Chain(bool hang)
{
	uint64 first = 0;
	CHECK(Sync(R5_GPU_SYNCOBJ_RESET, 1, 0) == B_OK);
	CHECK(Sync(R5_GPU_SYNCOBJ_SIGNAL, 1, 1) == B_OK);
	first = 1;
	uint32 expected = random_below(1000);
	put_word(word, expected);
	const uint32 bad = hang ? random_below(kChain) : kChain;
	for (uint32 i = 0; i < kChain; i++) {
		const uint32 number = random_below(1000);
		put_command(command, i, i == bad ? CARD_HANG : CARD_COUNT, number, kData,
			random_below(4) == 0 ? random_below(300) : 0);
		expected = expected * 3 + number;
	}
	for (uint32 i = 0; i < kChain; i++) {
		// on several rings the later one can go first
		bool swap = kRings > 1 && i + 1 < kChain && random_below(3) == 0;
		uint32 ring = random_below(kRings);
		status_t status = B_OK;
		if (swap)
			status = Submit((ring + 1) % kRings, i + 1, first + i + 1,
				first + i + 2);
		if (status == B_OK)
			status = Submit(ring, i, first + i, first + i + 1);
		if (status != B_OK) {
			CHECK(status == ECANCELED && (hang || card_goes()));
			return false;
		}
		if (swap)
			i++;
	}

	status_t status;
	switch (random_below(3)) {
		case 0:
			status = Sync(R5_GPU_SYNCOBJ_WAIT, 1, first + kChain, kLongest);
			break;
		case 1:
		{
			r5_gpu_fence in = make<r5_gpu_fence>();
			in.version = R5_GPU_SEQUENCE_VERSION;
			in.sequence = last;
			in.timeout_us = kLongest;
			status = Call(R5_GPU_FENCE_WAIT, &in, sizeof(in));
			if (status == B_OK) {
				status = Sync(R5_GPU_SYNCOBJ_WAIT, 1, first + kChain,
					kLongest);
			}
			break;
		}
		default:
		{
			// without a call
			bigtime_t start = system_time();
			uint32 flags;
			while (page_point(page, 1, &flags) < first + kChain
				&& (flags & R5_GPU_FENCE_GONE) == 0) {
				CHECK(system_time() - start < kLongest);
				usleep(50);
			}
			status = (flags & R5_GPU_FENCE_GONE) != 0 ? ECANCELED : B_OK;
			// The thread sanitizer does not know the order that the page
			// gives; it knows locks.
			if (status == B_OK)
				Sync(R5_GPU_SYNCOBJ_QUERY, 1, 0);
		}
	}
	if (status != B_OK) {
		CHECK(status == ECANCELED && (hang || card_goes()));
		return false;
	}
	CHECK(!hang);
	CHECK(get_word(word) == expected);
	atomic_add(&gChains, 1);
	if (random_below(3) == 0)
		GiveAway(expected);
	return true;
}


/* One more job writes a buffer of its own. The program frees that at once, and
 * app_server looks into it. */
void
Program::GiveAway(uint32 expected)
{
	uint32 handle;
	const uint64 va = FreeAddress();
	uint32* place = (uint32*)Buffer(1, va, &handle);
	put_word(place, 0);
	put_command(command, 0, CARD_COUNT, expected, va, random_below(2) * 200);
	status_t status = Submit(random_below(kRings), 0, 1, kChain + 10);
	Share share;
	memset(&share, 0, sizeof(share));
	if (status == B_OK) {
		r5_gpu_bo_export in = make<r5_gpu_bo_export>();
		in.version = 1;
		in.handle = handle;
		in.target = R5_GPU_SHARE_COMPOSITOR;
		status = Call(R5_GPU_BO_EXPORT, &in, sizeof(in));
		// the last ones may still be there
		CHECK(status == B_OK || status == B_NO_MEMORY);
		static_assert(sizeof(share.token) == sizeof(in.token), "a token");
		memcpy(share.token, in.token, sizeof(share.token));
	} else
		CHECK(status == ECANCELED && card_goes());
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.handle = handle;
	CHECK(Call(R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
	if (status == B_OK) {
		share.full = true;
		share.team = team;
		share.expected = expected;
		pthread_mutex_lock(&gShareLock);
		for (uint32 i = 0; i < kShares; i++) {
			if (!gShares[i].full) {
				gShares[i] = share;
				break;
			}
		}
		pthread_mutex_unlock(&gShareLock);
	}
	status = Sync(R5_GPU_SYNCOBJ_WAIT, 1, kChain + 10, kLongest);
	CHECK(status == B_OK || (status == ECANCELED && card_goes()));
}


/* A lost file works again with a new context, once its jobs have ended. */
void
Program::Renew()
{
	r5_gpu_ctx context = make<r5_gpu_ctx>();
	context.context = 1;
	CHECK(Call(R5_GPU_CTX_DESTROY, &context, sizeof(context)) == B_OK);
	r5_gpu_fence in = make<r5_gpu_fence>();
	in.version = R5_GPU_SEQUENCE_VERSION;
	in.sequence = last;
	in.timeout_us = kLongest;
	status_t status = Call(R5_GPU_FENCE_WAIT, &in, sizeof(in));
	if (status == B_OK)
		status = Call(R5_GPU_CTX_CREATE, &context, sizeof(context));
	if (status != B_OK) {
		CHECK(status == ECANCELED && card_goes());
		return;
	}
	atomic_add(&gHangs, 1);
}


/* What waits in a queue takes a place on the ring, also when it never runs, and
 * two programs that end like this could take all 16 of ring 1. Then every other
 * program waits until the time of such a job is over (15 s). So: one at a time,
 * with fewer jobs. */
static pthread_mutex_t gKillLock = PTHREAD_MUTEX_INITIALIZER;
static const uint32 kLastJobs = 11;


/* The program ends in the middle: its waits do, its areas go, and only then the
 * kernel closes the file. */
static void
kill(Program* program)
{
	pthread_mutex_lock(&gKillLock);
	uint32 jobs = random_below(kLastJobs + 1);
	// Its jobs of before may still run, so with others and other words.
	for (uint32 i = 0; i < jobs; i++) {
		put_command(program->command, kChain + i, CARD_COUNT, 0,
			kData + (1 + i) * 4, random_below(500));
	}
	program->Sync(R5_GPU_SYNCOBJ_RESET, 1, 0);
	for (uint32 i = 0; i < jobs; i++) {
		// every fifth waits for what never comes
		uint64 wait = i % 5 == 4 ? 1000 : i;
		status_t status = program->Submit(random_below(kRings), kChain + i, wait,
			i + 1);
		CHECK(status == B_OK || status == ECANCELED);
	}
	bigtime_t start = system_time();
	host_interrupt(tHostTeam, true);
	status_t status = program->Sync(R5_GPU_SYNCOBJ_WAIT, 1, 900, kLongest);
	CHECK(status == B_INTERRUPTED || status == ECANCELED);
	lx_haiku_wait_for_thread(program->helper);
	CHECK(system_time() - start < 5000000);
	host_team_ends(tHostTeam);
	gCard->Free(program->file);
	pthread_mutex_unlock(&gKillLock);
	atomic_add(&gKilled, 1);
}


static int
program_main(void* _index)
{
	tRandom = (uint32)(addr_t)_index * 7919 + 13;
	while (system_time() < __atomic_load_n(&gUntil, __ATOMIC_RELAXED)) {
		be_team(atomic_add(&gNextTeam, 1));
		if (tHostTeam >= 250)
			break;
		Program program;
		memset(&program, 0, sizeof(program));
		if (!program.Start()) {
			atomic_add(&gLeft, 1);
			break;
		}
		bool lost = false;
		for (int i = random_below(10) + 1; i > 0 && !lost; i--) {
			if (program.Chain(random_below(8) == 0 || (LOST_BY_HANG && card_goes())))
				continue;
			if (card_goes())
				lost = true;
			else
				program.Renew();
			// The helper may have been told, too.
			break;
		}
		if (!lost && random_below(2) == 0)
			kill(&program);
		else {
			program.Stop();
			host_team_ends(tHostTeam);
			atomic_add(&gLeft, 1);
		}
	}
	return 0;
}


/* Takes the buffers that programs give away, also of those that have ended. */
static int
app_server_main(void*)
{
	be_team(9);
	tHostUser = 0;
	tHostArgs = "/boot/system/servers/app_server";
	Program self;
	memset(&self, 0, sizeof(self));
	self.team = tHostTeam;
	CHECK(gCard->Open(&self.file) == B_OK);
	while (system_time() < __atomic_load_n(&gUntil, __ATOMIC_RELAXED)) {
		Share share;
		memset(&share, 0, sizeof(share));
		pthread_mutex_lock(&gShareLock);
		for (uint32 i = 0; i < kShares && !share.full; i++) {
			share = gShares[i];
			gShares[i].full = false;
		}
		pthread_mutex_unlock(&gShareLock);
		if (!share.full) {
			usleep(200);
			continue;
		}
		r5_gpu_bo_import in = make<r5_gpu_bo_import>();
		in.version = 1;
		in.client_team = share.team;
		memcpy(in.token, share.token, sizeof(in.token));
		if (self.Call(R5_GPU_BO_IMPORT, &in, sizeof(in)) != B_OK)
			continue;		// that program is gone, or its file was lost
		r5_gpu_bo_fence busy = make<r5_gpu_bo_fence>();
		busy.version = 1;
		busy.op = R5_GPU_BO_FENCE_GET;
		busy.count = 1;
		busy.handles[0] = in.handle;
		CHECK(self.Call(R5_GPU_BO_FENCE, &busy, sizeof(busy)) == B_OK);
		r5_gpu_fence wait = make<r5_gpu_fence>();
		wait.version = R5_GPU_SEQUENCE_VERSION;
		wait.sequence = busy.sequence;
		wait.timeout_us = kLongest;
		status_t status = self.Call(R5_GPU_FENCE_WAIT, &wait, sizeof(wait));
		CHECK(status == B_OK || (status == ECANCELED && card_goes()));
		r5_gpu_bo bo = make<r5_gpu_bo>();
		bo.handle = in.handle;
		CHECK(self.Call(R5_GPU_BO_MAP, &bo, sizeof(bo)) == B_OK);
		if (status == B_OK) {
			uint32 found = get_word((uint32*)seen(bo.area, self.team));
			// 0: its program ended, or was lost, before the job began
			CHECK(found == share.expected || found == 0);
			if (found != 0)
				atomic_add(&gShared, 1);
		}
		CHECK(self.Call(R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
	}
	gCard->Free(self.file);
	return 0;
}


/* The programs did everything at least a few times. */
static bool
enough()
{
	return atomic_get(&gChains) > 20 && atomic_get(&gHangs) > 0
		&& atomic_get(&gShared) > 0 && atomic_get(&gKilled) > 3;
}


/* Programs for so long, and longer when the hangs left too little time for the
 * rest. "lose": the card goes in the middle of it. */
static void
run_programs(bigtime_t time, bool lose)
{
	gNextTeam = 10;
	memset(gHostTeamGone, 0, sizeof(gHostTeamGone));
	memset(gHostKilled, 0, sizeof(gHostKilled));
	memset(gShares, 0, sizeof(gShares));
	gChains = gKilled = gHangs = gShared = gLeft = 0;
	gLose = false;

	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	r5_core_card* core = shell_card_start();
	gCard = new Card(core, CARD_OPS, settings);
	CHECK(gCard->Init() == B_OK);

	// The start of the card does not count: it can take longer than all the rest.
	bigtime_t end = system_time() + time;
	__atomic_store_n(&gUntil, end + 60000000, __ATOMIC_RELAXED);
	int32 threads[kPrograms + 1];
	for (int i = 0; i <= kPrograms; i++) {
		threads[i] = lx_haiku_spawn(
			i == kPrograms ? app_server_main : program_main, "program", 10,
			(void*)(addr_t)i);
		lx_haiku_resume(threads[i]);
	}
	if (lose) {
		usleep(time / 2);
		while (atomic_get(&gChains) == 0 && system_time() < end + 60000000)
			usleep(10000);
		__atomic_store_n(&gLose, true, __ATOMIC_SEQ_CST);
		shell_card_lose();
		__atomic_store_n(&gUntil, system_time() + time / 2, __ATOMIC_RELAXED);
	} else {
		while (system_time() < end
			|| (system_time() < end + 60000000 && !enough()))
			usleep(10000);
		__atomic_store_n(&gUntil, 0, __ATOMIC_RELAXED);
	}
	for (int i = 0; i <= kPrograms; i++)
		lx_haiku_wait_for_thread(threads[i]);

	delete gCard;
	gCard = NULL;
	int ended = shell_card_end();
	CHECK(host_areas_left() == 0);
	CHECK(ended == gKilled + gLeft + 1);
	fprintf(stderr, "shell: %d chains, %d hangs, %d buffers given away, %d programs of "
		"which %d ended in the middle\n", gChains, gHangs, gShared,
		gLeft + gKilled, gKilled);
	if (!lose)
		CHECK(enough());
}


/* A team that opens and closes the card on two threads, sometimes in vain. The
 * core hears that the team is gone only when it has no file (shell_card.c). */
static int
opener_main(void*)
{
	be_team(10);
	for (int i = 0; i < kOpens; i++) {
		File* file;
		status_t status = gCard->Open(&file);
		CHECK(status == B_OK || status == B_NO_MEMORY);
		if (status == B_OK)
			gCard->Free(file);
	}
	return 0;
}


static void
run_openers()
{
	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	gCard = new Card(shell_card_start(), CARD_OPS, settings);
	CHECK(gCard->Init() == B_OK);
#ifndef SHELL_I915
	shell_card_refuse();
#endif
	int32 threads[2];
	for (int i = 0; i < 2; i++) {
		threads[i] = lx_haiku_spawn(opener_main, "opener", 10, NULL);
		lx_haiku_resume(threads[i]);
	}
	for (int i = 0; i < 2; i++)
		lx_haiku_wait_for_thread(threads[i]);
	delete gCard;
	gCard = NULL;
	int ended = shell_card_end();
	CHECK(ended > 0);
	fprintf(stderr, "shell: a team came and went %d times\n", ended);
}


#ifndef SHELL_I915

/* The buffers for a screen, which only app_server gets. */
static void
run_pictures(uint64 vram)
{
	gShellCardVram = vram;
	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	gCard = new Card(shell_card_start(), CARD_OPS, settings);
	CHECK(gCard->Init() == B_OK);
	be_team(9);
	Program self;
	memset(&self, 0, sizeof(self));
	self.team = tHostTeam;
	CHECK(gCard->Open(&self.file) == B_OK);

	r5_gpu_scanout own = make<r5_gpu_scanout>();
	own.which = R5_GPU_SCANOUT_MAIN;
	uid_t user = tHostUser;
	const char* args = tHostArgs;
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &own, sizeof(own)) == B_NOT_ALLOWED);
	tHostUser = 0;
	tHostArgs = "/boot/system/servers/app_server";
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &own, sizeof(own)) == B_OK);
	CHECK(own.width == 128 && own.height == 32 && own.bytes_per_row == 512
		&& own.bytes == 4 * B_PAGE_SIZE && own.display_offset == 8
		&& own.gpu_va == CARD_VA && own.handle != 0);

	/* the next place is past the addresses of this card */
	r5_gpu_scanout next = make<r5_gpu_scanout>();
	next.which = R5_GPU_SCANOUT_NEW;
	next.width = 128;
	next.height = 32;
	next.bytes_per_row = 512;
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_BAD_VALUE);
	r5_gpu_bo gone = make<r5_gpu_bo>();
	gone.handle = own.handle;
	CHECK(self.Call(R5_GPU_BO_FREE, &gone, sizeof(gone)) == B_OK);
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_OK);
	CHECK(next.display_offset == 7 && next.gpu_va == CARD_VA
		&& next.bytes == 4 * B_PAGE_SIZE);
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK(self.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK(info.vram_usage == (vram != 0 ? next.bytes : 0)
		&& info.gtt_usage == (vram != 0 ? 0 : next.bytes));
	/* it can be given away as every other buffer */
	r5_gpu_bo_export out = make<r5_gpu_bo_export>();
	out.version = 1;
	out.handle = next.handle;
	out.target = R5_GPU_SHARE_COMPOSITOR;
	CHECK(self.Call(R5_GPU_BO_EXPORT, &out, sizeof(out)) == B_OK);

	next.which = 3;
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_BAD_VALUE);
	next.which = R5_GPU_SCANOUT_NEW;
	next.bytes_per_row = 516;
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_BAD_VALUE);
	next.bytes_per_row = 256;
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_BAD_VALUE);
	next.width = next.height = 16384;
	next.bytes_per_row = 65536;
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_BAD_VALUE);
	next.width = 100;		/* the core has no room */
	next.height = 32;
	next.bytes_per_row = 512;
	CHECK(self.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_NO_MEMORY);

	/* the last one goes with the file */
	gCard->Free(self.file);
	host_team_ends(tHostTeam);
	tHostUser = user;
	tHostArgs = args;
	delete gCard;
	gCard = NULL;
	CHECK(shell_card_end() == 1);
	CHECK(host_areas_left() == 0);
}


static File* gGuessed;
static bool gGuessing;


/* Frees every number that the other thread may just have got, and has a buffer of its
 * own in between. */
static int
guess_main(void*)
{
	be_team(9);
	while (__atomic_load_n(&gGuessing, __ATOMIC_SEQ_CST)) {
		for (uint32 i = 1; i <= 3; i++) {
			r5_gpu_bo bo = make<r5_gpu_bo>();
			bo.handle = i;
			CHECK(gCard->Control(gGuessed, R5_GPU_BO_FREE, &bo, sizeof(bo))
				== B_BAD_VALUE);
		}
		r5_gpu_bo bo = make<r5_gpu_bo>();
		bo.domain = R5_GPU_DOMAIN_GTT;
		bo.bytes = B_PAGE_SIZE;
		CHECK(gCard->Control(gGuessed, R5_GPU_BO_CREATE, &bo, sizeof(bo))
			== B_OK);
		CHECK(gCard->Control(gGuessed, R5_GPU_BO_FREE, &bo, sizeof(bo))
			== B_OK);
	}
	return 0;
}


/* The program does not get the number of its new buffer, because its memory may only be
 * read. The buffer goes again, and no other thread can free it before that. */
static int
read_only_main(void*)
{
	be_team(9);
	tHostUser = 0;
	tHostArgs = "/boot/system/servers/app_server";
	for (int i = 0; i < 40000; i++) {
		if (i % 2 == 0) {
			r5_gpu_bo bo = make<r5_gpu_bo>();
			bo.domain = R5_GPU_DOMAIN_GTT;
			bo.bytes = B_PAGE_SIZE;
			memcpy(gHostReadOnly, &bo, sizeof(bo));
			CHECK(gCard->Control(gGuessed, R5_GPU_BO_CREATE, gHostReadOnly,
				sizeof(bo)) == B_BAD_ADDRESS);
		} else {
			r5_gpu_scanout picture = make<r5_gpu_scanout>();
			picture.which = R5_GPU_SCANOUT_NEW;
			picture.width = 128;
			picture.height = 32;
			picture.bytes_per_row = 512;
			memcpy(gHostReadOnly, &picture, sizeof(picture));
			CHECK(gCard->Control(gGuessed, R5_GPU_SCANOUT_BO, gHostReadOnly,
				sizeof(picture)) == B_BAD_ADDRESS);
		}
	}
	__atomic_store_n(&gGuessing, false, __ATOMIC_SEQ_CST);
	return 0;
}


static void
run_guesses()
{
	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	gCard = new Card(shell_card_start(), CARD_OPS, settings);
	CHECK(gCard->Init() == B_OK);
	be_team(9);
	CHECK(gCard->Open(&gGuessed) == B_OK);
	gGuessing = true;
	int32 threads[2] = {
		lx_haiku_spawn(guess_main, "guesses", 10, NULL),
		lx_haiku_spawn(read_only_main, "reads only", 10, NULL)
	};
	for (int i = 0; i < 2; i++)
		lx_haiku_resume(threads[i]);
	for (int i = 0; i < 2; i++)
		lx_haiku_wait_for_thread(threads[i]);
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK(gCard->Control(gGuessed, R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK(info.vram_usage == 0 && info.gtt_usage == 0);
	gCard->Free(gGuessed);
	host_team_ends(tHostTeam);
	delete gCard;
	gCard = NULL;
	shell_card_end();
	CHECK(host_areas_left() == 0);
}


static const int kLive = 4;
static Program gLive[kLive];
static int32 gStarted;


/* A program that is at work when the computer goes off, in calls with the lock of the
 * shell and without it. Its helper waits for ever. */
static int
live_main(void* _index)
{
	Program* program = &gLive[(addr_t)_index];
	tRandom = (uint32)(addr_t)_index;
	be_team(20 + (addr_t)_index);
	CHECK(program->Start());
	atomic_add(&gStarted, 1);
	status_t status = B_OK;
	for (uint64 i = 1; status == B_OK; i++) {
		r5_gpu_bo bo = make<r5_gpu_bo>();
		bo.domain = R5_GPU_DOMAIN_GTT;
		bo.bytes = B_PAGE_SIZE;
		status = program->Call(R5_GPU_BO_CREATE, &bo, sizeof(bo));
		if (status == B_OK)
			status = program->Call(R5_GPU_BO_FREE, &bo, sizeof(bo));
		if (status != B_OK)
			break;
		put_command(program->command, 0, CARD_COUNT, 1, kData, 200);
		status = program->Submit(0, 0, i - 1, i);
		if (status == B_OK)
			status = program->Sync(R5_GPU_SYNCOBJ_WAIT, 1, i, kLongest);
	}
	CHECK(status == ECANCELED);
	lx_haiku_wait_for_thread(program->helper);
	/* the program ends, and nothing of it goes back to the core */
	gCard->Free(program->file);
	return 0;
}


/* The computer goes off while programs run. */
static void
run_shutdown()
{
	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	gCard = new Card(shell_card_start(), CARD_OPS, settings);
	CHECK(gCard->Init() == B_OK);
	memset(gLive, 0, sizeof(gLive));
	memset(gHostKilled, 0, sizeof(gHostKilled));
	gStarted = 0;
	int32 threads[kLive];
	for (int i = 0; i < kLive; i++) {
		threads[i] = lx_haiku_spawn(live_main, "live", 10, (void*)(addr_t)i);
		lx_haiku_resume(threads[i]);
	}
	while (atomic_get(&gStarted) < kLive)
		usleep(1000);
	usleep(20000);

	bigtime_t start = system_time();
	CHECK(gCard->Rest(start + 5000000) == B_OK);
	shell_card_rest(true);
	CHECK(system_time() - start < 2000000);
	File* file;
	CHECK(gCard->Open(&file) == ECANCELED);
	r5_gpu_sensors sensors = make<r5_gpu_sensors>();
	CHECK(gCard->SensorControl(R5_GPU_GET_SENSORS, &sensors, sizeof(sensors))
		== ECANCELED);
	for (int i = 0; i < kLive; i++)
		lx_haiku_wait_for_thread(threads[i]);
	fprintf(stderr, "shell: at rest in %d us, with %d programs at work\n",
		(int)(system_time() - start), kLive);

	/* only here: the computer goes on, and then all of it can go */
	usleep(20000);
	shell_card_rest(false);
	atomic_set(&gCard->fInside, 0);
	for (int i = 0; i < kLive; i++) {
		be_team(20 + i);
		gCard->Free(gLive[i].file);
		host_team_ends(tHostTeam);
	}
	delete gCard;
	gCard = NULL;
	CHECK(shell_card_end() == kLive);
	CHECK(host_areas_left() == 0);
}


void
test_shell(void)
{
	/* also as a card inside a processor, without memory of its own */
	run_pictures(0);
	run_pictures(64ull << 20);
	run_guesses();
	run_openers();
	run_shutdown();
	run_programs(2000000, false);
	for (int i = 0; i < 5; i++)
		run_programs(100000 + i * 20000, true);
}

#endif	// !SHELL_I915
