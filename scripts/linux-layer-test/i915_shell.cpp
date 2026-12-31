/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Programs on R5's shell, with Intel's own driver behind it and a made-up card
 * behind that. First one thing after the other, with what each must answer; then
 * the programs of shell.cpp, all at the same time.
 */


#define SHELL_I915
#include "shell.cpp"

extern "C" int shell_card_sleep(int lost);
extern "C" int shell_card_wake(int lost);


#ifdef __SANITIZE_ADDRESS__
// of the compiler, whose own header is not installed everywhere
extern "C" size_t __sanitizer_get_current_allocated_bytes();
#endif


static int
map_buffer(r5_core_bo* bo, int32_t* _area)
{
	int32_t area = -1;
	int status = kI915Core.bo_map(bo, &area);
	if (status != R5_CORE_OK)
		return status;
	host_pages* pages = (host_pages*)calloc(1, sizeof(host_pages));
	pages->base = host_area_address(area);
	pages->gone = host_area_gone;
	pthread_mutex_lock(&gHostAreaLock);
	*_area = host_area_add(tHostTeam, 0, pages);
	pthread_mutex_unlock(&gHostAreaLock);
	return R5_CORE_OK;
}


static void
team_gone(r5_core_card* card, int32_t team)
{
	atomic_add(&gTeamsGone, 1);
	kI915Core.team_gone(card, team);
}


static void
fill_ops()
{
	gI915Ops = kI915Core;
	gI915Ops.bo_map = map_buffer;
	gI915Ops.team_gone = team_gone;
}


int
i915_teams_gone(void)
{
	return atomic_get_and_set(&gTeamsGone, 0);
}


// #pragma mark - one thing after the other


static status_t submit_commands(Program& a, uint64 va, uint32 bytes,
	uint32 count);
static void wait_for_last(Program& a);


/* The caller goes on as this program. */
static void
go_on(Program& program, team_id team)
{
	be_team(team);
	if (program.file != NULL)
		return;
	CHECK(program.Start());
}


static void
leave(Program& program)
{
	be_team(program.team);
	program.Stop();
	host_team_ends(program.team);
	program.file = NULL;
}


/* Object 1 is at point 1, so a job that waits for that goes at once. */
static void
begin(Program& program)
{
	CHECK(program.Sync(R5_GPU_SYNCOBJ_RESET, 1, 0) == B_OK);
	CHECK(program.Sync(R5_GPU_SYNCOBJ_SIGNAL, 1, 1) == B_OK);
}


