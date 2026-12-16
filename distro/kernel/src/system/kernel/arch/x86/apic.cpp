/*
 * Copyright 2010, Michael Lotz, mmlr@mlotz.ch. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Copyright 2002-2005, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Copyright 2001-2002, Travis Geiselbrecht. All rights reserved.
 * Distributed under the terms of the NewOS License.
 */

#include <arch/x86/apic.h>
#include <arch/x86/msi.h>

#include <debug.h>
#include <kernel/cpu.h>
#include <safemode.h>
#include <vm/vm.h>
#include <util/AutoLock.h>

#include "timers/apic_timer.h"


//#define TRACE_APIC
#ifdef TRACE_APIC
#	define TRACE(x...) dprintf(x)
#else
#	define TRACE(x...) ;
#endif


static void *sLocalAPIC = NULL;
static bool sX2APIC = false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The thermal LVT as the firmware left it on the boot CPU (#5614; Linux:
// lvtthmr_init in drivers/thermal/intel/therm_throt.c)
static uint32 sLVTThermalBoot;
// IA32_MISC_ENABLE bit 3: automatic thermal control (TM1)
static const uint32 kMSRMiscEnable = 0x1a0;
static const uint64 kMiscEnableTM1 = 1ULL << 3;
// bits 10:8 of an LVT entry, the delivery mode
static const uint32 kLVTDeliveryModeMask = 0x700;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A WRMSR to the x2APIC registers is not serializing on Intel: the ICR
// write can pass earlier stores, so the target CPU may take the
// interrupt before the message it is about is visible. Linux puts
// "mfence; lfence" before it (weak_wrmsr_fence(), on CPUs with
// X86_FEATURE_APIC_MSRS_FENCE: not on AMD and Hygon).
static bool sX2APICFence = false;
// SPDX-SnippetEnd


bool
apic_available()
{
	return sLocalAPIC != NULL || sX2APIC;
}


bool
x2apic_available()
{
	return sX2APIC;
}


static uint32
apic_read(uint32 offset)
{
	return *(volatile uint32 *)((char *)sLocalAPIC + offset);
}


static void
apic_write(uint32 offset, uint32 data)
{
	*(volatile uint32 *)((char *)sLocalAPIC + offset) = data;
}


uint32
apic_local_id()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_ID);
	else
		return (apic_read(APIC_ID) & 0xffffffff) >> 24;
}


uint32
apic_version()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_VERSION);
	else
		return apic_read(APIC_VERSION);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static uint32
apic_lvt_thermal()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_LVT_THERMAL_SENSOR);
	else
		return apic_read(APIC_LVT_THERMAL_SENSOR);
}


static void
apic_set_lvt_thermal(uint32 config)
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_LVT_THERMAL_SENSOR, config);
	else
		apic_write(APIC_LVT_THERMAL_SENSOR, config);
}


/*!	The thermal LVT and TM1, as intel_init_thermal() in Linux leaves them
	(drivers/thermal/intel/therm_throt.c), issue #5614.
	An application processor comes out of INIT with its thermal LVT masked.
	When the firmware routes the boot CPU's thermal interrupt to SMI, every
	CPU gets that value back, so the firmware's own thermal handling sees
	all cores. When it is an SMI and TM1 is on, the firmware handles it and
	there is nothing more to do.
	Otherwise the entry stays masked. Linux writes its thermal vector masked
	here and unmasks it when its handler is ready; R5 has no thermal
	interrupt handler (the HWP notification interrupt stays off too,
	intel_pstates.cpp), so masked is the state Linux has without one. The
	interrupt thresholds in IA32_THERM_INTERRUPT are left as they are, for
	the same reason.
	TM1, the processor's own throttling when it is too hot, is turned on.
*/
static void
apic_thermal_per_cpu_init(int32 cpu)
{
	if (gCPU[cpu].arch.vendor != VENDOR_INTEL
		|| x86_check_feature(IA32_FEATURE_EXT_HYPERVISOR, FEATURE_EXT)
		|| !x86_check_feature(IA32_FEATURE_ACPI, FEATURE_COMMON)
		|| !x86_check_feature(IA32_FEATURE_TM, FEATURE_COMMON)) {
		return;
	}
	// the thermal LVT is entry 5 (lapic_get_maxlvt() >= 5)
	if (((apic_version() >> 16) & 0xff) < 5)
		return;

	if (cpu == 0)
		sLVTThermalBoot = apic_lvt_thermal();
	uint32 boot = sLVTThermalBoot;

	if ((boot & kLVTDeliveryModeMask) != APIC_DELIVERY_MODE_FIXED)
		apic_set_lvt_thermal(boot);

	uint64 miscEnable = x86_read_msr(kMSRMiscEnable);
	bool smi = (boot & APIC_DELIVERY_MODE_SMI) != 0;
	if ((miscEnable & kMiscEnableTM1) != 0 && smi) {
		if (cpu == 0) {
			dprintf("R5 thermal: LVT 0x%08" B_PRIx32 " handled by SMI, "
				"TM1 on\n", boot);
		}
		return;
	}

	apic_set_lvt_thermal((apic_lvt_thermal() & 0xff)
		| APIC_DELIVERY_MODE_FIXED | APIC_LVT_MASKED);
	if ((miscEnable & kMiscEnableTM1) == 0)
		x86_write_msr(kMSRMiscEnable, miscEnable | kMiscEnableTM1);

	if (cpu == 0) {
		dprintf("R5 thermal: LVT 0x%08" B_PRIx32 " now 0x%08" B_PRIx32
			" (masked, no handler), TM1 %s\n", boot, apic_lvt_thermal(),
			(miscEnable & kMiscEnableTM1) != 0 ? "was on" : "turned on");
	}
}
// SPDX-SnippetEnd


