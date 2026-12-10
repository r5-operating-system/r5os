/*
 * Copyright 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	EFI runtime services for kernel drivers: generic/efi/v1 (<EFI.h>).

	The EFI boot loader hands over the runtime services table and the
	runtime ranges of the memory map (<boot/r5_efi_runtime.h>). The firmware
	runs in its own address space with those ranges identity mapped, one call
	at a time, with interrupts off. A firmware fault turns the module off for
	the rest of the boot. Without the hand-over (BIOS boot, safe mode,
	"efi_runtime false" in the kernel settings) the module does not load.
	Design and limits: docs/EFI-RUNTIME.md.
*/


#include <EFI.h>

#include <string.h>

#include <KernelExport.h>
#include <driver_settings.h>
#include <safemode_defs.h>

#include <boot_item.h>
#include <lock.h>
#include <util/AutoLock.h>
#include <vm/vm.h>

#include <efi/runtime-services.h>

#include "efi_arch.h"


//#define TRACE_EFI
#ifdef TRACE_EFI
#	define TRACE(x...) dprintf("efi: " x)
#else
#	define TRACE(x...) ;
#endif
#define ERROR(x...) dprintf("efi: " x)


static const size_t kMaxNameChars = 1024;
	// UCS-2 characters, terminator included
static const size_t kMaxDataSize = 64 * 1024;


static mutex sLock = MUTEX_INITIALIZER("efi runtime");
static bool sBroken = false;
static bigtime_t sLongestCall = 0;
static uint32 sSupported = 0;
static uint64 sGetVariable = 0;
static uint64 sGetNextVariableName = 0;
static uint64 sSetVariable = 0;

// The firmware only ever sees these buffers, never the caller's memory.
static uint16 sName[kMaxNameChars];
static uint8 sData[kMaxDataSize];
static efi_vendor_guid sGuid;
static uint64 sDataSize;
static uint64 sNameSize;
static uint32 sAttributes;


static status_t
to_status(uint64 efiStatus)
{
	switch (efiStatus) {
		case EFI_SUCCESS:
			return B_OK;
		case EFI_NOT_FOUND:
			return B_ENTRY_NOT_FOUND;
		case EFI_BUFFER_TOO_SMALL:
			return B_BUFFER_OVERFLOW;
		case EFI_INVALID_PARAMETER:
			return B_BAD_VALUE;
		case EFI_UNSUPPORTED:
			return B_NOT_SUPPORTED;
		case EFI_DEVICE_ERROR:
			return B_IO_ERROR;
		case EFI_SECURITY_VIOLATION:
			return B_NOT_ALLOWED;
		case EFI_WRITE_PROTECTED:
			return B_READ_ONLY_DEVICE;
		case EFI_OUT_OF_RESOURCES:
			return B_DEVICE_FULL;
		default:
			ERROR("unexpected firmware status %#" B_PRIx64 "\n", efiStatus);
			return B_ERROR;
	}
}


/*!	Calls the firmware. Must hold sLock. */
static status_t
call_firmware(uint64 function, uint64 arg1, uint64 arg2, uint64 arg3,
	uint64 arg4, uint64 arg5, uint64* _efiStatus)
{
	if (sBroken)
		return B_NOT_SUPPORTED;

	bigtime_t start = system_time();
	uint64 efiStatus = efi_arch_call(function, arg1, arg2, arg3, arg4, arg5);
	bigtime_t duration = system_time() - start;
	if (duration > sLongestCall) {
		// Interrupts were off for this long; log each new maximum above 1 ms.
		sLongestCall = duration;
		if (duration > 1000) {
			dprintf("efi: a firmware call kept interrupts off for %" B_PRIdBIGTIME
				" us\n", duration);
		}
	}
	if (efiStatus == EFI_ARCH_FAULTED) {
		sBroken = true;
		ERROR("the firmware faulted; EFI runtime services are off until the "
			"next start\n");
		return B_NOT_SUPPORTED;
	}

	*_efiStatus = efiStatus;
	return B_OK;
}


