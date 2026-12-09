/*
 * Copyright 2010-2011, Michael Lotz, mmlr@mlotz.ch. All Rights Reserved.
 * Distributed under the terms of the MIT license.
 */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * The R5 changes in this file are the SPDX snippets, copyright 2026 R5
 * Operating System Contributors, MIT. The Haiku copyright and the license
 * above still cover the original work. Moving a vector now reaches the
 * device (through the hook of the PCI bus manager), and every vector of an
 * allocation is tracked on its own.
 */
// SPDX-SnippetEnd

#include <arch/x86/apic.h>
#include <arch/x86/msi.h>
#include <arch/x86/arch_smp.h>

#include <debug.h>
#include <interrupts.h>
#include <lock.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <arch/x86/arch_int.h>
#include <util/AutoLock.h>
// SPDX-SnippetEnd


struct MSIConfiguration {
	uint64*	fAddress;
	uint32* fData;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: per vector. fAddress and fData point at the caller's copy and are
	// only set for the first vector of an allocation.
	uint64				fCurrentAddress;
	int32				fCPU;
	uint32				fIndex;
	msi_retarget_hook	fHook;
	void*				fHookCookie;
	// SPDX-SnippetEnd
};

static MSIConfiguration sMSIConfigurations[NUM_IO_VECTORS];

static bool sMSISupported = false;
static uint32 sBootCPUAPICId = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: guards the hooks against a move on another CPU.
static spinlock sMSILock = B_SPINLOCK_INITIALIZER;


static inline uint64
msi_address_for_apic(uint32 apicID)
{
	return MSI_ADDRESS_BASE | (apicID << MSI_DESTINATION_ID_SHIFT)
		| MSI_NO_REDIRECTION | MSI_DESTINATION_MODE_PHYSICAL;
}
// SPDX-SnippetEnd


void
msi_init(kernel_args* args)
{
	if (!apic_available()) {
		dprintf("disabling msi due to missing apic\n");
		return;
	}

	dprintf("msi support enabled\n");
	sMSISupported = true;
	sBootCPUAPICId = args->arch_args.cpu_apic_id[0];
}


bool
msi_supported()
{
	return sMSISupported;
}


status_t
msi_allocate_vectors(uint32 count, uint32 *startVector, uint64 *address,
	uint32 *data)
{
	if (!sMSISupported)
		return B_UNSUPPORTED;

	int32 vector;
	status_t result = allocate_io_interrupt_vectors(count, &vector,
		INTERRUPT_TYPE_IRQ);
	if (result != B_OK)
		return result;

	if (vector >= NUM_IO_VECTORS) {
		free_io_interrupt_vectors(count, vector);
		return B_NO_MEMORY;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: also free the allocation when it runs past the table.
	if (vector + count > NUM_IO_VECTORS) {
		free_io_interrupt_vectors(count, vector);
		return B_NO_MEMORY;
	}

	// R5: every vector gets its own entry, so each one can move alone (and
	// a move of vector start + 1 no longer finds a NULL pointer).
	const uint64 bootAddress = msi_address_for_apic(sBootCPUAPICId);
	InterruptsSpinLocker locker(sMSILock);
	for (uint32 i = 0; i < count; i++) {
		MSIConfiguration& config = sMSIConfigurations[vector + i];
		config.fAddress = i == 0 ? address : NULL;
		config.fData = i == 0 ? data : NULL;
		config.fCurrentAddress = bootAddress;
		config.fCPU = 0;
		config.fIndex = i;
		config.fHook = NULL;
		config.fHookCookie = NULL;
		x86_set_irq_source(vector + i, IRQ_SOURCE_MSI);
	}
	locker.Unlock();
	// SPDX-SnippetEnd

	*startVector = (uint32)vector;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	*address = bootAddress;
	// SPDX-SnippetEnd
	*data = MSI_TRIGGER_MODE_EDGE | MSI_DELIVERY_MODE_FIXED
		| ((uint16)vector + ARCH_INTERRUPT_BASE);

	dprintf("msi_allocate_vectors: allocated %" B_PRIu32 " vectors starting from %" B_PRIu32 "\n",
		count, *startVector);
	return B_OK;
}


void
msi_free_vectors(uint32 count, uint32 startVector)
{
	if (!sMSISupported) {
		panic("trying to free msi vectors but msi not supported\n");
		return;
	}

	dprintf("msi_free_vectors: freeing %" B_PRIu32 " vectors starting from %" B_PRIu32 "\n", count,
		startVector);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: no hook may run on a device whose vectors are gone.
	InterruptsSpinLocker locker(sMSILock);
	for (uint32 i = 0; i < count && startVector + i < NUM_IO_VECTORS; i++) {
		MSIConfiguration& config = sMSIConfigurations[startVector + i];
		config.fAddress = NULL;
		config.fData = NULL;
		config.fHook = NULL;
		config.fHookCookie = NULL;
		x86_set_irq_source(startVector + i, IRQ_SOURCE_INVALID);
	}
	locker.Unlock();
	// SPDX-SnippetEnd

	free_io_interrupt_vectors(count, startVector);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	R5: Haiku only changed the RAM copy here, so the device kept sending to
	the CPU it got at configure time. Now the hook of the bus manager writes
	the new address to the device (the MSI capability, or the MSI-X table
	entry of this vector). Without a hook (not configured yet) only the
	address is kept; configure writes it. Called with interrupts off.
*/
int32
// SPDX-SnippetEnd
msi_assign_interrupt_to_cpu(uint32 irq, int32 cpu)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (irq >= NUM_IO_VECTORS)
		return cpu;

	uint64 address = msi_address_for_apic(x86_get_cpu_apic_id(cpu));

	InterruptsSpinLocker locker(sMSILock);
	MSIConfiguration& config = sMSIConfigurations[irq];
	if (config.fHook != NULL
		&& !config.fHook(config.fHookCookie, config.fIndex, address)) {
		// The device cannot move this vector alone; it stays.
		return config.fCPU;
	}

	if (config.fHook != NULL && config.fCPU != cpu) {
		// Moves are rare (rebalance); the line is the evidence on hardware.
		dprintf("msi: vector %" B_PRIu32 " moved from cpu %" B_PRId32
			" to cpu %" B_PRId32 "\n", irq, config.fCPU, cpu);
	}
	config.fCurrentAddress = address;
	config.fCPU = cpu;
	if (config.fAddress != NULL)
		*config.fAddress = address;
	return cpu;
}


void
msi_set_retarget_hook(uint32 startVector, uint32 count,
	msi_retarget_hook hook, void* cookie)
{
	InterruptsSpinLocker locker(sMSILock);
	for (uint32 i = 0; i < count && startVector + i < NUM_IO_VECTORS; i++) {
		MSIConfiguration& config = sMSIConfigurations[startVector + i];
		config.fHook = hook;
		config.fHookCookie = hook != NULL ? cookie : NULL;
	}
}


uint64
msi_vector_address(uint32 vector)
{
	if (vector >= NUM_IO_VECTORS)
		return msi_address_for_apic(sBootCPUAPICId);

	InterruptsSpinLocker locker(sMSILock);
	return sMSIConfigurations[vector].fCurrentAddress;
}
	// SPDX-SnippetEnd