uint32
apic_task_priority()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_TASK_PRIORITY);
	else
		return apic_read(APIC_TASK_PRIORITY);
}


void
apic_set_task_priority(uint32 config)
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_TASK_PRIORITY, config);
	else
		apic_write(APIC_TASK_PRIORITY, config);
}


void
apic_end_of_interrupt()
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_EOI, 0);
	else
		apic_write(APIC_EOI, 0);
}


uint32
apic_logical_apic_id()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_LOGICAL_DEST);
	else
		return apic_read(APIC_LOGICAL_DEST);
}


void
apic_disable_local_ints()
{
	// just clear them out completely
	if (sX2APIC) {
		x86_write_msr(IA32_MSR_APIC_LVT_LINT0, APIC_LVT_MASKED);
		x86_write_msr(IA32_MSR_APIC_LVT_LINT1, APIC_LVT_MASKED);
	} else {
		apic_write(APIC_LVT_LINT0, APIC_LVT_MASKED);
		apic_write(APIC_LVT_LINT1, APIC_LVT_MASKED);
	}
}


uint32
apic_spurious_intr_vector()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_SPURIOUS_INTR_VECTOR);
	else
		return apic_read(APIC_SPURIOUS_INTR_VECTOR);
}


void
apic_set_spurious_intr_vector(uint32 config)
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_SPURIOUS_INTR_VECTOR, config);
	else
		apic_write(APIC_SPURIOUS_INTR_VECTOR, config);
}


void
apic_set_interrupt_command(uint32 destination, uint32 mode)
{
	if (sX2APIC) {
		uint64 command = 0;
		command |= (uint64)destination << 32;
		command |= mode;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (sX2APICFence)
			asm volatile("mfence; lfence" : : : "memory");
		// SPDX-SnippetEnd
		x86_write_msr(IA32_MSR_APIC_INTR_COMMAND, command);
	} else {
		uint32 command2 = 0;
		command2 |= destination << 24;
		apic_write(APIC_INTR_COMMAND_2, command2);

		uint32 command1 = mode;
		apic_write(APIC_INTR_COMMAND_1, command1);
	}
}


bool
apic_interrupt_delivered(void)
{
	if (sX2APIC)
		return true;
	else
		return (apic_read(APIC_INTR_COMMAND_1) & APIC_DELIVERY_STATUS) == 0;
}


uint32
apic_lvt_timer()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_LVT_TIMER);
	else
		return apic_read(APIC_LVT_TIMER);
}


void
apic_set_lvt_timer(uint32 config)
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_LVT_TIMER, config);
	else
		apic_write(APIC_LVT_TIMER, config);
}


uint32
apic_lvt_error()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_LVT_ERROR);
	else
		return apic_read(APIC_LVT_ERROR);
}


void
apic_set_lvt_error(uint32 config)
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_LVT_ERROR, config);
	else
		apic_write(APIC_LVT_ERROR, config);
}


uint32
apic_lvt_initial_timer_count()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_INITIAL_TIMER_COUNT);
	else
		return apic_read(APIC_INITIAL_TIMER_COUNT);
}


void
apic_set_lvt_initial_timer_count(uint32 config)
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_INITIAL_TIMER_COUNT, config);
	else
		apic_write(APIC_INITIAL_TIMER_COUNT, config);
}


uint32
apic_lvt_current_timer_count()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_CURRENT_TIMER_COUNT);
	else
		return apic_read(APIC_CURRENT_TIMER_COUNT);
}


uint32
apic_lvt_timer_divide_config()
{
	if (sX2APIC)
		return x86_read_msr(IA32_MSR_APIC_TIMER_DIVIDE_CONFIG);
	else
		return apic_read(APIC_TIMER_DIVIDE_CONFIG);
}


void
apic_set_lvt_timer_divide_config(uint32 config)
{
	if (sX2APIC)
		x86_write_msr(IA32_MSR_APIC_TIMER_DIVIDE_CONFIG, config);
	else
		apic_write(APIC_TIMER_DIVIDE_CONFIG, config);
}


