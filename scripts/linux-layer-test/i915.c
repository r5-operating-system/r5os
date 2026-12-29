/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Intel's own driver, unchanged, on the made-up card of intel_card.c. This side
 * starts and stops it, as R5's driver of the screen would; i915_shell.cpp has
 * the programs.
 */


#include <linux/kernel.h>
#include <linux/delay.h>

#include <lx/haiku.h>

#include "intel_card.h"
#include "r5_i915.h"
#include "test.h"

int lx_workqueue_init(void);
void lx_workqueue_exit(void);
void lx_timer_exit(void);
void lx_rcu_exit(void);

/* i915_shell.cpp */
void i915_programs(int seconds);
void i915_one_by_one(void);
int i915_teams_gone(void);

/* i915_look.c */
int i915_keeps_screen(unsigned long long start, unsigned long long bytes);
void i915_show(void);

struct r5_core_card* shell_card_start(void);
void shell_card_lose(void);
int shell_card_end(void);

/* where the screen is in the card's table: 8 MB, not at the start */
#define SCREEN		0x400000ull
#define SCREEN_SIZE	0x800000ull

static struct r5_core_card* sCard;
static bool sLoses;


static void
take_interrupts(void* cookie, int on)
{
	CHECK(cookie == (void*)&kI915Core);
	intel_card_owner(on ? r5_i915_interrupt : NULL);
}


static void
interrupts_on(void* cookie)
{
	intel_card_interrupts_on();
}


static const struct r5_i915_host kHost = {
	.cookie = (void*)&kI915Core,
	.bus = 0,
	.device = 2,
	.function = 0,
	.screen_start = SCREEN,
	.screen_bytes = SCREEN_SIZE,
	.take_interrupts = take_interrupts,
	.interrupts_on = interrupts_on,
};


struct r5_core_card*
shell_card_start(void)
{
	int status;

	CHECK(lx_workqueue_init() == 0);
	CHECK(lx_memory_init() == 0);
	CHECK(lx_files_init() == 0);
	intel_card_plug(SCREEN, SCREEN_SIZE);
	status = r5_i915_start(&kHost, &sCard);
	if (status != R5_CORE_OK) {
		printk("i915 does not start: %d\n", status);
		host_fail("i915 does not start");
		intel_card_show();
		BUG();
	}
	CHECK(i915_keeps_screen(SCREEN, SCREEN_SIZE));
	return sCard;
}


/* from now on the card does not come back from a hang */
void
shell_card_lose(void)
{
	sLoses = true;
	intel_card_ignore_resets(1);
}


int
shell_card_end(void)
{
	struct intel_card_counts counts;

	/* a job hung, and the card did not come back from it */
	CHECK((kI915Core.lost(sCard) != 0) == sLoses);
	sLoses = false;
	r5_i915_stop(sCard);
	intel_card_count(&counts);
	printk("i915: %d batches, %d switches, %d interrupts, %d resets of an "
		"engine, %d of all\n", counts.batches, counts.switches,
		counts.interrupts, counts.resets, counts.fullResets);
	intel_card_unplug();
	lx_files_exit();
	rcu_barrier();
	lx_memory_exit();
	lx_rcu_exit();
	lx_workqueue_exit();
	lx_timer_exit();
	return i915_teams_gone();
}


/*	With LOOK in the environment: what the card does, all the time, and what i915
	thinks when nothing happens for longer than a lost card takes. */
static int
look(void* unused)
{
	struct intel_card_counts now;
	int before = -1;
	int same = 0;

	for (;;) {
		lx_haiku_snooze(1500000);
		intel_card_show();
		intel_card_count(&now);
		same = now.batches == before ? same + 1 : 0;
		before = now.batches;
		if (same == 10)
			i915_show();
	}
	return 0;
}


void
layer_test(int seconds, int rounds, int repeats)
{
	int i;

	if (host_looks())
		lx_haiku_resume(lx_haiku_spawn(look, "look", 10, NULL));
	/* only the programs, so often: for a fault that is rare */
	if (repeats > 0) {
		while (repeats-- > 0)
			i915_programs(seconds);
		return;
	}
	for (i = 0; i < 2; i++) {
		shell_card_start();
		shell_card_end();
	}
	i915_one_by_one();
	i915_programs(seconds);
}
