/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Intel's own driver for its newest cards, unchanged, on the made-up card of
 * xe_card.c: this side starts it, gives it jobs as R5's shell would, and stops it.
 */


#include <linux/kernel.h>
#include <linux/delay.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "r5_xe.h"
#include "test.h"
#include "xe_card.h"

#define COMMANDS	0x100000000ull
#define DATA		0x200000000ull
#define BYTES		0x10000

/* registers of the engine for drawing that count */
#define NUMBER(n)	(0x2600 + (n) * 8)
#define LOAD(to, n)	(0x080u << 20 | (to) << 10 | (n))
#define ADD			(0x100u << 20)
#define STORE(n)	(0x180u << 20 | (n) << 10 | 0x31)

/* xe_shell.cpp */
void xe_shell(int seconds, int lose);
int i915_teams_gone(void);
/* and its test of R5's library */
void xe_shell_library(void);
/* one whose memory the processor sees a part of */
void xe_shell_window(void);

struct buffer {
	struct r5_core_bo* bo;
	u32* words;					/* where the program sees it */
	u64 place;
};


static void
put(struct buffer* buffer, u32 at, u32 value)
{
	CHECK(host_word(buffer->words + at, &value, true));
}


static u32
look(struct buffer* buffer, u32 at)
{
	u32 value = 0;

	CHECK(host_word_meanwhile(buffer->words + at, &value, false));
	return value;
}


static bool
new_buffer(struct r5_core_file* file, u32 domain, u64 place,
	struct buffer* buffer)
{
	struct r5_core_mapping mapping = {
		.va = place,
		.bytes = BYTES,
		.flags = R5_GPU_VA_READ | R5_GPU_VA_WRITE | R5_GPU_VA_EXEC,
	};
	u32 flags = 0;
	int area = -1;

	if (!HOLDS(kXeCore.bo_create(file, domain, &flags, BYTES, &buffer->bo)
			== R5_CORE_OK))
		return false;
	mapping.bo = buffer->bo;
	buffer->place = place;
	CHECK(kXeCore.va_map(file, &mapping) == R5_CORE_OK);
	if (!HOLDS(kXeCore.bo_map(buffer->bo, &area) == R5_CORE_OK))
		return false;
	buffer->words = host_area_address(area);
	return true;
}


static void
buffer_gone(struct r5_core_file* file, struct buffer* buffer)
{
	host_area_gone(buffer->words);
	CHECK(kXeCore.va_clear(file, buffer->place, BYTES) == R5_CORE_OK);
	kXeCore.bo_put(buffer->bo);
}


/* the word at "target" doubled, and a number added to it */
static void
put_count(struct buffer* commands, u64 target, u32 number)
{
	const u32 words[] = {
		0x22u << 23 | 5, NUMBER(0) + 4, 0, NUMBER(1), number, NUMBER(1) + 4, 0,
		0x29u << 23 | 2, NUMBER(0), lower_32_bits(target), upper_32_bits(target),
		0x1au << 23 | 7, LOAD(0x20, 0), LOAD(0x21, 0), ADD, STORE(2),
		LOAD(0x20, 2), LOAD(0x21, 1), ADD, STORE(2),
		0x24u << 23 | 2, NUMBER(2), lower_32_bits(target), upper_32_bits(target),
		0x0au << 23, 0
	};
	u32 i;

	for (i = 0; i < ARRAY_SIZE(words); i++)
		put(commands, i, words[i]);
}


static int
submit(struct r5_core_file* file, struct r5_core_fence* const* wait,
	struct r5_core_fence** _fence)
{
	const r5_gpu_ib commands = { .gpu_va = COMMANDS, .dwords = 64 };
	const struct r5_core_job job = {
		.ib_count = 1,
		.ibs = &commands,
		.wait_count = wait != NULL ? 1 : 0,
		.waits = wait,
	};

	return kXeCore.submit(file, &job, _fence);
}


static int
wait_for(struct r5_core_fence* fence, int ms)
{
	int state = R5_CORE_RUNS;

	for (; ms > 0 && state == R5_CORE_RUNS; ms -= 5) {
		state = kXeCore.fence_state(fence);
		if (state == R5_CORE_RUNS)
			msleep(5);
	}
	return state;
}


