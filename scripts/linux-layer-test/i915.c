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
#include <r5_layer_haiku.h>

#include "intel_card.h"
#include "r5_i915.h"
#include "test.h"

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

	CHECK(lx_layer_start() == 0);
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
	lx_layer_stop();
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


/*	Cards that i915 knows and that cannot be used here: Cherryview (no cache in
	common with the processor), Haswell (graphics version 7) and DG2 (memory of
	its own). i915 must not start on them, so nothing touches the card. */
static void
refuse_by_id(void)
{
	static const unsigned short kDevices[] = { 0x22b0, 0x0412, 0x56a0 };
	struct r5_core_card* card = NULL;
	int i;

	CHECK(lx_layer_start() == 0);
	for (i = 0; i < ARRAY_SIZE(kDevices); i++) {
		intel_card_plug(SCREEN, SCREEN_SIZE);
		intel_card_set_device(kDevices[i]);
		CHECK(r5_i915_start(&kHost, &card) == R5_CORE_NOT_SUPPORTED);
		CHECK(card == NULL && intel_card_mapped() == 0);
		intel_card_unplug();
	}
	lx_layer_stop();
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
	refuse_by_id();
	for (i = 0; i < 2; i++) {
		shell_card_start();
		shell_card_end();
	}
	i915_one_by_one();
	i915_programs(seconds);
}
