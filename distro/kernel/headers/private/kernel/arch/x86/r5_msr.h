/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * MSR access that survives a refused MSR (issue #5259).
 *
 * A CPU can report a feature in CPUID and still refuse its MSR with a #GP:
 * the HWP registers before HWP is enabled, a register the firmware locked,
 * or a hypervisor that does not emulate it. Linux never panics on that:
 * every rdmsr and wrmsr has an exception-table entry
 * (arch/x86/include/asm/msr.h, __rdmsr() and native_read_msr_safe(); the
 * handler is ex_handler_msr() in arch/x86/mm/extable.c), and the drivers
 * that probe optional MSRs use the _safe variants (amd-pstate.c
 * msr_init_perf(), intel_pstate.c hwp_check_dec()). These calls are the R5
 * equivalent: they return B_OK, or B_ERROR when the CPU refused the MSR,
 * and a refused read gives 0.
 *
 * They use the current thread's fault handler, like user_memcpy(), so they
 * need a thread: from main2() on, in a module, in a syscall, and in a
 * call_all_cpus() function (interrupts are off there, so the interrupted
 * thread's handler is saved and put back without a race). Before the
 * threads exist, in early per-CPU init, there is no thread and they return
 * B_NO_INIT without touching the MSR.
 */
#ifndef _KERNEL_ARCH_X86_R5_MSR_H
#define _KERNEL_ARCH_X86_R5_MSR_H


#include <OS.h>

#include <cpu.h>
#include <thread.h>


#ifdef __x86_64__

extern "C" {

status_t _x86_read_msr_safe(uint32 msr, uint64* value,
	void (**faultHandler)(void));
status_t _x86_write_msr_safe(uint32 msr, uint64 value,
	void (**faultHandler)(void));

}


static inline status_t
x86_read_msr_safe(uint32 msr, uint64* value)
{
	*value = 0;
	Thread* thread = thread_get_current_thread();
	if (thread == NULL)
		return B_NO_INIT;
	return _x86_read_msr_safe(msr, value, &thread->fault_handler);
}


static inline status_t
x86_write_msr_safe(uint32 msr, uint64 value)
{
	Thread* thread = thread_get_current_thread();
	if (thread == NULL)
		return B_NO_INIT;
	return _x86_write_msr_safe(msr, value, &thread->fault_handler);
}

#else

// 32-bit x86 is not an R5 target (AGENTS.md, "Architectures"); this only
// keeps that tree building. The access is the plain one there.
static inline status_t
x86_read_msr_safe(uint32 msr, uint64* value)
{
	*value = x86_read_msr(msr);
	return B_OK;
}


static inline status_t
x86_write_msr_safe(uint32 msr, uint64 value)
{
	x86_write_msr(msr, value);
	return B_OK;
}

#endif


#endif	// _KERNEL_ARCH_X86_R5_MSR_H
