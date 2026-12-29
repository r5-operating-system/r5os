/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_FLOW_H
#define R5_SETUP_FLOW_H


#include <windows.h>

#include <stdint.h>
#include <string>
#include <vector>


class SetupState;


// Messages the flow posts to the window; lParam is a FlowEvent* the window
// deletes.
#define WM_FLOW_EVENT	(WM_APP + 1)


struct CheckRow {
	std::string	name;		// uefi, disk, bitlocker, ...
	std::string	result;		// ok, ask, wait, stop
	std::string	text;		// the tool's words
};


/*!	What R5 Setup knows and was told: filled by the steps, read by the
	screens. The password is only in memory, and cleared when the flow ends
	or the account changes (never in a file, a line or a log).
*/
struct SetupModel {
	char			windowsLetter;

	// The release (download release)
	bool			haveRelease;
	std::string		releaseTag;
	std::string		releaseVersion;
	std::string		releaseBuild;
	int64_t			imageBytes;
	std::string		offlineFile;	// "I already have the file", or empty

	// The checks (check)
	bool			haveChecks;
	std::vector<CheckRow> checks;
	int				decryptedPercent;
	int64_t			neededMiB;
	int64_t			mostMiB;
	int64_t			diskMiB;
	int64_t			windowsMiB;
	int64_t			windowsFreeMiB;

	// Location, keyboard and language from Windows (locale)
	bool			haveLocale;
	std::string		timeZone;
	std::string		region;
	std::string		keymap;
	std::string		language;

	// The person's choices
	int64_t			r5MiB;
	std::wstring	realName;
	std::wstring	login;
	std::wstring	password;
	bool			backup;

	// Where R5's disk space is after an uninstall: "back" (in Windows'
	// partition), "free" or "none" (there were no R5 partitions)
	std::string		space;

	// R5 is in Windows' Installed apps (after an install)
	bool			listed;

			SetupModel();
			~SetupModel();

	bool	ChecksPass() const;
	const CheckRow*	Check(const char* name) const;
	void	ClearPassword();
};


enum FlowTask {
	TASK_CHECK,			// the release's size, then the checks and locale
	TASK_INSTALL,		// download, check, room, R5, recovery, loader, entry
	TASK_UNDO,			// back from the journal (after a failure or Stop)
	TASK_REMOVE			// uninstall
};


struct FlowEvent {
	FlowTask		task;
	bool			done;		// the task ended (else: progress)
	int				status;		// 0 when it succeeded
	std::wstring	step;		// what it does now, for the screen
	double			fraction;	// 0..1 of the whole task
	std::string		error;		// in words, when it failed
	std::string		detail;		// a technical line, small
};


/*!	Runs one task at a time on its own thread; each step is a tool of
	R5Setup.exe in its own process (Tools.h). Events go to \a window as
	WM_FLOW_EVENT.
*/
class SetupFlow {
public:
						SetupFlow(HWND window, SetupModel& model);
						~SetupFlow();

			bool		Start(FlowTask task);
			bool		Busy() const { return fThread != NULL; }
			// Called by the window when it got a done event.
			void		Joined();
			// Stop: the install ends after the step it is doing (status 3);
			// the download ends at once and can go on later, a step that
			// writes to the disk is never cut off. False when it is too
			// late: R5 is installed.
			bool		Cancel();

			// Turns Fast Startup off (HiberbootEnabled 0), as the button on
			// the check screen asks.
	static	bool		TurnOffFastStartup();

			// When \a state is that of an install that finished, which
			// only a power cut or an error kept in the journal: does the
			// rest of it. R5 may be in use, so it is never undone.
			// \a _entry: the startup menu entry is there.
	static	bool		CompleteInstall(SetupState& state, bool& _entry);

private:
	static	DWORD WINAPI _Run(void* data);
			void		_Post(bool done, int status, const std::wstring& step,
							double fraction, const std::string& error = "",
							const std::string& detail = "");
			int			_Check();
			int			_Install();
			int			_Undo();
			int			_TakeBack(SetupState& state, std::string& detail);
			int			_Remove();
			bool		_Stopped(bool last = false);

			HWND		fWindow;
			SetupModel&	fModel;
			HANDLE		fThread;
			FlowTask	fTask;
			HANDLE		fCancelEvent;
			LONG volatile fCancel;
				// CANCEL_NO, ...
};


#endif	// R5_SETUP_FLOW_H
