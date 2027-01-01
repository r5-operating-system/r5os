/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "SetupFlow.h"

#include "R5SetupChoices.h"
#include "SetupState.h"
#include "Tools.h"
#include "UninstallEntry.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


enum {
	CANCEL_NO,
	CANCEL_ASKED,
	CANCEL_TOO_LATE
};


SetupModel::SetupModel()
	:
	windowsLetter('C'),
	haveRelease(false),
	imageBytes(0),
	haveChecks(false),
	decryptedPercent(0),
	neededMiB(0),
	mostMiB(0),
	diskMiB(0),
	windowsMiB(0),
	windowsFreeMiB(0),
	haveLocale(false),
	r5MiB(0),
	backup(false),
	listed(true)
{
	wchar_t folder[MAX_PATH];
	if (GetWindowsDirectoryW(folder, MAX_PATH) > 0)
		windowsLetter = (char)towupper(folder[0]);
}


SetupModel::~SetupModel()
{
	ClearPassword();
}


void
SetupModel::ClearPassword()
{
	if (!password.empty())
		SecureZeroMemory(&password[0], password.size() * sizeof(wchar_t));
	password.clear();
}


const CheckRow*
SetupModel::Check(const char* name) const
{
	for (const CheckRow& row : checks) {
		if (row.name == name)
			return &row;
	}
	return NULL;
}


bool
SetupModel::ChecksPass() const
{
	if (!haveChecks)
		return false;
	for (const CheckRow& row : checks) {
		if (row.result == "stop" || row.result == "wait")
			return false;
	}
	// A check that gave no answer is not a pass.
	static const char* kNeeded[] = { "uefi", "disk", "health", "space",
		"bitlocker", "secureboot", "faststartup", "power", "update" };
	for (const char* name : kNeeded) {
		if (Check(name) == NULL)
			return false;
	}
	return true;
}


// #pragma mark - SetupFlow


SetupFlow::SetupFlow(HWND window, SetupModel& model)
	:
	fWindow(window),
	fModel(model),
	fThread(NULL),
	fTask(TASK_CHECK),
	fCancelEvent(CreateEventW(NULL, TRUE, FALSE, NULL)),
	fCancel(CANCEL_NO)
{
}


SetupFlow::~SetupFlow()
{
	// The window waits for a running task before it goes (WM_CLOSE).
	if (fThread != NULL) {
		WaitForSingleObject(fThread, INFINITE);
		CloseHandle(fThread);
	}
	if (fCancelEvent != NULL)
		CloseHandle(fCancelEvent);
}


bool
SetupFlow::Start(FlowTask task)
{
	if (fThread != NULL)
		return false;
	fTask = task;
	fCancel = CANCEL_NO;
	if (fCancelEvent != NULL)
		ResetEvent(fCancelEvent);
	fThread = CreateThread(NULL, 0, _Run, this, 0, NULL);
	return fThread != NULL;
}


void
SetupFlow::Joined()
{
	if (fThread == NULL)
		return;
	WaitForSingleObject(fThread, INFINITE);
	CloseHandle(fThread);
	fThread = NULL;
}


bool
SetupFlow::Cancel()
{
	if (InterlockedCompareExchange(&fCancel, CANCEL_ASKED, CANCEL_NO)
			== CANCEL_TOO_LATE) {
		return false;
	}
	if (fCancelEvent != NULL)
		SetEvent(fCancelEvent);
	return true;
}


/*!	Whether the person stopped the install; posts that. After the \a last
	time it asks, Cancel() is too late.
*/
bool
SetupFlow::_Stopped(bool last)
{
	if (InterlockedCompareExchange(&fCancel,
			last ? CANCEL_TOO_LATE : CANCEL_NO, CANCEL_NO) != CANCEL_ASKED) {
		return false;
	}
	_Post(true, 3, L"", 0, "You stopped the installation.");
	return true;
}


bool
SetupFlow::TurnOffFastStartup()
{
	DWORD value = 0;
	return RegSetKeyValueW(HKEY_LOCAL_MACHINE,
		L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Power",
		L"HiberbootEnabled", REG_DWORD, &value, sizeof(value))
			== ERROR_SUCCESS;
}


