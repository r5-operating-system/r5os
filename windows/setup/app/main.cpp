/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	R5 Setup for Windows (docs/design/WINDOWS-SETUP.md): the program.

	R5Setup.exe                         the window, from Welcome
	R5Setup.exe --screenshot <screen> <file.png>
	                                    one screen as a PNG with its shadow,
	                                    for the build's checks
	R5Setup.exe --tool <name> ...       one of the tools (app/Tools.h)
*/

#include "Painter.h"
#include "SetupWindow.h"
#include "Tools.h"

#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <stdio.h>
#include <wchar.h>


static const struct {
	const wchar_t*	name;
	SetupScreen		screen;
} kScreenNames[] = {
	{ L"welcome", SCREEN_WELCOME },
	{ L"check", SCREEN_CHECK },
	{ L"room", SCREEN_ROOM },
	{ L"account", SCREEN_ACCOUNT },
	{ L"overview", SCREEN_OVERVIEW },
	{ L"installing", SCREEN_INSTALLING },
	{ L"failed", SCREEN_FAILED },
	{ L"done", SCREEN_DONE },
	{ L"noentry", SCREEN_NO_ENTRY },
	{ L"resume", SCREEN_RESUME },
	{ L"remove", SCREEN_REMOVE }
};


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
	SetupScreen screen = SCREEN_COUNT;
	for (const auto& entry : kScreenNames) {
		if (wcscmp(entry.name, name) == 0)
			screen = entry.screen;
	}
	if (screen == SCREEN_COUNT) {
		fwprintf(stderr, L"No screen %ls\n", name);
		return 2;
	}
	SetupWindow window;
	if (!window.Create(screen))
		return 1;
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


int WINAPI
wWinMain(HINSTANCE, HINSTANCE, PWSTR, int show)
{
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
	} else {
		SetupWindow window;
		if (!window.Create(SCREEN_WELCOME))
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
	}
	LocalFree(arguments);
	Painter::Shutdown();
	CoUninitialize();
	return result;
}
