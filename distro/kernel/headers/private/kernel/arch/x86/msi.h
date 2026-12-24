#ifndef _KERNEL_ARCH_x86_MSI_H
#define _KERNEL_ARCH_x86_MSI_H

#include <arch/generic/msi.h>

// address register
#define MSI_ADDRESS_BASE				0xfee00000
#define MSI_DESTINATION_ID_SHIFT		12
#define MSI_REDIRECTION					0x00000008
#define MSI_NO_REDIRECTION				0x00000000
#define MSI_DESTINATION_MODE_LOGICAL	0x00000004
#define MSI_DESTINATION_MODE_PHYSICAL	0x00000000

// data register
#define MSI_TRIGGER_MODE_EDGE			0x00000000
#define MSI_TRIGGER_MODE_LEVEL			0x00008000
#define MSI_LEVEL_DEASSERT				0x00000000
#define MSI_LEVEL_ASSERT				0x00004000
#define MSI_DELIVERY_MODE_FIXED			0x00000000
#define MSI_DELIVERY_MODE_LOWEST_PRIO	0x00000100
#define MSI_DELIVERY_MODE_SMI			0x00000200
#define MSI_DELIVERY_MODE_NMI			0x00000400
#define MSI_DELIVERY_MODE_INIT			0x00000500
#define MSI_DELIVERY_MODE_EXT_INT		0x00000700


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	R5: moves an MSI vector to \a cpu and returns the CPU it is on afterwards:
	\a cpu, or the old CPU when the device cannot move this vector alone.
*/
int32		msi_assign_interrupt_to_cpu(uint32 irq, int32 cpu);

/*!	R5: called with interrupts off and a spinlock held when a vector moves.
	Writes \a address for entry \a index (vector start + index) to the
	device. Returns false when the device cannot move that vector alone; the
	vector then stays where it is. The scheduler's locks may be held, too: the
	hook writes no log and releases no semaphore, it would wait for ever.
*/
typedef bool (*msi_retarget_hook)(void* cookie, uint32 index, uint64 address);

// R5: the bus manager sets the hook after it configured the vectors, and
// clears it (hook NULL) before it unconfigures them. msi_free_vectors()
// clears it too.
void		msi_set_retarget_hook(uint32 startVector, uint32 count,
				msi_retarget_hook hook, void* cookie);

// R5: the address a vector should use now (boot CPU, or where it moved).
uint64		msi_vector_address(uint32 vector);
// SPDX-SnippetEnd


#endif // _KERNEL_ARCH_x86_MSI_H
