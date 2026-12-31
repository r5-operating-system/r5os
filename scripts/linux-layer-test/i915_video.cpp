/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The engine for video as a second ring, a part of i915_shell.cpp: jobs on both,
 * the firmware that is there or not, and the cards that came with it. The made-up
 * engine counts, as the other one does; it knows nothing of video.
 */


struct VideoInfo {
	r5_gpu_info			info;
	r5_gpu_intel_info	intel;
	r5_gpu_engine_table	engines;
};


static VideoInfo
video_info(Program& a)
{
	VideoInfo all;
	memset(&all, 0, sizeof(all));
	all.info.size = sizeof(all);
	CHECK(a.Call(R5_GPU_GET_INFO, &all, sizeof(all)) == B_OK);
	CHECK(all.info.vendor_block_size == sizeof(all.intel));
	CHECK(all.intel.engine_count == all.engines.ring_count);
	return all;
}


/* What the card says of itself, and what a program can do with it. */
static void
test_what_there_is(Program& a, uint32 rings, uint32 huc)
{
	go_on(a, 20);
	VideoInfo all = video_info(a);
	CHECK(all.engines.ring_count == rings);
	CHECK(all.intel.huc == huc);
	CHECK(all.intel.engine[0].engine_class == R5_GPU_INTEL_ENGINE_RENDER);
	CHECK(all.intel.platform != 0 && all.intel.mocs_version != 0);
	CHECK(all.info.va_max == all.intel.ppgtt_bytes);
	for (uint32 i = 0; i < rings; i++) {
		const r5_gpu_ring& ring = all.engines.ring[i];
		CHECK(ring.ring == i && all.intel.engine[i].ring == i);
		CHECK((ring.flags & R5_GPU_RING_USABLE) != 0);
		CHECK(ring.engine == (i == 0 ? R5_GPU_ENGINE_3D
			: R5_GPU_ENGINE_VIDEO_DEC));
		begin(a);
		put_word(a.word, 5);
		put_command(a.command, 0, CARD_COUNT, i, kData, 0);
		CHECK(a.Submit(i, 0, 1, 2) == B_OK);
		wait_for_last(a);
		CHECK(get_word(a.word) == 15 + i);
	}
	CHECK(a.Submit(rings, 0, 1, 3) == B_BAD_VALUE);
}


/* A job on the ring that has done its work and does not end, on a word of its
 * own. */
static uint32*
hold_ring(Program& a, uint32 ring, uint64 va, uint32* _handle)
{
	uint32* word = (uint32*)a.Buffer(1, va, _handle);
	put_word(word, 7);
	put_command(a.command, 0, CARD_COUNT, 1, va, 0);
	hold_command(a.command, 0, true);
	begin(a);
	CHECK(a.Submit(ring, 0, 1, 2) == B_OK);
	for (int tries = 0; watch_word(word) == 7 && tries < 5000; tries++)
		usleep(1000);
	CHECK(watch_word(word) == 22);
	return word;
}


/* A long job for one engine does not keep the other one from work, unless a job
 * waits for it. */
static void
test_side_by_side(Program& a, uint32 busy)
{
	go_on(a, 20);
	uint32 handle;
	hold_ring(a, busy, CARD_VA + 40 * B_PAGE_SIZE, &handle);

	// waits for nothing, and says nothing new
	put_word(a.word, 5);
	put_command(a.command, 1, CARD_COUNT, 2, kData, 0);
	CHECK(a.Submit(1 - busy, 1, 1, 1) == B_OK);
	for (int tries = 0; watch_word(a.word) == 5 && tries < 5000; tries++)
		usleep(1000);
	CHECK(watch_word(a.word) == 17);

	put_command(a.command, 2, CARD_COUNT, 3, kData, 0);
	// waits for the long one
	CHECK(a.Submit(1 - busy, 2, 2, 3) == B_OK);
	usleep(20000);
	CHECK(watch_word(a.word) == 17);
	hold_command(a.command, 0, false);
	wait_for_last(a);
	CHECK(get_word(a.word) == 54);
	free_buffer(a, handle);
	CHECK(a.Chain(false));
}


/* A buffer goes to another address while a long job of the other engine has it at
 * the old one. The job for the new address waits, also longer than the 100 ms that
 * a full ring may take. */
