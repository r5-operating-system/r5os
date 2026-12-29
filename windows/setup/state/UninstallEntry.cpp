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
	std::string folder = program_folder();
	return folder.empty() ? folder : folder + "\\R5Setup.exe";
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


/*!	Whether the two names are one file, also through another spelling. */
static bool
is_same_file(const std::string& a, const std::string& b)
{
	const std::string* names[2] = { &a, &b };
	BY_HANDLE_FILE_INFORMATION info[2];
	for (int i = 0; i < 2; i++) {
		HANDLE file = CreateFileW(widen(*names[i]).c_str(), 0,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
			OPEN_EXISTING, 0, NULL);
		if (file == INVALID_HANDLE_VALUE)
			return false;
		bool ok = GetFileInformationByHandle(file, &info[i]) != 0;
		CloseHandle(file);
		if (!ok)
			return false;
	}
	return info[0].dwVolumeSerialNumber == info[1].dwVolumeSerialNumber
		&& info[0].nFileIndexHigh == info[1].nFileIndexHigh
		&& info[0].nFileIndexLow == info[1].nFileIndexLow;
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
	std::string program = r5_uninstall_program();
	// R5 Setup may have been started from that very copy.
	if (!is_same_file(setupProgram, program)
		&& !CopyFileW(widen(setupProgram).c_str(), widen(program).c_str(),
			FALSE)) {
		return set_error(error, "the copy of R5 Setup", GetLastError());
	}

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
	return 0;
}


int
r5_uninstall_unregister(std::string& error)
{
	LSTATUS status = RegDeleteKeyW(HKEY_LOCAL_MACHINE, kUninstallKey);
	if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
		return set_error(error, "the uninstall entry", status);
	std::string program = r5_uninstall_program();
	std::string folder = program_folder();
	if (program.empty())
		return 0;
	if (!DeleteFileW(widen(program).c_str())
		&& GetLastError() != ERROR_FILE_NOT_FOUND
		&& GetLastError() != ERROR_PATH_NOT_FOUND) {
		// The uninstall runs from this copy: it goes at the next restart.
		if (!MoveFileExW(widen(program).c_str(), NULL,
				MOVEFILE_DELAY_UNTIL_REBOOT)) {
			return set_error(error, "the copy of R5 Setup", GetLastError());
		}
		MoveFileExW(widen(folder).c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
		return 0;
	}
	if (!RemoveDirectoryW(widen(folder).c_str())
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
