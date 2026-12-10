/*
 * Copyright 2014, Paweł Dziepak, pdziepak@quarnos.org.
 * Distributed under the terms of the MIT License.
 */


#include <OS.h>

#include <stdint.h>

#include <x86gprintrin.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifdef _KERNEL_MODE
#	include <arch/x86/arch_altcodepatch.h>
#endif
// SPDX-SnippetEnd


static uint64_t cv_factor;
static uint64_t cv_factor_nsec;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// R5: the TSC value system_time() counts from. 0 when the kernel reset the
// TSCs at boot; the firmware's TSC at kernel start when the kernel kept them
// because they were already in sync. The kernel and libroot use the same
// value (the commpage's system_time_tsc_base).
static uint64_t cv_base;


static inline uint64_t
tsc_since_base(uint64_t tsc)
{
	// Never below the base: a read right at boot on a CPU a few cycles
	// behind gives 0, not a value near 2^64.
	return tsc > cv_base ? tsc - cv_base : 0;
}


// R5: the four readers count from cv_base (tsc_since_base()). The kernel does
// not use them (kernel_read_tsc()).
#ifndef _KERNEL_MODE
// SPDX-SnippetEnd
static int64_t
__system_time_lfence()
{
	__builtin_ia32_lfence();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	__uint128_t time = static_cast<__uint128_t>(tsc_since_base(__rdtsc()))
		* cv_factor;
	// SPDX-SnippetEnd
	return time >> 64;
}


static int64_t
__system_time_rdtscp()
{
	uint32_t aux;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	__uint128_t time
		= static_cast<__uint128_t>(tsc_since_base(__rdtscp(&aux))) * cv_factor;
	// SPDX-SnippetEnd
	return time >> 64;
}


static int64_t
__system_time_nsecs_lfence()
{
	__builtin_ia32_lfence();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	__uint128_t t = static_cast<__uint128_t>(tsc_since_base(__rdtsc()))
		* cv_factor_nsec;
	// SPDX-SnippetEnd
	return t >> 32;
}


static int64_t
__system_time_nsecs_rdtscp()
{
	uint32_t aux;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	__uint128_t t = static_cast<__uint128_t>(tsc_since_base(__rdtscp(&aux)))
		* cv_factor_nsec;
	// SPDX-SnippetEnd
	return t >> 32;
}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#endif	// !_KERNEL_MODE




#ifdef _KERNEL_MODE
/*!	R5: the kernel calls system_time() on every entry and exit. There it reads
	the TSC directly, without the function pointer: "lfence; rdtsc" by
	default, patched to "rdtscp" by arch_cpu_init_post_vm() when the CPU has
	it (ALTCODEPATCH_TAG_RDTSCP). Both are valid at any time, so a call
	before the patch is still right. User space keeps the pointer below.
*/
static inline uint64_t
kernel_read_tsc()
{
	uint32_t low, high;
	asm volatile(CODEPATCH_START
		".byte 0x0f, 0xae, 0xe8, 0x0f, 0x31\n"	// lfence; rdtsc
		CODEPATCH_END(ALTCODEPATCH_TAG_RDTSCP)
		: "=a" (low), "=d" (high) : : "rcx", "memory");
	return (static_cast<uint64_t>(high) << 32) | low;
}
#else
// SPDX-SnippetEnd
static int64_t (*sSystemTime)(void) = __system_time_lfence;
static int64_t (*sSystemTimeNsecs)(void) = __system_time_nsecs_lfence;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#endif
// SPDX-SnippetEnd


// from kernel/arch/x86/arch_cpu.h
#define IA32_FEATURE_AMD_EXT_RDTSCP		(1 << 27) // rdtscp instruction


extern "C" void
__x86_setup_system_time(uint64_t cv, uint64_t cv_nsec)
{
	cv_factor = cv;
	cv_factor_nsec = cv_nsec;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifdef _KERNEL_MODE
	// R5: the kernel chooses rdtscp by code patch (kernel_read_tsc()).
	return;
#else
// SPDX-SnippetEnd
	cpuid_info cpuInfo;
	get_cpuid(&cpuInfo, 0x80000000, 0);
	if (cpuInfo.eax_0.max_eax >= 0x80000001) {
		get_cpuid(&cpuInfo, 0x80000001, 0);
		if ((cpuInfo.regs.edx & IA32_FEATURE_AMD_EXT_RDTSCP)!= 0) {
			sSystemTime = __system_time_rdtscp;
			sSystemTimeNsecs = __system_time_nsecs_rdtscp;
		}
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#endif
}


/*!	R5: set once, before __x86_setup_system_time(): by the kernel from
	x86_init_tsc(), by libroot from the commpage (__arch_init_time()). Not
	exported from libroot.so.
*/
extern "C" __attribute__((visibility("hidden"))) void
__x86_setup_system_time_base(uint64_t base)
{
	cv_base = base;
}
// SPDX-SnippetEnd


extern "C" int64_t
system_time()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifdef _KERNEL_MODE
	__uint128_t time = static_cast<__uint128_t>(
		tsc_since_base(kernel_read_tsc())) * cv_factor;
	return time >> 64;
#else
// SPDX-SnippetEnd
	return sSystemTime();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#endif
// SPDX-SnippetEnd
}



extern "C" int64_t
system_time_nsecs()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifdef _KERNEL_MODE
	__uint128_t t = static_cast<__uint128_t>(
		tsc_since_base(kernel_read_tsc())) * cv_factor_nsec;
	return t >> 32;
#else
// SPDX-SnippetEnd
	return sSystemTimeNsecs();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#endif
// SPDX-SnippetEnd
}
