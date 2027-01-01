/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "SetupWindow.h"

#include "Painter.h"
#include "R5InstallAccount.h"
#include "R5InstallLayout.h"
#include "Resources.h"
#include "SystemLibrary.h"
#include "Theme.h"
#include "Tools.h"
#include "UninstallEntry.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
// oleacc.h only declares its GUIDs without this, and no library has them.
#include <initguid.h>
#include <oleacc.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <algorithm>


using namespace theme;


static const wchar_t* kWindowClass = L"R5SetupWindow";
static const wchar_t* kShadowClass = L"R5SetupShadow";
static const wchar_t* kSliderClass = L"R5SetupSlider";
static const wchar_t* kTabTitle = L"R5 Operating System";

enum {
	IDC_LEFT			= 10,
	IDC_BACK			= 11,
	IDC_NEXT			= 12,
	IDC_ROW_ACTION		= 13,
	IDC_SLIDER			= 14,
	IDC_NAME			= 20,
	IDC_LOGIN			= 21,
	IDC_PASSWORD		= 22,
	IDC_CONFIRM			= 23,
	IDC_SHOW			= 24,
	IDC_BACKUP			= 30,
	IDC_CHANGE_FILE		= 31,
	IDC_CHANGE_ROOM		= 32,
	IDC_CHANGE_ACCOUNT	= 33,
	IDC_ALERT_CANCEL	= 40,
	IDC_ALERT_OK		= 41,
	IDC_ALERT_TICK		= 42
};

static const UINT_PTR kCountdownTimer = 1;
static const UINT_PTR kRecheckTimer = 2;
// Checked again while Windows decrypts the disk.
static const UINT kRecheckDelay = 15000;
static const int kRestartSeconds = 10;

static const int64_t kGiBInMiB = 1024;
// The mockup's choice in advance: 64 GB, and Windows keeps what it uses
// plus 20 GB.
static const int64_t kDefaultR5MiB = 64 * kGiBInMiB;
static const int64_t kWindowsSpareMiB = 20 * kGiBInMiB;
static const int64_t kRecoveryMiB = R5_RECOVERY_PARTITION_SIZE / (1024 * 1024);

// Windows 11's corner preference (dwmapi.h of older SDKs lacks them).
static const DWORD kCornerPreference = 33;		// DWMWA_WINDOW_CORNER_PREFERENCE
static const DWORD kDoNotRound = 1;				// DWMWCP_DONOTROUND

// The tab when the window is not active: Haiku's inactive tab colour
// (B_WINDOW_INACTIVE_TAB_COLOR, 232, 232, 232), as R5Decorator takes it.
static const uint32_t kInactiveTab = 0xe8e8e8;
static const uint32_t kInactiveTabBorder = 0x8c8c8c;
static const uint32_t kInactiveTabClose = 0xf4f4f4;
static const uint32_t kInactiveTabText = 0x505050;

// The alert, as the stick's erase alert (mockup).
static const float kAlertWidth = 440;
static const float kAlertLeft = 180;
static const float kAlertTop = 178;
static const uint32_t kScrim = 0x0f172a;

// The account form: labels right-aligned in 150, the fields after them.
static const float kFormLabel = 150;
static const float kFormGap = 14;
static const float kFieldHeight = 30;
static const float kFieldWidth = 396;
static const float kFormRow = 42;


struct ScreenInfo {
	const wchar_t*	title;
	int				step;		// -1 without the steps line
	const wchar_t*	left;		// NULL: none
	const wchar_t*	back;		// NULL: none
	const wchar_t*	next;
	bool			red;
};


// The mockup's screens, their titles and buttons.
static const ScreenInfo kScreens[SCREEN_COUNT] = {
	{ L"Install R5 next to Windows", -1, L"Cancel", NULL, L"Next", false },
	{ L"Check your PC", 0, L"Cancel", L"Back", L"Next", false },
	{ L"Choose how much disk space R5 gets", 1, L"Cancel", L"Back", L"Next",
		false },
	{ L"Create your account", 2, L"Cancel", L"Back", L"Next", false },
	{ L"Ready to install", 3, L"Cancel", L"Back", L"Install", false },
	{ L"Installing R5 Operating System", 4, L"Stop", NULL, NULL, false },
	{ L"R5 couldn’t be installed", 4, L"Save log", NULL, L"Try again",
		false },
	{ L"R5 Operating System is installed", 5, L"Restart later", NULL,
		L"Restart now", false },
	{ L"R5 Operating System is installed", 5, L"Copy", NULL, L"Close",
		false },
	{ L"R5 Setup didn’t finish", -1, NULL, L"Try again", L"Undo",
		false },
	{ L"Uninstall R5 Operating System", -1, NULL, L"Cancel", L"Uninstall",
		true }
};

static const wchar_t* kSteps[] = { L"Check", L"Disk space", L"Account",
	L"Install" };

// The lines Windows' own firmware menu needs when it refused R5's entry.
static const wchar_t* kBcdedit
	= L"bcdedit /copy '{bootmgr}' /d 'R5 Operating System'\r\n"
	L"bcdedit /set '{id}' path \\EFI\\R5\\R5X64.EFI\r\n"
	L"bcdedit /set '{fwbootmgr}' displayorder '{id}' /addfirst";


enum ControlKind {
	KIND_BUTTON,
	KIND_ACCENT,
	KIND_RED,
	KIND_SMALL,
	KIND_LINK,
	KIND_TICK
};


static uint32_t
mix(uint32_t color, uint32_t base, float amount)
{
	uint32_t result = 0;
	for (int shift = 0; shift < 24; shift += 8) {
		float a = (color >> shift) & 0xff;
		float b = (base >> shift) & 0xff;
		result |= (uint32_t)lroundf(b + (a - b) * amount) << shift;
	}
	return result;
}


static void
box_blur(std::vector<uint8_t>& mask, int width, int height, int radius,
	bool horizontal)
{
	int length = horizontal ? width : height;
	int lines = horizontal ? height : width;
	int stride = horizontal ? 1 : width;
	int lineStride = horizontal ? width : 1;
	std::vector<uint8_t> line(length);
	int window = 2 * radius + 1;
	for (int l = 0; l < lines; l++) {
		uint8_t* start = mask.data() + l * lineStride;
		for (int i = 0; i < length; i++)
			line[i] = start[i * stride];
		int sum = 0;
		for (int i = -radius; i <= radius; i++)
			sum += i >= 0 && i < length ? line[i] : 0;
		for (int i = 0; i < length; i++) {
			start[i * stride] = (uint8_t)(sum / window);
			int out = i - radius;
			int in = i + radius + 1;
			sum -= out >= 0 ? line[out] : 0;
			sum += in < length ? line[in] : 0;
		}
	}
}


static std::wstring
gigabytes(int64_t mib)
{
	wchar_t text[32];
	swprintf(text, 32, L"%lld GB", (long long)((mib + kGiBInMiB / 2)
		/ kGiBInMiB));
	return text;
}


/*!	The least R5 can get, in whole gigabytes, as the slider moves. */
static int64_t
least_room(int64_t neededMiB)
{
	return (neededMiB + kGiBInMiB - 1) / kGiBInMiB * kGiBInMiB;
}


static std::wstring
window_text(HWND control)
{
	int length = GetWindowTextLengthW(control);
	std::wstring text(length, L'\0');
	if (length > 0)
		GetWindowTextW(control, &text[0], length + 1);
	return text;
}


// "Europe/Amsterdam" and "NL" as "Netherlands (Amsterdam)".
static std::wstring
location_text(const std::string& zone, const std::string& region)
{
	std::wstring city = r5_wide(zone.substr(zone.rfind('/') + 1));
	std::replace(city.begin(), city.end(), L'_', L' ');
	// The country's name in English, through a locale of that region.
	wchar_t country[128] = L"";
	if (!region.empty()) {
		GetLocaleInfoEx((L"en-" + r5_wide(region)).c_str(),
			LOCALE_SENGLISHCOUNTRYNAME, country, 128);
	}
	if (country[0] == L'\0')
		return city;
	return std::wstring(country) + L" (" + city + L")";
}


// "nl_NL" as "Dutch".
static std::wstring
language_text(const std::string& language)
{
	std::wstring name = r5_wide(language);
	std::replace(name.begin(), name.end(), L'_', L'-');
	wchar_t text[128] = L"";
	if (GetLocaleInfoEx(name.c_str(), LOCALE_SENGLISHLANGUAGENAME, text, 128)
			== 0)
		return r5_wide(language);
	return text;
}


SetupWindow::SetupWindow()
	:
	fWindow(NULL),
	fShadow(NULL),
	fScreen(SCREEN_WELCOME),
	fAlert(ALERT_NONE),
	fAlertTick(false),
	fScale(1),
	fTabWidth(0),
	fActive(true),
	fShadowWidth(0),
	fShadowHeight(0),
	fFieldFont(NULL),
	fFieldBrush(CreateSolidBrush(RGB(0xff, 0xff, 0xff))),
	fFlow(NULL),
	fChecking(false),
	fFraction(0),
	fInstallStart(0),
	fCountdown(0),
	fLoginEdited(false),
	fShowPassword(false),
	fUndoing(false),
	fUndoFailed(false),
	fRemoved(false),
	fStopAsked(false),
	fFocusField(0)
{
}


SetupWindow::~SetupWindow()
{
	delete fFlow;
	if (fWindow != NULL)
		DestroyWindow(fWindow);
	if (fShadow != NULL)
		DestroyWindow(fShadow);
	if (fFieldFont != NULL)
		DeleteObject(fFieldFont);
	DeleteObject(fFieldBrush);
}


float
SetupWindow::_Px(float dip) const
{
	return roundf(dip * fScale);
}


static ControlKind
kind_of(int id, const ScreenInfo& info)
{
	switch (id) {
		case IDC_NEXT:
			return info.red ? KIND_RED : KIND_ACCENT;
		case IDC_ALERT_OK:
			return KIND_ACCENT;
		case IDC_ROW_ACTION:
			return KIND_SMALL;
		case IDC_SHOW:
		case IDC_CHANGE_FILE:
		case IDC_CHANGE_ROOM:
		case IDC_CHANGE_ACCOUNT:
			return KIND_LINK;
		case IDC_BACKUP:
		case IDC_ALERT_TICK:
			return KIND_TICK;
		default:
			return KIND_BUTTON;
	}
}


bool
SetupWindow::BringForward()
{
	HWND window = FindWindowW(kWindowClass, NULL);
	if (window == NULL)
		return false;
	if (IsIconic(window))
		ShowWindow(window, SW_RESTORE);
	SetForegroundWindow(window);
	return true;
}


HWND
SetupWindow::_Control(int id, const wchar_t* className, DWORD style,
	const wchar_t* text)
{
	return CreateWindowExW(0, className, text, WS_CHILD | style, 0, 0, 1, 1,
		fWindow, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), this);
}


void
SetupWindow::_Place(int id, float left, float top, float width,
	float height)
{
	HWND control = GetDlgItem(fWindow, id);
	int x = (int)_Px(left);
	int y = (int)_Px(top);
	SetWindowPos(control, NULL, x, y, (int)_Px(left + width) - x,
		(int)_Px(top + height) - y, SWP_NOZORDER | SWP_NOACTIVATE);
	ShowWindow(control, SW_SHOW);
	InvalidateRect(control, NULL, TRUE);
}


bool
SetupWindow::Create(SetupScreen screen)
{
	HINSTANCE instance = GetModuleHandleW(NULL);
	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.lpfnWndProc = _WindowProc;
	windowClass.hInstance = instance;
	windowClass.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
	windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_R5SETUP));
	windowClass.lpszClassName = kWindowClass;
	RegisterClassExW(&windowClass);

	WNDCLASSEXW shadowClass = {};
	shadowClass.cbSize = sizeof(shadowClass);
	shadowClass.lpfnWndProc = DefWindowProcW;
	shadowClass.hInstance = instance;
	shadowClass.lpszClassName = kShadowClass;
	RegisterClassExW(&shadowClass);

	WNDCLASSEXW sliderClass = {};
	sliderClass.cbSize = sizeof(sliderClass);
	sliderClass.lpfnWndProc = _SliderProc;
	sliderClass.hInstance = instance;
	sliderClass.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
	sliderClass.lpszClassName = kSliderClass;
	RegisterClassExW(&sliderClass);

	fScreen = screen;
	if (screen == SCREEN_DONE) {
		// An install of before this start (SetupFlow::CompleteInstall()):
		// no countdown, and what Windows says about it.
		fModel.listed = r5_uninstall_registered();
	}

	// The shadow owns the window, so the window always stays above it;
	// the shadow never takes a click or the focus, and has no taskbar
	// button.
	fShadow = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT
		| WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kShadowClass, L"", WS_POPUP,
		0, 0, 1, 1, NULL, NULL, instance, NULL);

	fWindow = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_CONTROLPARENT,
		kWindowClass, L"R5 Setup",
		WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
		CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, fShadow, NULL, instance,
		this);
	if (fWindow == NULL)
		return false;

	// Not linked: loaded from System32 only.
	R5_SYSTEM_CALL("dwmapi.dll", DwmSetWindowAttribute)(fWindow, kCornerPreference, &kDoNotRound,
		sizeof(kDoNotRound));

	DWORD button = WS_TABSTOP | BS_OWNERDRAW;
	// Real tick boxes, which a screen reader knows as such and reads on or
	// off; drawn by us through NM_CUSTOMDRAW.
	DWORD tick = WS_TABSTOP | BS_CHECKBOX;
	_Control(IDC_LEFT, L"BUTTON", button);
	_Control(IDC_BACK, L"BUTTON", button);
	_Control(IDC_NEXT, L"BUTTON", button);
	_Control(IDC_ROW_ACTION, L"BUTTON", button);
	_Control(IDC_SLIDER, kSliderClass, WS_TABSTOP, L"Disk space for R5");
	DWORD edit = WS_TABSTOP | ES_AUTOHSCROLL;
	_Control(IDC_NAME, L"EDIT", edit);
	_Control(IDC_LOGIN, L"EDIT", edit);
	_Control(IDC_PASSWORD, L"EDIT", edit | ES_PASSWORD);
	_Control(IDC_CONFIRM, L"EDIT", edit | ES_PASSWORD);
	_Control(IDC_SHOW, L"BUTTON", button, L"Show");
	_Control(IDC_BACKUP, L"BUTTON", tick, L"I have a backup of my files");
	_Control(IDC_CHANGE_FILE, L"BUTTON", button, L"I already have the file");
	_Control(IDC_CHANGE_ROOM, L"BUTTON", button, L"Change");
	_Control(IDC_CHANGE_ACCOUNT, L"BUTTON", button, L"Change");
	_Control(IDC_ALERT_CANCEL, L"BUTTON", button, L"Cancel");
	_Control(IDC_ALERT_OK, L"BUTTON", button, L"Install");
	_Control(IDC_ALERT_TICK, L"BUTTON", tick,
		L"I understand that everything in R5 will be deleted.");
	SendDlgItemMessageW(fWindow, IDC_NAME, EM_LIMITTEXT, 80, 0);
	SendDlgItemMessageW(fWindow, IDC_LOGIN, EM_LIMITTEXT, 31, 0);
	SendDlgItemMessageW(fWindow, IDC_PASSWORD, EM_LIMITTEXT, 256, 0);
	SendDlgItemMessageW(fWindow, IDC_CONFIRM, EM_LIMITTEXT, 256, 0);

	fFlow = new SetupFlow(fWindow, fModel);
	_TellSlider();

	_SetScale(GetDpiForWindow(fWindow) / 96.0f);

	// In the middle of the work area of the screen the window is on.
	RECT frame;
	GetWindowRect(fWindow, &frame);
	MONITORINFO monitor = { sizeof(monitor) };
	GetMonitorInfoW(MonitorFromWindow(fWindow, MONITOR_DEFAULTTOPRIMARY),
		&monitor);
	int width = frame.right - frame.left;
	int height = frame.bottom - frame.top;
	int left = (monitor.rcWork.left + monitor.rcWork.right - width) / 2;
	int top = (monitor.rcWork.top + monitor.rcWork.bottom - height) / 2;
	SetWindowPos(fWindow, NULL, left, top, 0, 0,
		SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

	ShowScreen(screen);
	return true;
}


