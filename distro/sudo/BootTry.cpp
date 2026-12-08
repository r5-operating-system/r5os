/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The boot counter R5BootTry for sudo_server (docs/BOOT-TRY.md). See
 * BootTry.h. Every write is the whole variable and is read back; the
 * efi_vars driver checks the contents again with r5_boot_try_valid().
 */


#include "BootTry.h"

#include <r5_efi_vars.h>

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <syslog.h>
#include <unistd.h>


namespace {


static const efi_vendor_guid kR5VendorGuid = R5_VENDOR_GUID_INIT;


class BootTryVariable {
public:
	BootTryVariable()
	{
		fDevice = open(R5_EFI_VARS_DEVICE, O_RDWR | O_CLOEXEC);
		fStatus = fDevice >= 0 ? B_OK
			: (errno == ENOENT ? B_NOT_SUPPORTED : errno);
	}

	~BootTryVariable()
	{
		if (fDevice >= 0)
			close(fDevice);
	}

	status_t InitCheck() const { return fStatus; }

	status_t Read(r5_boot_try& bootTry)
	{
		r5_efi_vars_request request;
		_Prepare(request);
		request.data = &bootTry;
		request.data_size = sizeof(bootTry);
		if (ioctl(fDevice, R5_EFI_VARS_GET, &request, sizeof(request)) != 0)
			return errno == B_BUFFER_OVERFLOW ? B_BAD_DATA : errno;
		if (request.attributes != R5_BOOT_TRY_ATTRIBUTES
			|| !r5_boot_try_valid(&bootTry, request.data_size)) {
			return B_BAD_DATA;
		}
		return B_OK;
	}

	// NULL deletes; deleting a variable that is not there is not an error.
	status_t Write(const r5_boot_try* bootTry)
	{
		r5_efi_vars_request request;
		_Prepare(request);
		request.attributes = R5_BOOT_TRY_ATTRIBUTES;
		r5_boot_try copy;
		if (bootTry != NULL) {
			copy = *bootTry;
			request.data = &copy;
			request.data_size = sizeof(copy);
		}
		if (ioctl(fDevice, R5_EFI_VARS_SET, &request, sizeof(request)) != 0) {
			status_t status = errno;
			if (bootTry == NULL && status == B_ENTRY_NOT_FOUND)
				return B_OK;
			return status;
		}

		r5_boot_try check;
		status_t status = Read(check);
		if (bootTry == NULL)
			return status == B_ENTRY_NOT_FOUND ? B_OK : B_ERROR;
		if (status != B_OK)
			return status;
		return memcmp(&check, &copy, sizeof(copy)) == 0 ? B_OK : B_ERROR;
	}

private:
	void _Prepare(r5_efi_vars_request& request)
	{
		memset(&request, 0, sizeof(request));
		request.size = sizeof(request);
		strlcpy(request.name, R5_BOOT_TRY_NAME, sizeof(request.name));
		request.vendor = kR5VendorGuid;
	}

	int			fDevice;
	status_t	fStatus;
};


}	// namespace


status_t
boot_try_read(r5_boot_try& bootTry)
{
	BootTryVariable variable;
	if (variable.InitCheck() != B_OK)
		return variable.InitCheck();
	return variable.Read(bootTry);
}


status_t
boot_try_arm(const char* fallbackState)
{
	r5_boot_try bootTry;
	if (fallbackState == NULL || !r5_boot_try_arm(&bootTry, fallbackState))
		return B_BAD_VALUE;

	BootTryVariable variable;
	if (variable.InitCheck() != B_OK)
		return variable.InitCheck();
	status_t status = variable.Write(&bootTry);
	syslog(LOG_INFO, "sudo_server: boot counter armed, fall back to %s: %s",
		fallbackState, strerror(status));
	return status;
}


status_t
boot_try_confirm(bool newestStarted)
{
	BootTryVariable variable;
	if (variable.InitCheck() != B_OK)
		return variable.InitCheck();

	r5_boot_try bootTry;
	status_t status = variable.Read(bootTry);
	if (status == B_ENTRY_NOT_FOUND)
		return B_OK;

	if (status == B_BAD_DATA || newestStarted) {
		// The newest state reached Sign in: nothing to fall back from. A
		// variable the loader ignores goes too.
		status = variable.Write(NULL);
		syslog(LOG_INFO, "sudo_server: boot counter cleared (%s): %s",
			newestStarted ? "newest state started" : "not valid",
			strerror(status));
		return status;
	}
	if (status != B_OK)
		return status;

	if (bootTry.mode == R5_BOOT_TRY_MODE_FELL_BACK
		&& bootTry.failed_starts != 0) {
		// The fall-back state works; it stays the one the loader starts.
		bootTry.failed_starts = 0;
		status = variable.Write(&bootTry);
		syslog(LOG_INFO, "sudo_server: fall-back start confirmed (%s): %s",
			bootTry.fallback_state, strerror(status));
	}
	return status;
}