/*!	UTF-8 to UCS-2 with surrogate pairs, terminated. */
static status_t
utf8_to_ucs2(const char* source, uint16* target, size_t targetChars)
{
	const uint8* in = (const uint8*)source;
	size_t count = 0;

	while (*in != 0) {
		uint32 c;
		if (in[0] < 0x80) {
			c = in[0];
			in++;
		} else if ((in[0] & 0xe0) == 0xc0 && (in[1] & 0xc0) == 0x80) {
			c = ((in[0] & 0x1f) << 6) | (in[1] & 0x3f);
			in += 2;
		} else if ((in[0] & 0xf0) == 0xe0 && (in[1] & 0xc0) == 0x80
			&& (in[2] & 0xc0) == 0x80) {
			c = ((in[0] & 0x0f) << 12) | ((in[1] & 0x3f) << 6) | (in[2] & 0x3f);
			in += 3;
		} else if ((in[0] & 0xf8) == 0xf0 && (in[1] & 0xc0) == 0x80
			&& (in[2] & 0xc0) == 0x80 && (in[3] & 0xc0) == 0x80) {
			c = ((in[0] & 0x07) << 18) | ((in[1] & 0x3f) << 12)
				| ((in[2] & 0x3f) << 6) | (in[3] & 0x3f);
			in += 4;
		} else
			return B_BAD_VALUE;

		if (c >= 0x10000) {
			if (c > 0x10ffff || count + 2 >= targetChars)
				return B_BAD_VALUE;
			c -= 0x10000;
			target[count++] = 0xd800 | (c >> 10);
			target[count++] = 0xdc00 | (c & 0x3ff);
		} else {
			if (count + 1 >= targetChars)
				return B_BAD_VALUE;
			target[count++] = c;
		}
	}

	target[count] = 0;
	return B_OK;
}


/*!	Terminated UCS-2 (at most "sourceChars") to UTF-8, terminated. */
static status_t
ucs2_to_utf8(const uint16* source, size_t sourceChars, char* target,
	size_t targetSize)
{
	size_t length = 0;
	for (size_t i = 0; i < sourceChars && source[i] != 0; i++) {
		uint32 c = source[i];
		if (c >= 0xd800 && c < 0xdc00 && i + 1 < sourceChars
			&& source[i + 1] >= 0xdc00 && source[i + 1] < 0xe000) {
			c = 0x10000 + ((c - 0xd800) << 10) + (source[i + 1] - 0xdc00);
			i++;
		}

		uint8 bytes[4];
		size_t size;
		if (c < 0x80) {
			bytes[0] = c;
			size = 1;
		} else if (c < 0x800) {
			bytes[0] = 0xc0 | (c >> 6);
			bytes[1] = 0x80 | (c & 0x3f);
			size = 2;
		} else if (c < 0x10000) {
			bytes[0] = 0xe0 | (c >> 12);
			bytes[1] = 0x80 | ((c >> 6) & 0x3f);
			bytes[2] = 0x80 | (c & 0x3f);
			size = 3;
		} else {
			bytes[0] = 0xf0 | (c >> 18);
			bytes[1] = 0x80 | ((c >> 12) & 0x3f);
			bytes[2] = 0x80 | ((c >> 6) & 0x3f);
			bytes[3] = 0x80 | (c & 0x3f);
			size = 4;
		}

		if (length + size >= targetSize)
			return B_BUFFER_OVERFLOW;
		memcpy(target + length, bytes, size);
		length += size;
	}

	if (targetSize == 0)
		return B_BUFFER_OVERFLOW;
	target[length] = '\0';
	return B_OK;
}


//	#pragma mark - module API


/*!	The calls may block on the module lock and then keep interrupts off for
	one firmware call. Thread context only: never from an interrupt handler,
	with interrupts off, or with a spinlock held.
*/
static bool
caller_allowed(const char* call)
{
	if (are_interrupts_enabled())
		return true;

	ERROR("%s called with interrupts off, refused\n", call);
	return false;
}


