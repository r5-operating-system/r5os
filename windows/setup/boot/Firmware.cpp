/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include "Firmware.h"

#include <windows.h>


bool
r5_firmware_enable_privilege()
{
	HANDLE token;
	if (!OpenProcessToken(GetCurrentProcess(),
			TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
		return false;
	}
	TOKEN_PRIVILEGES privileges;
	privileges.PrivilegeCount = 1;
	privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
	bool ok = LookupPrivilegeValueW(NULL, L"SeSystemEnvironmentPrivilege",
			&privileges.Privileges[0].Luid)
		&& AdjustTokenPrivileges(token, FALSE, &privileges, 0, NULL, NULL)
		&& GetLastError() == ERROR_SUCCESS;
	CloseHandle(token);
	return ok;
}


int
r5_firmware_secure_boot()
{
	unsigned char value = 0;
	DWORD length = GetFirmwareEnvironmentVariableExW(L"SecureBoot",
		R5_EFI_GLOBAL_GUID_W, &value, sizeof(value), NULL);
	if (length == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
		// UEFI firmware without Secure Boot doesn't have the variable.
		return 0;
	}
	if (length != 1)
		return -1;
	return value != 0 ? 1 : 0;
}
