/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	/dev/misc/efi_vars: the firmware's boot variables for uid 0, on top of
	the EFI runtime module (generic/efi/v1). The interface and the rules are
	in <r5_efi_vars.h> and docs/EFI-RUNTIME.md. The device is published on
	every start through EFI, so its presence tells the installer how the
	computer started; it cannot be opened when the module does not load.

	Every buffer of the caller is a userland address and is only touched
	with user_memcpy(); the module copies again into its own buffers before
	the firmware sees anything.
*/


#include <r5_boot_try.h>
#include <r5_efi_vars.h>

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <KernelExport.h>

#include <boot/r5_efi_runtime.h>
#include <boot_item.h>
#include <kernel.h>


#define ERROR(x...) dprintf("efi_vars: " x)


int32 api_version = B_CUR_DRIVER_API_VERSION;


static const char* sDeviceNames[] = {
	"misc/efi_vars",
	NULL
};

static const efi_vendor_guid kGlobalVariableGuid = { 0x8be4df61, 0x93ca,
	0x11d2, { 0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c } };
static const efi_vendor_guid kR5VendorGuid = R5_VENDOR_GUID_INIT;

// A boot variable is small; the largest load option R5 writes is far
// below this.
static const uint32 kMaxWriteSize = 4096;
static const uint32 kMaxReadSize = 64 * 1024;
// UTF-8 of the longest name the module takes (1023 UCS-2 characters)
static const size_t kLongNameSize = 1024 * 3;

static efi_module_info* sEFI = NULL;


static bool
is_global(const efi_vendor_guid& vendor)
{
	return memcmp(&vendor, &kGlobalVariableGuid, sizeof(vendor)) == 0;
}


/*!	The boot counter (<r5_boot_try.h>, docs/BOOT-TRY.md): the one variable
	of R5's own vendor GUID this device knows.
*/
static bool
is_boot_try(const r5_efi_vars_request& request)
{
	return memcmp(&request.vendor, &kR5VendorGuid, sizeof(kR5VendorGuid)) == 0
		&& strcmp(request.name, R5_BOOT_TRY_NAME) == 0;
}


static bool
is_boot_option_name(const char* name)
{
	if (strncmp(name, "Boot", 4) != 0 || strlen(name) != 8)
		return false;
	for (int32 i = 4; i < 8; i++) {
		char c = name[i];
		if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')))
			return false;
	}
	return true;
}


/*!	The only writes this device passes on (<r5_efi_vars.h>). */
static status_t
check_write(const r5_efi_vars_request& request)
{
	if (is_boot_try(request)) {
		// Its contents are checked in do_set(), on the kernel's copy.
		if (request.attributes != R5_BOOT_TRY_ATTRIBUTES)
			return B_NOT_ALLOWED;
		if (request.data_size != 0
			&& request.data_size != sizeof(r5_boot_try)) {
			return B_BAD_VALUE;
		}
		return B_OK;
	}
	if (!is_global(request.vendor))
		return B_NOT_ALLOWED;
	// Also for a delete: the firmware deletes with the attributes the
	// variable has, as Linux's efivarfs does.
	if (request.attributes != R5_EFI_BOOT_VARIABLE_ATTRIBUTES)
		return B_NOT_ALLOWED;
	if (request.data_size > kMaxWriteSize)
		return B_BAD_VALUE;

	if (strcmp(request.name, "BootOrder") == 0) {
		// Deleting the order is never needed; an odd size is not a list
		// of 16-bit numbers.
		if (request.data_size == 0 || request.data_size % 2 != 0)
			return B_BAD_VALUE;
		return B_OK;
	}
	if (strcmp(request.name, "BootNext") == 0) {
		if (request.data_size != 0 && request.data_size != 2)
			return B_BAD_VALUE;
		return B_OK;
	}
	if (is_boot_option_name(request.name)) {
		// EFI_LOAD_OPTION: attributes, path list length, at least the
		// description's terminator and an end node.
		if (request.data_size != 0 && request.data_size < 4 + 2 + 2 + 4)
			return B_BAD_VALUE;
		return B_OK;
	}
	return B_NOT_ALLOWED;
}


static status_t
read_request(void* buffer, r5_efi_vars_request& request)
{
	// The whole range, not only its start: ARM64 and RISC-V have no
	// non-canonical hole between user and kernel addresses.
	if (buffer == NULL
		|| !is_user_address_range(buffer, sizeof(r5_efi_vars_request))) {
		return B_BAD_ADDRESS;
	}
	if (user_memcpy(&request, buffer, sizeof(request)) != B_OK)
		return B_BAD_ADDRESS;
	if (request.size != sizeof(request))
		return B_BAD_VALUE;
	if (strnlen(request.name, sizeof(request.name)) == sizeof(request.name))
		return B_BAD_VALUE;
	if (request.data_size != 0 && (request.data == NULL
			|| !is_user_address_range(request.data, request.data_size))) {
		return B_BAD_ADDRESS;
	}
	return B_OK;
}