static void
test_answers(Program& a)
{
	go_on(a, 20);
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK(a.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK(info.vendor == 0x8086 && info.device == intel_card_kind()->device
		&& info.dev == 2);
	CHECK(info.timestamp_hz == intel_card_kind()->clock);

	r5_gpu_read_reg clock = make<r5_gpu_read_reg>();
	clock.offset = R5_GPU_INTEL_REG_TIMESTAMP;
	CHECK(a.Call(R5_GPU_READ_REG, &clock, sizeof(clock)) == B_OK);
	uint32 first = clock.value;
	usleep(10000);
	CHECK(a.Call(R5_GPU_READ_REG, &clock, sizeof(clock)) == B_OK);
	CHECK(clock.value - first >= intel_card_kind()->clock / 100);
	clock.offset = 0x2030;
	CHECK(a.Call(R5_GPU_READ_REG, &clock, sizeof(clock)) != B_OK);

	// the clock and nothing else: this card has no temperature of its own
	r5_gpu_sensors sensors = make<r5_gpu_sensors>();
	sensors.version = R5_GPU_SENSORS_VERSION;
	CHECK(gCard->SensorControl(R5_GPU_GET_SENSORS, &sensors, sizeof(sensors))
		== B_OK);
	CHECK(sensors.count == 1
		&& sensors.sensor[0].kind == R5_GPU_SENSOR_CLOCK_GFX);
	CHECK(sensors.sensor[0].value >= 0 && sensors.sensor[0].value < 3000000);
}


/* What a program must see of a buffer: nothing of who had the memory before. */
static void
test_clean(Program& a)
{
	uint32 handle;
	uint32* place = (uint32*)a.Buffer(4, a.FreeAddress(), &handle);
	for (uint32 i = 0; i < 4 * B_PAGE_SIZE / 4; i += 64) {
		CHECK(get_word(place + i) == 0);
		put_word(place + i, 0x5ec2e7);
	}
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.handle = handle;
	CHECK(a.Call(R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
}


/* One program hangs. It hears that it was its own job, the other notices nothing,
 * also not when its job waits for the one that hung. */
static void
test_hang(Program& a, Program& b, uint32 kind)
{
	go_on(a, 20);
	put_command(a.command, 0, CARD_HANG, kind, kData, 0);
	begin(a);
	CHECK(a.Submit(0, 0, 1, 2) == B_OK);

	go_on(b, 21);
	r5_gpu_syncobj_fence after = make<r5_gpu_syncobj_fence>();
	after.version = 1;
	after.op = R5_GPU_SYNC_FENCE_SET;
	after.handle = 2;
	after.point = 0;
	after.sequence = a.last;
	status_t status = b.Call(R5_GPU_SYNCOBJ_FENCE, &after, sizeof(after));
	CHECK(status == B_OK);
	put_word(b.word, 5);
	put_command(b.command, 0, CARD_COUNT, 1, kData, 0);
	r5_gpu_ib ib;
	memset(&ib, 0, sizeof(ib));
	ib.gpu_va = CARD_VA;
	ib.dwords = kCommandBytes / 4;
	r5_gpu_cs_sync wait = { 2, R5_GPU_CS_SYNC_BINARY, 0 };
	r5_gpu_cs cs = make<r5_gpu_cs>();
	cs.version = R5_GPU_SEQUENCE_VERSION;
	cs.context = 1;
	cs.ib_count = 1;
	cs.ibs = (uint64)(addr_t)&ib;
	cs.wait_count = 1;
	cs.waits = (uint64)(addr_t)&wait;
	CHECK(b.Call(R5_GPU_CS_SUBMIT, &cs, sizeof(cs)) == B_OK);
	b.last = cs.sequence;
	usleep(20000);
	CHECK(get_word(b.word) == 5);

	r5_gpu_fence done = make<r5_gpu_fence>();
	done.version = R5_GPU_SEQUENCE_VERSION;
	done.sequence = b.last;
	done.timeout_us = 60000000;
	bigtime_t start = system_time();
	CHECK(b.Call(R5_GPU_FENCE_WAIT, &done, sizeof(done)) == B_OK);
	fprintf(stderr, "i915: a job that %s ended after %d ms\n", (kind & 1) != 0
		? "lets nobody go first" : "goes round and round",
		(int)((system_time() - start) / 1000));
	CHECK(get_word(b.word) == 16);
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK(b.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK((info.capabilities & (R5_GPU_CAP_LOST | R5_GPU_CAP_GUILTY)) == 0);

	go_on(a, 20);
	CHECK(a.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK(r5_gpu_query_guilty(info.capabilities));
	CHECK(a.Submit(0, 0, 1, 3) == ECANCELED);
	a.Renew();
	CHECK(a.Chain(false));
}


/* Only the time on the engine counts for the limit of a job. Two programs share the
 * engine for 14 seconds, and the second job of one of them has to wait before that:
 * nobody ran for 10 seconds, so nobody is ended. */
static void
test_waiting(Program& a, Program& b)
{
	go_on(b, 21);
	hold_command(b.command, 0, false);
	put_command(b.command, 0, CARD_COUNT, 1, kData, 0);
	hold_command(b.command, 0, true);
	CHECK(submit_commands(b, CARD_VA, kCommandBytes, 1) == B_OK);
	go_on(a, 20);
	for (uint32 i = 0; i < 2; i++) {
		put_command(a.command, i, CARD_COUNT, 1, kData, 0);
		hold_command(a.command, i, true);
		CHECK(submit_commands(a, CARD_VA + i * kCommandBytes, kCommandBytes, 1)
			== B_OK);
	}
	usleep(8000000);
	hold_command(a.command, 0, false);
	usleep(6000000);
	hold_command(a.command, 1, false);
	wait_for_last(a);
	CHECK(a.Chain(false));
	be_team(21);
	hold_command(b.command, 0, false);
	wait_for_last(b);
	CHECK(b.Chain(false));
}


#ifndef R5_I915_SCREEN
/* The computer goes off while a program draws. */
static void
test_rest(Program& a)
{
	go_on(a, 20);
	CHECK(a.Chain(false));
	put_command(a.command, 0, CARD_HANG, 0, kData, 0);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
	usleep(5000);
	bigtime_t start = system_time();
	shell_card_rest();
	fprintf(stderr, "i915: the card was at rest after %d ms\n",
		(int)((system_time() - start) / 1000));
	CHECK(system_time() - start < 5000000);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == ECANCELED);
	leave(a);
}
#endif


/* A buffer at a place where another one was, while a job still has that one. */
static void
test_place(Program& a)
{
	go_on(a, 20);
	begin(a);
	for (uint32 i = 0; i < 20; i++) {
		uint32 handle;
		const uint64 va = CARD_VA + 12 * B_PAGE_SIZE;
		uint32* place = (uint32*)a.Buffer(1, va, &handle);
		put_word(place, i);
		put_command(a.command, i, CARD_COUNT, i, va, 0);
		CHECK(a.Submit(0, i, i + 1, i + 2) == B_OK);
		if (i % 4 == 0) {
			CHECK(a.Sync(R5_GPU_SYNCOBJ_WAIT, 1, i + 2, 20000000) == B_OK);
			CHECK(get_word(place) == i * 4);
		}
		r5_gpu_bo bo = make<r5_gpu_bo>();
		bo.handle = handle;
		CHECK(a.Call(R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
	}
	r5_gpu_fence done = make<r5_gpu_fence>();
	done.version = R5_GPU_SEQUENCE_VERSION;
	done.sequence = a.last;
	done.timeout_us = 20000000;
	CHECK(a.Call(R5_GPU_FENCE_WAIT, &done, sizeof(done)) == B_OK);
}


static status_t
place_buffer(Program& a, uint32 op, uint32 handle, uint64 va, uint64 offset,
	uint32 pages)
{
	r5_gpu_va in = make<r5_gpu_va>();
	in.context = 1;
	in.handle = handle;
	in.gpu_va = va;
	in.bo_offset = offset;
	in.map_bytes = pages * B_PAGE_SIZE;
	return a.Call(op, &in, sizeof(in));
}


static uint32
new_buffer(Program& a, uint32 pages)
{
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = pages * B_PAGE_SIZE;
	CHECK(a.Call(R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	return bo.handle;
}


static void
free_buffer(Program& a, uint32 handle)
{
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.handle = handle;
	CHECK(a.Call(R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
}


static uint32*
look_into(Program& a, uint32 handle)
{
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.handle = handle;
	CHECK(a.Call(R5_GPU_BO_MAP, &bo, sizeof(bo)) == B_OK);
	return (uint32*)seen(bo.area, a.team);
}


static status_t
submit_commands(Program& a, uint64 va, uint32 bytes, uint32 count)
{
	r5_gpu_ib ibs[2];
	memset(ibs, 0, sizeof(ibs));
	for (uint32 i = 0; i < 2; i++) {
		ibs[i].gpu_va = va;
		ibs[i].dwords = bytes / 4;
	}
	r5_gpu_cs cs = make<r5_gpu_cs>();
	cs.version = R5_GPU_SEQUENCE_VERSION;
	cs.context = 1;
	cs.ib_count = count;
	cs.ibs = (uint64)(addr_t)ibs;
	status_t status = a.Call(R5_GPU_CS_SUBMIT, &cs, sizeof(cs));
	if (status == B_OK)
		a.last = cs.sequence;
	return status;
}


static void
wait_for_last(Program& a)
{
	r5_gpu_fence done = make<r5_gpu_fence>();
	done.version = R5_GPU_SEQUENCE_VERSION;
	done.sequence = a.last;
	done.timeout_us = 20000000;
	CHECK(a.Call(R5_GPU_FENCE_WAIT, &done, sizeof(done)) == B_OK);
}


/* What i915 cannot do is refused in the call that asks for it. Nothing has
 * changed then, and the file still works. */
static void
test_refusals(Program& a)
{
	const uint64 first = CARD_VA + 20 * B_PAGE_SIZE;
	const uint64 second = CARD_VA + 24 * B_PAGE_SIZE;
	go_on(a, 20);
	uint32 one = new_buffer(a, 2);
	uint32 two = new_buffer(a, 2);

	// a part of a buffer
	CHECK(place_buffer(a, R5_GPU_VA_MAP, one, first, 0, 1) == B_NOT_SUPPORTED);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, one, first, B_PAGE_SIZE, 1)
		== B_NOT_SUPPORTED);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, one, first, 0, 2) == B_OK);
	CHECK(a.Chain(false));

	// at a second address
	CHECK(place_buffer(a, R5_GPU_VA_MAP, one, second, 0, 2) == B_NOT_SUPPORTED);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, two, second, 0, 2) == B_OK);
	CHECK(place_buffer(a, R5_GPU_VA_REPLACE, one, second, 0, 2)
		== B_NOT_SUPPORTED);
	CHECK(place_buffer(a, R5_GPU_VA_REPLACE, two, second, 0, 1)
		!= B_OK);
	// the other one is still there
	CHECK(place_buffer(a, R5_GPU_VA_UNMAP, two, second, 0, 2) == B_OK);
	// it is there already, and that place is what goes
	CHECK(place_buffer(a, R5_GPU_VA_REPLACE, one, first, 0, 2) == B_OK);
	CHECK(a.Chain(false));

	// commands that go on in the next buffer
	CHECK(place_buffer(a, R5_GPU_VA_MAP, two, first + 2 * B_PAGE_SIZE, 0, 2)
		== B_OK);
	CHECK(submit_commands(a, first + 2 * B_PAGE_SIZE - 256, 512, 1)
		== B_NOT_SUPPORTED);
	CHECK(a.Chain(false));

	// two pieces of commands; a wrong address; a wrong length; no buffer
	put_command(a.command, 0, CARD_COUNT, 1, kData, 0);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 2) == B_NOT_SUPPORTED);
	CHECK(submit_commands(a, CARD_VA + 4, kCommandBytes, 1) == B_BAD_VALUE);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes - 4, 1) == B_BAD_VALUE);
	CHECK(submit_commands(a, second + 8 * B_PAGE_SIZE, kCommandBytes, 1)
		== B_BAD_ADDRESS);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
	wait_for_last(a);
	CHECK(a.Chain(false));
	free_buffer(a, one);
	free_buffer(a, two);
}


