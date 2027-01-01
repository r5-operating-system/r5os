/*
 * Copyright 2025-2026, Haiku, Inc. All rights reserved.
 * Copyright 2008, Dustin Howett, dustin.howett@gmail.com. All rights reserved.
 * Copyright 2002-2010, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Copyright 2001-2002, Travis Geiselbrecht. All rights reserved.
 * Distributed under the terms of the NewOS License.
 */

#include <timer.h>
#include <arch/x86/timer.h>

#include <interrupts.h>
#include <arch/x86/apic.h>
#include <arch/x86/arch_system_info.h>

#include <arch/cpu.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <cpu.h>
// SPDX-SnippetEnd

#include "apic_timer.h"


//#define TRACE_APIC
#ifdef TRACE_APIC
#	define TRACE(x...) dprintf("apic: " x)
#else
#	define TRACE(x...) ;
#endif


static uint32 sApicTicsPerSec = 0;
static uint32 sApicTimerConfigBase = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool sUseTscDeadline = false;
static uint64 sTimerFreq = 0;
static uint64 sTimerTicksPerUs = 0;
static uint64 sTimerFracScale = 0;
static const uint64 kMaxFastTimeoutUs = 18446744073709ULL; // floor(2^64 / 10^6)


static void
init_timer_scale(uint64 freq)
{
	sTimerFreq = freq;
	sTimerTicksPerUs = freq / 1000000ULL;
	uint64 rem = freq % 1000000ULL;
	// ceil(rem * 2^64 / 1000000): exact to the tick for timeout <= 2^64 / 10^6 us.
	sTimerFracScale = (uint64)((((__uint128_t)rem << 64) + 999999ULL)
		/ 1000000ULL);
}


static inline uint64
timeout_to_ticks(uint64 relativeTimeout)
{
	if (__builtin_expect(relativeTimeout <= kMaxFastTimeoutUs, 1)) {
		return relativeTimeout * sTimerTicksPerUs
			+ (uint64)(((__uint128_t)relativeTimeout * sTimerFracScale) >> 64);
	}
	uint64 secs = relativeTimeout / 1000000ULL;
	uint64 remUs = relativeTimeout % 1000000ULL;
	return secs * sTimerFreq + (remUs * sTimerFreq) / 1000000ULL;
}

#ifndef IA32_FEATURE_EXT_TSC_DEADLINE
#define IA32_FEATURE_EXT_TSC_DEADLINE (1 << 24)
#endif
#ifndef IA32_MSR_TSC_DEADLINE
#define IA32_MSR_TSC_DEADLINE 0x000006e0
#endif
#ifndef APIC_LVT_TIMER_TSC_DEADLINE
#define APIC_LVT_TIMER_TSC_DEADLINE (2 << 17)
#endif

static inline uint64
read_tsc()
{
	uint32 lo, hi;
	__asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
	return ((uint64)hi << 32) | lo;
}


static bool
tsc_deadline_has_errata()
{
	if (x86_check_feature(IA32_FEATURE_EXT_HYPERVISOR, FEATURE_EXT))
		return false;

	cpu_ent* cpu = get_cpu_struct();
	if (cpu->arch.vendor != VENDOR_INTEL || cpu->arch.family != 6)
		return false;

	uint32 model = (cpu->arch.extended_model << 4) | cpu->arch.model;
	switch (model) {
		case 0x3A: case 0x3E: // Ivy Bridge
		case 0x3C: case 0x3F: case 0x45: case 0x46: // Haswell
		case 0x3D: case 0x47: case 0x4F: case 0x56: // Broadwell
		case 0x4E: case 0x55: case 0x5E: // Skylake
			return true;
		case 0x8E: case 0x9E: // Kaby Lake / Whiskey Lake / Comet Lake-U
			// Linux arch/x86/kernel/apic/apic.c deadline_match[]: 0x52
			return cpu->arch.patch_level < 0x52;
		default:
			return false;
	}
}
// SPDX-SnippetEnd


static int
apic_timer_get_priority()
{
	return 3;
}


static int32
apic_timer_interrupt(void *data)
{
	return timer_interrupt();
}