static status_t
do_get(void* buffer)
{
	r5_efi_vars_request request;
	status_t status = read_request(buffer, request);
	if (status != B_OK)
		return status;
	if (request.name[0] == '\0')
		return B_BAD_VALUE;
	if (!is_global(request.vendor) && !is_boot_try(request))
		return B_NOT_ALLOWED;

	size_t size = request.data_size < kMaxReadSize
		? request.data_size : kMaxReadSize;
	void* data = NULL;
	if (size > 0) {
		data = malloc(size);
		if (data == NULL)
			return B_NO_MEMORY;
	}

	uint32 attributes = 0;
	status = sEFI->get_variable(request.name, &request.vendor, data, &size,
		&attributes);
	if (status == B_OK && size > 0
		&& user_memcpy(request.data, data, size) != B_OK) {
		status = B_BAD_ADDRESS;
	}
	free(data);
	if (status != B_OK && status != B_BUFFER_OVERFLOW)
		return status;

	request.data_size = size;
	request.attributes = attributes;
	if (user_memcpy(buffer, &request, sizeof(request)) != B_OK)
		return B_BAD_ADDRESS;
	return status;
}


static status_t
do_set(void* buffer)
{
	r5_efi_vars_request request;
	status_t status = read_request(buffer, request);
	if (status != B_OK)
		return status;
	if (request.name[0] == '\0')
		return B_BAD_VALUE;

	status = check_write(request);
	if (status != B_OK) {
		ERROR("write of \"%s\" refused: %s\n", request.name,
			strerror(status));
		return status;
	}

	void* data = NULL;
	if (request.data_size > 0) {
		data = malloc(request.data_size);
		if (data == NULL)
			return B_NO_MEMORY;
		if (user_memcpy(data, request.data, request.data_size) != B_OK) {
			free(data);
			return B_BAD_ADDRESS;
		}
	}
	if (data != NULL && is_boot_try(request)
		&& !r5_boot_try_valid(data, request.data_size)) {
		free(data);
		ERROR("write of \"%s\" refused: not a valid boot counter\n",
			request.name);
		return B_BAD_VALUE;
	}

	status = sEFI->set_variable(request.name, &request.vendor,
		request.attributes, data, request.data_size);
	free(data);
	dprintf("efi_vars: %s \"%s\" (%" B_PRIu32 " bytes): %s\n",
		request.data_size > 0 ? "wrote" : "deleted", request.name,
		request.data_size, strerror(status));
	return status;
}


static status_t
do_next_name(void* buffer)
{
	r5_efi_vars_request request;
	status_t status = read_request(buffer, request);
	if (status != B_OK)
		return status;

	char* name = (char*)malloc(kLongNameSize);
	if (name == NULL)
		return B_NO_MEMORY;
	strlcpy(name, request.name, kLongNameSize);

	efi_vendor_guid vendor = request.vendor;
	while (true) {
		status = sEFI->get_next_variable_name(name, kLongNameSize, &vendor);
		if (status != B_OK) {
			free(name);
			return status;
		}
		if (strlen(name) < sizeof(request.name))
			break;
		// Too long for the request: skip it.
	}

	strlcpy(request.name, name, sizeof(request.name));
	free(name);
	request.vendor = vendor;
	if (user_memcpy(buffer, &request, sizeof(request)) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


//	#pragma mark - device hooks


static status_t
efi_vars_open(const char* name, uint32 flags, void** _cookie)
{
	*_cookie = NULL;
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	// Safe mode, "efi_runtime false", or firmware without variable services
	if (sEFI == NULL)
		return B_NOT_SUPPORTED;
	return B_OK;
}


static status_t
efi_vars_close(void* cookie)
{
	return B_OK;
}


static status_t
efi_vars_free(void* cookie)
{
	return B_OK;
}


static status_t
efi_vars_control(void* cookie, uint32 op, void* buffer, size_t length)
{
	// The device is opened by uid 0 only, but a descriptor can be handed
	// on; check again for every call.
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

	switch (op) {
		case R5_EFI_VARS_GET:
			return do_get(buffer);
		case R5_EFI_VARS_SET:
			return do_set(buffer);
		case R5_EFI_VARS_NEXT_NAME:
			return do_next_name(buffer);
		default:
			return B_DEV_INVALID_IOCTL;
	}
}


static status_t
efi_vars_read(void* cookie, off_t position, void* buffer, size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static status_t
efi_vars_write(void* cookie, off_t position, const void* buffer,
	size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static device_hooks sHooks = {
	efi_vars_open,
	efi_vars_close,
	efi_vars_free,
	efi_vars_control,
	efi_vars_read,
	efi_vars_write
};


//	#pragma mark - driver


status_t
init_hardware()
{
	// Only the EFI boot loader hands this over: no device on a BIOS start.
	return get_boot_item(R5_EFI_RUNTIME_BOOT_ITEM, NULL) != NULL
		? B_OK : B_ERROR;
}


status_t
init_driver()
{
	// Without the module the device is there, but open() refuses.
	if (get_module(B_EFI_MODULE_NAME, (module_info**)&sEFI) != B_OK)
		sEFI = NULL;
	return B_OK;
}


void
uninit_driver()
{
	if (sEFI != NULL)
		put_module(B_EFI_MODULE_NAME);
	sEFI = NULL;
}


const char**
publish_devices()
{
	return sDeviceNames;
}


device_hooks*
find_device(const char* name)
{
	return &sHooks;
}
