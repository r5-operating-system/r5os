/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	R5 Setup for Windows (docs/design/WINDOWS-SETUP.md): the program.

	R5Setup.exe                         the window, from Welcome, or
	                                    Resume when a journal is left
	R5Setup.exe --resume                Resume (RunOnce after a power cut)
	R5Setup.exe --uninstall             Remove (Installed apps)
	R5Setup.exe --screenshot <screen> <file.png>
	                                    one screen as a PNG with its shadow,
	                                    for the build's checks
	R5Setup.exe --tool <name> ...       one of the tools (app/Tools.h)
*/

#include "Painter.h"
#include "SetupState.h"
#include "SystemLibrary.h"
#include "SetupWindow.h"
#include "Tools.h"

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <stdio.h>
#include <wchar.h>


static bool
save_png(const wchar_t* path, const std::vector<uint32_t>& pixels, int width,
	int height)
{
	IWICImagingFactory* factory = NULL;
	IWICStream* stream = NULL;
	IWICBitmapEncoder* encoder = NULL;
	IWICBitmapFrameEncode* frame = NULL;
	WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
	bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, NULL,
			CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
		&& SUCCEEDED(factory->CreateStream(&stream))
		&& SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE))
		&& SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, NULL,
			&encoder))
		&& SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache))
		&& SUCCEEDED(encoder->CreateNewFrame(&frame, NULL))
		&& SUCCEEDED(frame->Initialize(NULL))
		&& SUCCEEDED(frame->SetSize(width, height))
		&& SUCCEEDED(frame->SetPixelFormat(&format))
		&& IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)
		&& SUCCEEDED(frame->WritePixels(height, width * 4,
			width * height * 4, (BYTE*)pixels.data()))
		&& SUCCEEDED(frame->Commit())
		&& SUCCEEDED(encoder->Commit());
	if (frame != NULL)
		frame->Release();
	if (encoder != NULL)
		encoder->Release();
	if (stream != NULL)
		stream->Release();
	if (factory != NULL)
		factory->Release();
	return ok;
}


static void
pump_messages()
{
	MSG message;
	while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
}


static int
screenshot(const wchar_t* name, const wchar_t* path)
{
	SetupWindow window;
	if (!window.CreateSample(name)) {
		fwprintf(stderr, L"No screen %ls\n", name);
		return 2;
	}
	ShowWindow(window.Window(), SW_SHOWNOACTIVATE);
	UpdateWindow(window.Window());
	pump_messages();

	std::vector<uint32_t> pixels;
	int width;
	int height;
	if (!window.Capture(pixels, width, height)) {
		fwprintf(stderr, L"The window could not be captured\n");
		return 1;
	}
	if (!save_png(path, pixels, width, height)) {
		fwprintf(stderr, L"%ls could not be written\n", path);
		return 1;
	}
	wprintf(L"%ls: %d x %d\n", path, width, height);
	return 0;
}


static int
run_tool()
{
	int count = 0;
	wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
	std::vector<std::string> text;
	for (int i = 0; i < count; i++)
		text.push_back(r5_utf8(wide[i]));
	LocalFree(wide);
	std::vector<char*> arguments;
	for (std::string& argument : text)
		arguments.push_back(&argument[0]);
	arguments.push_back(NULL);
	// The window reads the lines as they come.
	setvbuf(stdout, NULL, _IONBF, 0);
	int result = r5_tool_run(count, arguments.data());
	fflush(stdout);
	return result < 0 ? 2 : result;
}


/*!	What R5 Setup makes belongs to the administrators, not to the account
	that started it: another program of that person could otherwise give
	itself rights on it.
*/
static void
own_as_administrators()
{
	HANDLE token;
	if (!OpenProcessToken(GetCurrentProcess(),
			TOKEN_QUERY | TOKEN_ADJUST_DEFAULT, &token)) {
		return;
	}
	BYTE buffer[SECURITY_MAX_SID_SIZE];
	DWORD size = sizeof(buffer);
	TOKEN_OWNER owner = { buffer };
	if (CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, buffer, &size))
		SetTokenInformation(token, TokenOwner, &owner, sizeof(owner));
	CloseHandle(token);
}


/*!	Whether another R5 Setup is open, for any person on this PC: two would
	change the disk and the journal at the same time. The name is kept until
	this program ends.
*/
static bool
is_running()
{
	return CreateMutexW(NULL, FALSE, L"Global\\R5OperatingSystemSetup") != NULL
		&& GetLastError() == ERROR_ALREADY_EXISTS;
}


int WINAPI
wWinMain(HINSTANCE, HINSTANCE, PWSTR, int show)
{
	r5_system_libraries_only();
	own_as_administrators();
	{
		int count = 0;
		wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
		bool tool = count >= 3 && wcscmp(arguments[1], L"--tool") == 0;
		LocalFree(arguments);
		if (tool)
			return run_tool();
	}

	if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)))
		return 1;
	if (!Painter::Init()) {
		MessageBoxW(NULL, L"R5 Setup can't draw its window on this PC.",
			L"R5 Setup", MB_ICONERROR);
		return 1;
	}

	int count = 0;
	wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
	int result = 0;
	if (count == 4 && wcscmp(arguments[1], L"--screenshot") == 0) {
		// A program built with -mwindows has no console; the build reads
		// its lines through a pipe.
		result = screenshot(arguments[2], arguments[3]);
	} else if (is_running()) {
		if (!SetupWindow::BringForward()) {
			MessageBoxW(NULL, L"R5 Setup is already open.", L"R5 Setup",
				MB_ICONINFORMATION);
		}
	} else {
		// The steps start this file again, with an administrator's rights,
		// and the journal copies it: while the window is open nobody
		// replaces, renames or deletes it.
		wchar_t program[MAX_PATH];
		GetModuleFileNameW(NULL, program, MAX_PATH);
		HANDLE self = CreateFileW(program, GENERIC_READ, FILE_SHARE_READ,
			NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

		// A journal left behind means an install stopped half way.
		SetupScreen screen = SCREEN_WELCOME;
		SetupState state;
		bool resume = count >= 2 && wcscmp(arguments[1], L"--resume") == 0;
		if ((count >= 2 && wcscmp(arguments[1], L"--uninstall") == 0)
			|| SetupState::RemovalStopped()) {
			// An uninstall takes the journal back itself. One that stopped
			// goes on before anything else.
			screen = SCREEN_REMOVE;
		} else if (state.InitCheck() == 0) {
			// RunOnce removed its entry before it started R5 Setup.
			state.KeepResume();
			bool entry;
			if (!SetupFlow::CompleteInstall(state, entry))
				screen = SCREEN_RESUME;
			else
				screen = entry ? SCREEN_DONE : SCREEN_NO_ENTRY;
		} else if (resume && state.InitCheck() < 0)
			screen = SCREEN_RESUME;
		SetupWindow window;
		if (!window.Create(screen))
			return 1;
		ShowWindow(window.Window(), show);
		MSG message;
		while (GetMessageW(&message, NULL, 0, 0) > 0) {
			if (window.Window() != NULL
				&& IsDialogMessageW(window.Window(), &message))
				continue;
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
		// What a stopped install kept for another try.
		SetupState::CleanUp();
		if (self != INVALID_HANDLE_VALUE)
			CloseHandle(self);
	}
	LocalFree(arguments);
	Painter::Shutdown();
	CoUninitialize();
	return result;
}