/* A buffer goes to another address while a job still uses it at the old one. The
 * job for the new address waits for that one. */
static void
test_move(Program& a)
{
	const uint64 places = CARD_VA + 20 * B_PAGE_SIZE;
	go_on(a, 20);
	uint32 handle = new_buffer(a, 1);
	uint32* word = look_into(a, handle);
	for (uint32 i = 0; i < 12; i++) {
		const uint64 before = places + i % 3 * B_PAGE_SIZE;
		const uint64 after = places + (i + 1) % 3 * B_PAGE_SIZE;
		put_word(word, 7);
		CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, before, 0, 1) == B_OK);
		put_command(a.command, 0, CARD_COUNT, i, before, 0);
		hold_command(a.command, 0, true);
		CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
		for (int tries = 0; watch_word(word) == 7 && tries < 5000; tries++)
			usleep(1000);
		CHECK(watch_word(word) == 21 + i);

		CHECK(place_buffer(a, R5_GPU_VA_UNMAP, handle, before, 0, 1) == B_OK);
		CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, after, 0, 1) == B_OK);
		put_command(a.command, 1, CARD_COUNT, 1, after, 0);
		CHECK(submit_commands(a, CARD_VA + kCommandBytes, kCommandBytes, 1)
			== B_OK);
		usleep(2000);
		CHECK(watch_word(word) == 21 + i);
		hold_command(a.command, 0, false);
		wait_for_last(a);
		CHECK(get_word(word) == (21 + i) * 3 + 1);
		CHECK(place_buffer(a, R5_GPU_VA_UNMAP, handle, after, 0, 1) == B_OK);
	}
	free_buffer(a, handle);
	CHECK(a.Chain(false));
}