static status_t
efi_get_variable(const char* name, const efi_vendor_guid* vendor,
	void* buffer, size_t* _size, uint32* _attributes)
{
	if (name == NULL || name[0] == '\0' || vendor == NULL || _size == NULL
		|| (buffer == NULL && *_size != 0)) {
		return B_BAD_VALUE;
	}
	if ((sSupported & R5_EFI_RT_GET_VARIABLE) == 0)
		return B_NOT_SUPPORTED;
	if (!caller_allowed("get_variable"))
		return B_NOT_ALLOWED;

	MutexLocker locker(sLock);

	status_t status = utf8_to_ucs2(name, sName, kMaxNameChars);
	if (status != B_OK)
		return status;

	sGuid = *vendor;
	sAttributes = 0;
	sDataSize = *_size < kMaxDataSize ? *_size : kMaxDataSize;

	uint64 efiStatus;
	status = call_firmware(sGetVariable, (addr_t)sName, (addr_t)&sGuid,
		(addr_t)&sAttributes, (addr_t)&sDataSize, (addr_t)sData, &efiStatus);
	if (status != B_OK)
		return status;

	status = to_status(efiStatus);
	if (status == B_OK) {
		if (sDataSize > kMaxDataSize || sDataSize > *_size) {
			// The firmware claims more than it was given room for.
			ERROR("GetVariable returned %" B_PRIu64 " bytes for a %" B_PRIuSIZE
				" byte buffer\n", sDataSize, *_size);
			return B_ERROR;
		}
		memcpy(buffer, sData, sDataSize);
		*_size = sDataSize;
		if (_attributes != NULL)
			*_attributes = sAttributes;
	} else if (status == B_BUFFER_OVERFLOW)
		*_size = sDataSize;

	TRACE("get_variable(\"%s\"): %s, %" B_PRIuSIZE " bytes\n", name,
		strerror(status), *_size);
	return status;
}


static status_t
efi_get_next_variable_name(char* name, size_t nameSize,
	efi_vendor_guid* vendor)
{
	if (name == NULL || nameSize == 0 || vendor == NULL)
		return B_BAD_VALUE;
	if ((sSupported & R5_EFI_RT_GET_NEXT_VARIABLE_NAME) == 0)
		return B_NOT_SUPPORTED;
	if (!caller_allowed("get_next_variable_name"))
		return B_NOT_ALLOWED;

	MutexLocker locker(sLock);

	// The name must be terminated inside "nameSize".
	if (strnlen(name, nameSize) == nameSize)
		return B_BAD_VALUE;

	status_t status = utf8_to_ucs2(name, sName, kMaxNameChars);
	if (status != B_OK)
		return status;

	if (name[0] != '\0')
		sGuid = *vendor;
	else
		memset(&sGuid, 0, sizeof(sGuid));
	sNameSize = sizeof(sName);

	uint64 efiStatus;
	status = call_firmware(sGetNextVariableName, (addr_t)&sNameSize,
		(addr_t)sName, (addr_t)&sGuid, 0, 0, &efiStatus);
	if (status != B_OK)
		return status;

	status = to_status(efiStatus);
	if (status != B_OK)
		return status;

	if (sNameSize > sizeof(sName))
		return B_ERROR;

	status = ucs2_to_utf8(sName, sNameSize / sizeof(uint16), name, nameSize);
	if (status == B_OK)
		*vendor = sGuid;
	return status;
}


// The attributes of an authenticated variable (UEFI 2.10, 8.2): such a
// write is how Secure Boot keys change, so it is never passed on.
// EFI_VARIABLE_AUTHENTICATED_WRITE_ACCESS (0x10),
// EFI_VARIABLE_TIME_BASED_AUTHENTICATED_WRITE_ACCESS (0x20),
// EFI_VARIABLE_ENHANCED_AUTHENTICATED_ACCESS (0x80).
static const uint32 kAuthenticatedAttributes = 0x10 | 0x20 | 0x80;

static const efi_vendor_guid kGlobalVariableGuid = { 0x8be4df61, 0x93ca,
	0x11d2, { 0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c } };
// db, dbx, dbt, dbr
static const efi_vendor_guid kImageSecurityDatabaseGuid = { 0xd719b2cb,
	0x3d3a, 0x4596, { 0xa3, 0xbc, 0xda, 0xd0, 0x0e, 0x67, 0x65, 0x6f } };
// shim: MokList, MokListX, MokSBState, ...
static const efi_vendor_guid kShimLockGuid = { 0x605dab50, 0xe046, 0x4300,
	{ 0xab, 0xb6, 0x3d, 0xd8, 0x10, 0xdd, 0x8b, 0x23 } };

// Secure Boot variables of the global GUID (UEFI 2.10, table 3.3), and
// OsRecoveryOrder, which is written only with an authenticated write.
static const char* const kSecureBootNames[] = {
	"PK", "KEK", "SecureBoot", "SetupMode", "AuditMode", "DeployedMode",
	"PKDefault", "KEKDefault", "dbDefault", "dbxDefault", "dbtDefault",
	"dbrDefault", "VendorKeys", "SignatureSupport", "OsRecoveryOrder", NULL
};