static void
test_move_from_other(Program& a, uint32 busy)
{
	const uint64 before = CARD_VA + 40 * B_PAGE_SIZE;
	const uint64 after = before + B_PAGE_SIZE;
	go_on(a, 20);
	uint32 handle;
	uint32* word = hold_ring(a, busy, before, &handle);
	CHECK(place_buffer(a, R5_GPU_VA_UNMAP, handle, before, 0, 1) == B_OK);
	CHECK(place_buffer(a, R5_GPU_VA_MAP, handle, after, 0, 1) == B_OK);
	put_command(a.command, 1, CARD_COUNT, 4, after, 0);
	CHECK(a.Submit(1 - busy, 1, 1, 3) == B_OK);
	usleep(500000);
	CHECK(watch_word(word) == 22);
	hold_command(a.command, 0, false);
	wait_for_last(a);
	CHECK(get_word(word) == 70);
	free_buffer(a, handle);
	CHECK(a.Chain(false));
}


/* A job for video hangs. That is this program's fault, and nobody else's. With a
 * new context both engines work for it again. */
static void
test_video_hangs(Program& a, Program& b)
{
	go_on(b, 21);
	go_on(a, 20);
	put_command(a.command, 0, CARD_HANG, 1, kData, 0);
	begin(a);
	CHECK(a.Submit(1, 0, 1, 2) == B_OK);
	be_team(21);
	CHECK(b.Chain(false));
	be_team(20);
	r5_gpu_fence done = make<r5_gpu_fence>();
	done.version = R5_GPU_SEQUENCE_VERSION;
	done.sequence = a.last;
	done.timeout_us = 60000000;
	CHECK(a.Call(R5_GPU_FENCE_WAIT, &done, sizeof(done)) == ECANCELED);
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK(a.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK(r5_gpu_query_guilty(info.capabilities));
	a.Renew();
	for (uint32 i = 0; i < 4; i++)
		CHECK(a.Chain(false));
	be_team(21);
	CHECK(b.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK((info.capabilities & (R5_GPU_CAP_LOST | R5_GPU_CAP_GUILTY)) == 0);
	CHECK(b.Chain(false));
}


/* The card with this firmware, as one program sees it. */
static void
try_card(int video, uint16 device, int files, uint32 rings, uint32 huc)
{
	fprintf(stderr, "i915: card %04x, video %s, firmware %d\n",
		device != 0 ? device : intel_card_kind()->device,
		video ? "on" : "off", files);
	shell_card_video(video, device, files);
	gRings = rings;
	start();
	Program a;
	memset(&a, 0, sizeof(a));
	test_what_there_is(a, rings, huc);
	for (uint32 i = 0; i < 4; i++)
		CHECK(a.Chain(false));
	leave(a);
	CHECK(video != 0 || intel_card_kind()->hasSmall
		|| intel_card_files_read() == 0);
	stop();
}


// #pragma mark - after a start that failed


static char gFolder[64];
static char gMark[96];


static VideoStart
video_start(const char* version)
{
	static const char* const kFolders[] = { gFolder, "/not/there/" };
	return VideoStart("made up", gMark, 0x8086, 0x9b41, kFolders, B_COUNT_OF(kFolders), "i915",
		version);
}


static void
write_firmware(const char* text)
{
	char path[128];
	snprintf(path, sizeof(path), "%si915/checker.bin", gFolder);
	FILE* file = fopen(path, "w");
	CHECK(file != NULL && fputs(text, file) >= 0 && fclose(file) == 0);
}


static bool
mark_is_there()
{
	return access(gMark, F_OK) == 0;
}


/*	What Driver.cpp does at a start, with the file on a real disk. The computer
	"starts again" where a new VideoStart and a new card are made. */
static void
test_after_failure()
{
	fprintf(stderr, "i915: a start with video that failed\n");
	strcpy(gFolder, "/tmp/r5-video-start-XXXXXX");
	CHECK(mkdtemp(gFolder) != NULL);
	strcat(gFolder, "/");
	char path[128];
	snprintf(path, sizeof(path), "%si915", gFolder);
	CHECK(mkdir(path, 0755) == 0);
	snprintf(gMark, sizeof(gMark), "%smark", gFolder);
	write_firmware("one");

	// the card refuses the firmware
	VideoStart first = video_start("1");
	CHECK(first.Begin(true) && mark_is_there());
	shell_card_video(1, 0, INTEL_FILES_CHECKER_BAD);
	shell_card_refuses_firmware();
	// the next start draws, and so does the one after it
	for (uint32 i = 0; i < 2; i++) {
		VideoStart again = video_start("1");
		CHECK(!again.Begin(true));
		try_card(0, 0, INTEL_FILES_CHECKER_BAD, 1, R5_GPU_INTEL_HUC_OFF);
		again.Done();
		CHECK(mark_is_there());
	}

	// new firmware is one new try; the computer stops before the end of it
	write_firmware("other");
	VideoStart second = video_start("1");
	CHECK(second.Begin(true) && mark_is_there());
	shell_card_video(1, 0, INTEL_FILES_GOOD);
	shell_card_start();
	shell_card_end();
	VideoStart third = video_start("1");
	CHECK(!third.Begin(true));
	try_card(0, 0, INTEL_FILES_GOOD, 1, R5_GPU_INTEL_HUC_OFF);

	// a new R5 is one too, and this one goes well
	VideoStart fourth = video_start("2");
	CHECK(fourth.Begin(true));
	try_card(1, 0, INTEL_FILES_GOOD, intel_card_kind()->rings,
		R5_GPU_INTEL_HUC_RUNS);
	fourth.Done();
	CHECK(!mark_is_there());
	// no video without a word on the disk; and half a word counts as none
	CHECK(video_start("2").Begin(true) && mark_is_there());
	CHECK(truncate(gMark, 5) == 0);
	CHECK(video_start("2").Begin(true));
	// off and on again
	CHECK(!video_start("2").Begin(true));
	CHECK(!video_start("2").Begin(false) && !mark_is_there());
	CHECK(video_start("2").Begin(true));
	CHECK(unlink(gMark) == 0);
	CHECK(mkdir(gMark, 0755) == 0);
	CHECK(!video_start("2").Begin(true));

	CHECK(rmdir(gMark) == 0);
	snprintf(path, sizeof(path), "%si915/checker.bin", gFolder);
	CHECK(unlink(path) == 0);
	*strrchr(path, '/') = '\0';
	CHECK(rmdir(path) == 0 && rmdir(gFolder) == 0);
}


/* i915 can do without its firmware here, as long as that does not say no. */
static void
start_without_small(uint32 rings)
{
	// Skylake, Kaby Lake, Coffee Lake, and Gemini Lake, which has no cache in common
	// with the processor. Broxton is refused in a virtual machine, so not here.
	static const uint16 kDevices[] = { 0, 0x1916, 0x5916, 0x3e9b,
#ifndef R5_I915_SCREEN
		// its screens are made in another way than those of the made-up card
		0x3185
#endif
	};
	for (uint32 i = 0; i < B_COUNT_OF(kDevices); i++)
		try_card(1, kDevices[i], INTEL_FILES_GOOD, rings, R5_GPU_INTEL_HUC_RUNS);
	try_card(1, 0, INTEL_FILES_NONE, rings, R5_GPU_INTEL_HUC_FAILED);
	try_card(1, 0, INTEL_FILES_VIDEO_BAD, rings, R5_GPU_INTEL_HUC_FAILED);
	try_card(1, 0, INTEL_FILES_VIDEO_DAMAGED, rings, R5_GPU_INTEL_HUC_FAILED);
	try_card(1, 0, INTEL_FILES_ALL_DAMAGED, rings, R5_GPU_INTEL_HUC_FAILED);
	// i915 gives this card up, until the computer starts again
	shell_card_video(1, 0, INTEL_FILES_CHECKER_BAD);
	shell_card_refuses_firmware();
	try_card(0, 0, INTEL_FILES_GOOD, 1, R5_GPU_INTEL_HUC_OFF);
	test_after_failure();
}


/* Here nothing goes without the small processor that gives the engines their work.
 * The firmware for video may still fail alone. */
static void
start_with_small(uint32 rings)
{
	static const int kNothing[] = { INTEL_FILES_NONE, INTEL_FILES_ALL_DAMAGED,
		INTEL_FILES_CHECKER_BAD };
	try_card(1, 0, INTEL_FILES_GOOD, rings, R5_GPU_INTEL_HUC_RUNS);
	try_card(1, 0, INTEL_FILES_VIDEO_BAD, rings, R5_GPU_INTEL_HUC_FAILED);
	try_card(1, 0, INTEL_FILES_VIDEO_DAMAGED, rings, R5_GPU_INTEL_HUC_FAILED);
	for (uint32 i = 0; i < B_COUNT_OF(kNothing); i++) {
		fprintf(stderr, "i915: no card with firmware %d\n", kNothing[i]);
		shell_card_video(1, 0, kNothing[i]);
		shell_card_refuses_firmware();
	}
}


void
i915_video(int seconds)
{
	fill_ops();
	const uint32 rings = intel_card_kind()->rings;
	if (intel_card_kind()->hasSmall)
		start_with_small(rings);
	else
		start_without_small(rings);

	shell_card_video(1, 0, INTEL_FILES_GOOD);
	gRings = rings;
	start();
	Program a, b;
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	for (uint32 busy = 0; busy < 2; busy++) {
		test_side_by_side(a, busy);
		test_move_from_other(a, busy);
	}
	test_video_hangs(a, b);
	leave(a);
	leave(b);
	stop();
	run_programs(seconds * 1000000, false);
	run_programs(500000, true);

	shell_card_video(!intel_card_kind()->hasCache, 0, INTEL_FILES_GOOD);
	gRings = 1;
}