static status_t
apic_timer_set_hardware_timer(bigtime_t relativeTimeout)
{
	if (relativeTimeout < 1)
		relativeTimeout = 1;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (sUseTscDeadline) {
		uint64 ticks = timeout_to_ticks((uint64)relativeTimeout);
		if (ticks == 0)
			ticks = 1;
		uint64 deadline = read_tsc() + ticks;
		if (deadline == 0)
			deadline = 1;
		// Serialize RDTSC/stores before the non-serializing WRMSR to IA32_MSR_TSC_DEADLINE.
		asm volatile("mfence; lfence" ::: "memory");
		x86_write_msr(IA32_MSR_TSC_DEADLINE, deadline);
		return B_OK;
	}

	uint64 ticks;
	if (__builtin_expect((uint64)relativeTimeout <= kMaxFastTimeoutUs, 1)) {
		ticks = timeout_to_ticks((uint64)relativeTimeout);
	} else {
		uint64 secs = (uint64)relativeTimeout / 1000000ULL;
		uint64 remUs = (uint64)relativeTimeout % 1000000ULL;
		__uint128_t total = (__uint128_t)secs * sTimerFreq
			+ (remUs * sTimerFreq) / 1000000ULL;
		ticks = total > UINT32_MAX ? UINT32_MAX : (uint64)total;
	}
	if (ticks == 0)
		ticks = 1;
	// SPDX-SnippetEnd
	if (ticks > UINT32_MAX)
		ticks = UINT32_MAX;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	apic_set_lvt_initial_timer_count((uint32)ticks);
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
apic_timer_clear_hardware_timer()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (sUseTscDeadline) {
		x86_write_msr(IA32_MSR_TSC_DEADLINE, 0);
		return B_OK;
	}
	// SPDX-SnippetEnd

	apic_set_lvt_initial_timer_count(0);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
extern "C" bool
r5_apic_timer_uses_tsc_deadline(void)
{
	return sUseTscDeadline;
}
// SPDX-SnippetEnd


//	#pragma mark - initialization


static uint32
calculate_apic_timer_conversion_factor()
{
	// setup the timer
	uint32 config = APIC_LVT_MASKED;
		// timer masked, vector 0
	apic_set_lvt_timer(config);

	apic_set_lvt_timer_divide_config(APIC_TIMER_DIVIDE_CONFIG_1);
		// divide clock by one

	apic_set_lvt_initial_timer_count(UINT32_MAX); // start the counter

	// Use CPUID as a fence (same as in TSC calibration).
	asm volatile ("cpuid" : : : "eax", "ebx", "ecx", "edx");
	int64 t1 = system_time_nsecs();
	uint32 startCount = apic_lvt_current_timer_count();

	spin(5000);

	asm volatile ("cpuid" : : : "eax", "ebx", "ecx", "edx");
	int64 t2 = system_time_nsecs();
	uint32 endCount = apic_lvt_current_timer_count();

	uint32 count = startCount - endCount;

	uint32 factor
		= (uint32)(((double(1) * 1000 * 1000 * 1000) / (t2 - t1)) * count);

	dprintf("APIC timer frequency: %d\n", factor);

	return factor;
}


static uint32
determine_apic_timer_conversion_factor()
{
	if (x86_check_feature(IA32_FEATURE_EXT_HYPERVISOR, FEATURE_EXT)) {
		cpuid_info info;
		get_current_cpuid(&info, 0x40000000, 0);
		const uint32 maxVMM = info.regs.eax;
		if (maxVMM >= 0x40000010) {
			get_current_cpuid(&info, 0x40000010, 0);

			uint32 freq = info.regs.ebx * 1000;
			dprintf("APIC timer frequency (from hypervisor CPUID leaf): %d\n", freq);
			return freq;
		}
	}

	return calculate_apic_timer_conversion_factor();
}


static status_t
apic_timer_init(struct kernel_args *args)
{
	if (!apic_available())
		return B_ERROR;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	sUseTscDeadline = x86_check_feature(IA32_FEATURE_EXT_TSC_DEADLINE, FEATURE_EXT)
		&& gCPUClockSpeed > 0 && !tsc_deadline_has_errata();
	if (!sUseTscDeadline)
	// SPDX-SnippetEnd
		sApicTicsPerSec = determine_apic_timer_conversion_factor();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	init_timer_scale(sUseTscDeadline ? gCPUClockSpeed : sApicTicsPerSec);
	// SPDX-SnippetEnd

	reserve_io_interrupt_vectors(1, 0xfb - ARCH_INTERRUPT_BASE,
		INTERRUPT_TYPE_LOCAL_IRQ);
	install_io_interrupt_handler(0xfb - ARCH_INTERRUPT_BASE,
		&apic_timer_interrupt, NULL, B_NO_LOCK_VECTOR);

	sApicTimerConfigBase = 0xfb; // one-shot mode, vector 0xfb
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (sUseTscDeadline)
		sApicTimerConfigBase |= APIC_LVT_TIMER_TSC_DEADLINE;

	dprintf("APIC timer: using %s mode (ucode 0x%" B_PRIx32 ")\n",
		sUseTscDeadline ? "TSC-deadline" : "one-shot count",
		get_cpu_struct()->arch.patch_level);
	// SPDX-SnippetEnd

	apic_timer_per_cpu_init(args, 0);
		// will be called on non-boot CPUs by apic_per_cpu_init()

	return B_OK;
}


status_t
apic_timer_per_cpu_init(struct kernel_args *args, int32 cpu)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	apic_set_lvt_timer(sApicTimerConfigBase);
	if (sUseTscDeadline) {
		x86_write_msr(IA32_MSR_TSC_DEADLINE, 0);
	} else {
	// SPDX-SnippetEnd
		apic_set_lvt_initial_timer_count(0);
		apic_set_lvt_timer_divide_config(APIC_TIMER_DIVIDE_CONFIG_1);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	}
	// SPDX-SnippetEnd
	return B_OK;
}


struct timer_info gAPICTimer = {
	"APIC",
	&apic_timer_get_priority,
	&apic_timer_set_hardware_timer,
	&apic_timer_clear_hardware_timer,
	&apic_timer_init
};