static bool
same_guid(const efi_vendor_guid& a, const efi_vendor_guid& b)
{
	return memcmp(&a, &b, sizeof(efi_vendor_guid)) == 0;
}


static bool
is_secure_boot_variable(const char* name, const efi_vendor_guid& vendor)
{
	if (same_guid(vendor, kImageSecurityDatabaseGuid)
		|| same_guid(vendor, kShimLockGuid)) {
		return true;
	}
	if (!same_guid(vendor, kGlobalVariableGuid))
		return false;
	for (int32 i = 0; kSecureBootNames[i] != NULL; i++) {
		if (strcmp(name, kSecureBootNames[i]) == 0)
			return true;
	}
	return false;
}


static status_t
efi_set_variable(const char* name, const efi_vendor_guid* vendor,
	uint32 attributes, const void* data, size_t size)
{
	if (name == NULL || name[0] == '\0' || vendor == NULL
		|| (data == NULL && size != 0) || size > kMaxDataSize) {
		return B_BAD_VALUE;
	}
	if ((sSupported & R5_EFI_RT_SET_VARIABLE) == 0)
		return B_NOT_SUPPORTED;
	if ((attributes & kAuthenticatedAttributes) != 0
		|| is_secure_boot_variable(name, *vendor)) {
		ERROR("set_variable(\"%s\") refused: Secure Boot variables are "
			"never written\n", name);
		return B_NOT_ALLOWED;
	}
	if (!caller_allowed("set_variable"))
		return B_NOT_ALLOWED;

	MutexLocker locker(sLock);

	status_t status = utf8_to_ucs2(name, sName, kMaxNameChars);
	if (status != B_OK)
		return status;

	sGuid = *vendor;
	if (size > 0)
		memcpy(sData, data, size);

	// A write to flash can keep interrupts off longer than a read; the
	// longest call is logged by call_firmware().
	uint64 efiStatus;
	status = call_firmware(sSetVariable, (addr_t)sName, (addr_t)&sGuid,
		attributes, size, size > 0 ? (addr_t)sData : 0, &efiStatus);
	if (status != B_OK)
		return status;

	status = to_status(efiStatus);
	if (status != B_OK) {
		ERROR("set_variable(\"%s\", %" B_PRIuSIZE " bytes): %s\n", name,
			size, strerror(status));
	}
	TRACE("set_variable(\"%s\"): %s, %" B_PRIuSIZE " bytes\n", name,
		strerror(status), size);
	return status;
}


//	#pragma mark - module


static bool
efi_disabled_by_settings()
{
	bool disabled = false;
	void* handle = load_driver_settings("kernel");
	if (handle != NULL) {
		disabled = !get_driver_boolean_parameter(handle, "efi_runtime", true,
			true);
		unload_driver_settings(handle);
	}

	handle = load_driver_settings(B_SAFEMODE_DRIVER_SETTINGS);
	if (handle != NULL) {
		if (get_driver_boolean_parameter(handle, "safemode", false, false)
			|| get_driver_boolean_parameter(handle, "disable_efi_runtime",
				false, false)) {
			disabled = true;
		}
		unload_driver_settings(handle);
	}

	return disabled;
}


/*!	Test only (docs/EFI-RUNTIME.md): with "fault_test true" in
	/boot/system/settings/kernel/drivers/efi, jump once into an unmapped
	page of the firmware address space, as broken firmware would, and log whether
	the kernel's firmware-fault hook brought the call back. The module keeps
	working afterwards; a real fault turns it off.
*/
static void
run_fault_test()
{
	void* handle = load_driver_settings("efi");
	if (handle == NULL)
		return;
	bool test = get_driver_boolean_parameter(handle, "fault_test", false,
		false);
	unload_driver_settings(handle);
	if (!test)
		return;

	// Far above any physical address, so never a runtime range.
	const uint64 kUnmapped = 0x00007ff000000000ULL;
	uint64 result = efi_arch_call(kUnmapped, 0, 0, 0, 0, 0);
	dprintf("efi: fault test: jump to %#" B_PRIx64 " %s\n", kUnmapped,
		result == EFI_ARCH_FAULTED ? "recovered" : "NOT recovered");
}


