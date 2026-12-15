/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include "SetupState.h"

#include <windows.h>
#include <sddl.h>
#include <shlobj.h>

#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static const wchar_t* kRunOnceKey
	= L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
static const wchar_t* kRunOnceValue = L"R5 Setup";
// Owned by the administrators (an elevated administrator may give that
// owner; Windows would otherwise make the signed-in account the owner), and
// protected, not inherited: full access for SYSTEM and the administrators,
// for the folder and what is made in it; nobody else can open it.
static const wchar_t* kFolderSecurity
	= L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";
static const char* kStateName = "state";
static const int kStateVersion = 1;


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


SetupState::SetupState()
	:
	fInitStatus(-1),
	fStep(0)
{
	fInitStatus = _Read();
}


std::string
SetupState::Folder()
{
	PWSTR programData = NULL;
	std::string folder;
	if (SHGetKnownFolderPath(FOLDERID_ProgramData, 0, NULL, &programData)
			== S_OK) {
		folder = narrow(programData) + "\\R5 Setup";
	}
	CoTaskMemFree(programData);
	return folder;
}


std::string
SetupState::RoomJournal()
{
	return Folder() + "\\room.journal";
}


std::string
SetupState::StartJournal()
{
	return Folder() + "\\start.journal";
}


int
SetupState::Begin(const std::string& command)
{
	if (fInitStatus == 0) {
		fLastError = "an install is already in the journal";
		return -1;
	}
	std::string folder = Folder();
	if (folder.empty()) {
		fLastError = "ProgramData was not found";
		return -1;
	}
	SECURITY_ATTRIBUTES attributes;
	attributes.nLength = sizeof(attributes);
	attributes.bInheritHandle = FALSE;
	if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kFolderSecurity,
			SDDL_REVISION_1, &attributes.lpSecurityDescriptor, NULL)) {
		return _SetError("the folder's security", GetLastError());
	}
	BOOL made = CreateDirectoryW(widen(folder).c_str(), &attributes);
	DWORD error = GetLastError();
	LocalFree(attributes.lpSecurityDescriptor);
	if (!made) {
		// Someone else may have made it, with their own rights on it: R5
		// Setup only uses a folder it made itself.
		if (error == ERROR_ALREADY_EXISTS) {
			fLastError = "\"" + folder + "\" is already there; remove it "
				"and start R5 Setup again";
			return -1;
		}
		return _SetError("the journal's folder", error);
	}
	fStep = STEP_JOURNAL;
	fCommand = command;
	if (_Write() != 0 || KeepResume() != 0)
		return -1;
	fInitStatus = 0;
	return 0;
}


