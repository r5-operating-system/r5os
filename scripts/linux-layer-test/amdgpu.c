/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * AMD's own driver, unchanged, on the made-up card of amd_card.c: this side
 * starts and stops it, as R5's driver would.
 */


#include <linux/kernel.h>
#include <linux/delay.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "amd_card.h"
#include "amd_program.h"
#include "r5_amdgpu.h"
#include "test.h"


/* amdgpu_drv.c: the blocks that start, one bit for each */
extern unsigned int amdgpu_ip_block_mask;
extern int amdgpu_dpm;
/* amdgpu_video.c */
void test_video(struct r5_core_card* card);


/* In a thread of its own, so that STACK=1 (test-linux-amdgpu.sh) says how much of its
 * stack a program's calls take, apart from the start of the card. */
static int
program_thread(void* card)
{
	CHECK(kAmdgpuCore.enter(card) == R5_CORE_OK);
	amd_program(card);
	return 0;
}


static void
run_program(struct r5_core_card* card)
{
	int32_t program = lx_haiku_spawn(program_thread, "a program", 10, card);

	lx_haiku_resume(program);
	lx_haiku_wait_for_thread(program);
}


/* What Driver.cpp does around a sleep. A program works before it and after it. */
static void
test_sleep(struct r5_core_card* card, bool idle)
{
	const char* why = r5_amdgpu_stays_awake(card, idle);
	int round;

	CHECK((why == NULL) == amd_card_can_sleep(idle));
	if (why != NULL) {
		printk("amdgpu: it cannot sleep%s\n", why);
		CHECK(r5_amdgpu_suspend(card, idle) == R5_CORE_NOT_SUPPORTED);
		run_program(card);
		return;
	}
	for (round = 0; round < 3; round++) {
		/* the second time the computer does not get as far as S3 */
		const bool off = !idle && round != 1;
		ktime_t start;
		s64 slept;

		amd_keep(card);
		start = ktime_get();
		CHECK(r5_amdgpu_suspend(card, idle) == R5_CORE_OK);
		slept = ktime_ms_delta(ktime_get(), start);
		if (off || amd_card_is_reset())
			amd_card_forgets(off);
		/* nothing of amdgpu comes along later */
		msleep(300);
		/*	The made-up security processor answers 0 to one part of a Navi 21's
			firmware, which is not "good" there. At the wake amdgpu then gives back
			its memory, and itself warns about that. */
		if (amd_card_is_reset())
			host_allow_warnings(1);
		start = ktime_get();
		CHECK(r5_amdgpu_resume(card) == R5_CORE_OK);
		CHECK(!kAmdgpuCore.lost(card));
		printk("amdgpu: asleep in %lld ms, awake in %lld ms%s\n", slept,
			ktime_ms_delta(ktime_get(), start), off ? ", the power was gone" : "");
		amd_kept(card);
		run_program(card);
	}
	/* one kind until the next start */
	CHECK(r5_amdgpu_suspend(card, !idle) == R5_CORE_NOT_SUPPORTED);
}


void
layer_test(int seconds, int rounds, int repeats)
{
	struct r5_amdgpu_host host = {
		.bus = 4,
		.screen = amd_card_has_screen(),
		.video = amd_card_video() != 0
	};
	struct r5_core_card* card = NULL;
	/* amdgpu wants every file of a card, also when nobody asks for video */
	const bool good = !amd_card_is_broken() && !amd_card_has_no_copies()
		&& amd_card_video() != AMD_CARD_NO_FILE;
	int status;

	lx_layer_log(true);
	amd_card_plug();
	amdgpu_ip_block_mask &= ~amd_card_leaves_out();
	if (!amd_card_sets_clocks())
		amdgpu_dpm = 0;
	CHECK(lx_layer_start() == 0);
	/*	The made-up card gives no clocks of its memory: one warning of the screens
		where they ask for it.
		After a start that fails, amdgpu itself puts back fifteen interrupts that it
		had not turned on yet; in Linux that gives the same lines. */
	host_expect_warnings((host.screen && amd_card_video() != AMD_CARD_NO_FILE
		? amd_card_warnings() : 0) + (amd_card_is_broken() ? 15 : 0));
	status = r5_amdgpu_start(&host, &card);
	printk("amdgpu: the start said %d\n", status);
	amd_card_show();
	CHECK((status == R5_CORE_OK) == good);
	host_expect_warnings(0);
	if (status == R5_CORE_OK) {
		run_program(card);
		if (amd_card_sleeps() != 0)
			test_sleep(card, amd_card_sleeps() == 2);
		else if (amd_card_video() != 0)
			test_video(card);
		else
			msleep(3000);
		/* a computer that goes off: the card rests, and nothing is given back */
		if (amd_card_only_rests()) {
			r5_amdgpu_rest(card);
			printk("amdgpu: at rest\n");
			amd_card_show();
			host_goes_off();
		}
		r5_amdgpu_stop(card);
	}
	amd_card_unplug();
	lx_layer_stop();
	/*	What amdgpu 7.3 never frees, by name in test-linux-amdgpu.sh: a few kilobytes
		once, when the driver stops. */
	host_leaves(amd_card_leaves());
}