static void
test_jobs(struct r5_core_card* card)
{
	const u32 own = xe_card_has_memory() ? R5_GPU_DOMAIN_VRAM
		: R5_GPU_DOMAIN_GTT;
	struct r5_core_file* file = NULL;
	struct buffer commands, data;
	struct r5_core_fence* fence[2];
	struct xe_card_counts before, after;
	u32 expected = 5, i;

	if (!HOLDS(kXeCore.file_open(card, &file) == R5_CORE_OK))
		return;
	if (!new_buffer(file, R5_GPU_DOMAIN_GTT, COMMANDS, &commands)
			|| !new_buffer(file, own, DATA, &data))
		return;
	/* what a program gets is empty */
	for (i = 0; i < BYTES / 4; i += 97)
		CHECK(look(&data, i) == 0);
	put(&data, 100, expected);
	put_count(&commands, DATA + 400, 7);
	xe_card_count(&before);
	for (i = 0; i < 20; i++) {
		if (!HOLDS(submit(file, NULL, &fence[0]) == R5_CORE_OK))
			return;
		if (!HOLDS(submit(file, &fence[0], &fence[1]) == R5_CORE_OK))
			return;
		CHECK(wait_for(fence[1], 2000) == R5_CORE_DONE);
		CHECK(kXeCore.fence_state(fence[0]) == R5_CORE_DONE);
		kXeCore.fence_put(fence[0]);
		kXeCore.fence_put(fence[1]);
		expected = (expected * 2 + 7) * 2 + 7;
		CHECK(look(&data, 100) == expected);
	}
	/* the word is where the program asked for it */
	xe_card_count(&after);
	CHECK((after.own - before.own >= 40) == (xe_card_has_memory() != 0));
	printk("xe: 40 jobs, the last word is %#x\n", expected);
	buffer_gone(file, &data);
	buffer_gone(file, &commands);
	kXeCore.file_close(file);
}


/*	A job of a program that did nothing wrong. When the whole renderer is reset at that
	moment, it can lose its queue, too: then it gets a new one and gives the job again. */
static void
good_job(struct r5_core_file* file, struct buffer* data, bool mayBeLost)
{
	int state = R5_CORE_LOST;
	u32 tries;

	for (tries = 0; tries < 5 && state != R5_CORE_DONE; tries++) {
		struct r5_core_fence* fence;
		int status;

		if (tries > 0) {
			CHECK(mayBeLost);
			CHECK(kXeCore.file_renew(file) == R5_CORE_OK);
		}
		put(data, 0, 20);
		status = submit(file, NULL, &fence);
		if (status == R5_CORE_LOST)
			continue;
		if (!HOLDS(status == R5_CORE_OK))
			return;
		state = wait_for(fence, 2000);
		/* never as if it was the one that hung */
		CHECK(state == R5_CORE_DONE || (mayBeLost && state == R5_CORE_INNOCENT));
		kXeCore.fence_put(fence);
	}
	CHECK(state == R5_CORE_DONE);
	CHECK(look(data, 0) == 41);
	if (tries > 1)
		printk("xe: the other program gave its job %u times\n", tries);
}


/*	A job that never ends, and one that writes where the program has nothing. Only
	that program loses its queue, and gets a new one; the other one goes on. Where the
	whole renderer is reset, that is seen here, and how long it takes. */
