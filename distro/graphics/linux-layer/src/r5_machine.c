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

struct lx_haiku_cpu_info lx_cpu_info;

static DEFINE_MUTEX(sStopLock);


/* #pragma mark - what they can do */


void
lx_machine_init(void)
{
	lx_haiku_cpu_info(&lx_cpu_info);
	boot_cpu_data.x86 = lx_cpu_info.family;
	if (lx_cpu_info.flush_line != 0)
		boot_cpu_data.x86_clflush_size = lx_cpu_info.flush_line;
}


const struct x86_cpu_id*
x86_match_cpu(const struct x86_cpu_id* list)
{
	if (!lx_cpu_info.intel || lx_cpu_info.family != 6)
		return NULL;
	for (; list->model != 0; list++) {
		if (list->model == lx_cpu_info.model)
			return list;
	}
	return NULL;
}


void
clflushopt(volatile void* address)
{
	if (lx_cpu_has(X86_FEATURE_CLFLUSHOPT)) {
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