bool
SetupFlow::CompleteInstall(SetupState& state, bool& _entry)
{
	_entry = false;
	if (state.InitCheck() != 0 || state.Step() < SetupState::STEP_ENTRY)
		return false;
	// The step before the last ends in the firmware: when the entry is there
	// the loader and both partitions are too, whatever the journal still
	// says.
	char letter[2] = { SetupModel().windowsLetter, '\0' };
	ToolResult result;
	_entry = r5_tool_spawn({ "start", "entered", letter }, "", result)
		&& result.exitCode == 0;
	if (state.Step() != SetupState::STEP_DONE) {
		if (!_entry)
			return false;
		if (state.SetStep(SetupState::STEP_DONE) != 0)
			return true;
	}
	wchar_t program[MAX_PATH];
	GetModuleFileNameW(NULL, program, MAX_PATH);
	// When this fails the journal stays at its last step, for the next time.
	bool listed;
	state.Complete(r5_utf8(program), listed);
	return true;
}


DWORD WINAPI
SetupFlow::_Run(void* data)
{
	SetupFlow* self = (SetupFlow*)data;
	CoInitializeEx(NULL, COINIT_MULTITHREADED);
	// The PC doesn't go to sleep while R5 is written or put back.
	if (self->fTask != TASK_CHECK)
		SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
	int status = 1;
	switch (self->fTask) {
		case TASK_CHECK:
			status = self->_Check();
			break;
		case TASK_INSTALL:
			status = self->_Install();
			break;
		case TASK_UNDO:
			status = self->_Undo();
			break;
		case TASK_REMOVE:
			status = self->_Remove();
			break;
	}
	SetThreadExecutionState(ES_CONTINUOUS);
	CoUninitialize();
	(void)status;
	return 0;
}


void
SetupFlow::_Post(bool done, int status, const std::wstring& step,
	double fraction, const std::string& error, const std::string& detail)
{
	FlowEvent* event = new FlowEvent;
	event->task = fTask;
	event->done = done;
	event->status = status;
	event->step = step;
	event->fraction = fraction;
	event->error = error;
	event->detail = detail;
	if (!PostMessageW(fWindow, WM_FLOW_EVENT, 0, (LPARAM)event))
		delete event;
}


static int64_t
number(const std::vector<std::string>& lines, const char* key)
{
	std::string value = r5_tool_value(lines, key);
	return value.empty() ? 0 : _strtoi64(value.c_str(), NULL, 10);
}


// The last line a tool wrote to stderr, for the technical line.
static std::string
last_error_line(const ToolResult& result)
{
	std::string text = result.errors;
	while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
		text.pop_back();
	size_t start = text.rfind('\n');
	return start == std::string::npos ? text : text.substr(start + 1);
}


