/*
 * Copyright 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _EFI_H
#define _EFI_H


/*!	EFI runtime services for kernel drivers.

	A driver loads the module with get_module() and must work without it:
	get_module() fails on a legacy BIOS start, in safe mode, on a CPU without
	a backend, and when the firmware's runtime map is unusable. The contract
	is in docs/EFI.md, the implementation in docs/EFI-RUNTIME.md. Calls are
	only ever added at the end of efi_module_info.

	Thread context only. A call may block on the module lock and then runs
	the firmware with interrupts off for the length of that one call (well
	under a millisecond for a read in QEMU; flash-backed firmware can take
	longer). Never call from an interrupt handler, with interrupts off (the
	call is refused with B_NOT_ALLOWED), or with a spinlock held.
*/


#include <module.h>


#define B_EFI_MODULE_NAME	"generic/efi/v1"


// An EFI vendor GUID, in the field layout of the UEFI specification.
typedef struct efi_vendor_guid {
	uint32		data1;
	uint16		data2;
	uint16		data3;
	uint8		data4[8];
} efi_vendor_guid;


// Variable attributes (UEFI specification).
enum {
	B_EFI_VARIABLE_NON_VOLATILE			= 0x00000001,
	B_EFI_VARIABLE_BOOTSERVICE_ACCESS	= 0x00000002,
	B_EFI_VARIABLE_RUNTIME_ACCESS		= 0x00000004,
};


typedef struct efi_module_info {
	module_info	info;

	// Reads variable "name" (UTF-8) of "vendor" into "buffer". "*_size" is
	// the buffer size on entry and the variable size on return.
	// B_BUFFER_OVERFLOW when the buffer is too small (the size is still
	// set); "buffer" may be NULL with "*_size" 0 to ask for the size.
	// B_ENTRY_NOT_FOUND when the variable does not exist. "_attributes"
	// may be NULL.
	status_t	(*get_variable)(const char* name,
					const efi_vendor_guid* vendor, void* buffer, size_t* _size,
					uint32* _attributes);

	// Steps through the variable names: start with an empty "name".
	// B_ENTRY_NOT_FOUND after the last one.
	status_t	(*get_next_variable_name)(char* name, size_t nameSize,
					efi_vendor_guid* vendor);

	// Added 7 Dec 2026 (the installer's boot entry, docs/EFI-RUNTIME.md).
	// Writes "size" bytes of "data" as variable "name" (UTF-8) of "vendor"
	// with "attributes". "size" 0 deletes the variable. Secure Boot
	// variables (PK, KEK, db, dbx, the shim's MOK lists, ...) and the
	// authenticated write attributes are refused with B_NOT_ALLOWED.
	// B_READ_ONLY_DEVICE when the firmware does not let the variable be
	// written, B_DEVICE_FULL when the variable store is full. On an error
	// the firmware keeps the old value.
	status_t	(*set_variable)(const char* name,
					const efi_vendor_guid* vendor, uint32 attributes,
					const void* data, size_t size);
} efi_module_info;


#endif	// _EFI_H