bool
SetupState::_FolderTrusted()
{
	// The folder Begin() made belongs to the administrators (or to SYSTEM);
	// a folder of anyone else is not read.
	std::wstring folder = widen(Folder());
	DWORD attributes = GetFileAttributesW(folder.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES
		|| (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0
		|| (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
		return false;
	}
	DWORD size = 0;
	GetFileSecurityW(folder.c_str(), OWNER_SECURITY_INFORMATION, NULL, 0,
		&size);
	if (size == 0)
		return false;
	std::string buffer(size, '\0');
	PSECURITY_DESCRIPTOR descriptor = (PSECURITY_DESCRIPTOR)&buffer[0];
	PSID owner = NULL;
	BOOL defaulted = FALSE;
	if (!GetFileSecurityW(folder.c_str(), OWNER_SECURITY_INFORMATION,
			descriptor, size, &size)
		|| !GetSecurityDescriptorOwner(descriptor, &owner, &defaulted)
		|| owner == NULL) {
		return false;
	}
	return IsWellKnownSid(owner, WinBuiltinAdministratorsSid)
		|| IsWellKnownSid(owner, WinLocalSystemSid);
}


int
SetupState::SetStep(int step)
{
	if (fInitStatus != 0) {
		fLastError = "no install in the journal";
		return -1;
	}
	if (step < STEP_JOURNAL || step > STEP_DONE) {
		fLastError = "not a step";
		return -1;
	}
	fStep = step;
	return _Write();
}


int
SetupState::KeepResume()
{
	std::wstring command = widen(fCommand);
	LSTATUS status = RegSetKeyValueW(HKEY_LOCAL_MACHINE, kRunOnceKey,
		kRunOnceValue, REG_SZ, command.c_str(),
		(DWORD)((command.size() + 1) * sizeof(wchar_t)));
	if (status != ERROR_SUCCESS)
		return _SetError("the RunOnce entry", status);
	return 0;
}


bool
SetupState::HasResume() const
{
	return RegGetValueW(HKEY_LOCAL_MACHINE, kRunOnceKey, kRunOnceValue,
		RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}


int
SetupState::Finish()
{
	LSTATUS status = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kRunOnceKey,
		kRunOnceValue);
	if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
		return _SetError("the RunOnce entry", status);
	std::string folder = Folder();
	const std::string files[] = {
		folder + "\\" + kStateName, RoomJournal(), StartJournal(),
		folder + "\\" + kStateName + ".new"
	};
	for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
		if (!DeleteFileW(widen(files[i]).c_str())
			&& GetLastError() != ERROR_FILE_NOT_FOUND) {
			return _SetError(files[i].c_str(), GetLastError());
		}
	}
	if (!RemoveDirectoryW(widen(folder).c_str())
		&& GetLastError() != ERROR_FILE_NOT_FOUND) {
		return _SetError("the journal's folder", GetLastError());
	}
	fInitStatus = 1;
	fStep = 0;
	return 0;
}


int
SetupState::_Read()
{
	std::string path = Folder() + "\\" + kStateName;
	if (GetFileAttributesW(widen(Folder()).c_str())
			== INVALID_FILE_ATTRIBUTES) {
		return 1;
	}
	if (!_FolderTrusted()) {
		fLastError = "the journal's folder does not belong to the "
			"administrators";
		return -1;
	}
	FILE* file = _wfopen(widen(path).c_str(), L"rb");
	if (file == NULL)
		return 1;
	char line[1024];
	int version = 0;
	while (fgets(line, sizeof(line), file) != NULL) {
		line[strcspn(line, "\r\n")] = '\0';
		char* equals = strchr(line, '=');
		if (equals == NULL)
			continue;
		*equals = '\0';
		const char* value = equals + 1;
		if (strcmp(line, "version") == 0)
			version = atoi(value);
		else if (strcmp(line, "step") == 0)
			fStep = atoi(value);
		else if (strcmp(line, "command") == 0)
			fCommand = value;
	}
	fclose(file);
	if (version != kStateVersion || fStep < STEP_JOURNAL
		|| fStep > STEP_DONE) {
		fLastError = "the journal is not one of this R5 Setup";
		return -1;
	}
	return 0;
}


int
SetupState::_Write()
{
	// Written under another name and moved over the old one, so a power
	// cut leaves the old state or the new one, never half of one.
	std::string path = Folder() + "\\" + kStateName;
	std::string temporary = path + ".new";
	FILE* file = _wfopen(widen(temporary).c_str(), L"wb");
	if (file == NULL)
		return _SetError("the journal", GetLastError());
	fprintf(file, "version=%d\nstep=%d\ncommand=%s\n", kStateVersion, fStep,
		fCommand.c_str());
	bool ok = fflush(file) == 0
		&& FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)));
	fclose(file);
	if (!ok || !MoveFileExW(widen(temporary).c_str(), widen(path).c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		return _SetError("the journal", GetLastError());
	}
	return 0;
}


int
SetupState::_SetError(const char* what, unsigned long error)
{
	char message[256];
	snprintf(message, sizeof(message), "%s: Windows error %lu", what, error);
	fLastError = message;
	return -1;
}
