/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include "SetupState.h"

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <shlobj.h>

#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ProgramCopy.h"
#include "UninstallEntry.h"


static const wchar_t* kRunOnceKey
	= L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
static const wchar_t* kRunOnceValue = L"R5 Setup";
// Owned by the administrators (an elevated administrator may give that
// owner; Windows would otherwise make the signed-in account the owner), and
// protected, not inherited: full access for SYSTEM and the administrators,
// for the folder and what is made in it; nobody else can open it.
// is_trusted() accepts nothing looser.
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


static bool
is_administrators(PSID sid)
{
	return IsWellKnownSid(sid, WinBuiltinAdministratorsSid)
		|| IsWellKnownSid(sid, WinLocalSystemSid);
}


/*!	Whether \a path is a real folder that belongs to the administrators (or
	SYSTEM) and that nobody else has any right to. Asked of one open handle,
	so all the answers are about the same folder; a link is not followed.
*/
static bool
is_trusted(const std::wstring& path)
{
	HANDLE folder = CreateFileW(path.c_str(),
		READ_CONTROL | FILE_READ_ATTRIBUTES,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	if (folder == INVALID_HANDLE_VALUE)
		return false;
	BY_HANDLE_FILE_INFORMATION info;
	PSID owner = NULL;
	PACL acl = NULL;
	PSECURITY_DESCRIPTOR descriptor = NULL;
	bool trusted = GetFileInformationByHandle(folder, &info)
		&& (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0
		&& (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0
		&& GetSecurityInfo(folder, SE_FILE_OBJECT,
			OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner,
			NULL, &acl, NULL, &descriptor) == ERROR_SUCCESS
		// No list at all means everything for everyone.
		&& owner != NULL && acl != NULL && is_administrators(owner);
	ACL_SIZE_INFORMATION size = {};
	trusted = trusted
		&& GetAclInformation(acl, &size, sizeof(size), AclSizeInformation);
	for (DWORD i = 0; trusted && i < size.AceCount; i++) {
		void* entry;
		if (!GetAce(acl, i, &entry)) {
			trusted = false;
			break;
		}
		BYTE type = ((ACE_HEADER*)entry)->AceType;
		if (type == ACCESS_DENIED_ACE_TYPE)
			continue;
		trusted = type == ACCESS_ALLOWED_ACE_TYPE
			&& is_administrators(&((ACCESS_ALLOWED_ACE*)entry)->SidStart);
	}
	if (descriptor != NULL)
		LocalFree(descriptor);
	CloseHandle(folder);
	return trusted;
}


/*!	Makes the folder \a path with R5 Setup's rights; Windows' error, which
	is ERROR_ALREADY_EXISTS when there is something of that name. */
static DWORD
make_folder(const std::wstring& path)
{
	SECURITY_ATTRIBUTES attributes;
	attributes.nLength = sizeof(attributes);
	attributes.bInheritHandle = FALSE;
	if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kFolderSecurity,
			SDDL_REVISION_1, &attributes.lpSecurityDescriptor, NULL)) {
		return GetLastError();
	}
	DWORD error = CreateDirectoryW(path.c_str(), &attributes) ? ERROR_SUCCESS
		: GetLastError();
	LocalFree(attributes.lpSecurityDescriptor);
	return error;
}


SetupState::SetupState()
	:
	fInitStatus(-1),
	fStep(0),
	fPartitionsBytes(0)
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
SetupState::DownloadFolder()
{
	return Folder() + "\\download";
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


std::string
SetupState::RemovalJournal()
{
	return Folder() + "\\remove.journal";
}


bool
SetupState::RemovalStopped()
{
	return _FolderTrusted()
		&& GetFileAttributesW(widen(RemovalJournal()).c_str())
			!= INVALID_FILE_ATTRIBUTES;
}


/*!	Deletes the files in \a folder that match \a pattern, and with
	\a remove the folder too. Folders in it stay: R5 Setup makes none. A
	link in the folder's place is removed, not followed. Nothing here is left
	for the next restart: the same names are used again. True when everything
	is gone.
*/
static bool
delete_files(const std::wstring& folder, const wchar_t* pattern, bool remove)
{
	DWORD attributes = GetFileAttributesW(folder.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES)
		return true;
	if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
		return RemoveDirectoryW(folder.c_str()) != 0;

	DWORD error = ERROR_SUCCESS;
	WIN32_FIND_DATAW entry;
	HANDLE find = FindFirstFileW((folder + L"\\" + pattern).c_str(), &entry);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
				continue;
			if (!DeleteFileW((folder + L"\\" + entry.cFileName).c_str()))
				error = GetLastError();
		} while (FindNextFileW(find, &entry));
		FindClose(find);
	}
	if (error != ERROR_SUCCESS) {
		SetLastError(error);
		return false;
	}
	return !remove || RemoveDirectoryW(folder.c_str()) != 0;
}


