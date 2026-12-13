/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * The per-process GTT of the backend's one context. Linux 6.18 gives the
 * kernel context of a graphics version 9 GPU a 4-level PPGTT (48-bit,
 * gt/gen8_ppgtt.c) whose every entry starts at the scratch chain. The
 * fence test runs only privileged batches through the global GTT, so the
 * PPGTT here is just that chain: PML4 -> PDP -> PD -> PT -> scratch page,
 * each entry the next level's physical address | present | writable
 * (gen8_pde_encode() for PPAT_CACHED_PDE, index 0 of the private PAT).
 * The context image gets the PML4 address in PDP0 (ASSIGN_CTX_PML4()).
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"

#include <string.h>


void
intel_gpu_build_ppgtt(intel_gpu& gpu)
{
	for (uint32 level = 0; level < INTEL_GPU_PPGTT_PAGES; level++) {
		uint32 page = INTEL_GPU_PAGE_PPGTT + level;
		uint64* entries = (uint64*)intel_gpu_page(gpu, page);
		if (level == INTEL_GPU_PPGTT_PAGES - 1) {
			// the scratch page itself
			memset(entries, 0, B_PAGE_SIZE);
			continue;
		}
		uint64 next = (uint64)intel_gpu_physical(gpu, page + 1)
			| INTEL_GEN8_PAGE_PRESENT | INTEL_GEN8_PAGE_RW;
		for (uint32 i = 0; i < INTEL_GEN8_PTES_PER_PAGE; i++)
			entries[i] = next;
	}
}


// #pragma mark - I2b: the PPGTT of one render node file


/*
 * Each file of /dev/gpu/intel_extreme/<n> gets the 4-level PPGTT Linux 6.18
 * gives every address space on this GPU (gt/gen8_ppgtt.c gen8_ppgtt_create()
 * and gen8_init_scratch()): a scratch page with a scratch PT, PD and PDP on
 * top, each level's unused entries pointing at the scratch below it. The
 * scratch PTE is read-only and uncached (vm->has_read_only on Gen 9, pte
 * flags PTE_READ_ONLY, I915_CACHE_NONE), the scratch PDEs uncached
 * (gen8_pde_encode(..., I915_CACHE_NONE)). A real table gets PPAT_CACHED_PDE,
 * a data page PPAT_CACHED (gen8_pte_encode() for I915_CACHE_LLC).
 *
 * A stray access of a batch therefore reads zeros and its writes are
 * dropped, inside its own address space; nothing faults (Gen 9 has no
 * recoverable page faults). Every file has its own scratch page, so one
 * file cannot leave data there for another.
 *
 * The table pages come from kernel-only chunks of 16 contiguous pages,
 * write-back like the kernel's own map of that RAM; the GPU snoops them
 * through the LLC, as i915 relies on with HAS_LLC (no clflush of the
 * tables). Tables are not freed before the address space goes, as on AMD.
 */


static uint64
intel_gpu_pde(phys_addr_t physical, bool scratch)
{
	return ((uint64)physical & INTEL_GEN8_PTE_ADDRESS_MASK)
		| INTEL_GEN8_PAGE_PRESENT | INTEL_GEN8_PAGE_RW
		| (scratch ? INTEL_PPAT_UNCACHED : INTEL_PPAT_CACHED_PDE);
}


uint64
intel_gpu_pte(phys_addr_t physical, bool writable)
{
	uint64 pte = ((uint64)physical & INTEL_GEN8_PTE_ADDRESS_MASK)
		| INTEL_GEN8_PAGE_PRESENT | INTEL_PPAT_CACHED;
	if (writable)
		pte |= INTEL_GEN8_PAGE_RW;
	return pte;
}