/* The two handles of a buffer that a program gave to itself are one buffer. Only
 * app_server may take one, so this program is app_server. */
static void
test_two_handles(Program& a)
{
	const uint64 va = CARD_VA + 20 * B_PAGE_SIZE;
	be_team(9);
	uid_t user = tHostUser;
	const char* args = tHostArgs;
	tHostUser = 0;
	tHostArgs = "/boot/system/servers/app_server";
	go_on(a, 9);
	uint32 handle = new_buffer(a, 1);
	r5_gpu_bo_export out = make<r5_gpu_bo_export>();
	out.version = 1;
	out.handle = handle;
	out.target = R5_GPU_SHARE_COMPOSITOR;
	CHECK(a.Call(R5_GPU_BO_EXPORT, &out, sizeof(out)) == B_OK);
	r5_gpu_bo_import in = make<r5_gpu_bo_import>();
	in.version = 1;
	in.client_team = 9;
	memcpy(in.token, out.token, sizeof(in.token));
	CHECK(a.Call(R5_GPU_BO_IMPORT, &in, sizeof(in)) == B_OK);
	CHECK(in.handle != handle);

	CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, va, 0, 1) == B_OK);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, in.handle, va + B_PAGE_SIZE, 0, 1)
		== B_NOT_SUPPORTED);
	CHECK(a.Chain(false));
	// the other handle, in the same place
	CHECK(place_buffer(a, R5_GPU_VA_REPLACE, in.handle, va, 0, 1) == B_OK);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, va + B_PAGE_SIZE, 0, 1)
		== B_NOT_SUPPORTED);
	CHECK(place_buffer(a, R5_GPU_VA_UNMAP, in.handle, va, 0, 1) == B_OK);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, va + B_PAGE_SIZE, 0, 1)
		== B_OK);
	CHECK(a.Chain(false));
	free_buffer(a, in.handle);
	free_buffer(a, handle);
	leave(a);
	tHostUser = user;
	tHostArgs = args;
}


#ifdef R5_I915_SCREEN
/*	app_server draws with the card into what the panel shows, and into a second
	picture that comes on the panel with a flip. */