bool
SetupWindow::CreateSample(const wchar_t* name)
{
	static const struct {
		const wchar_t*	name;
		SetupScreen		screen;
		SetupAlert		alert;
	} kSamples[] = {
		{ L"welcome", SCREEN_WELCOME, ALERT_NONE },
		{ L"check", SCREEN_CHECK, ALERT_NONE },
		{ L"check-bitlocker", SCREEN_CHECK, ALERT_NONE },
		{ L"room", SCREEN_ROOM, ALERT_NONE },
		{ L"account", SCREEN_ACCOUNT, ALERT_NONE },
		{ L"overview", SCREEN_OVERVIEW, ALERT_NONE },
		{ L"install-alert", SCREEN_OVERVIEW, ALERT_INSTALL },
		{ L"installing", SCREEN_INSTALLING, ALERT_NONE },
		{ L"failed", SCREEN_FAILED, ALERT_NONE },
		{ L"done", SCREEN_DONE, ALERT_NONE },
		{ L"noentry", SCREEN_NO_ENTRY, ALERT_NONE },
		{ L"resume", SCREEN_RESUME, ALERT_NONE },
		{ L"remove", SCREEN_REMOVE, ALERT_NONE },
		{ L"remove-alert", SCREEN_REMOVE, ALERT_REMOVE }
	};
	int found = -1;
	for (size_t i = 0; i < sizeof(kSamples) / sizeof(kSamples[0]); i++) {
		if (wcscmp(kSamples[i].name, name) == 0)
			found = (int)i;
	}
	if (found < 0)
		return false;

	// A 476 GB disk with Windows on 475 GB of it, 120 GB used.
	fModel.haveRelease = true;
	fModel.releaseTag = "r5-2026.1-alpha1-build10102";
	fModel.releaseVersion = "2026.1 Alpha 1";
	fModel.releaseBuild = "10102";
	fModel.haveChecks = true;
	bool bitlocker = wcscmp(name, L"check-bitlocker") == 0;
	const char* rows[][2] = {
		{ "uefi", "ok" }, { "disk", "ok" }, { "health", "ok" },
		{ "space", "ok" }, { "bitlocker", bitlocker ? "wait" : "ok" },
		{ "secureboot", "ok" }, { "faststartup", "ask" }, { "power", "ok" },
		{ "update", "ok" }
	};
	for (const auto& row : rows) {
		CheckRow check = { row[0], row[1], "" };
		fModel.checks.push_back(check);
	}
	fModel.decryptedPercent = 62;
	fModel.diskMiB = 488386;
	fModel.windowsMiB = 486400;
	fModel.windowsFreeMiB = 363520;
	fModel.neededMiB = 4096;
	fModel.mostMiB = 330000;
	fModel.haveLocale = true;
	fModel.timeZone = "Europe/Amsterdam";
	fModel.region = "NL";
	fModel.keymap = "US-International";
	fModel.language = "en_US";
	fModel.backup = kSamples[found].screen == SCREEN_OVERVIEW;

	if (!Create(SCREEN_WELCOME))
		return false;
	_SetDefaultRoom();
	SetDlgItemTextW(fWindow, IDC_NAME, L"Sam de Vries");
	SetDlgItemTextW(fWindow, IDC_PASSWORD, L"correct horse");
	SetDlgItemTextW(fWindow, IDC_CONFIRM, L"correct horse");
	fFlowStep = L"Writing R5";
	fFraction = 0.62;
	fInstallStart = GetTickCount64() - 9 * 60 * 1000;
	fError = "An error occurred while writing R5 to the disk.";
	fDetail = "r5-bfs-copy: write at 12884901888: The device is not ready.";
	fCountdown = 7;
	if (kSamples[found].screen != SCREEN_FAILED) {
		fError.clear();
		fDetail.clear();
	}
	if (kSamples[found].screen == SCREEN_FAILED)
		fLog.push_back(fError);

	SetupScreen screen = kSamples[found].screen;
	fScreen = screen;
	_Layout();
	if (kSamples[found].alert != ALERT_NONE)
		ShowAlert(kSamples[found].alert);
	InvalidateRect(fWindow, NULL, TRUE);
	return true;
}


