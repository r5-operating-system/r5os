/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Calculating with floating point: what kernel_fpu_begin() promises, and what
 * AMD's screen code expects of it.
 */


#include <r5_linux.h>
#include <r5_layer_haiku.h>
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/slab.h>

#include "amd_clocks.h"
#include "test.h"


#define THREADS	12
#define TIMES	60

static atomic_t sMoved;
static atomic_t sWrong;


static void
get_settings(u32* _mxcsr, u16* _control)
{
	asm volatile("stmxcsr %0" : "=m" (*_mxcsr));
	asm volatile("fnstcw %0" : "=m" (*_control));
}


static void
set_settings(u32 mxcsr, u16 control)
{
	asm volatile("ldmxcsr %0" : : "m" (mxcsr));
	asm volatile("fldcw %0" : : "m" (control));
}


/* the errors that happened are marked in the lowest six bits */
static bool
settings_are(u32 mxcsr, u16 control)
{
	u32 mxcsrNow;
	u16 controlNow;

	get_settings(&mxcsrNow, &controlNow);
	return (mxcsrNow & ~0x3f) == mxcsr && controlNow == control;
}


/*	Each thread rounds in its own way outside, and must not find another one's
	inside. They wait inside, begin again there, and stop for a moment as AMD does
	with DC_RUN_WITH_PREEMPTION_ENABLED(). */
static int
calculate_in_turns(void* data)
{
	const long index = (long)data;
	const u32 mxcsr = 0x1f80 | (u32)(index % 4) << 13;
	const u16 control = 0x037f | (u16)((index + 1) % 4) << 10;
	int wrong = 0;
	int i;

	set_settings(mxcsr, control);
	for (i = 0; i < TIMES; i++) {
		const int processor = raw_smp_processor_id();

		wrong += dc_is_fp_enabled();
		dc_fpu_begin(__func__, __LINE__);
		wrong += !dc_is_fp_enabled() || !settings_are(0x1f80, 0x037f);
		if (i % 4 == index % 4)
			usleep_range(100, 300);
		else
			cond_resched();
		wrong += !settings_are(0x1f80, 0x037f);

		dc_fpu_begin(__func__, __LINE__);
		cond_resched();
		dc_fpu_end(__func__, __LINE__);
		wrong += !dc_is_fp_enabled() || !settings_are(0x1f80, 0x037f);

		dc_fpu_end(__func__, __LINE__);
		wrong += !settings_are(mxcsr, control);
		cond_resched();
		dc_fpu_begin(__func__, __LINE__);
		wrong += !settings_are(0x1f80, 0x037f);
		dc_assert_fp_enabled();

		if (raw_smp_processor_id() != processor)
			atomic_inc(&sMoved);
		dc_fpu_end(__func__, __LINE__);
		wrong += !settings_are(mxcsr, control);
	}
	set_settings(0x1f80, 0x037f);
	atomic_add(wrong, &sWrong);
	return 0;
}


#ifdef R5_WITH_LINUX
#ifndef TEST_IN_KERNEL
unsigned long long
host_clocks(void)
{
	static unsigned long long sClocks;
	static DEFINE_MUTEX(sLock);

	mutex_lock(&sLock);
	if (sClocks == 0) {
		void* memory = kvzalloc(amd_clocks_size(), GFP_KERNEL);

		if (HOLDS(memory != NULL))
			sClocks = amd_clocks(memory);
		kvfree(memory);
	}
	mutex_unlock(&sLock);
	return sClocks;
}
#endif


static int
calculate_clocks(void* data)
{
	const u32 mxcsr = 0x1f80 | (u32)((long)data % 4) << 13;
	const unsigned long long expected = host_clocks();
	void* memory = kvzalloc(amd_clocks_size(), GFP_KERNEL);
	int i;

	if (!HOLDS(memory != NULL))
		return 0;
	set_settings(mxcsr, 0x037f);
	for (i = 0; i < 20; i++) {
		unsigned long long sum;

		dc_fpu_begin(__func__, __LINE__);
		sum = amd_clocks(memory);
		if (i % 5 == 0)
			usleep_range(100, 300);
		dc_fpu_end(__func__, __LINE__);
		if (sum != expected || !settings_are(mxcsr, 0x037f))
			atomic_inc(&sWrong);
		cond_resched();
	}
	set_settings(0x1f80, 0x037f);
	kvfree(memory);
	return 0;
}


/*	Without the pair the way of rounding is that of the program, and AMD's code
	comes to something else. So the test above would see it. */
static void
check_rounding_matters(void)
{
	void* memory = kvzalloc(amd_clocks_size(), GFP_KERNEL);
	unsigned long long sum;

	if (!HOLDS(memory != NULL))
		return;
	set_settings(0x3f80, 0x037f);
	sum = amd_clocks(memory);
	set_settings(0x1f80, 0x037f);
	CHECK(sum != host_clocks());

	lx_haiku_stack_fill();
	CHECK(amd_clocks(memory) == host_clocks());
#ifdef TEST_IN_KERNEL
	/* docs/design/gpu-linux-core/KERNEL-FLOAT.md asks that 4 KiB stay free */
	const unsigned long untouched = lx_haiku_stack_untouched();
	pr_info("%lu bytes of the stack left\n", untouched);
	CHECK(untouched >= 4096);
#endif
	pr_info("AMD's code: %u kHz for the screens\n", amd_clocks_khz(memory));
	CHECK(amd_clocks_khz(memory) > 100000 && amd_clocks_khz(memory) < 1300000);
	kvfree(memory);
}
#endif


/*	Runs in a system call of a program that has these settings, and that looks at
	them again when it is back (run.cpp). It would get a signal for 1 / 0; the
	kernel would stop. */
static void
calculate_for_program(void)
{
	volatile float zero = 0;
	volatile float result;
	int i;

#ifndef TEST_IN_KERNEL
	set_settings(TEST_PROGRAM_MXCSR, TEST_PROGRAM_CONTROL);
#endif
	CHECK(settings_are(TEST_PROGRAM_MXCSR, TEST_PROGRAM_CONTROL));
	for (i = 0; i < 20; i++) {
		dc_fpu_begin(__func__, __LINE__);
		result = 1.0f / zero;
		usleep_range(100, 300);
		result = result + 1.0f / 3;
		dc_fpu_end(__func__, __LINE__);
		CHECK(settings_are(TEST_PROGRAM_MXCSR, TEST_PROGRAM_CONTROL));
	}
#ifndef TEST_IN_KERNEL
	set_settings(0x1f80, 0x037f);
#endif
}


void
test_calculating(void)
{
	atomic_set(&sMoved, 0);
	atomic_set(&sWrong, 0);
	run_threads(THREADS, calculate_in_turns);
	CHECK(atomic_read(&sWrong) == 0);
	pr_info("%d times on another processor halfway\n", atomic_read(&sMoved));

	host_expect_warnings(2);
	dc_assert_fp_enabled();
	dc_fpu_end(__func__, __LINE__);
	CHECK(!dc_is_fp_enabled());
	host_expect_warnings(0);

	host_in_program(calculate_for_program);
#ifdef R5_WITH_LINUX
	check_rounding_matters();
	run_threads(THREADS, calculate_clocks);
	CHECK(atomic_read(&sWrong) == 0);
#endif
}