int
SetupState::PrepareFolder()
{
	std::string folder = Folder();
	if (folder.empty()) {
		fLastError = "ProgramData was not found";
		return -1;
	}
	DWORD error = make_folder(widen(folder));
	if (error == ERROR_ALREADY_EXISTS) {
		// An earlier R5 Setup left it: used again. Someone else may have
		// made it, with their own rights on it: that one is not used, and
		// giving it other rights would not reach what is in it already.
		if (!_FolderTrusted()) {
			fLastError = "\"" + folder + "\" was not made by R5 Setup; "
				"remove it and start R5 Setup again";
			return -1;
		}
	} else if (error != ERROR_SUCCESS)
		return _SetError("the journal's folder", error);
	return 0;
}


int
SetupState::Begin(const std::string& program, const std::string& arguments)
{
	if (fInitStatus == 0) {
		fLastError = "an install is already in the journal";
		return -1;
	}
	if (PrepareFolder() != 0)
		return -1;
	if (RemovalStopped()) {
		fLastError = "an uninstall did not finish";
		return -1;
	}
	// Old journals say nothing about this install.
	if (!_Empty(true))
		return _SetError("the journal's folder", GetLastError());

	std::string copy;
	if (_CopyProgram(program, copy) != 0)
		return -1;
	fStep = STEP_JOURNAL;
	fCommand = "\"" + copy + "\" " + arguments;
	if (_Write() != 0 || KeepResume() != 0)
		return -1;
	fInitStatus = 0;
	return 0;
}


/*!	RunOnce starts this copy with an administrator's rights. The program
	itself is often in Downloads, where every program of that person can
	replace it.
*/
int
SetupState::_CopyProgram(const std::string& program, std::string& copy)
{
	std::wstring path;
	DWORD error = r5_copy_program(widen(program), widen(Folder()), path);
	if (error != ERROR_SUCCESS)
		return _SetError("the copy of R5 Setup", error);
	copy = narrow(path.c_str());
	return 0;
}


/*!	Empties the folder: the download, the journals and the copies of R5
	Setup. The folder itself stays.
*/
bool
SetupState::_Empty(bool keepDownload)
{
	std::wstring folder = widen(Folder());
	bool later;
	return (keepDownload
			|| delete_files(widen(DownloadFolder()), L"*", true))
		&& r5_delete_programs(folder, L"", later)
		&& delete_files(folder, L"*.journal*", false)
		&& delete_files(folder, L"state*", false);
}


int
SetupState::PrepareDownloadFolder()
{
	std::wstring folder = widen(DownloadFolder());
	DWORD error = make_folder(folder);
	if (error == ERROR_ALREADY_EXISTS && !is_trusted(folder)) {
		// Not made by R5 Setup: nothing in it is used.
		if (!delete_files(folder, L"*", true))
			return _SetError("the download's folder", GetLastError());
		error = make_folder(folder);
	}
	if (error != ERROR_SUCCESS && error != ERROR_ALREADY_EXISTS)
		return _SetError("the download's folder", error);
	if (!is_trusted(folder)) {
		fLastError = "the download's folder can't be used";
		return -1;
	}
	return 0;
}


bool
SetupState::_FolderTrusted()
{
	return is_trusted(widen(Folder()));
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
SetupState::Finish(bool keepDownload)
{
	LSTATUS status = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kRunOnceKey,
		kRunOnceValue);
	if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
		return _SetError("the RunOnce entry", status);
	// The state first: without it there is no install to undo, whatever
	// else stays behind.
	std::string state = Folder() + "\\" + kStateName;
	if (!DeleteFileW(widen(state).c_str())
		&& GetLastError() != ERROR_FILE_NOT_FOUND
		&& GetLastError() != ERROR_PATH_NOT_FOUND) {
		return _SetError("the journal", GetLastError());
	}
	fInitStatus = 1;
	fStep = 0;
	if (!_Empty(keepDownload))
		return _SetError("the journal's folder", GetLastError());
	std::wstring folder = widen(Folder());
	if (!keepDownload && !RemoveDirectoryW(folder.c_str())
		&& GetLastError() != ERROR_FILE_NOT_FOUND) {
		// The copy of R5 Setup in it still runs. Windows removes the folder
		// after it, unless something was put in it since.
		MoveFileExW(folder.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
	}
	return 0;
}


int
SetupState::Complete(const std::string& program, bool& _listed)
{
	if (fInitStatus != 0 || fStep != STEP_DONE) {
		fLastError = "no finished install in the journal";
		return -1;
	}
	std::string error;
	_listed = r5_uninstall_register(program, fPartitionsBytes, error) == 0;
	if (Finish() != 0)
		return -1;
	if (!_listed) {
		fLastError = error;
		return -1;
	}
	return 0;
}


void
SetupState::CleanUp()
{
	SetupState state;
	// The journal of an uninstall that stopped is still needed.
	if (state.InitCheck() == 1 && _FolderTrusted() && !RemovalStopped())
		state.Finish();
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
		else if (strcmp(line, "bytes") == 0)
			fPartitionsBytes = strtoull(value, NULL, 10);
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
	fprintf(file, "version=%d\nstep=%d\nbytes=%llu\ncommand=%s\n", kStateVersion,
		fStep, (unsigned long long)fPartitionsBytes, fCommand.c_str());
	bool ok = fflush(file) == 0 && ferror(file) == 0
		&& FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)));
	ok = fclose(file) == 0 && ok;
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
