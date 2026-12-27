/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The registers of AMD's system management network are read through a pair of
 * registers of the host bridge 0:0.0: the address goes into one, the value comes
 * out of the other. Everybody who uses that pair holds this lock from the one
 * to the other, or gets the value of somebody else's address.
 */
#ifndef _KERNEL_ARCH_X86_R5_AMD_SMN_H
#define _KERNEL_ARCH_X86_R5_AMD_SMN_H


#include <KernelExport.h>


static const uint16 kR5AMDSMNIndex = 0x60;
static const uint16 kR5AMDSMNData = 0x64;

extern spinlock gR5AMDSMNLock;
	// with interrupts off


#endif	/* _KERNEL_ARCH_X86_R5_AMD_SMN_H */