int
SetupFlow::_Check()
{
	ToolResult result;
	// The image's size from the release, as the medium's size: the volume
	// in it is never larger. With a file of the person's own, its size.
	if (fModel.offlineFile.empty()) {
		_Post(false, 0, L"Checking for the latest version", 0.1);
		if (!r5_tool_spawn({ "download", "release",
				SetupState::DownloadFolder() }, "", result)
			|| result.exitCode != 0) {
			_Post(true, 1, L"", 0, "R5 Setup can't reach GitHub. Check the "
				"internet connection.",
				last_error_line(result));
			return 1;
		}
		fModel.releaseTag = r5_tool_value(result.lines, "R5_RELEASE_TAG");
		fModel.releaseVersion = r5_tool_value(result.lines,
			"R5_RELEASE_VERSION");
		fModel.releaseBuild = r5_tool_value(result.lines, "R5_RELEASE_BUILD");
		fModel.imageBytes = number(result.lines, "R5_IMAGE_BYTES");
		fModel.haveRelease = fModel.imageBytes > 0;
	} else {
		// The person's own file says it itself, so this needs no internet.
		if (!r5_tool_spawn({ "download", "size", fModel.offlineFile }, "",
				result)
			|| result.exitCode != 0) {
			_Post(true, 1, L"", 0, "R5 Setup can't use that file.",
				last_error_line(result));
			return 1;
		}
		fModel.imageBytes = number(result.lines, "R5_IMAGE_BYTES");
	}
	// The download goes to the Windows partition before that gets smaller.
	// Of a file of the person's own only the unpacked image does.
	int64_t bytesToCome = fModel.offlineFile.empty()
		? number(result.lines, "R5_BYTES_TO_COME") : fModel.imageBytes;

	_Post(false, 0, L"Checking your PC", 0.4);
	char letter[2] = { fModel.windowsLetter, '\0' };
	char used[32];
	snprintf(used, sizeof(used), "%lld", (long long)fModel.imageBytes);
	char toCome[32];
	snprintf(toCome, sizeof(toCome), "%lld", (long long)bytesToCome);
	if (!r5_tool_spawn({ "check", letter, used, toCome }, "", result)
		|| result.exitCode > 1) {
		_Post(true, 1, L"", 0, "R5 Setup couldn't check your PC.",
			last_error_line(result));
		return 1;
	}
	std::vector<CheckRow> checks;
	for (const std::string& line : result.lines) {
		if (line.compare(0, 6, "CHECK ") != 0)
			continue;
		size_t nameEnd = line.find(' ', 6);
		size_t resultEnd = nameEnd == std::string::npos ? std::string::npos
			: line.find(' ', nameEnd + 1);
		if (resultEnd == std::string::npos)
			continue;
		CheckRow row;
		row.name = line.substr(6, nameEnd - 6);
		row.result = line.substr(nameEnd + 1, resultEnd - nameEnd - 1);
		row.text = line.substr(resultEnd + 1);
		checks.push_back(row);
	}
	fModel.checks = checks;
	fModel.decryptedPercent = (int)number(result.lines,
		"R5_DECRYPTED_PERCENT");
	fModel.neededMiB = number(result.lines, "R5_NEEDED_MIB");
	fModel.mostMiB = number(result.lines, "R5_MOST_MIB");
	fModel.diskMiB = number(result.lines, "R5_DISK_MIB");
	fModel.windowsMiB = number(result.lines, "R5_WINDOWS_MIB");
	fModel.windowsFreeMiB = number(result.lines, "R5_WINDOWS_FREE_MIB");
	fModel.haveChecks = true;

	if (!fModel.haveLocale) {
		_Post(false, 0, L"Getting your language and keyboard settings", 0.8);
		if (r5_tool_spawn({ "locale" }, "", result)
			&& result.exitCode == 0) {
			fModel.timeZone = r5_tool_value(result.lines, "R5_TIMEZONE");
			fModel.region = r5_tool_value(result.lines, "R5_REGION");
			fModel.keymap = r5_tool_value(result.lines, "R5_KEYMAP");
			fModel.language = r5_tool_value(result.lines, "R5_LANGUAGE");
			fModel.haveLocale = true;
		}
	}
	_Post(true, 0, L"", 1);
	return 0;
}


namespace {

// The installing screen's steps and the part of the bar each one takes.
struct InstallStep {
	const wchar_t*	text;
	double			start;
	double			end;
};

const InstallStep kDownloading = { L"Downloading R5", 0.00, 0.40 };
const InstallStep kChecking = { L"Checking the download", 0.40, 0.50 };
const InstallStep kMakingRoom = { L"Shrinking the Windows partition", 0.50, 0.55 };
const InstallStep kWriting = { L"Installing R5", 0.55, 0.80 };
const InstallStep kRecovery = { L"Installing R5 Recovery", 0.80, 0.95 };
const InstallStep kStartMenu = { L"Adding R5 to the startup menu", 0.95, 1.00 };

}	// namespace


