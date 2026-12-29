/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include "UninstallEntry.h"

#include <windows.h>
#include <shlobj.h>

#include <stdio.h>

#include "ProgramCopy.h"


static const wchar_t* kUninstallKey = L"SOFTWARE\\Microsoft\\Windows\\"
	L"CurrentVersion\\Uninstall\\R5OperatingSystem";
static const char* kName = "R5 Operating System";


static std::wstring
widen(const std::string& text)
{
	int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, NULL, 0);
	std::wstring result(length > 0 ? length - 1 : 0, L'\0');
	if (length > 1) {
		MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &result[0],
			length);
	}
	return result;
}


static std::string
narrow(const wchar_t* text)
{
	int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL,
		NULL);
	std::string result(length > 0 ? length - 1 : 0, '\0');
	if (length > 1) {
		WideCharToMultiByte(CP_UTF8, 0, text, -1, &result[0], length, NULL,
			NULL);
	}
	return result;
}


static int
set_error(std::string& error, const char* what, unsigned long code)
{
	char message[256];
	snprintf(message, sizeof(message), "%s: Windows error %lu", what, code);
	error = message;
	return -1;
}


static std::string
program_folder()
{
	PWSTR programFiles = NULL;
	std::string folder;
	if (SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, NULL, &programFiles)
			== S_OK) {
		folder = narrow(programFiles) + "\\R5 Setup";
	}
	CoTaskMemFree(programFiles);
	return folder;
}


std::string
r5_uninstall_program()
{
	wchar_t path[1024];
	DWORD size = sizeof(path);
	if (RegGetValueW(HKEY_LOCAL_MACHINE, kUninstallKey, L"DisplayIcon",
			RRF_RT_REG_SZ, NULL, path, &size) != ERROR_SUCCESS) {
		return std::string();
	}
	return narrow(path);
}


static LSTATUS
set_string(HKEY key, const wchar_t* name, const std::string& value)
{
	std::wstring wide = widen(value);
	return RegSetValueExW(key, name, 0, REG_SZ, (const BYTE*)wide.c_str(),
		(DWORD)((wide.size() + 1) * sizeof(wchar_t)));
}


static LSTATUS
set_number(HKEY key, const wchar_t* name, DWORD value)
{
	return RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE*)&value,
		sizeof(value));
}


int
r5_uninstall_register(const std::string& setupProgram,
	uint64_t partitionsBytes, std::string& error)
{
	std::string folder = program_folder();
	if (folder.empty()) {
		error = "Program Files was not found";
		return -1;
	}
	// Program Files gives the folder the administrators' rights.
	if (!CreateDirectoryW(widen(folder).c_str(), NULL)
		&& GetLastError() != ERROR_ALREADY_EXISTS) {
		return set_error(error, "the program's folder", GetLastError());
	}
	std::wstring copy;
	DWORD copyError = r5_copy_program(widen(setupProgram), widen(folder),
		copy);
	if (copyError != ERROR_SUCCESS)
		return set_error(error, "the copy of R5 Setup", copyError);
	std::string program = narrow(copy.c_str());

	HKEY key;
	LSTATUS status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0,
		NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
	if (status != ERROR_SUCCESS)
		return set_error(error, "the uninstall entry", status);
	std::string quoted = "\"" + program + "\"";
	if (status == ERROR_SUCCESS)
		status = set_string(key, L"DisplayName", kName);
	if (status == ERROR_SUCCESS)
		status = set_string(key, L"Publisher", kName);
	if (status == ERROR_SUCCESS)
		status = set_string(key, L"DisplayIcon", program);
	if (status == ERROR_SUCCESS)
		status = set_string(key, L"InstallLocation", folder);
	if (status == ERROR_SUCCESS)
		status = set_string(key, L"UninstallString", quoted + " --uninstall");
	if (status == ERROR_SUCCESS) {
		// In KiB, as Windows shows it.
		uint64_t kilobytes = partitionsBytes / 1024;
		status = set_number(key, L"EstimatedSize",
			kilobytes > 0xffffffffULL ? 0xffffffffUL : (DWORD)kilobytes);
	}
	if (status == ERROR_SUCCESS)
		status = set_number(key, L"NoModify", 1);
	if (status == ERROR_SUCCESS)
		status = set_number(key, L"NoRepair", 1);
	RegCloseKey(key);
	if (status != ERROR_SUCCESS)
		return set_error(error, "the uninstall entry", status);
	// The copies of an earlier install.
	bool later;
	r5_delete_programs(widen(folder), copy, later);
	return 0;
}


int
r5_uninstall_unregister(std::string& error)
{
	LSTATUS status = RegDeleteKeyW(HKEY_LOCAL_MACHINE, kUninstallKey);
	if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
		return set_error(error, "the uninstall entry", status);
	std::wstring folder = widen(program_folder());
	if (folder.empty())
		return 0;
	// The uninstall runs from the copy itself: that goes at the next restart,
	// and the folder after it, unless R5 is installed again before that.
	bool later;
	if (!r5_delete_programs(folder, L"", later))
		return set_error(error, "the copy of R5 Setup", GetLastError());
	if (later)
		MoveFileExW(folder.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
	else if (!RemoveDirectoryW(folder.c_str())
		&& GetLastError() != ERROR_FILE_NOT_FOUND
		&& GetLastError() != ERROR_PATH_NOT_FOUND) {
		return set_error(error, "the program's folder", GetLastError());
	}
	return 0;
}


bool
r5_uninstall_registered()
{
	HKEY key;
	if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, KEY_READ, &key)
			!= ERROR_SUCCESS) {
		return false;
	}
	RegCloseKey(key);
	return true;
}
