/*
 * Copyright 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_EFI_RUNTIME_LOADER_H
#define R5_EFI_RUNTIME_LOADER_H


#include <SupportDefs.h>

#include <efi/boot-services.h>


// Before ExitBootServices: allocate the hand-over block, copy the memory
// attributes table and the runtime properties, and store the block in the
// boot volume message. Must run after heap_init and before the loader
// clones that message (platform_load_ucode).
void r5_efi_runtime_init();

// Also where the ACPI NVS memory is (<boot/r5_acpi_nvs.h>), in a block of its
// own.

// What SetVirtualAddressMap returned (set in arch_mmu.cpp).
void r5_efi_runtime_set_virtual_status(efi_status status);

// After SetVirtualAddressMap: copy the runtime descriptors of the final
// memory map into the block and mark it complete.
void r5_efi_runtime_handoff(const efi_memory_descriptor* memoryMap,
	size_t memoryMapSize, size_t descriptorSize, uint32 descriptorVersion);


#endif	// R5_EFI_RUNTIME_LOADER_H