status_t
apic_init(kernel_args *args)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// Not known until the MADT is read (ioapic_init()), which happens before
	// the application processors set up their local APICs.
	for (uint32 i = 0; i < args->num_cpus; i++)
		gCPU[i].arch.acpi_processor_id = -1;
	// SPDX-SnippetEnd

	if (args->arch_args.apic == NULL)
		return B_NO_INIT;

	uint64 apic_base = x86_read_msr(IA32_MSR_APIC_BASE);

	if (x86_check_feature(IA32_FEATURE_EXT_X2APIC, FEATURE_EXT)
		&& (x86_check_feature(IA32_FEATURE_EXT_HYPERVISOR, FEATURE_EXT)
			|| ((apic_base & IA32_MSR_APIC_BASE_X2APIC) != 0))) {
		TRACE("found x2apic\n");

		if (get_safemode_boolean(B_SAFEMODE_DISABLE_X2APIC, false)) {
			TRACE("x2apic disabled per safemode setting\n");
		} else {
			sX2APIC = true;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			uint8 vendor = gCPU[0].arch.vendor;
			sX2APICFence = vendor != VENDOR_AMD && vendor != VENDOR_HYGON;
			// SPDX-SnippetEnd
			return B_OK;
		}
	}

	sLocalAPIC = args->arch_args.apic;
	TRACE("mapping local apic at %p\n", sLocalAPIC);
	if (vm_map_physical_memory(B_SYSTEM_TEAM, "local apic", &sLocalAPIC,
			B_EXACT_ADDRESS, B_PAGE_SIZE,
			B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
			args->arch_args.apic_phys, true) < 0) {
		panic("mapping the local apic failed");
		return B_ERROR;
	}

	return B_OK;
}


status_t
apic_per_cpu_init(kernel_args *args, int32 cpu)
{
	if (sX2APIC) {
		uint64 apic_base = x86_read_msr(IA32_MSR_APIC_BASE);
		if ((apic_base & IA32_MSR_APIC_BASE_X2APIC) == 0) {
			x86_write_msr(IA32_MSR_APIC_BASE, apic_base
				| IA32_MSR_APIC_BASE_X2APIC);
		}
	}

	TRACE("setting up %sapic for CPU %" B_PRId32 ": apic id %" B_PRIu32 ", "
		"version %" B_PRIu32 "\n", sX2APIC ? "x2" : "", cpu, apic_local_id(),
		apic_version());

	if (!sX2APIC && cpu < 8) {
		apic_write(APIC_DEST_FORMAT, uint32(-1));

		uint8 logical_apic_id = 1 << cpu;
		uint32 value = apic_read(APIC_LOGICAL_DEST);
		value &= 0xffffff;
		apic_write(APIC_LOGICAL_DEST, value | (logical_apic_id << 24));
	}

	// get logical APIC ID
	gCPU[cpu].arch.logical_apic_id = apic_logical_apic_id();
	if (!sX2APIC)
		gCPU[cpu].arch.logical_apic_id >>= 24;
	TRACE("CPU %" B_PRId32 ": logical apic id: %#" B_PRIx32 "\n", cpu,
		gCPU[cpu].arch.logical_apic_id);

	/* set spurious interrupt vector to 0xff */
	uint32 config = apic_spurious_intr_vector() & 0xffffff00;
	config |= APIC_ENABLE | 0xff;
	apic_set_spurious_intr_vector(config);

	// don't touch the LINT0/1 configuration in virtual wire mode
	// ToDo: implement support for other modes...
#if 0
	if (cpu == 0) {
		/* setup LINT0 as ExtINT */
		config = (apic_read(APIC_LINT0) & 0xffff00ff);
		config |= APIC_LVT_DM_ExtINT | APIC_LVT_IIPP | APIC_LVT_TM;
		apic_write(APIC_LINT0, config);

		/* setup LINT1 as NMI */
		config = (apic_read(APIC_LINT1) & 0xffff00ff);
		config |= APIC_LVT_DM_NMI | APIC_LVT_IIPP;
		apic_write(APIC_LINT1, config);
	}
	if (cpu > 0) {
		dprintf("LINT0: %p\n", (void *)apic_read(APIC_LINT0));
		dprintf("LINT1: %p\n", (void *)apic_read(APIC_LINT1));

		/* disable LINT0/1 */
		config = apic_read(APIC_LINT0);
		apic_write(APIC_LINT0, config | APIC_LVT_MASKED);

		config = apic_read(APIC_LINT1);
		apic_write(APIC_LINT1, config | APIC_LVT_MASKED);
	} else {
		dprintf("0: LINT0: %p\n", (void *)apic_read(APIC_LINT0));
		dprintf("0: LINT1: %p\n", (void *)apic_read(APIC_LINT1));
	}
#endif

	apic_timer_per_cpu_init(args, cpu);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	apic_thermal_per_cpu_init(cpu);
	// SPDX-SnippetEnd

	/* setup error vector to 0xfe */
	config = (apic_lvt_error() & 0xffffff00) | 0xfe;
	apic_set_lvt_error(config);

	/* accept all interrupts */
	config = apic_task_priority() & 0xffffff00;
	apic_set_task_priority(config);

	config = apic_spurious_intr_vector();
	apic_end_of_interrupt();

	return B_OK;
}