static void
test_pictures(Program& a)
{
	uid_t user = tHostUser;
	const char* args = tHostArgs;
	r5_gpu_scanout own = make<r5_gpu_scanout>();
	own.which = R5_GPU_SCANOUT_MAIN;
	go_on(a, 9);
	CHECK(a.Call(R5_GPU_SCANOUT_BO, &own, sizeof(own)) == B_NOT_ALLOWED);
	tHostUser = 0;
	tHostArgs = "/boot/system/servers/app_server";
	CHECK(a.Call(R5_GPU_SCANOUT_BO, &own, sizeof(own)) == B_OK);
	CHECK(own.width == INTEL_PANEL_WIDTH && own.height == INTEL_PANEL_HEIGHT
		&& own.bytes_per_row >= own.width * 4 && own.handle != 0);

	intel_card_picture_uncached(1);
	uint32 there = intel_card_pixel(0, 0);
	CHECK((there >> 16) != 0xdead);
	put_command(a.command, 0, CARD_COUNT, 7, own.gpu_va, 0);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
	wait_for_last(a);
	CHECK(intel_card_pixel(0, 0) == there * 3 + 7);

	r5_gpu_scanout next = make<r5_gpu_scanout>();
	next.which = R5_GPU_SCANOUT_NEW;
	next.width = own.width;
	next.height = own.height;
	next.bytes_per_row = own.bytes_per_row;
	CHECK(a.Call(R5_GPU_SCANOUT_BO, &next, sizeof(next)) == B_OK);
	CHECK(next.gpu_va != own.gpu_va && next.display_offset != 0
		&& next.display_offset != own.display_offset);
	for (uint32 i = 0; i < 6; i++) {
		// what the panel does not show gets the next picture
		const bool second = i % 2 == 0;
		const uint64 va = second ? next.gpu_va : own.gpu_va;
		put_command(a.command, 0, CARD_COUNT, 100 + i, va, 0);
		CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
		wait_for_last(a);
		uint32 before = intel_card_pixel(0, 0);
		CHECK(i915_flip(second ? next.display_offset : 0) == R5_CORE_OK);
		CHECK(intel_card_pixel(0, 0) != before);
		if (i == 0)
			CHECK(intel_card_pixel(0, 0) == 100);
	}
	// what the processor writes there goes past the caches too
	uint32* word = look_into(a, next.handle);
	put_word(word, 4711);
	CHECK(i915_flip(next.display_offset) == R5_CORE_OK);
	CHECK(intel_card_pixel(0, 0) == 4711);
	intel_card_picture_uncached(0);

	// it goes while the panel shows it, and stays on the panel until the next one
	free_buffer(a, next.handle);
	CHECK(intel_card_pixel(0, 0) == 4711);
	word = look_into(a, own.handle);
	put_word(word, there);
	CHECK(i915_flip(0) == R5_CORE_OK);
	CHECK(intel_card_pixel(0, 0) == there);
	i915_pointer();
	free_buffer(a, own.handle);
	leave(a);
	tHostUser = user;
	tHostArgs = args;
}
#endif


/* A program whose jobs hang one after the other makes a new context each time and
 * goes on. What it gave after the job that hung is not done. */
static void
test_hang_often(Program& a)
{
	go_on(a, 20);
	for (uint32 i = 0; i < 4; i++) {
		put_word(a.word, 5);
		put_command(a.command, 0, CARD_HANG, 1, kData, 0);
		put_command(a.command, 1, CARD_COUNT, 1, kData, 0);
		CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
		CHECK(submit_commands(a, CARD_VA + kCommandBytes, kCommandBytes, 1)
			== B_OK);
		r5_gpu_fence done = make<r5_gpu_fence>();
		done.version = R5_GPU_SEQUENCE_VERSION;
		done.sequence = a.last;
		done.timeout_us = 60000000;
		bigtime_t start = system_time();
		status_t status = a.Call(R5_GPU_FENCE_WAIT, &done, sizeof(done));
		fprintf(stderr, "i915: hang %d ended after %d ms (%x)\n", (int)i,
			(int)((system_time() - start) / 1000), (int)status);
		CHECK(status == ECANCELED);
		usleep(20000);
		CHECK(get_word(a.word) == 5);
		a.Renew();
		CHECK(a.Chain(false));
	}
}


/* The commands of a job are in the last of the buffers. */
static void
test_commands_elsewhere(Program& a)
{
	const uint64 va = CARD_VA + 200 * B_PAGE_SIZE;
	go_on(a, 20);
	uint32 handle = new_buffer(a, 1);
	uint32* commands = look_into(a, handle);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, va, 0, 1) == B_OK);
	put_word(a.word, 5);
	put_command(commands, 3, CARD_COUNT, 1, kData, 0);
	CHECK(submit_commands(a, va + 3 * kCommandBytes, kCommandBytes, 1) == B_OK);
	wait_for_last(a);
	CHECK(get_word(a.word) == 16);
	free_buffer(a, handle);
}


/* Buffers that were used and freed give their memory back while the program goes
 * on, and a program hears it when there is none. */
