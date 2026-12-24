/*
** Copyright 2001-2002, Travis Geiselbrecht. All rights reserved.
** Distributed under the terms of the NewOS License.
*/
#ifndef KERNEL_ARCH_x86_KERNEL_ARGS_H
#define KERNEL_ARCH_x86_KERNEL_ARGS_H

#ifndef KERNEL_BOOT_KERNEL_ARGS_H
#	error This file is included from <boot/kernel_args.h> only
#endif


#include <util/FixedWidthPointer.h>


#define MAX_BOOT_PTABLES 16

#define _PACKED __attribute__((packed))

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#define R5_SLEEP_LOW_PAGES	5
// SPDX-SnippetEnd

// kernel args
typedef struct {
	// architecture specific
	uint32	_unused1; // previously: system_time_cv_factor
	uint64	_unused2; // previously: cpu_clock_speed
	uint32	phys_pgdir;
	uint64	vir_pgdir;
	uint32	num_pgtables;
	uint32	pgtables[MAX_BOOT_PTABLES];
	uint64	virtual_end;
	uint64	page_hole;
	// smp stuff
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The physical address of R5_SLEEP_LOW_PAGES pages below 640 KB that
	// nothing else uses, for the way back from S3 (r5_suspend.cpp). 0 when the
	// loader found none. Before R5: _unused, and always 0.
	uint32	sleep_low_pages;
	// SPDX-SnippetEnd
	uint32	apic_phys;
	FixedWidthPointer<void> apic;
	uint32	ioapic_phys;
	uint32	cpu_apic_id[SMP_MAX_CPUS];
	uint32	cpu_apic_version[SMP_MAX_CPUS];
	// hpet stuff
	uint32	hpet_phys;
	FixedWidthPointer<void> hpet;
	FixedWidthPointer<void> acpi_root;
} _PACKED arch_kernel_args;


#endif	/* KERNEL_ARCH_x86_KERNEL_ARGS_H */