static void
test_bad_jobs(struct r5_core_card* card)
{
	static const char* const kNames[] = { "never ends", "goes astray",
		"is left behind" };
	struct r5_core_file* file[2] = {};
	struct buffer commands[2], data[2];
	struct r5_core_fence* fence;
	u32 how, i;

	for (i = 0; i < 2; i++) {
		if (!HOLDS(kXeCore.file_open(card, &file[i]) == R5_CORE_OK)
				|| !new_buffer(file[i], R5_GPU_DOMAIN_GTT, COMMANDS, &commands[i])
				|| !new_buffer(file[i], R5_GPU_DOMAIN_GTT, DATA, &data[i]))
			return;
	}
	put_count(&commands[1], DATA, 1);
	for (how = 0; how < 3; how++) {
		struct xe_card_counts before, after;
		unsigned long start = jiffies, took;
		int state;

		if (how == 1) {
			put_count(&commands[0], DATA + 0x10000000, 1);
			xe_card_expect_faults(!xe_card_is_arc_a());
		} else {
			/* the end of the batch is its begin */
			put(&commands[0], 0, 0x31u << 23 | 1 << 8 | 1);
			put(&commands[0], 1, lower_32_bits(COMMANDS));
			put(&commands[0], 2, upper_32_bits(COMMANDS));
		}
		xe_card_count(&before);
		if (!HOLDS(submit(file[0], NULL, &fence) == R5_CORE_OK))
			return;
		/* the other program does not wait for it */
		good_job(file[1], &data[1], how == 1 && xe_card_is_safe_way());
		if (how == 2)
			break;
		state = wait_for(fence, 20000);
		took = jiffies - start;
		xe_card_count(&after);
		/* the job may have its end just before the reset */
		for (i = 0; i < 1000 && xe_card_is_safe_way()
				&& after.full_resets == before.full_resets; i++) {
			msleep(5);
			xe_card_count(&after);
		}
		printk("xe: a job that %s: %d, after %u ms, %u full resets\n", kNames[how],
			state, jiffies_to_msecs(took),
			after.full_resets - before.full_resets);
		if (how == 1 && xe_card_is_arc_a()) {
			/* there is a spare page behind every empty address */
			CHECK(state == R5_CORE_DONE);
			CHECK(look(&data[0], 0) == 5);
			kXeCore.fence_put(fence);
			continue;
		}
		CHECK(state == R5_CORE_GUILTY);
		CHECK((after.full_resets > before.full_resets)
			== (xe_card_is_safe_way() != 0));
		kXeCore.fence_put(fence);
		CHECK(submit(file[0], NULL, &fence) == R5_CORE_LOST);
		CHECK(!kXeCore.lost(card));
		CHECK(kXeCore.file_renew(file[0]) == R5_CORE_OK);
		put_count(&commands[0], DATA, 3);
		put(&data[0], 0, 1);
		if (!HOLDS(submit(file[0], NULL, &fence) == R5_CORE_OK))
			return;
		CHECK(wait_for(fence, 2000) == R5_CORE_DONE);
		CHECK(look(&data[0], 0) == 5);
		kXeCore.fence_put(fence);
		xe_card_expect_faults(false);
	}
	/* the program is gone while its job runs, and the shell still has the fence */
	buffer_gone(file[0], &data[0]);
	host_area_gone(commands[0].words);
	kXeCore.bo_put(commands[0].bo);
	kXeCore.file_close(file[0]);
	/* it was the one that ran */
	CHECK(wait_for(fence, 20000) == R5_CORE_GUILTY);
	printk("xe: a job that %s: ended\n", kNames[2]);
	kXeCore.fence_put(fence);
	buffer_gone(file[1], &data[1]);
	buffer_gone(file[1], &commands[1]);
	kXeCore.file_close(file[1]);
	CHECK(!kXeCore.lost(card));
}


/*	A job that hangs keeps its engine. One program had a job there that had begun, and
	one only waits. The one that waits never hears of it: its queue stays, and its jobs
	are done after all. The other can lose its queue, but not as the guilty one. */
static void
test_waiting_programs(struct r5_core_card* card)
{
	enum { kBegan, kHangs, kWaits, kPrograms };
	struct r5_core_file* file[kPrograms] = {};
	struct buffer commands[kPrograms], data[kPrograms];
	struct r5_core_fence* fence[kPrograms];
	struct r5_core_fence* second;
	const u64 word = DATA + 0x100;
	unsigned long start;
	u32 waited, i;
	int state;

	for (i = 0; i < kPrograms; i++) {
		if (!HOLDS(kXeCore.file_open(card, &file[i]) == R5_CORE_OK)
				|| !new_buffer(file[i], R5_GPU_DOMAIN_GTT, COMMANDS, &commands[i])
				|| !new_buffer(file[i], R5_GPU_DOMAIN_GTT, DATA, &data[i]))
			return;
	}
	/* it writes that it began, and waits until a word is 1 */
	put(&commands[kBegan], 0, 0x20u << 23 | 2);
	put(&commands[kBegan], 1, lower_32_bits(DATA));
	put(&commands[kBegan], 2, upper_32_bits(DATA));
	put(&commands[kBegan], 3, 1);
	put(&commands[kBegan], 4, 0x1cu << 23 | 1 << 15 | 4 << 12 | 3);
	put(&commands[kBegan], 5, 1);
	put(&commands[kBegan], 6, lower_32_bits(word));
	put(&commands[kBegan], 7, upper_32_bits(word));
	put(&commands[kBegan], 8, 0);
	put(&commands[kBegan], 9, 0x0au << 23);
	put(&commands[kHangs], 0, 0x31u << 23 | 1 << 8 | 1);
	put(&commands[kHangs], 1, lower_32_bits(COMMANDS));
	put(&commands[kHangs], 2, upper_32_bits(COMMANDS));
	put_count(&commands[kWaits], DATA, 1);
	put(&data[kWaits], 0, 20);

	xe_card_keep_engines(true);
	if (!HOLDS(submit(file[kBegan], NULL, &fence[kBegan]) == R5_CORE_OK))
		return;
	for (i = 0; i < 1000 && look(&data[kBegan], 0) == 0; i++)
		msleep(1);
	CHECK(look(&data[kBegan], 0) == 1);
	msleep(1000);
	if (!HOLDS(submit(file[kHangs], NULL, &fence[kHangs]) == R5_CORE_OK))
		return;
	/* it has the engine before the next one comes */
	msleep(1000);
	start = jiffies;
	if (!HOLDS(submit(file[kWaits], NULL, &fence[kWaits]) == R5_CORE_OK)
			|| !HOLDS(submit(file[kWaits], NULL, &second) == R5_CORE_OK))
		return;
	state = wait_for(fence[kWaits], 20000);
	waited = jiffies_to_msecs(jiffies - start);
	printk("xe: a program that waits for one that hangs: %d, after %u ms\n", state,
		waited);
	CHECK(state == R5_CORE_DONE);
	CHECK(wait_for(second, 2000) == R5_CORE_DONE);
	CHECK(look(&data[kWaits], 0) == 83);
	CHECK(wait_for(fence[kHangs], 20000) == R5_CORE_GUILTY);
	xe_card_keep_engines(false);

	put(&data[kBegan], 0x100 / 4, 1);
	state = wait_for(fence[kBegan], 20000);
	printk("xe: a program whose job had begun: %d\n", state);
	CHECK(state == (xe_card_is_safe_way() ? R5_CORE_INNOCENT : R5_CORE_DONE));
	kXeCore.fence_put(second);
	kXeCore.fence_put(fence[kWaits]);
	/* the same queue goes on */
	if (!HOLDS(submit(file[kWaits], NULL, &fence[kWaits]) == R5_CORE_OK))
		return;
	CHECK(wait_for(fence[kWaits], 2000) == R5_CORE_DONE);
	for (i = 0; i < kPrograms; i++) {
		kXeCore.fence_put(fence[i]);
		buffer_gone(file[i], &data[i]);
		buffer_gone(file[i], &commands[i]);
		kXeCore.file_close(file[i]);
	}
	CHECK(!kXeCore.lost(card));
}