int
SetupFlow::_Install()
{
	SetupState state;
	if (state.InitCheck() < 0) {
		_Post(true, 1, L"", 0, "R5 Setup can't keep its journal.",
			state.LastError());
		return 1;
	}
	if (state.InitCheck() == 1) {
		// Started again from RunOnce, a copy of this program runs with
		// --resume.
		wchar_t program[MAX_PATH];
		GetModuleFileNameW(NULL, program, MAX_PATH);
		if (state.Begin(r5_utf8(program), "--resume") != 0) {
			_Post(true, 1, L"", 0, "R5 Setup can't keep its journal.",
				state.LastError());
			return 1;
		}
	} else if (state.Step() >= SetupState::STEP_SHRINK) {
		// It knows how big Windows was; a second install would forget that.
		_Post(true, 1, L"", 0, "An earlier installation was not undone yet.");
		return 1;
	}
	// A step that is not in the journal is not undone after a power cut.
	auto setStep = [&](int step) {
		if (state.SetStep(step) == 0)
			return true;
		_Post(true, 1, L"", 0, "R5 Setup can't keep its journal.",
			state.LastError());
		return false;
	};
	std::string folder = SetupState::DownloadFolder();
	if (state.PrepareDownloadFolder() != 0) {
		_Post(true, 1, L"", 0, "R5 Setup can't use its download folder.",
			state.LastError());
		return 1;
	}
	ToolResult result;

	// Download and check, or check the person's own file.
	std::string image;
	auto onProgress = [&](const std::string& line) {
		// "R5_PROGRESS <step> <done> <total>"
		char step[16];
		long long done;
		long long total;
		if (sscanf(line.c_str(), "R5_PROGRESS %15s %lld %lld", step, &done,
				&total) != 3 || total <= 0)
			return;
		const InstallStep& which = strcmp(step, "download") == 0
			? kDownloading : kChecking;
		double part = (double)done / total;
		if (strcmp(step, "check") == 0)
			part /= 2;
		else if (strcmp(step, "unpack") == 0)
			part = 0.5 + part / 2;
		_Post(false, 0, which.text,
			which.start + (which.end - which.start) * part);
	};
	if (fModel.offlineFile.empty()) {
		_Post(false, 0, kDownloading.text, kDownloading.start);
		if (!r5_tool_spawn({ "download", "get", folder }, "", result,
				onProgress, fCancelEvent) || result.exitCode != 0) {
			if (_Stopped())
				return 3;
			_Post(true, 1, L"", 0, "R5 couldn't be downloaded. Nothing on "
				"this PC has changed.", last_error_line(result));
			return 1;
		}
	} else {
		std::string own = fModel.offlineFile;
		size_t slash = own.find_last_of("\\/");
		std::string ownFolder = slash == std::string::npos ? "."
			: own.substr(0, slash);
		_Post(false, 0, kChecking.text, kChecking.start);
		if (!r5_tool_spawn({ "download", "verify", ownFolder, own,
				folder }, "", result, onProgress, fCancelEvent)
			|| result.exitCode != 0) {
			if (_Stopped())
				return 3;
			_Post(true, 1, L"", 0, "That file can't be used. Nothing on this "
				"PC has changed.", last_error_line(result));
			return 1;
		}
	}
	image = r5_tool_value(result.lines, "R5_IMAGE");

	if (_Stopped())
		return 3;

	// Room: Windows gets smaller, R5's and Recovery's partitions are made.
	_Post(false, 0, kMakingRoom.text, kMakingRoom.start);
	char letter[2] = { fModel.windowsLetter, '\0' };
	char size[32];
	snprintf(size, sizeof(size), "%lld", (long long)fModel.r5MiB);
	if (!setStep(SetupState::STEP_SHRINK))
		return 1;
	if (!r5_tool_spawn({ "room", "make", letter, size,
			SetupState::RoomJournal() }, "", result)
		|| result.exitCode != 0) {
		_Post(true, 1, L"", 0, "Windows couldn't free up disk space for R5.",
			last_error_line(result));
		return 1;
	}
	std::string disk = r5_tool_value(result.lines, "R5_DISK");
	std::string r5Offset = r5_tool_value(result.lines, "R5_OFFSET");
	std::string r5Size = r5_tool_value(result.lines, "R5_SIZE");
	std::string recoveryOffset = r5_tool_value(result.lines,
		"RECOVERY_OFFSET");
	std::string recoverySize = r5_tool_value(result.lines, "RECOVERY_SIZE");
	state.SetPartitionsBytes(_strtoui64(r5Size.c_str(), NULL, 10)
		+ _strtoui64(recoverySize.c_str(), NULL, 10));
	if (!setStep(SetupState::STEP_WRITE))
		return 1;

	if (_Stopped())
		return 3;

	// R5, with the account and the location; the password only on the
	// tool's standard input.
	_Post(false, 0, kWriting.text, kWriting.start);
	std::string secret = r5_utf8(fModel.password);
	std::string password;
	password.reserve(secret.size() + 1);
		// growing would leave a copy behind
	password = secret;
	password += '\n';
	if (!secret.empty())
		SecureZeroMemory(&secret[0], secret.size());
	// Windows did not say which keyboard: the installer's own fallback.
	std::string keymap = fModel.keymap.empty() ? R5_FALLBACK_KEYMAP
		: fModel.keymap;
	bool written = r5_tool_spawn({ "bfs-copy", "--install",
			r5_utf8(fModel.login), r5_utf8(fModel.realName), "--location",
			fModel.timeZone, keymap, fModel.language, image, disk,
			r5Offset, r5Size }, password, result)
		&& result.exitCode == 0;
	SecureZeroMemory(&password[0], password.size());
	fModel.ClearPassword();
	if (!written) {
		_Post(true, 1, L"", 0, "An error occurred while writing R5 to the "
			"disk.", last_error_line(result));
		return 1;
	}

	if (_Stopped())
		return 3;
	_Post(false, 0, kRecovery.text, kRecovery.start);
	if (!r5_tool_spawn({ "bfs-copy", "--recovery", image, disk,
			recoveryOffset, recoverySize }, "", result)
		|| result.exitCode != 0) {
		_Post(true, 1, L"", 0, "An error occurred while setting up R5 "
			"Recovery.", last_error_line(result));
		return 1;
	}

	if (_Stopped())
		return 3;
	_Post(false, 0, kStartMenu.text, kStartMenu.start);
	if (!setStep(SetupState::STEP_LOADER))
		return 1;
	if (!r5_tool_spawn({ "start", "loader", image, letter,
			SetupState::StartJournal() }, "", result)
		|| result.exitCode != 0) {
		_Post(true, 1, L"", 0, "R5's loader couldn't be written.",
			last_error_line(result));
		return 1;
	}
	if (!setStep(SetupState::STEP_ENTRY))
		return 1;
	bool entry = r5_tool_spawn({ "start", "entry", letter,
			SetupState::StartJournal() }, "", result)
		&& result.exitCode == 0;

	if (_Stopped(true))
		return 3;

	// R5 is installed from here on, also when the power goes now or one of
	// these fails: CompleteInstall() does the rest at the next start.
	std::string error;
	fModel.listed = false;
	if (state.SetStep(SetupState::STEP_DONE) != 0) {
		// Without an entry nothing else knows that this install finished.
		if (!entry) {
			_Post(true, 1, L"", 0, "R5 Setup can't keep its journal.",
				state.LastError());
			return 1;
		}
		error = state.LastError();
	} else {
		wchar_t program[MAX_PATH];
		GetModuleFileNameW(NULL, program, MAX_PATH);
		if (state.Complete(r5_utf8(program), fModel.listed) != 0)
			error = state.LastError();
	}
	// status 2: installed, but the firmware didn't take the start entry.
	_Post(true, entry ? 0 : 2, L"", 1, "", error);
	return 0;
}