static void
test_memory_of_buffers(Program& a)
{
	const uint64 va = CARD_VA + 32 * B_PAGE_SIZE;
	go_on(a, 20);
	CHECK(a.Chain(false));
	const unsigned long before = host_frames_used();
	for (uint32 i = 0; i < 40; i++) {
		uint32 handle = new_buffer(a, 64);
		CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, va, 0, 64) == B_OK);
		put_word(look_into(a, handle), 3);
		put_command(a.command, 0, CARD_COUNT, 1, va, 0);
		CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
		wait_for_last(a);
		free_buffer(a, handle);
	}
	for (int tries = 0; host_frames_used() > before + 640 && tries < 500; tries++)
		usleep(10000);
	CHECK(host_frames_used() <= before + 640);

	host_allow_frames(host_frames_used() + 100);
	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = 1000 * B_PAGE_SIZE;
	CHECK(a.Call(R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_NO_MEMORY);
	host_allow_frames(~0ul);
	CHECK(a.Chain(false));
}


/* What the tests take from malloc(), where the compiler counts it. */
static size_t
heap_used()
{
#ifdef __SANITIZE_ADDRESS__
	return __sanitizer_get_current_allocated_bytes();
#else
	return 0;
#endif
}


/* More buffers than R5's own drivers allow, all of them used by a job, and one
 * larger than 64 MB. What one costs next to its pages is what the shell counts. */
static void
test_many_buffers(Program& a)
{
#ifdef __SANITIZE_THREAD__
	// It compares every lock with all others that are held: minutes with 1000.
	const uint32 kMany = 100;
#else
	const uint32 kMany = 5000;
#endif
	const uint64 va = CARD_VA + 0x10000000;
	go_on(a, 20);
	CHECK(a.Chain(false));
	uint32* handles = (uint32*)malloc(kMany * sizeof(uint32));
	const size_t before = heap_used();
	bigtime_t start = system_time();
	for (uint32 i = 0; i < kMany; i++) {
		handles[i] = new_buffer(a, 1);
		CHECK(place_buffer(a, R5_GPU_VA_MAP, handles[i], va + i * B_PAGE_SIZE, 0,
			1) == B_OK);
	}
	bigtime_t made = system_time();
	put_word(look_into(a, handles[kMany - 1]), 3);
	put_command(a.command, 0, CARD_COUNT, 1, va + (kMany - 1) * B_PAGE_SIZE, 0);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
	wait_for_last(a);
	bigtime_t first = system_time();
	const size_t each = (heap_used() - before) / kMany;
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
	wait_for_last(a);
	bigtime_t second = system_time();
	for (uint32 i = 0; i < kMany; i++)
		free_buffer(a, handles[i]);
	free(handles);
	fprintf(stderr, "i915: %d buffers in %d ms, the first job with them %d ms, "
		"the next %d ms; one costs %d bytes\n", kMany, (int)((made - start) / 1000),
		(int)((first - made) / 1000), (int)((second - first) / 1000), (int)each);
	CHECK(each <= R5Shell::kBufferCost);

	const uint32 pages = 26129;		// what app_server's Skia asks for
	uint32 handle = new_buffer(a, pages);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, va, 0, pages) == B_OK);
	// the PC has no room to show all of it
	put_command(a.command, 0, CARD_COUNT, 1, va, 0);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
	wait_for_last(a);
	free_buffer(a, handle);
	CHECK(a.Chain(false));
}


/* The program ends while its job goes round and round. */
static void
test_close_while_busy(Program& a, Program& b, uint32 kind)
{
	go_on(a, 20);
	put_command(a.command, 0, CARD_HANG, kind, kData, 0);
	begin(a);
	CHECK(a.Submit(0, 0, 1, 2) == B_OK);
	usleep(5000);
	bigtime_t start = system_time();
	leave(a);
	CHECK(system_time() - start < 2000000);
	go_on(b, 21);
	CHECK(b.Chain(false));
	fprintf(stderr, "i915: closed with a job that ran; the next chain took %d ms\n",
		(int)((system_time() - start) / 1000));
}


/* The computer sleeps, with and without power for the card. What the programs had is
 * there afterwards, and their contexts go on. */