static int
start(struct r5_core_card** _card)
{
	struct r5_xe_host host = {
		.bus = xe_card_has_memory() ? 3 : 0,
		.device = xe_card_has_memory() ? 0 : 2,
	};
	unsigned long bytes;

	xe_card_plug();
	host.picture_start = xe_card_picture(&bytes);
	host.picture_bytes = bytes;
	CHECK(lx_layer_start() == 0);
	return r5_xe_start(&host, _card);
}


/*	What the programs of shell.cpp ask of a card (i915_programs.h). */

static struct r5_core_card* sCard;
static bool sLoses;


struct r5_core_card*
shell_card_start(void)
{
	int status = start(&sCard);

	if (status != R5_CORE_OK) {
		printk("xe: the start said %d\n", status);
		host_fail("xe does not start");
		BUG();
	}
	return sCard;
}


void
shell_card_lose(void)
{
	sLoses = true;
	xe_card_lose();
}


int
shell_card_end(void)
{
	/* a job hung, and the card did not come back from it */
	CHECK((kXeCore.lost(sCard) != 0) == sLoses);
	sLoses = false;
	r5_xe_stop(sCard);
	xe_card_show();
	xe_card_unplug();
	lx_layer_stop();
	return i915_teams_gone();
}


void
layer_test(int seconds, int rounds, int repeats)
{
	struct r5_core_card* card = NULL;
	int status;

	lx_layer_log(true);
	CHECK(r5_xe_has_card(xe_card_device()));
	CHECK(!r5_xe_has_card(0x9b41));
	/* the chip of an Arc A on a card for servers */
	CHECK(!r5_xe_has_card(0x56c0));
	if (xe_card_only_programs()) {
		if (xe_card_only_programs() == 3)
			xe_shell_library();
		else if (xe_card_only_programs() == 4)
			xe_shell_window();
		else
			xe_shell(seconds, xe_card_only_programs() == 2);
		return;
	}
	/* xe complains about its own job that never ends */
	if (xe_card_broken() >= XE_CARD_NO_ANSWER) {
		host_expect_warnings(1);
		/*	and sometimes that the card stops before the fence of that job is gone; it
			ends the fence itself then (xe_hw_fence_irq_finish()) */
		host_allow_warnings(1);
	}
	status = start(&card);
	host_expect_warnings(0);
	printk("xe: the start said %d\n", status);
	xe_card_show();
	CHECK((status == R5_CORE_OK) == (xe_card_broken() == XE_CARD_WHOLE));
	if (status == R5_CORE_OK) {
		test_jobs(card);
		xe_card_show();
		/* a computer that goes off: the card rests, and nothing is given back */
		if (xe_card_only_rests()) {
			r5_xe_rest(card);
			printk("xe: at rest\n");
			xe_card_show();
			host_goes_off();
		}
		test_bad_jobs(card);
		test_waiting_programs(card);
		/* and that it does not sleep, after the resets as well */
		xe_card_show();
		r5_xe_stop(card);
	}
	xe_card_show();
	xe_card_unplug();
	lx_layer_stop();
	host_leaves(0);
}
