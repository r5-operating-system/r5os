/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_EFI_VARS_H
#define _R5_EFI_VARS_H


/*!	/dev/misc/efi_vars: the firmware's boot variables for uid 0
	(docs/EFI-RUNTIME.md, "Boot variables from userland").

	Only a team with effective uid 0 may open the device; on the system
	that is sudo_server, which carries out r5_efi_add_boot_entry() and
	r5_efi_set_boot_next() (<R5Admin.h>) for uid 0 only. The device
	is absent when the computer started through BIOS. When it started
	through EFI but the EFI runtime module does not load (safe mode, ...),
	the device is there and open() gives B_NOT_SUPPORTED.

	Reads: any variable of the global GUID (BootOrder, Boot####, BootNext,
	BootCurrent, Timeout, ...). Writes: only Boot#### (four upper-case hex
	digits), BootOrder and BootNext of the global GUID, with the attributes
	non-volatile, boot service and runtime access. Boot#### and BootNext
	may be deleted (size 0), BootOrder not. Since 8 Dec 2026 also the boot
	counter R5BootTry of R5's own vendor GUID (<r5_boot_try.h>,
	docs/BOOT-TRY.md): read, deleted, or written whole with those
	attributes and contents that r5_boot_try_valid() accepts. Everything
	else is refused with B_NOT_ALLOWED, Secure Boot variables always.
*/


#include <Drivers.h>
#include <EFI.h>


#define R5_EFI_VARS_DEVICE		"/dev/misc/efi_vars"
#define R5_EFI_VARS_NAME_SIZE	64
	// bytes, terminator included; longer names are refused

enum {
	// Reads "name" of "vendor": "data_size" is the buffer size on entry and
	// the variable size on return (also with B_BUFFER_OVERFLOW).
	R5_EFI_VARS_GET = B_DEVICE_OP_CODES_END + 0x5205,
	// Writes "data_size" bytes of "data" as "name" of "vendor" with
	// "attributes"; "data_size" 0 deletes.
	R5_EFI_VARS_SET,
	// The next variable name after "name" and "vendor" (start with an
	// empty "name"); B_ENTRY_NOT_FOUND after the last one. Longer names
	// are skipped.
	R5_EFI_VARS_NEXT_NAME
};

typedef struct r5_efi_vars_request {
	uint32			size;
		// sizeof(r5_efi_vars_request)
	char			name[R5_EFI_VARS_NAME_SIZE];
	efi_vendor_guid	vendor;
	uint32			attributes;
	uint32			data_size;
	void*			data;
} r5_efi_vars_request;


// Non-volatile, boot service and runtime access: what every boot variable
// is written with.
#define R5_EFI_BOOT_VARIABLE_ATTRIBUTES	(B_EFI_VARIABLE_NON_VOLATILE \
	| B_EFI_VARIABLE_BOOTSERVICE_ACCESS | B_EFI_VARIABLE_RUNTIME_ACCESS)


#endif	// _R5_EFI_VARS_H
