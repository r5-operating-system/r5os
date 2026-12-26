/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The parts of S0ix that belong to one vendor (r5_s0ix_vendor.cpp). Each is
 * used where its hardware is; without it, and after it failed, the generic
 * path of r5_s2idle.cpp goes on alone. Only the thread of the sleep calls this.
 */
#ifndef _KERNEL_ARCH_X86_R5_S0IX_VENDOR_H
#define _KERNEL_ARCH_X86_R5_S0IX_VENDOR_H


#include <ACPI.h>

#include <r5_sleep_idle.h>


void r5_s0ix_vendor_init(acpi_module_info* acpi);
	// Finds the hardware. Only the first call does something. Before the
	// devices sleep.
void r5_s0ix_vendor_enter(uint32 wakeAfter, void (*event)());
	// The last thing before the processors rest. event: called by an interrupt
	// handler when something happened.
bigtime_t r5_s0ix_vendor_after_event();
	// The processors run again. How long they have to go on before they may
	// rest again.
void r5_s0ix_vendor_leave(bigtime_t slept, r5_sleep_depth& depth);
	// slept: by the hardware clock
void r5_s0ix_check_devices(acpi_module_info* acpi,
	const acpi_object_type* list, r5_sleep_depth& depth);
	// Compares the firmware's list of devices (function 1 of the LPS0 device)
	// with the states they are in, and adds those that are too awake.


#endif	/* _KERNEL_ARCH_X86_R5_S0IX_VENDOR_H */