static status_t
efi_init()
{
	size_t size = 0;
	const r5_efi_runtime_args* args = (const r5_efi_runtime_args*)
		get_boot_item(R5_EFI_RUNTIME_BOOT_ITEM, &size);
	if (args == NULL) {
		TRACE("no hand-over from the boot loader (BIOS boot)\n");
		return B_ENTRY_NOT_FOUND;
	}

	if (size < sizeof(r5_efi_runtime_args) || args->size > size
		|| args->magic != R5_EFI_RUNTIME_MAGIC
		|| args->version != R5_EFI_RUNTIME_VERSION) {
		ERROR("hand-over block is not valid\n");
		return B_BAD_DATA;
	}
	if ((args->flags & R5_EFI_RUNTIME_COMPLETE) == 0
		|| (args->flags & R5_EFI_RUNTIME_IDENTITY) == 0) {
		ERROR("runtime map incomplete or not identity mapped (flags %#"
			B_PRIx32 ", SetVirtualAddressMap %#" B_PRIx64 ")\n", args->flags,
			args->set_virtual_status);
		return B_NOT_SUPPORTED;
	}
	if (args->descriptor_offset + (uint64)args->descriptor_count
			* args->descriptor_size > args->size
		|| ((args->flags & R5_EFI_RUNTIME_ATTRIBUTES) != 0
			&& args->attribute_offset + (uint64)args->attribute_count
				* args->attribute_descriptor_size > args->size)) {
		ERROR("hand-over block is truncated\n");
		return B_BAD_DATA;
	}

	if (efi_disabled_by_settings()) {
		dprintf("efi: runtime services turned off in the settings\n");
		return B_NOT_ALLOWED;
	}

	// The table sits in runtime data, which the kernel does not map; read
	// it through the physical address (identity mapped for the firmware).
	efi_runtime_services table;
	if (vm_memcpy_from_physical(&table, args->runtime_services, sizeof(table),
			false) != B_OK
		|| table.Hdr.Signature != EFI_RUNTIME_SERVICES_SIGNATURE
		|| table.Hdr.HeaderSize < sizeof(table)) {
		ERROR("runtime services table at %#" B_PRIx64 " is not valid\n",
			args->runtime_services);
		return B_BAD_DATA;
	}

	sGetVariable = (addr_t)table.GetVariable;
	sGetNextVariableName = (addr_t)table.GetNextVariableName;
	sSetVariable = (addr_t)table.SetVariable;
	sSupported = args->supported;
	if (sGetVariable == 0)
		sSupported &= ~R5_EFI_RT_GET_VARIABLE;
	if (sGetNextVariableName == 0)
		sSupported &= ~R5_EFI_RT_GET_NEXT_VARIABLE_NAME;
	if (sSetVariable == 0)
		sSupported &= ~R5_EFI_RT_SET_VARIABLE;
	if ((sSupported & (R5_EFI_RT_GET_VARIABLE
			| R5_EFI_RT_GET_NEXT_VARIABLE_NAME)) == 0) {
		ERROR("the firmware offers no variable services after boot\n");
		return B_NOT_SUPPORTED;
	}

	status_t status = efi_arch_init(args);
	if (status != B_OK) {
		ERROR("no runtime address space: %s\n", strerror(status));
		return status;
	}

	run_fault_test();

	sBroken = false;
	dprintf("efi: runtime services ready, revision %" B_PRIu32 ".%" B_PRIu32
		", %" B_PRIu32 " ranges, attributes table %s, services %#" B_PRIx32
		"\n", table.Hdr.Revision >> 16, table.Hdr.Revision & 0xffff,
		args->descriptor_count,
		(args->flags & R5_EFI_RUNTIME_ATTRIBUTES) != 0 ? "yes" : "no",
		sSupported);
	return B_OK;
}


static status_t
efi_std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			return efi_init();
		case B_MODULE_UNINIT:
			efi_arch_uninit();
			return B_OK;
		default:
			return B_ERROR;
	}
}


static efi_module_info sEFIModule = {
	{
		B_EFI_MODULE_NAME,
		B_KEEP_LOADED,
		efi_std_ops
	},

	efi_get_variable,
	efi_get_next_variable_name,
	efi_set_variable
};


module_info* modules[] = {
	(module_info*)&sEFIModule,
	NULL
};
