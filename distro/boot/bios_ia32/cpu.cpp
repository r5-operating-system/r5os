/*
 * Copyright 2009, Ingo Weinhold, ingo_weinhold@gmx.de.
 * Copyright 2004-2005, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include <OS.h>

#include <boot/arch/x86/arch_cpu.h>
#include <boot/kernel_args.h>
#include <boot/platform.h>
#include <boot/stage2.h>
#include <boot/stdio.h>

#include <arch/x86/arch_cpu.h>
#include <arch_kernel.h>
#include <arch_system_info.h>

#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <boot/r5_acpi_nvs.h>


extern r5_acpi_nvs_args gR5ACPINVS;
	// mmu.cpp
// SPDX-SnippetEnd


//#define TRACE_CPU
#ifdef TRACE_CPU
#	define TRACE(x) dprintf x
#else
#	define TRACE(x) ;
#endif


#define CPUID_EFLAGS	(1UL << 21)
#define RDTSC_FEATURE	(1UL << 4)


static status_t
check_cpu_features()
{
	// check the eflags register to see if the cpuid instruction exists
	if ((get_eflags() & CPUID_EFLAGS) == 0) {
		// it's not set yet, but maybe we can set it manually
		set_eflags(get_eflags() | CPUID_EFLAGS);
		if ((get_eflags() & CPUID_EFLAGS) == 0)
			return B_ERROR;
	}

	cpuid_info info;
	if (get_current_cpuid(&info, 1, 0) != B_OK)
		return B_ERROR;

	if ((info.eax_1.features & RDTSC_FEATURE) == 0) {
		// we currently require RDTSC
		return B_ERROR;
	}

	return B_OK;
}


//	#pragma mark -


void
cpu_init()
{
	if (check_cpu_features() != B_OK)
		panic("You need a Pentium or higher in order to boot!\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The BIOS loader is 32-bit and starts the 64-bit kernel. The check lives
	// in the shared arch_cpu.cpp, which this platform does not call on its own.
	if (boot_arch_cpu_init() != B_OK) {
		while (true) {
		}
	}
	// SPDX-SnippetEnd

	gKernelArgs.num_cpus = 1;
		// this will eventually be corrected later on
}


void
platform_load_ucode(BootVolume& volume)
{
	arch_ucode_load(volume);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// for the way back from S3 (docs/POWER.md, section 6)
	if (gR5ACPINVS.magic == R5_ACPI_NVS_MAGIC) {
		gBootParams.SetData(R5_ACPI_NVS_DATA_KEY, B_RAW_TYPE, &gR5ACPINVS,
			sizeof(gR5ACPINVS));
	}
	// SPDX-SnippetEnd
}
