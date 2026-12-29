/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a driver asks of the processors; see r5_machine.h.
 */


#include <r5_linux.h>
#include <r5_layer_haiku.h>


/* what a program starts with: all errors masked, round to nearest */
#define MXCSR_START	0x1f80
#define X87_START	0x037f

/* set by lx_machine_init(), before any other thread asks */
struct cpuinfo_x86 boot_cpu_data = { .x86 = 6, .x86_clflush_size = 64 };

static bool sHasFlushOpt;
static DEFINE_MUTEX(sStopLock);


/* #pragma mark - what they can do */


/* false when the processor does not have this leaf */
static bool
cpuid(u32 leaf, u32 words[4])
{
	u32 highest, b, c, d;

	asm volatile("cpuid" : "=a" (highest), "=b" (b), "=c" (c), "=d" (d)
		: "a" (0), "c" (0));
	if (leaf > highest)
		return false;
	asm volatile("cpuid" : "=a" (words[0]), "=b" (words[1]), "=c" (words[2]),
		"=d" (words[3]) : "a" (leaf), "c" (0));
	return true;
}


bool
lx_cpu_has(unsigned int feature)
{
	u32 words[4];

	return cpuid(feature >> 8, words)
		&& (words[feature >> 5 & 3] >> (feature & 31) & 1) != 0;
}


void
lx_machine_init(void)
{
	u32 words[4];

	if (cpuid(1, words)) {
		u32 family = words[0] >> 8 & 0xf;

		/* 15 says that there is a second part (Intel's manual, CPUID leaf 1) */
		if (family == 15)
			family += words[0] >> 20 & 0xff;
		boot_cpu_data.x86 = family;
		if ((words[1] >> 8 & 0xff) != 0)
			boot_cpu_data.x86_clflush_size = (words[1] >> 8 & 0xff) * 8;
	}
	sHasFlushOpt = lx_cpu_has(X86_FEATURE_CLFLUSHOPT);
}


const struct x86_cpu_id*
x86_match_cpu(const struct x86_cpu_id* list)
{
	u32 words[4];
	u32 model;

	/* "Genu", "ineI", "ntel" */
	if (!cpuid(0, words) || words[1] != 0x756e6547 || words[3] != 0x49656e69
		|| words[2] != 0x6c65746e || !cpuid(1, words)
		|| (words[0] >> 8 & 0xf) != 6)
		return NULL;
	model = (words[0] >> 4 & 0xf) | (words[0] >> 12 & 0xf0);
	for (; list->model != 0; list++) {
		if (list->model == model)
			return list;
	}
	return NULL;
}


/*	Reads both clocks as close together as it can: of a few tries the one that
	took the shortest, because this thread can lose its processor in between. */
static void
read_clocks(u64* _ticks, u64* _time)
{
	u64 shortest = U64_MAX;
	int i;

	for (i = 0; i < 8; i++) {
		u32 low, high;
		u64 before = ktime_get(), after;

		asm volatile("rdtsc" : "=a" (low), "=d" (high));
		after = ktime_get();
		if (after - before < shortest) {
			shortest = after - before;
			*_ticks = (u64)high << 32 | low;
			*_time = before + (after - before) / 2;
		}
	}
}


unsigned int
lx_tsc_khz(void)
{
	static unsigned int sKHz;
	unsigned int result = READ_ONCE(sKHz);

	if (result == 0) {
		u64 ticks = 0, time = 0, laterTicks = 0, laterTime = 0;

		read_clocks(&ticks, &time);
		usleep_range(5000, 6000);
		read_clocks(&laterTicks, &laterTime);
		result = (laterTicks - ticks) * NSEC_PER_MSEC / (laterTime - time);
		WRITE_ONCE(sKHz, result);
	}
	return result;
}


void
clflushopt(volatile void* address)
{
	if (sHasFlushOpt) {
		asm volatile("clflushopt %0" : "+m" (*(volatile char*)address));
	} else
		clflush(address);
}


/* #pragma mark - which one, and all of them */


int
smp_processor_id(void)
{
	return lx_haiku_cpu();
}


void
lx_on_each_cpu(void (*function)(void*), void* data)
{
	might_sleep();
	lx_haiku_on_each_cpu(function, data);
}


void
wbinvd_on_all_cpus(void)
{
	might_sleep();
	lx_haiku_flush_caches();
}


int
stop_machine(int (*function)(void*), void* data, const void* processors)
{
	int result;

	pr_warn_once("stop_machine() does not stop the other processors\n");
	mutex_lock(&sStopLock);
	result = function(data);
	mutex_unlock(&sStopLock);
	return result;
}


/* #pragma mark - calculating */


void
kernel_fpu_begin(void)
{
	struct task_struct* task = current;
	const u32 mxcsr = MXCSR_START;
	const u16 control = X87_START;

	WARN_ON(task->lx_fpu_used);
	task->lx_fpu_used = true;
	asm volatile("stmxcsr %0" : "=m" (task->lx_mxcsr));
	asm volatile("fnstcw %0" : "=m" (task->lx_x87_control));
	/* a program may have left the x87 with an error that waits, or with MMX */
	asm volatile("fninit");
	asm volatile("fldcw %0" : : "m" (control));
	asm volatile("ldmxcsr %0" : : "m" (mxcsr));
}


void
kernel_fpu_end(void)
{
	struct task_struct* task = current;

	WARN_ON(!task->lx_fpu_used);
	asm volatile("fninit");
	asm volatile("fldcw %0" : : "m" (task->lx_x87_control));
	asm volatile("ldmxcsr %0" : : "m" (task->lx_mxcsr));
	task->lx_fpu_used = false;
}