/*!	Takes back what the journal says; 0 when all of it worked. The journal
	itself stays, for the caller.
*/
int
SetupFlow::_TakeBack(SetupState& state, std::string& detail)
{
	ToolResult result;
	int status = 0;
	_Post(false, 0, L"Undoing changes", 0.2);
	// From here on it is not a finished install any more, also when the start
	// entry can't be deleted (CompleteInstall()).
	if (state.Step() == SetupState::STEP_ENTRY
		&& state.SetStep(SetupState::STEP_LOADER) != 0) {
		detail = state.LastError();
		return 1;
	}
	if (state.Step() >= SetupState::STEP_LOADER
		&& (!r5_tool_spawn({ "start", "undo", SetupState::StartJournal() },
				"", result) || result.exitCode != 0)) {
		status = 1;
		detail = last_error_line(result);
	}
	_Post(false, 0, L"Giving disk space back to Windows", 0.6);
	if (state.Step() >= SetupState::STEP_SHRINK
		&& (!r5_tool_spawn({ "room", "undo", SetupState::RoomJournal() }, "",
				result) || result.exitCode != 0)) {
		status = 1;
		detail = last_error_line(result);
	}
	return status;
}


static const char* kUndoFailed = "Setup couldn't undo all changes. Its "
	"journal stays, so it can try again.";