static void
test_sleep(Program& a, Program& b)
{
	for (int round = 0; round < 6; round++) {
		const int lost = round % 3 != 1;
		go_on(a, 20);
		CHECK(a.Chain(false));
		go_on(b, 21);
		begin(b);
		put_word(b.word, 5);
		put_command(b.command, 0, CARD_COUNT, 1, kData, 200);
		CHECK(b.Submit(0, 0, 1, 2) == B_OK);

		bigtime_t start = system_time();
		CHECK(gCard->Sleep() == B_OK);
		CHECK(get_word(b.word) == 16);
		CHECK(shell_card_sleep(lost) == R5_CORE_OK);
		const bigtime_t slept = system_time() - start;
		// nothing of i915 comes along later
		usleep(round == 0 ? 2500000 : 100000);
		start = system_time();
		CHECK(shell_card_wake(lost) == R5_CORE_OK);
		gCard->WakeUp();
		CHECK(!gCard->IsLost());
		fprintf(stderr, "i915: asleep in %d ms, awake in %d ms%s\n",
			(int)(slept / 1000), (int)((system_time() - start) / 1000),
			lost ? ", the power was gone" : "");

		CHECK(get_word(b.word) == 16);
		put_command(b.command, 0, CARD_COUNT, 2, kData, 0);
		CHECK(submit_commands(b, CARD_VA, kCommandBytes, 1) == B_OK);
		wait_for_last(b);
		CHECK(get_word(b.word) == 50);
		CHECK(b.Chain(false));
		go_on(a, 20);
		CHECK(a.Chain(false));
	}

	// a job that hangs: the sleep waits until i915 has ended it
	go_on(a, 20);
	put_command(a.command, 0, CARD_HANG, 1, kData, 0);
	begin(a);
	CHECK(a.Submit(0, 0, 1, 2) == B_OK);
	bigtime_t start = system_time();
	status_t status = gCard->Sleep();
	fprintf(stderr, "i915: the sleep waited %d ms for a job that hung: %d\n",
		(int)((system_time() - start) / 1000), (int)status);
	CHECK(status == B_OK);
	CHECK(shell_card_sleep(1) == R5_CORE_OK);
	CHECK(shell_card_wake(1) == R5_CORE_OK);
	gCard->WakeUp();
	a.Renew();
	CHECK(a.Chain(false));
	go_on(b, 21);
	CHECK(b.Chain(false));
}


/* The card does not come back from the job of one program. The other one loses its
 * file as well, and hears that it was not its own fault. */
