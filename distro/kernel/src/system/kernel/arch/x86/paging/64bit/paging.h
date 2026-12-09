/*
 * Copyright 2012, Alex Smith, alex@alex-smith.me.uk.
 * Distributed under the terms of the MIT License.
 */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
// SPDX-SnippetEnd
#ifndef KERNEL_ARCH_X86_PAGING_64BIT_PAGING_H
#define KERNEL_ARCH_X86_PAGING_64BIT_PAGING_H


#include <OS.h>


// PML5 entry bits.
#define X86_64_PML5E_PRESENT			(1LL << 0)
#define X86_64_PML5E_WRITABLE			(1LL << 1)
#define X86_64_PML5E_USER				(1LL << 2)
#define X86_64_PML5E_WRITE_THROUGH		(1LL << 3)
#define X86_64_PML5E_CACHING_DISABLED	(1LL << 4)
#define X86_64_PML5E_ACCESSED			(1LL << 5)
#define X86_64_PML5E_NOT_EXECUTABLE		(1LL << 63)
#define X86_64_PML5E_ADDRESS_MASK		0x000ffffffffff000L

// PML4 entry bits.
#define X86_64_PML4E_PRESENT			(1LL << 0)
#define X86_64_PML4E_WRITABLE			(1LL << 1)
#define X86_64_PML4E_USER				(1LL << 2)
#define X86_64_PML4E_WRITE_THROUGH		(1LL << 3)
#define X86_64_PML4E_CACHING_DISABLED	(1LL << 4)
#define X86_64_PML4E_ACCESSED			(1LL << 5)
#define X86_64_PML4E_NOT_EXECUTABLE		(1LL << 63)
#define X86_64_PML4E_ADDRESS_MASK		0x000ffffffffff000L

// PDPT entry bits.
#define X86_64_PDPTE_PRESENT			(1LL << 0)
#define X86_64_PDPTE_WRITABLE			(1LL << 1)
#define X86_64_PDPTE_USER				(1LL << 2)
#define X86_64_PDPTE_WRITE_THROUGH		(1LL << 3)
#define X86_64_PDPTE_CACHING_DISABLED	(1LL << 4)
#define X86_64_PDPTE_ACCESSED			(1LL << 5)
#define X86_64_PDPTE_DIRTY				(1LL << 6)
#define X86_64_PDPTE_LARGE_PAGE			(1LL << 7)
#define X86_64_PDPTE_GLOBAL				(1LL << 8)
#define X86_64_PDPTE_PAT				(1LL << 12)
#define X86_64_PDPTE_NOT_EXECUTABLE		(1LL << 63)
#define X86_64_PDPTE_ADDRESS_MASK		0x000ffffffffff000L

// Page directory entry bits.
#define X86_64_PDE_PRESENT				(1LL << 0)
#define X86_64_PDE_WRITABLE				(1LL << 1)
#define X86_64_PDE_USER					(1LL << 2)
#define X86_64_PDE_WRITE_THROUGH		(1LL << 3)
#define X86_64_PDE_CACHING_DISABLED		(1LL << 4)
#define X86_64_PDE_ACCESSED				(1LL << 5)
#define X86_64_PDE_DIRTY				(1LL << 6)
#define X86_64_PDE_LARGE_PAGE			(1LL << 7)
#define X86_64_PDE_GLOBAL				(1LL << 8)
#define X86_64_PDE_PAT					(1LL << 12)
#define X86_64_PDE_NOT_EXECUTABLE		(1LL << 63)
#define X86_64_PDE_ADDRESS_MASK			0x000ffffffffff000L
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#define X86_64_PDE_LARGE_ADDRESS_MASK	0x000fffffffe00000L
#define X86_64_PDE_MEMORY_TYPE_MASK		(X86_64_PDE_WRITE_THROUGH \
											| X86_64_PDE_CACHING_DISABLED \
											| X86_64_PDE_PAT)
// SPDX-SnippetEnd

// Page table entry bits.
#define X86_64_PTE_PRESENT				(1LL << 0)
#define X86_64_PTE_WRITABLE				(1LL << 1)
#define X86_64_PTE_USER					(1LL << 2)
#define X86_64_PTE_WRITE_THROUGH		(1LL << 3)
#define X86_64_PTE_CACHING_DISABLED		(1LL << 4)
#define X86_64_PTE_ACCESSED				(1LL << 5)
#define X86_64_PTE_DIRTY				(1LL << 6)
#define X86_64_PTE_PAT					(1LL << 7)
#define X86_64_PTE_GLOBAL				(1LL << 8)
#define X86_64_PTE_NOT_EXECUTABLE		(1LL << 63)
#define X86_64_PTE_ADDRESS_MASK			0x000ffffffffff000L
#define X86_64_PTE_PROTECTION_MASK		(X86_64_PTE_NOT_EXECUTABLE	\
											| X86_64_PTE_WRITABLE	\
											| X86_64_PTE_USER)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#define X86_64_PTE_MEMORY_TYPE_MASK		(X86_64_PTE_WRITE_THROUGH \
											| X86_64_PTE_CACHING_DISABLED \
											| X86_64_PTE_PAT)
// SPDX-SnippetEnd


static const size_t k64BitPageTableRange = 0x200000L;
static const size_t k64BitPageDirectoryRange = 0x40000000L;
static const size_t k64BitPDPTRange = 0x8000000000L;
static const size_t k64BitPML4TRange = 0x1000000000000L;

static const size_t k64BitTableEntryCount = 512;


#define VADDR_TO_PML5E(va)	(((va) & 0x01fffffffffff000L) / k64BitPML4TRange)
#define VADDR_TO_PML4E(va)	(((va) % k64BitPML4TRange) / k64BitPDPTRange)
#define VADDR_TO_PDPTE(va)	(((va) % k64BitPDPTRange) / k64BitPageDirectoryRange)
#define VADDR_TO_PDE(va)	(((va) % k64BitPageDirectoryRange) / k64BitPageTableRange)
#define VADDR_TO_PTE(va)	(((va) % k64BitPageTableRange) / B_PAGE_SIZE)


#endif	// KERNEL_ARCH_X86_PAGING_64BIT_PAGING_H