void
SetupWindow::_SetScale(float scale)
{
	fScale = scale;
	fTabWidth = ceilf(kTabPadLeft + kTabCloseSize + kTabGap
		+ Painter::TextWidth(kTabTitle,
			TextStyle(kTabFontSize, TEXT_BOLD, kText))
		+ kTabPadRight);
	if (fFieldFont != NULL)
		DeleteObject(fFieldFont);
	fFieldFont = CreateFontW(-(int)_Px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
		FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
	int fields[] = { IDC_NAME, IDC_LOGIN, IDC_PASSWORD, IDC_CONFIRM };
	for (int id : fields)
		SendDlgItemMessageW(fWindow, id, WM_SETFONT, (WPARAM)fFieldFont, TRUE);
	SetWindowPos(fWindow, NULL, 0, 0, (int)_Px(kPanelWidth),
		(int)(_Px(kTabHeight) + _Px(kPanelHeight)),
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	_UpdateRegion();
	_UpdateShadow();
	_Layout();
}


void
SetupWindow::_UpdateRegion()
{
	int tabHeight = (int)_Px(kTabHeight);
	HRGN region = CreateRectRgn(0, 0, (int)_Px(fTabWidth), tabHeight);
	HRGN panel = CreateRectRgn(0, tabHeight, (int)_Px(kPanelWidth),
		tabHeight + (int)_Px(kPanelHeight));
	CombineRgn(region, region, panel, RGN_OR);
	DeleteObject(panel);
	// The system owns the region from here on.
	SetWindowRgn(fWindow, region, TRUE);
}


void
SetupWindow::_UpdateShadow()
{
	// R5's compositor makes the shadow from the window's footprint: a box
	// blur three times, moved down, black at kShadowStrength.
	int radius = std::max(1, (int)lroundf(kShadowRadius * fScale));
	int reach = radius * 3;
	int offset = (int)lroundf(kShadowOffset * fScale);
	int tabWidth = (int)_Px(fTabWidth);
	int tabHeight = (int)_Px(kTabHeight);
	int width = (int)_Px(kPanelWidth);
	int height = tabHeight + (int)_Px(kPanelHeight);

	fShadowWidth = width + 2 * reach;
	fShadowHeight = height + 2 * reach + offset;
	std::vector<uint8_t> mask(fShadowWidth * fShadowHeight, 0);
	for (int y = 0; y < height; y++) {
		int right = y < tabHeight ? tabWidth : width;
		memset(mask.data() + (y + reach + offset) * fShadowWidth + reach, 255,
			right);
	}
	for (int pass = 0; pass < 3; pass++) {
		box_blur(mask, fShadowWidth, fShadowHeight, radius, true);
		box_blur(mask, fShadowWidth, fShadowHeight, radius, false);
	}
	fShadowPixels.assign(mask.size(), 0);
	for (size_t i = 0; i < mask.size(); i++) {
		uint32_t alpha = mask[i] * kShadowStrength / 255;
		fShadowPixels[i] = alpha << 24;		// black, premultiplied
	}

	if (fShadow == NULL)
		return;
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = fShadowWidth;
	info.bmiHeader.biHeight = -fShadowHeight;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void* bits = NULL;
	HDC screen = GetDC(NULL);
	HDC dc = CreateCompatibleDC(screen);
	HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL,
		0);
	bool shown = false;
	if (bitmap != NULL) {
		memcpy(bits, fShadowPixels.data(), fShadowPixels.size() * 4);
		HGDIOBJ old = SelectObject(dc, bitmap);
		RECT frame;
		GetWindowRect(fWindow, &frame);
		POINT position = { frame.left - reach, frame.top - reach };
		SIZE size = { fShadowWidth, fShadowHeight };
		POINT origin = { 0, 0 };
		BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
		shown = UpdateLayeredWindow(fShadow, screen, &position, &size, dc,
			&origin, 0, &blend, ULW_ALPHA) != 0;
		SelectObject(dc, old);
		DeleteObject(bitmap);
	}
	DeleteDC(dc);
	ReleaseDC(NULL, screen);
	// Without layered drawing (some remote sessions) there is no shadow:
	// the window itself stays as it is.
	if (!shown)
		ShowWindow(fShadow, SW_HIDE);
}


void
SetupWindow::_MoveShadow()
{
	if (fShadow == NULL)
		return;
	int reach = std::max(1, (int)lroundf(kShadowRadius * fScale)) * 3;
	RECT frame;
	GetWindowRect(fWindow, &frame);
	SetWindowPos(fShadow, NULL, frame.left - reach, frame.top - reach, 0, 0,
		SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}


float
SetupWindow::_BodyTop() const
{
	// Under the head and the steps line, which keeps its place when it is
	// not shown.
	return kTabHeight + kHeadTop + kPebble + 8
		+ Painter::TextHeight(L"1", TextStyle(kStepsSize, TEXT_REGULAR, 0),
			100) + kStepsBottom + kBodyTop;
}


std::vector<SetupWindow::CheckLine>
SetupWindow::_CheckLines() const
{
	std::vector<CheckLine> lines;
	auto add = [&](const std::wstring& title, const std::wstring& text,
			const char* mark, bool action = false, int percent = -1) {
		CheckLine line = { title, text, mark, action, percent };
		lines.push_back(line);
	};
	if (fChecking || !fModel.haveChecks) {
		if (!fError.empty() && !fChecking)
			add(r5_wide(fError), r5_wide(fDetail), "no", true);
		else {
			add(fFlowStep.empty() ? L"Checking your PC…"
				: fFlowStep + L"…", L"", "wait");
		}
		return lines;
	}

	const CheckRow* uefi = fModel.Check("uefi");
	const CheckRow* disk = fModel.Check("disk");
	const CheckRow* health = fModel.Check("health");
	const CheckRow* space = fModel.Check("space");
	const CheckRow* bitlocker = fModel.Check("bitlocker");
	const CheckRow* secure = fModel.Check("secureboot");
	const CheckRow* fast = fModel.Check("faststartup");
	const CheckRow* power = fModel.Check("power");
	const CheckRow* update = fModel.Check("update");
	auto ok = [](const CheckRow* row) {
		return row != NULL && row->result == "ok";
	};
	// A check that gave no answer (the tool stopped early) says so.
	auto missing = [&](const CheckRow* row, const wchar_t* what) {
		if (row != NULL)
			return false;
		add(std::wstring(what) + L" couldn\u2019t be checked", L"", "no");
		return true;
	};
	if (missing(uefi, L"UEFI"))
		return lines;
	if (ok(uefi))
		add(L"This PC starts with UEFI", L"", "ok");
	else {
		add(L"This PC doesn’t start with UEFI", uefi != NULL
			? r5_wide(uefi->text) : L"", "no");
	}
	if (missing(disk, L"Disk"))
		return lines;
	if (!ok(disk))
		add(L"R5 can’t use this disk", r5_wide(disk->text), "no");
	if (missing(health, L"Disk health"))
		return lines;
	if (ok(health))
		add(L"No problems found", L"", "ok");
	else {
		add(L"Windows reports a problem with this disk", L"Back up your "
			L"files and let Windows repair it first.", "no");
	}

	if (missing(bitlocker, L"BitLocker"))
		return lines;
	// While BitLocker is on, the other checks wait for it (mockup).
	if (bitlocker->result == "wait") {
		wchar_t title[96];
		swprintf(title, 96, L"Windows is still decrypting the disk (%d %%)",
			fModel.decryptedPercent);
		add(title, L"You can keep using your PC. R5 Setup continues when "
			L"it’s done.", "wait", false, fModel.decryptedPercent);
		return lines;
	}
	if (!ok(bitlocker)
		&& bitlocker->text.compare(0, 22, "This disk is encrypted") != 0) {
		add(L"R5 Setup couldn\u2019t check BitLocker",
			r5_wide(bitlocker->text), "no");
		return lines;
	}
	if (!ok(bitlocker)) {
		add(L"Windows is encrypted with BitLocker", L"Turn it off first: "
			L"Settings > Privacy & security > Device encryption, or Control "
			L"Panel > BitLocker Drive Encryption > Turn off BitLocker. "
			L"Windows then decrypts the disk, which can take an hour or "
			L"more. Keep your PC plugged in, then open R5 Setup again.",
			"no");
		add(L"Secure Boot, Fast Startup and disk space are checked after "
			L"BitLocker is turned off.", L"", "wait");
		return lines;
	}

	if (missing(space, L"Disk space") || missing(secure, L"Secure Boot")
		|| missing(fast, L"Fast Startup") || missing(power, L"Power")
		|| missing(update, L"Windows Update"))
		return lines;
	if (ok(space)) {
		add(L"Enough disk space: up to "
			+ gigabytes(fModel.mostMiB) + L" available for R5", L"", "ok");
	} else {
		add(L"Not enough disk space", space != NULL ? r5_wide(space->text) : L"",
			"no");
	}
	add(L"BitLocker is off", L"", "ok");
	if (ok(secure))
		add(L"Secure Boot is off", L"", "ok");
	else if (secure != NULL && secure->text.find("doesn't say")
			!= std::string::npos) {
		add(L"The firmware doesn’t say whether Secure Boot is on",
			L"Open your PC’s firmware settings and make sure Secure "
			L"Boot is off.", "no");
	} else {
		add(L"Secure Boot is on", L"R5 can’t start while Secure Boot "
			L"is on. Restart your PC, open its firmware settings (often F2, "
			L"F10 or Del while it starts) and turn Secure Boot off. Then "
			L"start R5 Setup again. Windows keeps working with Secure Boot "
			L"off.", "no");
	}
	if (ok(fast))
		add(L"Fast Startup is off", L"", "ok");
	else {
		add(L"Fast Startup is on", L"R5 needs Windows to shut down fully.",
			"warn", true);
	}
	if (!ok(power)) {
		add(L"Your PC isn’t plugged in", L"Plug it in before you "
			L"continue.", "warn");
	}
	if (!ok(update)) {
		add(L"Windows Update needs to restart your PC", L"Restart, then "
			L"open R5 Setup again.", "no");
	}
	return lines;
}


void
SetupWindow::_Layout()
{
	const ScreenInfo& info = kScreens[fScreen];
	_ShowTicks();
	float top = kTabHeight + kPanelHeight - kFootBottom - kButtonHeight;
	// Each button is its face plus a 2 pixel focus ring around it.
	float ring = 2;

	int all[] = { IDC_ROW_ACTION, IDC_SLIDER, IDC_NAME, IDC_LOGIN,
		IDC_PASSWORD, IDC_CONFIRM, IDC_SHOW, IDC_BACKUP, IDC_CHANGE_FILE,
		IDC_CHANGE_ROOM, IDC_CHANGE_ACCOUNT, IDC_ALERT_CANCEL, IDC_ALERT_OK,
		IDC_ALERT_TICK };
	for (int id : all)
		ShowWindow(GetDlgItem(fWindow, id), SW_HIDE);

	struct {
		int				id;
		const wchar_t*	text;
	} buttons[] = {
		{ IDC_LEFT, info.left },
		{ IDC_BACK, info.back },
		{ IDC_NEXT, info.next }
	};
	float right = kPanelWidth - kPad;
	for (int i = 2; i >= 0; i--) {
		HWND control = GetDlgItem(fWindow, buttons[i].id);
		const wchar_t* text = buttons[i].text;
		if (fScreen == SCREEN_FAILED && i == 0 && fLog.empty())
			text = NULL;
		if (fScreen == SCREEN_REMOVE && fRemoved)
			text = i == 2 ? L"Close" : NULL;
		if (text == NULL) {
			ShowWindow(control, SW_HIDE);
			continue;
		}
		SetWindowTextW(control, text);
		float width = Painter::TextWidth(text, TextStyle(kButtonSize,
			i == 2 ? TEXT_BOLD : TEXT_REGULAR, kText)) + 2 * kButtonPad;
		float left = i == 0 ? kPad : right - width;
		if (i != 0)
			right = left - kButtonGap;
		_Place(buttons[i].id, left - ring, top - ring, width + 2 * ring,
			kButtonHeight + 2 * ring);
	}

	float body = _BodyTop();
	float width = kPanelWidth - 2 * kPad;
	// The same link is the way back to the download.
	SetDlgItemTextW(fWindow, IDC_CHANGE_FILE, fModel.offlineFile.empty()
		? L"I already have the file" : L"Download R5 instead");
	switch (fScreen) {
		case SCREEN_CHECK:
		{
			// The button on the row that has one: Fast Startup's "Turn
			// off", or "Try again" when R5 Setup couldn't check.
			std::vector<CheckLine> lines = _CheckLines();
			float y = body;
			TextStyle title(13, TEXT_REGULAR, kText);
			TextStyle text(12, TEXT_REGULAR, kSubText, 1.45f);
			for (const CheckLine& line : lines) {
				float height = Painter::TextHeight(line.title.c_str(), title,
					width - 150);
				if (!line.text.empty()) {
					height += 2 + Painter::TextHeight(line.text.c_str(), text,
						width - 150);
				}
				if (line.percent >= 0)
					height += 18;
				if (line.action) {
					const wchar_t* label = fModel.haveChecks ? L"Turn off"
						: L"Try again";
					SetDlgItemTextW(fWindow, IDC_ROW_ACTION, label);
					float buttonWidth = Painter::TextWidth(label,
						TextStyle(12.5f, TEXT_REGULAR, kText)) + 2 * 12 + 4;
					_Place(IDC_ROW_ACTION, kPad + width - 12 - buttonWidth,
						y + 9 - 2, buttonWidth, 28 + 4);
				}
				y += height + 18 + 1;
			}
			// Without internet, a file the person has is another way on.
			if (!fModel.haveChecks && !fChecking && !fError.empty()) {
				float linkWidth = Painter::TextWidth(
					window_text(GetDlgItem(fWindow, IDC_CHANGE_FILE)).c_str(),
					TextStyle(12, TEXT_BOLD, kLink)) + 4;
				_Place(IDC_CHANGE_FILE, kPad, y + 1 + kBodyGap, linkWidth, 18);
			}
			break;
		}
		case SCREEN_ROOM:
			_Place(IDC_SLIDER, kPad - 8, body + 31 + 44 + 6, width + 16, 28);
			break;
		case SCREEN_ACCOUNT:
		{
			float left = kPad + kFormLabel + kFormGap;
			int fields[] = { IDC_NAME, IDC_LOGIN, IDC_PASSWORD, IDC_CONFIRM };
			float rowTops[] = { 0, kFormRow, 2 * kFormRow + 0,
				3 * kFormRow + 28 };
			float textHeight = 18;
			for (int i = 0; i < 4; i++) {
				float y = body + 6 + rowTops[i];
				float editWidth = kFieldWidth - 20
					- (fields[i] == IDC_PASSWORD ? 44 : 0);
				_Place(fields[i], left + 10, y + (kFieldHeight - textHeight) / 2,
					editWidth, textHeight);
			}
			_Place(IDC_SHOW, left + kFieldWidth - 48,
				body + 6 + 2 * kFormRow + 5, 42, 20);
			SetDlgItemTextW(fWindow, IDC_SHOW, fShowPassword ? L"Hide"
				: L"Show");
			break;
		}
		case SCREEN_OVERVIEW:
		{
			// The links at the right of the R5, Room and Account rows.
			float rowHeight = 8 + 18 + 8 + 1;
			float linkRight = kPad + width - 12;
			struct {
				int		id;
				int		row;
			} links[] = {
				{ IDC_CHANGE_FILE, 0 },
				{ IDC_CHANGE_ROOM, 2 },
				{ IDC_CHANGE_ACCOUNT, 3 }
			};
			for (const auto& link : links) {
				float linkWidth = Painter::TextWidth(
					window_text(GetDlgItem(fWindow, link.id)).c_str(),
					TextStyle(12, TEXT_BOLD, kLink)) + 4;
				_Place(link.id, linkRight - linkWidth,
					body + 1 + link.row * rowHeight + 8, linkWidth, 18);
			}
			float tickTop = body + 7 * rowHeight + 2 + kBodyGap;
			float tickWidth = 24 + Painter::TextWidth(
				L"I have a backup of my files",
				TextStyle(13, TEXT_BOLD, kText));
			_Place(IDC_BACKUP, kPad, tickTop, tickWidth, 20);
			break;
		}
		default:
			break;
	}

	if (fAlert != ALERT_NONE) {
		// The alert's own buttons, at its bottom right.
		bool remove = fAlert == ALERT_REMOVE;
		const wchar_t* ok = fAlert == ALERT_INSTALL ? L"Install"
			: remove ? L"Uninstall" : L"Stop";
		SetDlgItemTextW(fWindow, IDC_ALERT_OK, ok);
		float alertHeight = remove ? 196 : 168;
		float bottom = kAlertTop + alertHeight - 18;
		float okWidth = Painter::TextWidth(ok, TextStyle(kButtonSize,
			TEXT_BOLD, kText)) + 2 * kButtonPad;
		float cancelWidth = Painter::TextWidth(L"Cancel",
			TextStyle(kButtonSize, TEXT_REGULAR, kText)) + 2 * kButtonPad;
		float alertRight = kAlertLeft + kAlertWidth - 22;
		_Place(IDC_ALERT_OK, alertRight - okWidth - ring,
			bottom - kButtonHeight - ring, okWidth + 2 * ring,
			kButtonHeight + 2 * ring);
		_Place(IDC_ALERT_CANCEL, alertRight - okWidth - 10 - cancelWidth
			- ring, bottom - kButtonHeight - ring, cancelWidth + 2 * ring,
			kButtonHeight + 2 * ring);
		if (remove) {
			float tickWidth = 24 + Painter::TextWidth(
				L"I understand that everything in R5 will be deleted.",
				TextStyle(13, TEXT_BOLD, kText));
			_Place(IDC_ALERT_TICK, kAlertLeft + 22 + 40 + 16,
				bottom - kButtonHeight - 14 - 20, tickWidth, 20);
		}
		EnableWindow(GetDlgItem(fWindow, IDC_ALERT_OK),
			!remove || fAlertTick);
	}
	// Behind an alert, only the alert takes input.
	int behind[] = { IDC_LEFT, IDC_BACK, IDC_NEXT, IDC_ROW_ACTION, IDC_SLIDER,
		IDC_NAME, IDC_LOGIN, IDC_PASSWORD, IDC_CONFIRM, IDC_SHOW, IDC_BACKUP,
		IDC_CHANGE_FILE, IDC_CHANGE_ROOM, IDC_CHANGE_ACCOUNT };
	for (int id : behind) {
		if (id != IDC_NEXT)
			EnableWindow(GetDlgItem(fWindow, id), fAlert == ALERT_NONE);
	}
	_UpdateNext();
}


void
SetupWindow::_UpdateNext()
{
	bool enabled = fAlert == ALERT_NONE;
	switch (fScreen) {
		case SCREEN_CHECK:
			enabled = enabled && !fChecking && fModel.ChecksPass();
			break;
		case SCREEN_ROOM:
			enabled = enabled && fModel.r5MiB > 0;
			break;
		case SCREEN_ACCOUNT:
			enabled = enabled && _AccountValid();
			break;
		case SCREEN_OVERVIEW:
			enabled = enabled && fModel.backup
				&& (fModel.haveRelease || !fModel.offlineFile.empty());
			break;
		case SCREEN_INSTALLING:
			enabled = false;
			break;
		case SCREEN_RESUME:
		case SCREEN_REMOVE:
			enabled = enabled && fFlow != NULL && !fFlow->Busy();
			break;
		default:
			break;
	}
	EnableWindow(GetDlgItem(fWindow, IDC_NEXT), enabled);
	// Stop is offered while the install runs, not while it undoes.
	if (fScreen == SCREEN_INSTALLING) {
		EnableWindow(GetDlgItem(fWindow, IDC_LEFT), fAlert == ALERT_NONE
			&& !fUndoing && !fStopAsked);
	}
	if (fScreen == SCREEN_RESUME) {
		EnableWindow(GetDlgItem(fWindow, IDC_BACK), fAlert == ALERT_NONE
			&& fFlow != NULL && !fFlow->Busy());
	}
}


void
SetupWindow::ShowScreen(SetupScreen screen)
{
	SetupScreen old = fScreen;
	fScreen = screen;
	fError.clear();
	fDetail.clear();
	if (screen == SCREEN_CHECK && !fModel.haveChecks && !fFlow->Busy()) {
		fChecking = _StartTask(TASK_CHECK);
		fFlowStep.clear();
	}
	if (screen == SCREEN_ROOM && fModel.r5MiB == 0)
		_SetDefaultRoom();
	_Layout();
	InvalidateRect(fWindow, NULL, TRUE);
	if (screen == SCREEN_ACCOUNT && old != SCREEN_ACCOUNT)
		SetFocus(GetDlgItem(fWindow, IDC_NAME));
	else if (screen != old)
		SetFocus(GetDlgItem(fWindow, IDC_NEXT));
}


void
SetupWindow::ShowAlert(SetupAlert alert)
{
	fAlert = alert;
	fAlertTick = false;
	_Layout();
	InvalidateRect(fWindow, NULL, TRUE);
	if (alert != ALERT_NONE) {
		// Cancel is the default (mockup).
		SetFocus(GetDlgItem(fWindow, IDC_ALERT_CANCEL));
	}
}


void
SetupWindow::_SetDefaultRoom()
{
	int64_t windowsUsed = fModel.windowsMiB - fModel.windowsFreeMiB;
	int64_t byRule = fModel.windowsMiB - windowsUsed - kWindowsSpareMiB
		- kRecoveryMiB;
	int64_t room = std::min(kDefaultR5MiB, fModel.mostMiB);
	if (byRule > 0)
		room = std::min(room, byRule);
	fModel.r5MiB = std::min(least_room(std::max(room, fModel.neededMiB)),
		fModel.mostMiB);
	_TellSlider();
}


void
SetupWindow::_SetRoom(int64_t mib)
{
	// The least is rounded up to a whole gigabyte, which can be more than
	// there is.
	mib = std::min(std::max(least_room(fModel.neededMiB), mib),
		fModel.mostMiB);
	if (mib == fModel.r5MiB)
		return;
	fModel.r5MiB = mib;
	_TellSlider();
	InvalidateRect(fWindow, NULL, FALSE);
}


/*!	The slider is a window of our own, of which Windows knows only the name:
	this tells a screen reader what it is and where it stands.
*/
void
SetupWindow::_TellSlider()
{
	HWND slider = GetDlgItem(fWindow, IDC_SLIDER);
	IAccPropServices* services = NULL;
	if (FAILED(CoCreateInstance(CLSID_AccPropServices, NULL,
			CLSCTX_INPROC_SERVER, IID_IAccPropServices,
			(void**)&services))) {
		return;
	}
	VARIANT role;
	VariantInit(&role);
	role.vt = VT_I4;
	role.lVal = ROLE_SYSTEM_SLIDER;
	services->SetHwndProp(slider, OBJID_CLIENT, CHILDID_SELF,
		PROPID_ACC_ROLE, role);
	services->SetHwndPropStr(slider, OBJID_CLIENT, CHILDID_SELF,
		PROPID_ACC_VALUE, gigabytes(fModel.r5MiB).c_str());
	services->Release();
	NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, slider, OBJID_CLIENT,
		CHILDID_SELF);
}


void
SetupWindow::_ShowTicks()
{
	SendDlgItemMessageW(fWindow, IDC_BACKUP, BM_SETCHECK,
		fModel.backup ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessageW(fWindow, IDC_ALERT_TICK, BM_SETCHECK,
		fAlertTick ? BST_CHECKED : BST_UNCHECKED, 0);
}


// #pragma mark - Painting


void
SetupWindow::_PaintFrame(Painter& painter)
{
	uint32_t tab = fActive ? kTab : kInactiveTab;
	uint32_t border = fActive ? kTabBorder : kInactiveTabBorder;
	uint32_t close = fActive ? kTabClose : kInactiveTabClose;

	// The tab: its line on three sides; the panel's line is below it.
	painter.Fill(0, 0, fTabWidth, kTabHeight, tab);
	painter.Fill(0, 0, fTabWidth, 1, border);
	painter.Fill(0, 0, 1, kTabHeight, border);
	painter.Fill(fTabWidth - 1, 0, fTabWidth, kTabHeight, border);

	float closeTop = (kTabHeight - kTabCloseSize) / 2;
	painter.Fill(kTabPadLeft, closeTop, kTabPadLeft + kTabCloseSize,
		closeTop + kTabCloseSize, close);
	painter.Frame(kTabPadLeft, closeTop, kTabPadLeft + kTabCloseSize,
		closeTop + kTabCloseSize, border);

	TextStyle title(kTabFontSize, TEXT_BOLD,
		fActive ? kText : kInactiveTabText);
	float textHeight = Painter::TextHeight(kTabTitle, title, 1000);
	painter.Text(kTabTitle, title, kTabPadLeft + kTabCloseSize + kTabGap,
		(kTabHeight - textHeight) / 2, 1000);

	// The panel and its line.
	painter.Fill(0, kTabHeight, kPanelWidth, kTabHeight + kPanelHeight,
		kPanel);
	painter.Frame(0, kTabHeight, kPanelWidth, kTabHeight + kPanelHeight,
		kPanelBorder);
}


void
SetupWindow::_PaintHead(Painter& painter)
{
	const ScreenInfo& info = kScreens[fScreen];
	float top = kTabHeight + kHeadTop;
	painter.Picture(IDP_PEBBLE_64, kPad, top);

	const wchar_t* titleText = info.title;
	if (fScreen == SCREEN_REMOVE && fRemoved)
		titleText = L"R5 Operating System was uninstalled";
	TextStyle kicker(kKickerSize, TEXT_REGULAR, kSubText);
	TextStyle title(kTitleSize, TEXT_HEAVY, kText);
	float left = kPad + kPebble + kHeadGap;
	float width = kPanelWidth - kPad - left;
	float kickerHeight = Painter::TextHeight(L"R5 Operating System", kicker,
		width);
	float titleHeight = Painter::TextHeight(titleText, title, width);
	float y = top + (kPebble - kickerHeight - 2 - titleHeight) / 2;
	painter.Text(L"R5 Operating System", kicker, left, y, width);
	painter.Text(titleText, title, left, y + kickerHeight + 2, width);

	if (info.step < 0)
		return;
	// The steps line: done, the current one in bold, the rest grey.
	float x = kPad;
	float stepsTop = top + kPebble + 8;
	int count = sizeof(kSteps) / sizeof(kSteps[0]);
	for (int i = 0; i < count; i++) {
		wchar_t text[32];
		swprintf(text, 32, L"%d %ls", i + 1, kSteps[i]);
		bool current = i == info.step || (info.step >= count && i == count - 1);
		uint32_t color = i < info.step && !current ? kListText
			: current ? kText : kSmallText;
		TextStyle style(kStepsSize, current ? TEXT_HEAVY : TEXT_REGULAR,
			color);
		painter.Text(text, style, x, stepsTop, 200);
		x += Painter::TextWidth(text, style) + 6;
		if (i < count - 1) {
			TextStyle arrow(kStepsSize, TEXT_REGULAR, kStepsArrow);
			painter.Text(L"›", arrow, x, stepsTop, 20);
			x += Painter::TextWidth(L"›", arrow) + 6;
		}
	}
}


void
SetupWindow::_PaintWelcome(Painter& painter, float top)
{
	TextStyle text(kTextSize, TEXT_REGULAR, kBodyText, kTextLine);
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	float y = top;
	y += painter.Text(L"R5 Setup installs R5 Operating System alongside "
		L"Windows. Your Windows apps and files aren’t changed.", text, left, y,
		kTextWidth) + kBodyGap;
	y += painter.Text(L"When your PC starts, you can choose R5 or Windows. "
		L"If you don’t choose, Windows starts after 10 seconds.", text, left, y,
		kTextWidth) + kBodyGap;

	// The card: what changes on this PC.
	static const wchar_t* kChanges[] = {
		L"The Windows partition is made smaller to free up space for R5.",
		L"A startup menu is added so you can choose R5 or Windows.",
		L"If Fast Startup is on, Setup asks you to turn it off.",
		L"You can uninstall R5 later in Settings > Apps > Installed apps."
	};
	TextStyle heading(13, TEXT_BOLD, kText);
	TextStyle item(12.5f, TEXT_REGULAR, kListText, 1.7f);
	float inner = width - 28;
	float height = 12 + Painter::TextHeight(L"What Setup changes",
		heading, inner) + 6;
	for (const wchar_t* change : kChanges)
		height += Painter::TextHeight(change, item, inner - 18);
	height += 12;
	painter.Fill(left, y, left + width, y + height, kCard);
	painter.Frame(left, y, left + width, y + height, kCardBorder);
	float cy = y + 12;
	cy += painter.Text(L"What Setup changes", heading, left + 14, cy,
		inner) + 6;
	for (const wchar_t* change : kChanges) {
		painter.Text(L"•", item, left + 14 + 5, cy, 12);
		cy += painter.Text(change, item, left + 14 + 18, cy, inner - 18);
	}
	y += height + kBodyGap;

	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	painter.Text(L"Installation takes about 30 minutes. Keep your PC "
		L"plugged in and connected to the internet.", small, left, y, width);
}


void
SetupWindow::_PaintCheck(Painter& painter, float top)
{
	std::vector<CheckLine> lines = _CheckLines();
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	TextStyle title(13, TEXT_REGULAR, kText);
	TextStyle text(12, TEXT_REGULAR, kSubText, 1.45f);
	TextStyle waitTitle(13, TEXT_REGULAR, kSmallText);

	float height = 0;
	std::vector<float> heights;
	for (const CheckLine& line : lines) {
		float h = Painter::TextHeight(line.title.c_str(), title, width - 150);
		if (!line.text.empty()) {
			h += 2 + Painter::TextHeight(line.text.c_str(), text,
				width - 150);
		}
		if (line.percent >= 0)
			h += 18;
		heights.push_back(h + 18);
		height += h + 18;
	}
	height += lines.size() > 0 ? lines.size() - 1 : 0;
	painter.Fill(left, top, left + width, top + height + 2, kCard);
	painter.Frame(left, top, left + width, top + height + 2, kCardBorder);

	float y = top + 1;
	for (size_t i = 0; i < lines.size(); i++) {
		const CheckLine& line = lines[i];
		uint32_t mark = strcmp(line.mark, "ok") == 0 ? kOk
			: strcmp(line.mark, "warn") == 0 ? kWarn
			: strcmp(line.mark, "no") == 0 ? kRed : kWait;
		const wchar_t* glyph = strcmp(line.mark, "ok") == 0 ? L"✓"
			: strcmp(line.mark, "warn") == 0 ? L"!"
			: strcmp(line.mark, "no") == 0 ? L"✕" : L"…";
		float markTop = y + 9 + 1;
		painter.Fill(left + 12, markTop, left + 30, markTop + 18, mark);
		TextStyle markStyle(12, TEXT_HEAVY, 0xffffff, 0,
			DWRITE_TEXT_ALIGNMENT_CENTER);
		float glyphHeight = Painter::TextHeight(glyph, markStyle, 18);
		painter.Text(glyph, markStyle, left + 12,
			markTop + (18 - glyphHeight) / 2, 18);

		float x = left + 12 + 18 + 12;
		float textWidth = width - 150;
		bool waitLine = strcmp(line.mark, "wait") == 0 && line.percent < 0
			&& !fChecking;
		float ty = y + 9;
		ty += painter.Text(line.title.c_str(), waitLine ? waitTitle : title,
			x, ty, textWidth);
		if (!line.text.empty())
			ty += 2 + painter.Text(line.text.c_str(), text, x, ty + 2,
				textWidth);
		if (line.percent >= 0) {
			float barTop = ty + 8;
			painter.Fill(x, barTop, x + 380, barTop + 10, kTrack);
			painter.Fill(x, barTop, x + 380 * line.percent / 100.0f,
				barTop + 10, kAccent);
		}
		y += heights[i];
		if (i + 1 < lines.size()) {
			painter.Fill(left + 1, y, left + width - 1, y + 1, kRule);
			y += 1;
		}
	}
}


void
SetupWindow::_PaintRoom(Painter& painter, float top)
{
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	TextStyle text(kTextSize, TEXT_REGULAR, kBodyText, kTextLine);
	float y = top;
	y += painter.Text(L"Drag the slider to set the size of R5.", text, left, y,
		kTextWidth) + kBodyGap;

	// The disk bar: EFI, Windows, R5, Recovery.
	int64_t r5 = fModel.r5MiB;
	int64_t windowsAfter = std::max<int64_t>(0, fModel.windowsMiB - r5
		- kRecoveryMiB);
	float barTop = y;
	float barHeight = 44;
	painter.Fill(left, barTop, left + width, barTop + barHeight, kCard);
	painter.Frame(left, barTop, left + width, barTop + barHeight,
		kControlBorder);
	float efi = 34;
	float recovery = 62;
	float middle = width - 2 - efi - recovery;
	float r5Width = windowsAfter + r5 > 0
		? middle * r5 / (float)(windowsAfter + r5) : middle / 2;
	r5Width = std::max(90.0f, std::min(middle - 120, r5Width));
	float x = left + 1;
	painter.Fill(x, barTop + 1, x + efi, barTop + barHeight - 1, kDiskEfi);
	x += efi;
	float windowsWidth = middle - r5Width;
	painter.Fill(x, barTop + 1, x + windowsWidth, barTop + barHeight - 1,
		kDiskWindows);
	TextStyle segment(12, TEXT_REGULAR, 0xffffff);
	TextStyle segmentBold(12, TEXT_BOLD, 0xffffff);
	painter.Text(L"Windows", segment, x + 10, barTop + 6, windowsWidth - 20);
	painter.Text(gigabytes(windowsAfter).c_str(), segmentBold, x + 10,
		barTop + 22, windowsWidth - 20);
	x += windowsWidth;
	painter.Fill(x, barTop + 1, x + r5Width, barTop + barHeight - 1, kDiskR5);
	painter.Fill(x, barTop + 1, x + 2, barTop + barHeight - 1, kText);
	TextStyle r5Style(12, TEXT_REGULAR, kNoteYellowText);
	TextStyle r5Bold(12, TEXT_BOLD, kNoteYellowText);
	painter.Text(L"R5", r5Style, x + 10, barTop + 6, r5Width - 20);
	painter.Text(gigabytes(r5).c_str(), r5Bold, x + 10, barTop + 22,
		r5Width - 20);
	x += r5Width;
	painter.Fill(x, barTop + 1, x + recovery, barTop + barHeight - 1,
		kDiskRecovery);
	TextStyle recoveryStyle(10.5f, TEXT_REGULAR, kNoteYellowText);
	float recoveryHeight = Painter::TextHeight(L"Recovery", recoveryStyle,
		recovery);
	painter.Text(L"Recovery", recoveryStyle, x + 4,
		barTop + (barHeight - recoveryHeight) / 2, recovery - 8);

	// The slider is a control of its own; the legend under it.
	y = barTop + barHeight + 6 + 28;
	TextStyle legend(12, TEXT_REGULAR, kSubText);
	std::wstring least = L"Minimum "
		+ gigabytes(least_room(fModel.neededMiB));
	std::wstring most = L"Maximum " + gigabytes(fModel.mostMiB);
	painter.Text(least.c_str(), legend, left, y, width);
	TextStyle legendRight(12, TEXT_REGULAR, kSubText, 0,
		DWRITE_TEXT_ALIGNMENT_TRAILING);
	y += painter.Text(most.c_str(), legendRight, left, y, width) + kBodyGap;

	TextStyle label(13, TEXT_REGULAR, kText);
	TextStyle value(13, TEXT_BOLD, kText);
	int64_t freeAfter = std::max<int64_t>(0, fModel.windowsFreeMiB - r5
		- kRecoveryMiB);
	std::wstring windowsLine = gigabytes(windowsAfter) + L", "
		+ gigabytes(freeAfter) + L" available afterwards";
	float labelWidth = Painter::TextWidth(L"Windows", label) + 16;
	painter.Text(L"Windows", label, left, y, 200);
	y += painter.Text(windowsLine.c_str(), value, left + labelWidth, y,
		width) + 6;
	painter.Text(L"R5", label, left, y, 200);
	y += painter.Text(gigabytes(r5).c_str(), value, left + labelWidth, y,
		width) + kBodyGap;

	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	std::wstring recoveryText = L"R5 Recovery uses another "
		+ gigabytes(kRecoveryMiB) + L". It helps you repair R5 if R5 doesn’t "
		L"start.";
	painter.Text(recoveryText.c_str(), small, left, y, width);
}


void
SetupWindow::_PaintAccount(Painter& painter, float top)
{
	static const wchar_t* kLabels[] = { L"Your name", L"Username",
		L"Password", L"Confirm password" };
	int fields[] = { IDC_NAME, IDC_LOGIN, IDC_PASSWORD, IDC_CONFIRM };
	float rowTops[] = { 0, kFormRow, 2 * kFormRow, 3 * kFormRow + 28 };
	TextStyle label(13, TEXT_SEMIBOLD, kListText, 0,
		DWRITE_TEXT_ALIGNMENT_TRAILING);
	float fieldLeft = kPad + kFormLabel + kFormGap;
	for (int i = 0; i < 4; i++) {
		float y = top + 6 + rowTops[i];
		float labelHeight = Painter::TextHeight(kLabels[i], label, kFormLabel);
		painter.Text(kLabels[i], label, kPad,
			y + (kFieldHeight - labelHeight) / 2, kFormLabel);
		bool focus = fFocusField == fields[i];
		painter.Fill(fieldLeft, y, fieldLeft + kFieldWidth, y + kFieldHeight,
			kCard);
		if (focus) {
			painter.Fill(fieldLeft - 2, y - 2, fieldLeft + kFieldWidth + 2,
				y + kFieldHeight + 2, kAccent, 0.25f);
			painter.Fill(fieldLeft, y, fieldLeft + kFieldWidth,
				y + kFieldHeight, kCard);
		}
		painter.Frame(fieldLeft, y, fieldLeft + kFieldWidth, y + kFieldHeight,
			focus ? kAccent : kControlBorder);
	}

	// The strength bar and its hint, under the password (T14, P11).
	std::wstring wide = window_text(GetDlgItem(fWindow, IDC_PASSWORD));
	std::string password = r5_utf8(wide);
	int strength = r5_install_password_strength(password.c_str());
	if (!wide.empty()) {
		SecureZeroMemory(&wide[0], wide.size() * sizeof(wchar_t));
		SecureZeroMemory(&password[0], password.size());
	}
	float barTop = top + 6 + 2 * kFormRow + kFieldHeight + 6;
	float segment = (kFieldWidth - 3 * 4) / 4;
	for (int i = 0; i < 4; i++) {
		float x = fieldLeft + i * (segment + 4);
		painter.Fill(x, barTop, x + segment, barTop + 4,
			i < strength ? kOk : kTrack);
	}
	static const wchar_t* kHints[] = {
		L"A phrase of a few words is easy to remember.",
		L"Weak. Use at least 8 characters.",
		L"Fair. Add another word or a number.",
		L"Good. A longer phrase is stronger.",
		L"Strong."
	};
	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	painter.Text(kHints[strength], small, fieldLeft, barTop + 6, kFieldWidth);

	// Why a username is refused, beside its field.
	std::string login = r5_utf8(window_text(GetDlgItem(fWindow, IDC_LOGIN)));
	const wchar_t* hint = NULL;
	if (!login.empty()) {
		int check = r5_install_check_login_name(login.c_str());
		if (check == R5_LOGIN_RESERVED)
			hint = L"This name is reserved for the system.";
		else if (check != R5_LOGIN_OK)
			hint = L"Use lowercase letters, digits, - or _.";
	}
	if (hint != NULL) {
		painter.Text(hint, small, fieldLeft + kFieldWidth + 10,
			top + 6 + kFormRow + 7, kPanelWidth - kPad - fieldLeft
				- kFieldWidth - 10);
	}

	std::wstring confirm = window_text(GetDlgItem(fWindow, IDC_CONFIRM));
	std::wstring typed = window_text(GetDlgItem(fWindow, IDC_PASSWORD));
	if (!confirm.empty() && typed.compare(0, confirm.size(), confirm) != 0) {
		painter.Text(L"The passwords don’t match.", small,
			fieldLeft + kFieldWidth + 10, top + 6 + 3 * kFormRow + 28 + 7,
			kPanelWidth - kPad - fieldLeft - kFieldWidth - 10);
	}
	if (!confirm.empty())
		SecureZeroMemory(&confirm[0], confirm.size() * sizeof(wchar_t));
	if (!typed.empty())
		SecureZeroMemory(&typed[0], typed.size() * sizeof(wchar_t));

	painter.Text(L"This account is an administrator. You can add more "
		L"accounts later in Settings.", small, fieldLeft,
		top + 6 + 4 * kFormRow + 28 + 4, kPanelWidth - kPad - fieldLeft);
}


void
SetupWindow::_PaintOverview(Painter& painter, float top)
{
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;

	std::wstring release;
	if (!fModel.offlineFile.empty()) {
		std::string name = fModel.offlineFile.substr(
			fModel.offlineFile.find_last_of("\\/") + 1);
		release = r5_wide(name);
	} else {
		release = L"R5 " + r5_wide(fModel.releaseVersion) + L" · Build "
			+ r5_wide(fModel.releaseBuild);
	}
	wchar_t disk[96];
	swprintf(disk, 96, L"Internal disk · %.1f GiB · Windows",
		fModel.diskMiB / 1024.0);
	int64_t windowsAfter = std::max<int64_t>(0, fModel.windowsMiB
		- fModel.r5MiB - kRecoveryMiB);
	std::wstring room = L"R5 " + gigabytes(fModel.r5MiB) + L" · Windows "
		+ gigabytes(windowsAfter);
	std::wstring account = window_text(GetDlgItem(fWindow, IDC_NAME))
		+ L" · " + window_text(GetDlgItem(fWindow, IDC_LOGIN));
	std::wstring location = location_text(fModel.timeZone, fModel.region)
		+ L" · set automatically";
	struct {
		const wchar_t*	key;
		std::wstring	value;
	} rows[] = {
		{ L"R5", release },
		{ L"Disk", disk },
		{ L"Disk space", room },
		{ L"Account", account },
		{ L"Location", location },
		{ L"Keyboard", r5_wide(fModel.keymap) },
		{ L"Language", language_text(fModel.language) }
	};
	int count = sizeof(rows) / sizeof(rows[0]);
	float rowHeight = 8 + 18 + 8;
	float height = count * rowHeight + (count - 1);
	painter.Fill(left, top, left + width, top + height + 2, kCard);
	painter.Frame(left, top, left + width, top + height + 2, kCardBorder);
	TextStyle key(12, TEXT_BOLD, kSmallText);
	TextStyle value(13, TEXT_REGULAR, kText);
	float y = top + 1;
	for (int i = 0; i < count; i++) {
		float keyHeight = Painter::TextHeight(rows[i].key, key, 110);
		float valueHeight = Painter::TextHeight(rows[i].value.c_str(), value,
			width - 24 - 122 - 160);
		painter.Text(rows[i].key, key, left + 12,
			y + (rowHeight - keyHeight) / 2, 110);
		painter.Text(rows[i].value.c_str(), value, left + 12 + 110 + 12,
			y + (rowHeight - valueHeight) / 2, width - 24 - 122 - 160);
		y += rowHeight;
		if (i + 1 < count) {
			painter.Fill(left + 1, y, left + width - 1, y + 1, kRule);
			y += 1;
		}
	}
	y = top + height + 2 + kBodyGap + 20 + kBodyGap;
	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	painter.Text(L"Save your work first: the PC restarts after the "
		L"installation.", small, left, y, width);
}


void
SetupWindow::_PaintInstalling(Painter& painter, float top)
{
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	float bottom = kTabHeight + kPanelHeight - kFootBottom - kButtonHeight
		- kFootTop;

	// The pebble stands still while R5 Setup works (no animation in the
	// Windows program).
	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	float smallHeight = Painter::TextHeight(L"Keep", small, width);
	float progressTop = bottom - 4 - smallHeight - 8 - 10 - 6 - 18;
	float center = (top + progressTop) / 2;
	painter.Picture(IDP_PEBBLE_128, kPanelWidth / 2 - kBigPebble / 2,
		center - kBigPebble / 2);

	TextStyle step(13, TEXT_BOLD, kText);
	painter.Text((fFlowStep + L"…").c_str(), step, left, progressTop,
		width);
	if (!fUndoing && fFraction > 0.03 && fInstallStart != 0) {
		double elapsed = (GetTickCount64() - fInstallStart) / 1000.0;
		int minutes = (int)ceil(elapsed * (1 - fFraction) / fFraction / 60);
		wchar_t left_[48];
		if (minutes <= 1)
			swprintf(left_, 48, L"About a minute left");
		else
			swprintf(left_, 48, L"About %d minutes left", minutes);
		TextStyle time(13, TEXT_REGULAR, kSubText, 0,
			DWRITE_TEXT_ALIGNMENT_TRAILING);
		painter.Text(left_, time, left, progressTop, width);
	}
	float barTop = progressTop + 18 + 6;
	painter.Fill(left, barTop, left + width, barTop + 10, kTrack);
	painter.Fill(left, barTop, left + width * (float)fFraction, barTop + 10,
		kAccent);
	painter.Text(L"Keep your PC plugged in.", small, left, barTop + 10 + 8,
		width);
}


float
SetupWindow::_PaintNote(Painter& painter, float top, const wchar_t* bold,
	const std::wstring& text, uint32_t fill, uint32_t border, uint32_t color)
{
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	TextStyle boldStyle(12.5f, TEXT_BOLD, color, 1.45f);
	TextStyle textStyle(12.5f, TEXT_REGULAR, color, 1.45f);
	float height = 20 + Painter::TextHeight(text.c_str(), textStyle,
		width - 24);
	if (bold != NULL)
		height += Painter::TextHeight(bold, boldStyle, width - 24);
	painter.Fill(left, top, left + width, top + height, fill);
	painter.Frame(left, top, left + width, top + height, border);
	float y = top + 10;
	if (bold != NULL)
		y += painter.Text(bold, boldStyle, left + 12, y, width - 24);
	painter.Text(text.c_str(), textStyle, left + 12, y, width - 24);
	return height;
}


void
SetupWindow::_PaintFailed(Painter& painter, float top)
{
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	std::wstring text = r5_wide(fError);
	if (!fUndoFailed) {
		text += L" Setup undid all changes. Windows starts as before, and "
			L"your files haven’t changed.";
	}
	float y = top + _PaintNote(painter, top, L"R5 couldn’t be installed",
		text, kNoteRed, kNoteRedBorder, kNoteRedText) + kBodyGap;
	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	if (!fDetail.empty())
		y += painter.Text(r5_wide(fDetail).c_str(), small, left, y, width)
			+ kBodyGap;
	TextStyle body(kTextSize, TEXT_REGULAR, kBodyText, kTextLine);
	painter.Text(L"You can try again, or save the log for a bug report. "
		L"Antivirus programs sometimes block R5 Setup from writing to the "
		L"disk.", body, left, y, kTextWidth);
}


void
SetupWindow::_PaintDone(Painter& painter, float top)
{
	float left = kPad;
	float y = top + 10;
	TextStyle big(15, TEXT_REGULAR, kBodyText, kTextLine);
	TextStyle body(kTextSize, TEXT_REGULAR, kBodyText, kTextLine);
	wchar_t line[96] = L"Restart your PC and choose R5 in the startup menu.";
	if (fCountdown > 0) {
		swprintf(line, 96, L"Your PC restarts in %d seconds and starts R5.",
			fCountdown);
	}
	y += painter.Text(line, big, left, y, kTextWidth) + 14;
	y += painter.Text(L"From now on, choose R5 or Windows in the startup "
		L"menu when your PC starts.", body, left, y,
		kTextWidth) + 14;
	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	if (fModel.listed) {
		painter.Text(L"R5 Operating System is in Settings > Apps > Installed "
			L"apps, where you can uninstall it.", small, left, y, kTextWidth);
	}
}


void
SetupWindow::_PaintNoEntry(Painter& painter, float top)
{
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	float y = top + _PaintNote(painter, top, NULL, L"Your PC didn’t "
		L"accept the startup menu entry for R5. Open PowerShell as "
		L"administrator "
		L"and type these lines once, then restart:", kNoteYellow,
		kNoteYellowBorder, kNoteYellowText) + kBodyGap;
	TextStyle code(12, TEXT_REGULAR, kText, 1.6f);
	float height = 20 + Painter::TextHeight(kBcdedit, code, width - 24);
	painter.Fill(left, y, left + width, y + height, kCard);
	painter.Frame(left, y, left + width, y + height, kCardBorder);
	painter.Text(kBcdedit, code, left + 12, y + 10, width - 24);
	y += height + kBodyGap;
	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	painter.Text(L"Replace {id} with what the first line shows between "
		L"braces, and keep the braces and quotation marks. Or choose R5 in "
		L"your PC’s own startup menu (often F12 while it starts).", small,
		left, y, width);
}


void
SetupWindow::_PaintResume(Painter& painter, float top)
{
	float left = kPad;
	TextStyle body(kTextSize, TEXT_REGULAR, kBodyText, kTextLine);
	float y = top;
	if (fFlow->Busy()) {
		painter.Text((fFlowStep + L"…").c_str(), body, left, y,
			kTextWidth);
		return;
	}
	y += painter.Text(L"The installation didn’t finish, maybe because "
		L"the PC lost power. Windows starts as before.", body, left,
		y, kTextWidth) + kBodyGap;
	y += painter.Text(L"Undo removes R5 and gives the disk space back to "
		L"Windows. Try again starts the installation over.", body, left,
		y, kTextWidth) + kBodyGap;
	if (!fError.empty()) {
		_PaintNote(painter, y, NULL, r5_wide(fError), kNoteRed,
			kNoteRedBorder, kNoteRedText);
	}
}


void
SetupWindow::_PaintRemove(Painter& painter, float top)
{
	float left = kPad;
	float width = kPanelWidth - 2 * kPad;
	TextStyle body(kTextSize, TEXT_REGULAR, kBodyText, kTextLine);
	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	float y = top;
	if (fFlow->Busy()) {
		painter.Text((fFlowStep + L"…").c_str(), body, left, y,
			kTextWidth);
		return;
	}
	if (fRemoved) {
		const wchar_t* text = L"R5 was uninstalled. Windows has its disk "
			L"space back.";
		if (fModel.space == "free") {
			text = L"R5 was uninstalled. Its disk space is free, but it "
				L"isn’t next to the Windows partition, so Windows can’t add "
				L"it there. You can use it in Disk Management.";
		} else if (fModel.space == "none") {
			text = L"R5’s partitions weren’t found on the Windows disk, so no "
				L"disk space changed. R5 is no longer in the startup menu.";
		}
		y += painter.Text(text, body, left, y, kTextWidth) + kBodyGap;
		if (fModel.listed) {
			painter.Text(L"R5 is still in Settings > Apps > Installed apps. "
				L"Uninstall it there once more to remove it from the list.",
				small, left, y, kTextWidth);
		}
		return;
	}
	y += painter.Text(L"Setup removes R5, R5 Recovery and the startup menu, "
		L"and gives the disk space back to Windows.", body, left, y,
		kTextWidth) + kBodyGap;
	if (!fError.empty()) {
		y += _PaintNote(painter, y, NULL, r5_wide(fError), kNoteRed,
			kNoteRedBorder, kNoteRedText) + kBodyGap;
	}
	y += 6;
	painter.Text(L"If you turned off Fast Startup for R5, it stays off. You "
		L"can turn it on again in Control Panel > Power Options.", small,
		left, y, width);
}


void
SetupWindow::_PaintAlert(Painter& painter)
{
	if (fAlert == ALERT_NONE)
		return;
	painter.Fill(0, 0, kPanelWidth, kTabHeight + kPanelHeight, kScrim, 0.25f);
	bool remove = fAlert == ALERT_REMOVE;
	float height = remove ? 196 : 168;
	float left = kAlertLeft;
	float top = kAlertTop;
	painter.Fill(left, top, left + kAlertWidth, top + height, kPanel);
	painter.Frame(left, top, left + kAlertWidth, top + height, kPanelBorder);
	uint32_t iconColor = fAlert == ALERT_INSTALL ? kAccent : kRed;
	const wchar_t* glyph = fAlert == ALERT_INSTALL ? L"i" : L"!";
	painter.Fill(left + 22, top + 20, left + 62, top + 60, iconColor);
	TextStyle icon(24, TEXT_HEAVY, 0xffffff, 0, DWRITE_TEXT_ALIGNMENT_CENTER);
	float iconHeight = Painter::TextHeight(glyph, icon, 40);
	painter.Text(glyph, icon, left + 22, top + 20 + (40 - iconHeight) / 2, 40);

	const wchar_t* title;
	std::wstring text;
	if (fAlert == ALERT_INSTALL) {
		title = L"Install R5 Operating System?";
		text = L"The Windows partition is made "
			+ gigabytes(fModel.r5MiB + kRecoveryMiB)
			+ L" smaller. Your files aren’t changed.";
	} else if (remove) {
		title = L"Uninstall R5 Operating System?";
		text = L"Everything stored in R5, such as your documents and settings "
			L"there, will be deleted. Windows and its files are not changed.";
	} else {
		title = L"Stop installing R5?";
		text = L"Setup finishes the current step and then undoes all "
			L"changes.";
	}
	float x = left + 22 + 40 + 16;
	float width = kAlertWidth - 22 - 40 - 16 - 22;
	TextStyle titleStyle(14.5f, TEXT_BOLD, kText);
	TextStyle textStyle(12.5f, TEXT_REGULAR, kListText, 1.5f);
	float y = top + 20;
	y += painter.Text(title, titleStyle, x, y, width) + 6;
	painter.Text(text.c_str(), textStyle, x, y, width);
}


void
SetupWindow::_PaintBody(Painter& painter)
{
	float top = _BodyTop();
	switch (fScreen) {
		case SCREEN_WELCOME:
			_PaintWelcome(painter, top);
			break;
		case SCREEN_CHECK:
			_PaintCheck(painter, top);
			break;
		case SCREEN_ROOM:
			_PaintRoom(painter, top);
			break;
		case SCREEN_ACCOUNT:
			_PaintAccount(painter, top);
			break;
		case SCREEN_OVERVIEW:
			_PaintOverview(painter, top);
			break;
		case SCREEN_INSTALLING:
			_PaintInstalling(painter, top);
			break;
		case SCREEN_FAILED:
			_PaintFailed(painter, top);
			break;
		case SCREEN_DONE:
			_PaintDone(painter, top);
			break;
		case SCREEN_NO_ENTRY:
			_PaintNoEntry(painter, top);
			break;
		case SCREEN_RESUME:
			_PaintResume(painter, top);
			break;
		case SCREEN_REMOVE:
			_PaintRemove(painter, top);
			break;
		default:
			break;
	}
}


void
SetupWindow::_Paint(HDC dc)
{
	RECT rect;
	GetClientRect(fWindow, &rect);
	Painter painter(dc, rect, fScale);
	if (!painter.InitCheck())
		return;
	_PaintFrame(painter);
	_PaintHead(painter);
	_PaintBody(painter);
	_PaintAlert(painter);
}


void
SetupWindow::_DrawControl(const DRAWITEMSTRUCT& item)
{
	const ScreenInfo& info = kScreens[fScreen];
	RECT rect = item.rcItem;
	Painter painter(item.hDC, rect, fScale);
	if (!painter.InitCheck())
		return;
	float width = (rect.right - rect.left) / fScale;
	float height = (rect.bottom - rect.top) / fScale;
	ControlKind kind = kind_of(item.CtlID, info);
	bool disabled = (item.itemState & ODS_DISABLED) != 0;
	bool pressed = (item.itemState & ODS_SELECTED) != 0;
	bool focus = (item.itemState & ODS_FOCUS) != 0;
	wchar_t text[96];
	GetWindowTextW(item.hwndItem, text, 96);

	// What lies under the control: the panel, a card, a field, the alert.
	uint32_t under = kPanel;
	if (item.CtlID == IDC_SHOW || item.CtlID == IDC_CHANGE_FILE
		|| item.CtlID == IDC_CHANGE_ROOM || item.CtlID == IDC_CHANGE_ACCOUNT
		|| item.CtlID == IDC_ROW_ACTION)
		under = kCard;
	if (fAlert != ALERT_NONE && item.CtlID < IDC_ALERT_CANCEL)
		under = mix(kScrim, kPanel, 0.25f);
	painter.Fill(0, 0, width, height, under);

	if (kind == KIND_LINK) {
		TextStyle style(item.CtlID == IDC_SHOW ? 11.5f : 12, TEXT_BOLD,
			item.CtlID == IDC_SHOW ? kSmallText : kLink, 0,
			DWRITE_TEXT_ALIGNMENT_TRAILING);
		float textHeight = Painter::TextHeight(text, style, width);
		painter.Text(text, style, 0, (height - textHeight) / 2, width - 2);
		if (focus)
			painter.Fill(0, height - 1, width, height, kAccent);
		return;
	}
	if (kind == KIND_TICK) {
		bool on = item.CtlID == IDC_BACKUP ? fModel.backup : fAlertTick;
		float box = 15;
		float boxTop = (height - box) / 2;
		if (focus) {
			painter.Fill(-2 + 2, boxTop - 2, box + 2 + 2, boxTop + box + 2,
				kAccent, 0.4f);
		}
		painter.Fill(2, boxTop, 2 + box, boxTop + box, on ? kAccent : kCard);
		painter.Frame(2, boxTop, 2 + box, boxTop + box,
			on ? kAccent : kTickBorder);
		if (on) {
			painter.Line(5.5f, boxTop + 7.5f, 8.5f, boxTop + 10.5f, 0xffffff,
				2);
			painter.Line(8.5f, boxTop + 10.5f, 14, boxTop + 4.5f, 0xffffff, 2);
		}
		TextStyle style(13, TEXT_BOLD, kText);
		float textHeight = Painter::TextHeight(text, style, width - 24);
		painter.Text(text, style, 24, (height - textHeight) / 2, width - 24);
		return;
	}

	float ring = 2;
	uint32_t face = kControl;
	uint32_t border = kControlBorder;
	uint32_t textColor = kText;
	if (kind == KIND_ACCENT || kind == KIND_RED) {
		face = kind == KIND_RED ? kRed : kAccent;
		border = kind == KIND_RED ? kRedBorder : kAccentBorder;
		textColor = 0xffffff;
	}
	if (item.CtlID == IDC_ALERT_OK && fAlert != ALERT_INSTALL) {
		face = kRed;
		border = kRedBorder;
		textColor = 0xffffff;
	}
	if (pressed)
		face = mix(face, 0x000000, 0.88f);
	if (disabled) {
		face = mix(face, under, 0.45f);
		border = mix(border, under, 0.45f);
		textColor = mix(textColor, under, 0.45f);
	}
	if (focus) {
		// The mockup's ring: the accent at 40 %.
		painter.Fill(0, 0, width, height, kAccent, 0.4f);
	}
	painter.Fill(ring, ring, width - ring, height - ring, face);
	painter.Frame(ring, ring, width - ring, height - ring, border);

	bool bold = kind == KIND_ACCENT || kind == KIND_RED
		|| item.CtlID == IDC_ALERT_OK;
	TextStyle style(kind == KIND_SMALL ? 12.5f : kButtonSize,
		bold ? TEXT_BOLD : TEXT_REGULAR, textColor, 0,
		DWRITE_TEXT_ALIGNMENT_CENTER);
	float textHeight = Painter::TextHeight(text, style, width);
	painter.Text(text, style, 0, (height - textHeight) / 2, width);
}


// #pragma mark - The slider


LRESULT CALLBACK
SetupWindow::_SliderProc(HWND slider, UINT message, WPARAM wParam,
	LPARAM lParam)
{
	SetupWindow* self = (SetupWindow*)GetWindowLongPtrW(slider,
		GWLP_USERDATA);
	if (message == WM_NCCREATE) {
		self = (SetupWindow*)((CREATESTRUCTW*)lParam)->lpCreateParams;
		SetWindowLongPtrW(slider, GWLP_USERDATA, (LONG_PTR)self);
	}
	if (self == NULL)
		return DefWindowProcW(slider, message, wParam, lParam);

	RECT bounds;
	GetClientRect(slider, &bounds);
	// The track runs between the knob's half widths inside an 8 pixel
	// margin on each side (the margin leaves room for the focus ring).
	float margin = 8 * self->fScale;
	float trackWidth = bounds.right - 2 * margin;
	auto valueAt = [&](int x) {
		double part = (x - margin) / trackWidth;
		part = std::max(0.0, std::min(1.0, part));
		int64_t least = self->fModel.neededMiB;
		int64_t most = self->fModel.mostMiB;
		int64_t mib = least + (int64_t)(part * (most - least));
		return (mib + kGiBInMiB / 2) / kGiBInMiB * kGiBInMiB;
	};

	switch (message) {
		case WM_GETDLGCODE:
			return DLGC_WANTARROWS;
		case WM_SETFOCUS:
		case WM_KILLFOCUS:
		case WM_ENABLE:
			InvalidateRect(slider, NULL, FALSE);
			return 0;
		case WM_LBUTTONDOWN:
			SetFocus(slider);
			SetCapture(slider);
			self->_SetRoom(valueAt((short)LOWORD(lParam)));
			InvalidateRect(slider, NULL, FALSE);
			return 0;
		case WM_MOUSEMOVE:
			if (GetCapture() == slider) {
				self->_SetRoom(valueAt((short)LOWORD(lParam)));
				InvalidateRect(slider, NULL, FALSE);
			}
			return 0;
		case WM_LBUTTONUP:
			ReleaseCapture();
			return 0;
		case WM_KEYDOWN:
		{
			int64_t mib = self->fModel.r5MiB;
			switch (wParam) {
				case VK_LEFT:
				case VK_DOWN:
					mib -= kGiBInMiB;
					break;
				case VK_RIGHT:
				case VK_UP:
					mib += kGiBInMiB;
					break;
				case VK_PRIOR:
					mib += 10 * kGiBInMiB;
					break;
				case VK_NEXT:
					mib -= 10 * kGiBInMiB;
					break;
				case VK_HOME:
					mib = 0;
					break;
				case VK_END:
					mib = self->fModel.mostMiB;
					break;
				default:
					return DefWindowProcW(slider, message, wParam, lParam);
			}
			self->_SetRoom(mib);
			InvalidateRect(slider, NULL, FALSE);
			return 0;
		}
		case WM_ERASEBKGND:
			return 1;
		case WM_PAINT:
		{
			PAINTSTRUCT paint;
			HDC dc = BeginPaint(slider, &paint);
			self->_PaintSlider(dc);
			EndPaint(slider, &paint);
			return 0;
		}
	}
	return DefWindowProcW(slider, message, wParam, lParam);
}


void
SetupWindow::_PaintSlider(HDC dc)
{
	HWND slider = GetDlgItem(fWindow, IDC_SLIDER);
	RECT bounds;
	GetClientRect(slider, &bounds);
	Painter painter(dc, bounds, fScale);
	if (!painter.InitCheck())
		return;
	float width = bounds.right / fScale;
	float margin = 8;
	float track = width - 2 * margin;
	painter.Fill(0, 0, width, 28, kPanel);
	painter.Fill(margin, 12, margin + track, 16, kTrack);
	int64_t least = fModel.neededMiB;
	int64_t span = std::max<int64_t>(1, fModel.mostMiB - least);
	float part = (float)(fModel.r5MiB - least) / span;
	part = std::max(0.0f, std::min(1.0f, part));
	float x = margin + track * part;
	painter.Fill(margin, 12, x, 16, kAccent);
	if (GetFocus() == slider)
		painter.Fill(x - 8, 2, x + 8, 26, kAccent, 0.4f);
	painter.Fill(x - 6, 4, x + 6, 24, kControl);
	painter.Frame(x - 6, 4, x + 6, 24, kKnobBorder);
}


// #pragma mark - Actions


bool
SetupWindow::_AccountValid() const
{
	std::wstring name = window_text(GetDlgItem(fWindow, IDC_NAME));
	std::string login = r5_utf8(window_text(GetDlgItem(fWindow, IDC_LOGIN)));
	std::string realName = r5_utf8(name);
	size_t first = realName.find_first_not_of(" \t");
	bool nameOk = first != std::string::npos
		&& r5_install_valid_real_name(realName.c_str());
	HWND password = GetDlgItem(fWindow, IDC_PASSWORD);
	HWND confirm = GetDlgItem(fWindow, IDC_CONFIRM);
	std::wstring a = window_text(password);
	std::wstring b = window_text(confirm);
	bool same = !a.empty() && a == b;
	if (!a.empty())
		SecureZeroMemory(&a[0], a.size() * sizeof(wchar_t));
	if (!b.empty())
		SecureZeroMemory(&b[0], b.size() * sizeof(wchar_t));
	return nameOk && r5_install_check_login_name(login.c_str()) == R5_LOGIN_OK
		&& same;
}


void
SetupWindow::_ReadAccount()
{
	std::wstring name = window_text(GetDlgItem(fWindow, IDC_NAME));
	size_t first = name.find_first_not_of(L" \t");
	size_t last = name.find_last_not_of(L" \t");
	fModel.realName = first == std::wstring::npos ? L""
		: name.substr(first, last - first + 1);
	fModel.login = window_text(GetDlgItem(fWindow, IDC_LOGIN));
	fModel.ClearPassword();
	fModel.password = window_text(GetDlgItem(fWindow, IDC_PASSWORD));
}


void
SetupWindow::_AccountChanged(int id)
{
	if (id == IDC_NAME && !fLoginEdited) {
		// The first word of the name as the username, until the person
		// types one (libr5admin's suggestion).
		std::string name = r5_utf8(window_text(GetDlgItem(fWindow,
			IDC_NAME)));
		char login[32];
		if (!r5_install_suggest_login_name(name.c_str(), login, sizeof(login)))
			login[0] = '\0';
		SetDlgItemTextA(fWindow, IDC_LOGIN, login);
		fLoginEdited = false;
	} else if (id == IDC_LOGIN) {
		std::string name = r5_utf8(window_text(GetDlgItem(fWindow,
			IDC_NAME)));
		char suggestion[32];
		if (!r5_install_suggest_login_name(name.c_str(), suggestion,
				sizeof(suggestion)))
			suggestion[0] = '\0';
		std::string login = r5_utf8(window_text(GetDlgItem(fWindow,
			IDC_LOGIN)));
		fLoginEdited = !login.empty() && login != suggestion;
	}
	InvalidateRect(fWindow, NULL, FALSE);
	_UpdateNext();
}


void
SetupWindow::_ChooseFile()
{
	wchar_t path[MAX_PATH] = L"";
	OPENFILENAMEW open = { sizeof(open) };
	open.hwndOwner = fWindow;
	open.lpstrFilter = L"R5 image (*.iso.xz, *.iso)\0*.iso.xz;*.iso\0";
	open.lpstrFile = path;
	open.nMaxFile = MAX_PATH;
	open.lpstrTitle = L"Choose the R5 image you already have";
	open.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
	if (!GetOpenFileNameW(&open))
		return;
	fModel.offlineFile = r5_utf8(path);
	_FileChanged();
}


/*!	The person chose their own file, or the download again. The download needs
	more free disk space than a file that is already there, so going back to it
	starts the checks again.
*/
void
SetupWindow::_FileChanged()
{
	if (!fModel.haveChecks || fModel.offlineFile.empty()) {
		fModel.haveChecks = false;
		ShowScreen(SCREEN_CHECK);
		return;
	}
	_Layout();
	InvalidateRect(fWindow, NULL, FALSE);
}


void
SetupWindow::_Log(const std::string& line)
{
	fLog.push_back(line);
}


void
SetupWindow::_SaveLog()
{
	wchar_t path[MAX_PATH] = L"R5 Setup log.txt";
	OPENFILENAMEW save = { sizeof(save) };
	save.hwndOwner = fWindow;
	save.lpstrFilter = L"Text\0*.txt\0";
	save.lpstrFile = path;
	save.nMaxFile = MAX_PATH;
	save.lpstrDefExt = L"txt";
	save.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
	if (!GetSaveFileNameW(&save))
		return;
	FILE* file = _wfopen(path, L"wb");
	if (file == NULL)
		return;
	// What R5 Setup did and the errors; never the password.
	for (const std::string& line : fLog)
		fprintf(file, "%s\r\n", line.c_str());
	fclose(file);
}


void
SetupWindow::_Restart()
{
	HANDLE token;
	if (OpenProcessToken(GetCurrentProcess(),
			TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
		TOKEN_PRIVILEGES privileges = {};
		privileges.PrivilegeCount = 1;
		privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
		LookupPrivilegeValueW(NULL, L"SeShutdownPrivilege",
			&privileges.Privileges[0].Luid);
		AdjustTokenPrivileges(token, FALSE, &privileges, 0, NULL, NULL);
		CloseHandle(token);
	}
	// BootNext is R5: the firmware starts R5 once.
	ExitWindowsEx(EWX_REBOOT, SHTDN_REASON_MAJOR_OPERATINGSYSTEM
		| SHTDN_REASON_MINOR_INSTALLATION | SHTDN_REASON_FLAG_PLANNED);
}


/*!	Starts \a task. One that writes also tells Windows why a shutdown has to
	wait, before anyone asks for one.
*/
bool
SetupWindow::_StartTask(FlowTask task)
{
	if (!fFlow->Start(task))
		return false;
	if (task != TASK_CHECK) {
		ShutdownBlockReasonCreate(fWindow, task == TASK_INSTALL
			? L"R5 is being installed. Wait until it is done."
			: L"R5 Setup is changing the disk. Wait until it is done.");
	}
	return true;
}


/*!	True while a task writes to the disk or puts it back. */
bool
SetupWindow::_Writing() const
{
	return fFlow != NULL && fFlow->Busy() && (fScreen == SCREEN_INSTALLING
		|| fScreen == SCREEN_RESUME || fScreen == SCREEN_REMOVE);
}


void
SetupWindow::_FlowEvent(FlowEvent* event)
{
	if (!event->step.empty())
		fFlowStep = event->step;
	if (!event->done) {
		if (event->task == TASK_INSTALL)
			fFraction = event->fraction;
		if (event->task == TASK_UNDO)
			fFraction = 1 - event->fraction;
		InvalidateRect(fWindow, NULL, FALSE);
		return;
	}
	fFlow->Joined();
	ShutdownBlockReasonDestroy(fWindow);
	if (!event->error.empty())
		_Log("Error: " + event->error);
	if (!event->detail.empty())
		_Log("Detail: " + event->detail);

	switch (event->task) {
		case TASK_CHECK:
			fChecking = false;
			fError = event->error;
			fDetail = event->detail;
			if (fModel.haveChecks) {
				// The size chosen before can be too much now.
				if (fModel.r5MiB > 0)
					_SetRoom(fModel.r5MiB);
				const CheckRow* bitlocker = fModel.Check("bitlocker");
				// Windows decrypts on its own; R5 Setup goes on when done.
				if (bitlocker != NULL && bitlocker->result == "wait")
					SetTimer(fWindow, kRecheckTimer, kRecheckDelay, NULL);
			}
			_Layout();
			break;

		case TASK_INSTALL:
			// "Stop installing R5?" has nothing to stop any more.
			ShowAlert(ALERT_NONE);
			// The download took disk space from Windows.
			fModel.haveChecks = false;
			if (event->status == 0 || event->status == 2) {
				fModel.ClearPassword();
				SetDlgItemTextW(fWindow, IDC_PASSWORD, L"");
				SetDlgItemTextW(fWindow, IDC_CONFIRM, L"");
				if (event->status == 0) {
					fCountdown = kRestartSeconds;
					SetTimer(fWindow, kCountdownTimer, 1000, NULL);
					ShowScreen(SCREEN_DONE);
				} else
					ShowScreen(SCREEN_NO_ENTRY);
				break;
			}
			// Failed or stopped: put everything back first.
			fError = event->status == 3 ? "You stopped the installation."
				: event->error;
			fDetail = event->detail;
			fUndoing = true;
			fFlowStep = L"Undoing changes";
			_StartTask(TASK_UNDO);
			_Layout();
			break;

		case TASK_UNDO:
			fUndoing = false;
			if (fScreen == SCREEN_RESUME) {
				if (event->status != 0) {
					fError = event->error;
					_Layout();
					break;
				}
				// Undo closes; Try again starts from the checks.
				if (fStopAsked) {
					fStopAsked = false;
					fModel.haveChecks = false;
					ShowScreen(SCREEN_WELCOME);
				} else
					DestroyWindow(fWindow);
				break;
			}
			{
				fUndoFailed = event->status != 0;
				std::string error = fError;
				std::string detail = fDetail;
				if (event->status != 0) {
					error += " " + event->error;
					detail = event->detail;
				}
				fStopAsked = false;
				ShowScreen(SCREEN_FAILED);
				fError = error;
				fDetail = detail;
				_Layout();
			}
			break;

		case TASK_REMOVE:
			if (event->status == 0)
				fRemoved = true;
			else
				fError = event->error;
			_Layout();
			break;
	}
	InvalidateRect(fWindow, NULL, TRUE);
}


void
SetupWindow::_Next()
{
	switch (fScreen) {
		case SCREEN_WELCOME:
			ShowScreen(SCREEN_CHECK);
			break;
		case SCREEN_CHECK:
			ShowScreen(SCREEN_ROOM);
			break;
		case SCREEN_ROOM:
			ShowScreen(SCREEN_ACCOUNT);
			break;
		case SCREEN_ACCOUNT:
			_ReadAccount();
			ShowScreen(SCREEN_OVERVIEW);
			break;
		case SCREEN_OVERVIEW:
			ShowAlert(ALERT_INSTALL);
			break;
		case SCREEN_FAILED:
			if (fUndoFailed) {
				// First what is still in the journal.
				ShowScreen(SCREEN_RESUME);
				break;
			}
			// Try again: the checks first, then the same choices.
			ShowScreen(SCREEN_CHECK);
			break;
		case SCREEN_DONE:
			_Restart();
			break;
		case SCREEN_NO_ENTRY:
			DestroyWindow(fWindow);
			break;
		case SCREEN_RESUME:
			// Undo, the default.
			fStopAsked = false;
			fFlowStep = L"Undoing changes";
			_StartTask(TASK_UNDO);
			_Layout();
			InvalidateRect(fWindow, NULL, FALSE);
			break;
		case SCREEN_REMOVE:
			if (fRemoved)
				DestroyWindow(fWindow);
			else
				ShowAlert(ALERT_REMOVE);
			break;
		default:
			break;
	}
}


void
SetupWindow::_Back()
{
	switch (fScreen) {
		case SCREEN_CHECK:
			ShowScreen(SCREEN_WELCOME);
			break;
		case SCREEN_ROOM:
			ShowScreen(SCREEN_CHECK);
			break;
		case SCREEN_ACCOUNT:
			ShowScreen(SCREEN_ROOM);
			break;
		case SCREEN_OVERVIEW:
			ShowScreen(SCREEN_ACCOUNT);
			break;
		case SCREEN_RESUME:
			// Try again: undo first, then from the start.
			fStopAsked = true;
			fFlowStep = L"Undoing changes";
			_StartTask(TASK_UNDO);
			_Layout();
			InvalidateRect(fWindow, NULL, FALSE);
			break;
		case SCREEN_REMOVE:
			DestroyWindow(fWindow);
			break;
		default:
			break;
	}
}


void
SetupWindow::_Left()
{
	switch (fScreen) {
		case SCREEN_INSTALLING:
			ShowAlert(ALERT_STOP);
			break;
		case SCREEN_FAILED:
			_SaveLog();
			break;
		case SCREEN_DONE:
			// Restart later: R5's entry is used at the next restart.
			KillTimer(fWindow, kCountdownTimer);
			DestroyWindow(fWindow);
			break;
		case SCREEN_NO_ENTRY:
			if (OpenClipboard(fWindow)) {
				EmptyClipboard();
				size_t bytes = (wcslen(kBcdedit) + 1) * sizeof(wchar_t);
				HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bytes);
				if (data != NULL) {
					memcpy(GlobalLock(data), kBcdedit, bytes);
					GlobalUnlock(data);
					if (SetClipboardData(CF_UNICODETEXT, data) == NULL)
						GlobalFree(data);
				}
				CloseClipboard();
			}
			break;
		default:
			PostMessageW(fWindow, WM_CLOSE, 0, 0);
			break;
	}
}


void
SetupWindow::_Command(int id, int code)
{
	switch (id) {
		case IDC_NAME:
		case IDC_LOGIN:
		case IDC_PASSWORD:
		case IDC_CONFIRM:
			if (code == EN_CHANGE)
				_AccountChanged(id);
			else if (code == EN_SETFOCUS || code == EN_KILLFOCUS) {
				fFocusField = code == EN_SETFOCUS ? id : 0;
				InvalidateRect(fWindow, NULL, FALSE);
			}
			return;
	}
	if (code != BN_CLICKED && id != IDOK && id != IDCANCEL)
		return;
	switch (id) {
		case IDC_LEFT:
			_Left();
			break;
		case IDCANCEL:
			if (fAlert != ALERT_NONE)
				ShowAlert(ALERT_NONE);
			else if (fScreen != SCREEN_INSTALLING)
				PostMessageW(fWindow, WM_CLOSE, 0, 0);
			break;
		case IDC_BACK:
			_Back();
			break;
		case IDC_NEXT:
		case IDOK:
			if (fAlert != ALERT_NONE) {
				// Enter in an alert is Cancel, its default button.
				ShowAlert(ALERT_NONE);
			} else if (IsWindowEnabled(GetDlgItem(fWindow, IDC_NEXT)))
				_Next();
			break;
		case IDC_ROW_ACTION:
			if (fModel.haveChecks)
				SetupFlow::TurnOffFastStartup();
			fModel.haveChecks = false;
			ShowScreen(SCREEN_CHECK);
			break;
		case IDC_SHOW:
			fShowPassword = !fShowPassword;
			SendDlgItemMessageW(fWindow, IDC_PASSWORD, EM_SETPASSWORDCHAR,
				fShowPassword ? 0 : 0x25cf, 0);
			InvalidateRect(GetDlgItem(fWindow, IDC_PASSWORD), NULL, TRUE);
			_Layout();
			break;
		case IDC_BACKUP:
			fModel.backup = !fModel.backup;
			_ShowTicks();
			InvalidateRect(GetDlgItem(fWindow, IDC_BACKUP), NULL, FALSE);
			_UpdateNext();
			break;
		case IDC_CHANGE_FILE:
			if (fModel.offlineFile.empty())
				_ChooseFile();
			else {
				fModel.offlineFile.clear();
				_FileChanged();
			}
			break;
		case IDC_CHANGE_ROOM:
			ShowScreen(SCREEN_ROOM);
			break;
		case IDC_CHANGE_ACCOUNT:
			ShowScreen(SCREEN_ACCOUNT);
			break;
		case IDC_ALERT_TICK:
			fAlertTick = !fAlertTick;
			_ShowTicks();
			InvalidateRect(GetDlgItem(fWindow, IDC_ALERT_TICK), NULL, FALSE);
			EnableWindow(GetDlgItem(fWindow, IDC_ALERT_OK), fAlertTick);
			break;
		case IDC_ALERT_CANCEL:
			ShowAlert(ALERT_NONE);
			break;
		case IDC_ALERT_OK:
		{
			SetupAlert alert = fAlert;
			ShowAlert(ALERT_NONE);
			if (alert == ALERT_INSTALL) {
				fFraction = 0;
				fFlowStep = L"Downloading R5";
				fInstallStart = GetTickCount64();
				fUndoFailed = false;
				fLog.clear();
				_Log("R5 Setup: install " + fModel.releaseTag);
				ShowScreen(SCREEN_INSTALLING);
				_StartTask(TASK_INSTALL);
			} else if (alert == ALERT_REMOVE) {
				fFlowStep = L"Uninstalling R5";
				_StartTask(TASK_REMOVE);
				_Layout();
			} else if (alert == ALERT_STOP) {
				// Too late when R5 is just installed: Done follows.
				if (fFlow->Cancel()) {
					fStopAsked = true;
					fFlowStep = L"Stopping";
					_UpdateNext();
				}
			}
			InvalidateRect(fWindow, NULL, TRUE);
			break;
		}
	}
}


bool
SetupWindow::Capture(std::vector<uint32_t>& pixels, int& width, int& height)
{
	RECT frame;
	GetWindowRect(fWindow, &frame);
	int windowWidth = frame.right - frame.left;
	int windowHeight = frame.bottom - frame.top;
	int reach = std::max(1, (int)lroundf(kShadowRadius * fScale)) * 3;

	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = windowWidth;
	info.bmiHeader.biHeight = -windowHeight;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void* bits = NULL;
	HDC screen = GetDC(NULL);
	HDC dc = CreateCompatibleDC(screen);
	HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL,
		0);
	ReleaseDC(NULL, screen);
	if (bitmap == NULL) {
		DeleteDC(dc);
		return false;
	}
	HGDIOBJ old = SelectObject(dc, bitmap);
	// PW_RENDERFULLCONTENT: the window and its controls as they are drawn.
	bool ok = PrintWindow(fWindow, dc, 2) != 0;

	width = fShadowWidth;
	height = fShadowHeight;
	pixels = fShadowPixels;
	HRGN region = CreateRectRgn(0, 0, 0, 0);
	GetWindowRgn(fWindow, region);
	const uint32_t* window = (const uint32_t*)bits;
	for (int y = 0; ok && y < windowHeight; y++) {
		for (int x = 0; x < windowWidth; x++) {
			if (!PtInRegion(region, x, y))
				continue;
			pixels[(y + reach) * width + x + reach]
				= window[y * windowWidth + x] | 0xff000000;
		}
	}
	DeleteObject(region);
	SelectObject(dc, old);
	DeleteObject(bitmap);
	DeleteDC(dc);
	return ok;
}


LRESULT CALLBACK
SetupWindow::_WindowProc(HWND window, UINT message, WPARAM wParam,
	LPARAM lParam)
{
	SetupWindow* self;
	if (message == WM_NCCREATE) {
		self = (SetupWindow*)((CREATESTRUCTW*)lParam)->lpCreateParams;
		self->fWindow = window;
		SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)self);
	} else
		self = (SetupWindow*)GetWindowLongPtrW(window, GWLP_USERDATA);
	if (self == NULL)
		return DefWindowProcW(window, message, wParam, lParam);
	if (message == WM_NCDESTROY) {
		self->fWindow = NULL;
		SetWindowLongPtrW(window, GWLP_USERDATA, 0);
		return DefWindowProcW(window, message, wParam, lParam);
	}
	return self->_Message(message, wParam, lParam);
}