static void
test_lost(Program& a, Program& b)
{
	go_on(a, 20);
	go_on(b, 21);
	CHECK(b.Chain(false));
	shell_card_lose();
	be_team(20);
	put_word(a.word, 0);
	put_command(a.command, 0, CARD_HANG, 1 | kHangTells, kData, 0);
	CHECK(submit_commands(a, CARD_VA, kCommandBytes, 1) == B_OK);
	// the card may take the jobs in another order, and then the other one just ends
	bigtime_t patience = system_time() + 20000000;
	while (watch_word(a.word) == 0 && system_time() < patience)
		usleep(1000);
	CHECK(watch_word(a.word) == 1);
	be_team(21);
	put_command(b.command, 0, CARD_COUNT, 1, kData, 0);
	CHECK(submit_commands(b, CARD_VA, kCommandBytes, 1) == B_OK);
	r5_gpu_fence done = make<r5_gpu_fence>();
	done.version = R5_GPU_SEQUENCE_VERSION;
	done.sequence = b.last;
	done.timeout_us = 60000000;
	CHECK(b.Call(R5_GPU_FENCE_WAIT, &done, sizeof(done)) == ECANCELED);
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK(b.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK((info.capabilities & R5_GPU_CAP_LOST) != 0);
	CHECK(!r5_gpu_query_guilty(info.capabilities));
	leave(a);
	leave(b);
}


// #pragma mark - the core without the shell


/* What the shell only meets now and then, because it asks at another moment. */
struct Direct {
	r5_core_file*	file;
	r5_core_bo*		bo[2];		/* the commands, and the word they count in */
	uint32*			seen[2];
};


static const uint32 kDirectPages = 37;


static void
open_direct(r5_core_card* card, Direct& a)
{
	CHECK(gI915Ops.file_open(card, &a.file) == R5_CORE_OK);
	for (int i = 0; i < 2; i++) {
		uint32 flags = 0;
		int32_t area;
		CHECK(gI915Ops.bo_create(a.file, R5_GPU_DOMAIN_GTT, &flags,
			kDirectPages * B_PAGE_SIZE, &a.bo[i]) == R5_CORE_OK);
		CHECK(gI915Ops.bo_map(a.bo[i], &area) == R5_CORE_OK);
		a.seen[i] = (uint32*)seen(area, tHostTeam);
	}
}


static r5_core_fence*
submit_direct(Direct& a, uint32 what, uint32 number, r5_core_fence* after)
{
	r5_core_mapping mappings[2];
	memset(mappings, 0, sizeof(mappings));
	for (int i = 0; i < 2; i++) {
		mappings[i].va = CARD_VA + i * kDirectPages * B_PAGE_SIZE;
		mappings[i].bytes = kDirectPages * B_PAGE_SIZE;
		mappings[i].bo = a.bo[i];
	}
	put_command(a.seen[0], 0, what, number, mappings[1].va, 0);
	r5_gpu_ib ib;
	memset(&ib, 0, sizeof(ib));
	ib.gpu_va = CARD_VA;
	ib.dwords = kCommandBytes / 4;
	r5_core_job job;
	memset(&job, 0, sizeof(job));
	job.ib_count = 1;
	job.ibs = &ib;
	job.mapping_count = 2;
	job.mappings = mappings;
	job.wait_count = after != NULL ? 1 : 0;
	job.waits = &after;
	r5_core_fence* fence;
	CHECK(gI915Ops.submit(a.file, &job, &fence) == R5_CORE_OK);
	return fence;
}


static int
end_of(r5_core_fence* fence)
{
	bigtime_t end = system_time() + 60000000;
	while (gI915Ops.fence_state(fence) == R5_CORE_RUNS) {
		CHECK(system_time() < end);
		usleep(1000);
	}
	return gI915Ops.fence_state(fence);
}


static void
count_hook(void* count)
{
	atomic_add((int32*)count, 1);
}


static void
test_core()
{
	r5_core_card* card = shell_card_start();
	Direct a, b;
	be_team(30);
	open_direct(card, a);
	open_direct(card, b);
	// their memory is theirs from the start, and not only once a job has it
	CHECK(i915_may_drop(kDirectPages * B_PAGE_SIZE) == 0);

	// who asks to be told after the end is told at once, and once
	r5_core_fence* first = submit_direct(a, CARD_COUNT, 5, NULL);
	CHECK(end_of(first) == R5_CORE_DONE);
	int32 told = 0;
	gI915Ops.fence_hook(first, count_hook, &told);
	CHECK(atomic_get(&told) == 1);
	// and a job that waits for what is done already goes
	r5_core_fence* second = submit_direct(b, CARD_COUNT, 7, first);
	CHECK(end_of(second) == R5_CORE_DONE);
	CHECK(get_word(a.seen[1]) == 5 && get_word(b.seen[1]) == 7);
	gI915Ops.fence_put(second);
	gI915Ops.fence_put(first);
	CHECK(atomic_get(&told) == 1);

	// the card does not come back: only one of the two did that
	shell_card_lose();
	first = submit_direct(a, CARD_HANG, 1, NULL);
	// not at once: the time of a job also runs while it waits for the engine
	usleep(4000000);
	second = submit_direct(b, CARD_COUNT, 1, NULL);
	// with a small processor i915 does not learn whose job it was
	CHECK(end_of(first) == (intel_card_kind()->hasSmall ? R5_CORE_INNOCENT
		: R5_CORE_GUILTY));
	CHECK(end_of(second) == R5_CORE_INNOCENT);
	gI915Ops.fence_put(second);
	gI915Ops.fence_put(first);
	// such a card stays awake
	CHECK(shell_card_sleep(1) != R5_CORE_OK);

	for (int i = 0; i < 2; i++) {
		gI915Ops.bo_put(a.bo[i]);
		gI915Ops.bo_put(b.bo[i]);
	}
	gI915Ops.file_close(a.file);
	gI915Ops.file_close(b.file);
	host_team_ends(30);
	shell_card_end();
	CHECK(host_areas_left() == 0);
}


static void
start()
{
	gLose = false;
	gChains = gHangs = 0;
	memset(gHostTeamGone, 0, sizeof(gHostTeamGone));
	memset(gHostKilled, 0, sizeof(gHostKilled));
	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	gCard = new Card(shell_card_start(), CARD_OPS, settings);
	CHECK(gCard->Init() == B_OK);
}


static void
stop()
{
	delete gCard;
	gCard = NULL;
	shell_card_end();
	CHECK(host_areas_left() == 0);
}


void
i915_one_by_one(void)
{
	fill_ops();
	test_core();
	start();
	Program a, b;
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	test_answers(a);
	test_clean(a);
	test_clean(a);
	CHECK(a.Chain(false));
	test_place(a);
	test_refusals(a);
	test_move(a);
	test_commands_elsewhere(a);
	test_memory_of_buffers(a);
	test_many_buffers(a);
	test_hang_often(a);
	// the made-up cards with a small processor cannot go away
	if (!intel_card_kind()->hasSmall)
		test_sleep(a, b);
	test_hang(a, b, 1);
	test_hang(a, b, 0);
	test_waiting(a, b);
	test_close_while_busy(a, b, 1);
	memset(gHostTeamGone, 0, sizeof(gHostTeamGone));
	test_close_while_busy(a, b, 0);
	leave(b);
	Program server;
	memset(&server, 0, sizeof(server));
	test_two_handles(server);
#ifdef R5_I915_SCREEN
	test_pictures(server);
#endif
	stop();

	start();
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	test_lost(a, b);
	stop();

#ifndef R5_I915_SCREEN
	// with the screens i915.c does this as its last thing, power_off()
	start();
	memset(&a, 0, sizeof(a));
	test_rest(a);
	stop();
#endif
}


void
i915_programs(int seconds)
{
	fill_ops();
	run_openers();
	run_programs(seconds * 1000000, false);
	run_programs(500000, true);
}


#include "VideoStart.cpp"
#include "i915_video.cpp"