static bool
vm_page_alloc(intel_gpu_vm& vm, phys_addr_t& _physical, uint64*& _cpu)
{
	if (vm.used == vm.chunk_count * INTEL_GPU_VM_CHUNK_PAGES) {
		if (vm.chunk_count == INTEL_GPU_VM_CHUNKS)
			return false;
		intel_gpu_pt_chunk& chunk = vm.chunks[vm.chunk_count];
		void* cpu = NULL;
		chunk.area = create_area("intel gpu page tables", &cpu,
			B_ANY_KERNEL_ADDRESS, INTEL_GPU_VM_CHUNK_PAGES * B_PAGE_SIZE,
			B_CONTIGUOUS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
		if (chunk.area < B_OK)
			return false;
		physical_entry entry;
		if (get_memory_map(cpu, B_PAGE_SIZE, &entry, 1) != B_OK) {
			delete_area(chunk.area);
			chunk.area = -1;
			return false;
		}
		chunk.cpu = (addr_t)cpu;
		chunk.physical = entry.address;
		vm.chunk_count++;
	}
	uint32 page = vm.used++;
	const intel_gpu_pt_chunk& chunk
		= vm.chunks[page / INTEL_GPU_VM_CHUNK_PAGES];
	uint32 offset = (page % INTEL_GPU_VM_CHUNK_PAGES) * B_PAGE_SIZE;
	_physical = chunk.physical + offset;
	_cpu = (uint64*)(chunk.cpu + offset);
	return true;
}


static uint64*
vm_page_cpu(intel_gpu_vm& vm, uint64 entry)
{
	phys_addr_t physical = entry & INTEL_GEN8_PTE_ADDRESS_MASK;
	for (uint32 i = 0; i < vm.chunk_count; i++) {
		const intel_gpu_pt_chunk& chunk = vm.chunks[i];
		if (physical >= chunk.physical && physical
				< chunk.physical + INTEL_GPU_VM_CHUNK_PAGES * B_PAGE_SIZE)
			return (uint64*)(chunk.cpu + (physical - chunk.physical));
	}
	return NULL;
}


static void
vm_fill(uint64* table, uint64 entry)
{
	for (uint32 i = 0; i < INTEL_GEN8_PTES_PER_PAGE; i++)
		table[i] = entry;
}


status_t
intel_gpu_vm_tables_init(intel_gpu_vm& vm)
{
	vm.chunk_count = 0;
	vm.used = 0;

	// scratch page, then the scratch PT, PD and PDP, then the PML4
	uint64* cpu[5];
	phys_addr_t physical[5];
	for (int i = 0; i < 5; i++) {
		if (!vm_page_alloc(vm, physical[i], cpu[i])) {
			intel_gpu_vm_tables_free(vm);
			return B_NO_MEMORY;
		}
	}
	memset(cpu[0], 0, B_PAGE_SIZE);
	vm.scratch[0] = physical[0];
	vm.scratch_entry[0] = ((uint64)physical[0] & INTEL_GEN8_PTE_ADDRESS_MASK)
		| INTEL_GEN8_PAGE_PRESENT | INTEL_PPAT_UNCACHED;
	for (int level = 1; level < 4; level++) {
		vm_fill(cpu[level], vm.scratch_entry[level - 1]);
		vm.scratch[level] = physical[level];
		vm.scratch_entry[level] = intel_gpu_pde(physical[level], true);
	}
	vm_fill(cpu[4], vm.scratch_entry[3]);
	vm.pml4 = physical[4];
	__sync_synchronize();
	return B_OK;
}


void
intel_gpu_vm_tables_free(intel_gpu_vm& vm)
{
	for (uint32 i = 0; i < vm.chunk_count; i++) {
		if (vm.chunks[i].area >= B_OK)
			delete_area(vm.chunks[i].area);
		vm.chunks[i].area = -1;
	}
	vm.chunk_count = 0;
	vm.used = 0;
}


bool
intel_gpu_vm_set(intel_gpu_vm& vm, uint64 va, uint64 pte)
{
	// gen8_pd_index(): 9 bits per level from bit 12
	uint64* table = vm_page_cpu(vm, vm.pml4);
	for (int level = 3; level >= 1 && table != NULL; level--) {
		uint32 index = (va >> (12 + 9 * level)) & 0x1ff;
		uint64 entry = table[index];
		if (entry == vm.scratch_entry[level]) {
			if (pte == 0)
				return true;	// nothing mapped below
			phys_addr_t physical;
			uint64* next;
			if (!vm_page_alloc(vm, physical, next))
				return false;
			vm_fill(next, vm.scratch_entry[level - 1]);
			__sync_synchronize();
			entry = intel_gpu_pde(physical, false);
			table[index] = entry;
		}
		table = vm_page_cpu(vm, entry);
	}
	if (table == NULL)
		return false;
	table[(va >> 12) & 0x1ff] = pte != 0 ? pte : vm.scratch_entry[0];
	return true;
}


bool
intel_gpu_vm_mapped(intel_gpu_vm& vm, uint64 va)
{
	uint64* table = vm_page_cpu(vm, vm.pml4);
	for (int level = 3; level >= 1 && table != NULL; level--) {
		uint64 entry = table[(va >> (12 + 9 * level)) & 0x1ff];
		if (entry == vm.scratch_entry[level])
			return false;
		table = vm_page_cpu(vm, entry);
	}
	return table != NULL && table[(va >> 12) & 0x1ff] != vm.scratch_entry[0];
}