LRESULT
SetupWindow::_Message(UINT message, WPARAM wParam, LPARAM lParam)
{
	switch (message) {
		case WM_NCCALCSIZE:
			// No title bar or border from Windows: all of it is ours.
			if (wParam)
				return 0;
			break;

		case WM_NCHITTEST:
		{
			POINT point = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			ScreenToClient(fWindow, &point);
			float x = point.x / fScale;
			float y = point.y / fScale;
			if (y < kTabHeight && x < fTabWidth) {
				// The close box is ours; the rest of the tab drags the
				// window, as in R5.
				if (x >= kTabPadLeft && x < kTabPadLeft + kTabCloseSize + 2)
					return HTCLIENT;
				return HTCAPTION;
			}
			return HTCLIENT;
		}

		case WM_NCLBUTTONDBLCLK:
			// R5 Setup cannot be maximized: a double-click does nothing.
			if (wParam == HTCAPTION)
				return 0;
			break;

		case WM_LBUTTONUP:
		{
			float x = (short)LOWORD(lParam) / fScale;
			float y = (short)HIWORD(lParam) / fScale;
			float closeTop = (kTabHeight - kTabCloseSize) / 2;
			if (x >= kTabPadLeft && x < kTabPadLeft + kTabCloseSize + 2
				&& y >= closeTop - 2 && y < closeTop + kTabCloseSize + 2)
				PostMessageW(fWindow, WM_CLOSE, 0, 0);
			return 0;
		}

		case WM_ACTIVATE:
			fActive = LOWORD(wParam) != WA_INACTIVE;
			InvalidateRect(fWindow, NULL, FALSE);
			break;

		case WM_WINDOWPOSCHANGED:
			_MoveShadow();
			break;

		case WM_SHOWWINDOW:
			if (fShadow != NULL)
				ShowWindow(fShadow, wParam ? SW_SHOWNOACTIVATE : SW_HIDE);
			break;

		case WM_SIZE:
			if (fShadow != NULL && IsWindowVisible(fWindow)) {
				ShowWindow(fShadow, wParam == SIZE_MINIMIZED
					? SW_HIDE : SW_SHOWNOACTIVATE);
			}
			break;

		case WM_DPICHANGED:
		{
			const RECT* suggested = (const RECT*)lParam;
			SetWindowPos(fWindow, NULL, suggested->left, suggested->top, 0, 0,
				SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
			_SetScale(HIWORD(wParam) / 96.0f);
			InvalidateRect(fWindow, NULL, TRUE);
			return 0;
		}

		case WM_ERASEBKGND:
			return 1;

		case WM_PAINT:
		{
			PAINTSTRUCT paint;
			HDC dc = BeginPaint(fWindow, &paint);
			_Paint(dc);
			EndPaint(fWindow, &paint);
			return 0;
		}

		case WM_CTLCOLOREDIT:
		{
			HDC dc = (HDC)wParam;
			SetBkColor(dc, RGB(0xff, 0xff, 0xff));
			SetTextColor(dc, RGB(0x14, 0x14, 0x14));
			return (LRESULT)fFieldBrush;
		}

		case WM_DRAWITEM:
			_DrawControl(*(const DRAWITEMSTRUCT*)lParam);
			return TRUE;

		case WM_NOTIFY:
		{
			const NMHDR* header = (const NMHDR*)lParam;
			if (header->code != NM_CUSTOMDRAW
				|| (header->idFrom != IDC_BACKUP
					&& header->idFrom != IDC_ALERT_TICK)) {
				break;
			}
			const NMCUSTOMDRAW* draw = (const NMCUSTOMDRAW*)lParam;
			if (draw->dwDrawStage != CDDS_PREPAINT)
				return CDRF_DODEFAULT;
			DRAWITEMSTRUCT item = {};
			item.CtlType = ODT_BUTTON;
			item.CtlID = (UINT)header->idFrom;
			item.hwndItem = header->hwndFrom;
			item.hDC = draw->hdc;
			GetClientRect(header->hwndFrom, &item.rcItem);
			if (GetFocus() == header->hwndFrom)
				item.itemState |= ODS_FOCUS;
			_DrawControl(item);
			return CDRF_SKIPDEFAULT;
		}

		case DM_GETDEFID:
		{
			// Enter presses the button that has the focus, as in Windows;
			// buttons we draw don't say themselves that they are one. In a
			// field, on a tick box or on the slider it is the default one.
			int focus = GetDlgCtrlID(GetFocus());
			switch (focus) {
				case IDC_LEFT:
				case IDC_BACK:
				case IDC_NEXT:
				case IDC_ROW_ACTION:
				case IDC_SHOW:
				case IDC_CHANGE_FILE:
				case IDC_CHANGE_ROOM:
				case IDC_CHANGE_ACCOUNT:
				case IDC_ALERT_CANCEL:
				case IDC_ALERT_OK:
					return MAKELONG(focus, DC_HASDEFID);
			}
			return MAKELONG(fAlert != ALERT_NONE ? IDC_ALERT_CANCEL : IDC_NEXT,
				DC_HASDEFID);
		}

		case WM_COMMAND:
			_Command(LOWORD(wParam), HIWORD(wParam));
			return 0;

		case WM_FLOW_EVENT:
		{
			FlowEvent* event = (FlowEvent*)lParam;
			_FlowEvent(event);
			delete event;
			return 0;
		}

		case WM_TIMER:
			if (wParam == kCountdownTimer) {
				if (--fCountdown <= 0) {
					KillTimer(fWindow, kCountdownTimer);
					_Restart();
				}
				InvalidateRect(fWindow, NULL, FALSE);
			} else if (wParam == kRecheckTimer) {
				KillTimer(fWindow, kRecheckTimer);
				if (fScreen == SCREEN_CHECK && !fFlow->Busy()) {
					fModel.haveChecks = false;
					ShowScreen(SCREEN_CHECK);
				}
			}
			return 0;

		case WM_CLOSE:
			// Never while R5 is written or put back.
			if (_Writing())
				return 0;
			fModel.ClearPassword();
			DestroyWindow(fWindow);
			return 0;

		case WM_QUERYENDSESSION:
			// Windows shows _StartTask()'s line and lets the person choose:
			// wait, or shut down anyway. The journal undoes the rest later.
			return !_Writing();

		case WM_DESTROY:
			PostQuitMessage(0);
			return 0;
	}
	return DefWindowProcW(fWindow, message, wParam, lParam);
}