int
SetupFlow::_Undo()
{
	SetupState state;
	if (state.InitCheck() != 0) {
		// 1: no journal, so nothing was changed.
		bool failed = state.InitCheck() < 0;
		_Post(true, failed ? 1 : 0, L"", 1,
			failed ? "R5 Setup can't read its journal." : "",
			state.LastError());
		return 0;
	}
	if (state.Step() == SetupState::STEP_DONE) {
		_Post(true, 1, L"", 1, "R5 is installed. To remove it, use Settings > "
			"Apps > Installed apps.");
		return 1;
	}
	std::string detail;
	int status = _TakeBack(state, detail);
	// The download stays until R5 Setup closes: Try again goes on with it.
	if (status == 0 && state.Finish(true) != 0)
		detail = state.LastError();
	_Post(true, status, L"", 1, status == 0 ? "" : kUndoFailed, detail);
	return status;
}


int
SetupFlow::_Remove()
{
	// An install that stopped half way first, as long as its journal knows
	// how big Windows was. A finished one goes as every other.
	SetupState state;
	bool tookBack = false;
	bool entry;
	if (state.InitCheck() == 0 && !CompleteInstall(state, entry)) {
		std::string detail;
		tookBack = state.Step() >= SetupState::STEP_SHRINK;
		if (_TakeBack(state, detail) != 0) {
			_Post(true, 1, L"", 0, kUndoFailed, detail);
			return 1;
		}
		state.Finish();
	}
	// Its own journal, in the same folder.
	if (SetupState().InitCheck() == 0 || state.PrepareFolder() != 0) {
		_Post(true, 1, L"", 0, "R5 Setup can't keep its journal. Nothing has "
			"changed.", state.LastError());
		return 1;
	}
	ToolResult result;
	char letter[2] = { fModel.windowsLetter, '\0' };
	_Post(false, 0, L"Removing the startup menu", 0.2);
	if (!r5_tool_spawn({ "start", "remove", letter }, "", result)
		|| result.exitCode != 0) {
		_Post(true, 1, L"", 0, "The startup menu couldn't be removed. "
			"Nothing else has changed.", last_error_line(result));
		return 1;
	}
	_Post(false, 0, L"Removing R5 and R5 Recovery", 0.5);
	if (!r5_tool_spawn({ "room", "remove", letter,
			SetupState::RemovalJournal() }, "", result)
		|| result.exitCode != 0) {
		bool gone = r5_tool_value(result.lines, "R5_PARTITIONS") == "gone";
		_Post(true, 1, L"", 0, gone
			? "R5 was removed, but Windows couldn't take its disk space back. "
				"Choose Uninstall to try once more."
			: "R5’s partitions couldn't be removed. R5 doesn't start any "
				"more; choose Uninstall to try once more.",
			last_error_line(result));
		return 1;
	}
	fModel.space = r5_tool_value(result.lines, "R5_SPACE");
	if (tookBack && fModel.space == "none")
		fModel.space = "back";
	std::string error;
	fModel.listed = r5_uninstall_unregister(error) != 0
		&& r5_uninstall_registered();
	_Post(true, 0, L"", 1, "", error);
	return 0;
}
