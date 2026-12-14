/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "SetupWindow.h"

#include "Painter.h"
#include "Resources.h"
#include "Theme.h"

#include <dwmapi.h>

#include <math.h>
#include <string.h>

#include <algorithm>


using namespace theme;


static const wchar_t* kWindowClass = L"R5SetupWindow";
static const wchar_t* kShadowClass = L"R5SetupShadow";
static const wchar_t* kTabTitle = L"R5 Operating System";

enum {
	IDC_LEFT	= 10,
	IDC_BACK	= 11,
	IDC_NEXT	= 12
};

// Windows 11's corner preference (dwmapi.h of older SDKs lacks them).
static const DWORD kCornerPreference = 33;		// DWMWA_WINDOW_CORNER_PREFERENCE
static const DWORD kDoNotRound = 1;				// DWMWCP_DONOTROUND

// The tab when the window is not active: Haiku's inactive tab colour
// (B_WINDOW_INACTIVE_TAB_COLOR, 232, 232, 232), as R5Decorator takes it.
static const uint32_t kInactiveTab = 0xe8e8e8;
static const uint32_t kInactiveTabBorder = 0x8c8c8c;
static const uint32_t kInactiveTabClose = 0xf4f4f4;
static const uint32_t kInactiveTabText = 0x505050;


struct ScreenInfo {
	const wchar_t*	title;
	int				step;		// -1 without the steps line
	const wchar_t*	left;		// NULL: none
	const wchar_t*	back;		// NULL: none
	const wchar_t*	next;
	bool			nextOff;
	bool			red;
};


// The mockup's screens, their titles and buttons.
static const ScreenInfo kScreens[SCREEN_COUNT] = {
	{ L"Install R5 next to Windows", -1, L"Cancel", NULL, L"Next",
		false, false },
	{ L"Check your PC", 0, L"Cancel", L"Back", L"Next", false, false },
	{ L"Choose how much room R5 gets", 1, L"Cancel", L"Back", L"Next",
		false, false },
	{ L"Create your account", 2, L"Cancel", L"Back", L"Next", false, false },
	{ L"Check and install", 3, L"Cancel", L"Back", L"Install", false,
		false },
	{ L"Installing R5 Operating System", 4, L"Stop", NULL, L"Next", true,
		false },
	{ L"R5 couldn’t be installed", 4, L"Save log", NULL, L"Try again",
		false, false },
	{ L"R5 Operating System is installed", 5, L"Restart later", NULL,
		L"Restart now", false, false },
	{ L"R5 Operating System is installed", 5, L"Copy", NULL, L"Close", false,
		false },
	{ L"R5 Setup didn’t finish", -1, NULL, L"Try again", L"Undo", false,
		false },
	{ L"Remove R5 Operating System", -1, NULL, L"Cancel", L"Remove…",
		false, true }
};

static const wchar_t* kSteps[] = { L"Check", L"Room", L"Account",
	L"Install" };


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


SetupWindow::SetupWindow()
	:
	fWindow(NULL),
	fShadow(NULL),
	fLeft(NULL),
	fBack(NULL),
	fNext(NULL),
	fScreen(SCREEN_WELCOME),
	fScale(1),
	fTabWidth(0),
	fActive(true),
	fShadowWidth(0),
	fShadowHeight(0)
{
}


SetupWindow::~SetupWindow()
{
	if (fWindow != NULL)
		DestroyWindow(fWindow);
	if (fShadow != NULL)
		DestroyWindow(fShadow);
}


float
SetupWindow::_Px(float dip) const
{
	return roundf(dip * fScale);
}


bool
SetupWindow::Create(SetupScreen screen)
{
	HINSTANCE instance = GetModuleHandleW(NULL);
	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.lpfnWndProc = _WindowProc;
	windowClass.hInstance = instance;
	windowClass.hCursor = LoadCursorW(NULL, IDC_ARROW);
	windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_R5SETUP));
	windowClass.lpszClassName = kWindowClass;
	RegisterClassExW(&windowClass);

	WNDCLASSEXW shadowClass = {};
	shadowClass.cbSize = sizeof(shadowClass);
	shadowClass.lpfnWndProc = DefWindowProcW;
	shadowClass.hInstance = instance;
	shadowClass.lpszClassName = kShadowClass;
	RegisterClassExW(&shadowClass);

	fScreen = screen;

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

	DwmSetWindowAttribute(fWindow, kCornerPreference, &kDoNotRound,
		sizeof(kDoNotRound));

	DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW;
	fLeft = CreateWindowExW(0, L"BUTTON", L"", style, 0, 0, 1, 1, fWindow,
		(HMENU)(INT_PTR)IDC_LEFT, instance, NULL);
	fBack = CreateWindowExW(0, L"BUTTON", L"", style, 0, 0, 1, 1, fWindow,
		(HMENU)(INT_PTR)IDC_BACK, instance, NULL);
	fNext = CreateWindowExW(0, L"BUTTON", L"", style, 0, 0, 1, 1, fWindow,
		(HMENU)(INT_PTR)IDC_NEXT, instance, NULL);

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


void
SetupWindow::_SetScale(float scale)
{
	fScale = scale;
	fTabWidth = ceilf(kTabPadLeft + kTabCloseSize + kTabGap
		+ Painter::TextWidth(kTabTitle,
			TextStyle(kTabFontSize, TEXT_BOLD, kText))
		+ kTabPadRight);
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


void
SetupWindow::_Layout()
{
	const ScreenInfo& info = kScreens[fScreen];
	// Each control is its face plus a 2 pixel focus ring around it.
	float ring = 2;
	float top = kTabHeight + kPanelHeight - kFootBottom - kButtonHeight;

	struct {
		HWND			control;
		const wchar_t*	text;
	} buttons[] = {
		{ fLeft, info.left },
		{ fBack, info.back },
		{ fNext, info.next }
	};
	float right = kPanelWidth - kPad;
	for (int i = 2; i >= 0; i--) {
		HWND control = buttons[i].control;
		if (buttons[i].text == NULL) {
			ShowWindow(control, SW_HIDE);
			continue;
		}
		SetWindowTextW(control, buttons[i].text);
		float width = Painter::TextWidth(buttons[i].text,
			TextStyle(kButtonSize, i == 2 ? TEXT_BOLD : TEXT_REGULAR, kText))
			+ 2 * kButtonPad;
		float left = i == 0 ? kPad : right - width;
		if (i != 0)
			right = left - kButtonGap;
		int x = (int)_Px(left - ring);
		int y = (int)_Px(top - ring);
		SetWindowPos(control, NULL, x, y,
			(int)_Px(left + width + ring) - x,
			(int)_Px(top + kButtonHeight + ring) - y,
			SWP_NOZORDER | SWP_NOACTIVATE);
		ShowWindow(control, SW_SHOW);
		InvalidateRect(control, NULL, TRUE);
	}
	EnableWindow(fNext, !info.nextOff);
}


void
SetupWindow::ShowScreen(SetupScreen screen)
{
	fScreen = screen;
	_Layout();
	InvalidateRect(fWindow, NULL, TRUE);
}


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

	TextStyle kicker(kKickerSize, TEXT_REGULAR, kSubText);
	TextStyle title(kTitleSize, TEXT_HEAVY, kText);
	float left = kPad + kPebble + kHeadGap;
	float width = kPanelWidth - kPad - left;
	float kickerHeight = Painter::TextHeight(L"R5 Operating System", kicker,
		width);
	float titleHeight = Painter::TextHeight(info.title, title, width);
	float y = top + (kPebble - kickerHeight - 2 - titleHeight) / 2;
	painter.Text(L"R5 Operating System", kicker, left, y, width);
	painter.Text(info.title, title, left, y + kickerHeight + 2, width);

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
	y += painter.Text(L"R5 Setup makes room on this PC and installs R5 next "
		L"to Windows. Windows and its files stay as they are.", text, left, y,
		kTextWidth) + kBodyGap;
	y += painter.Text(L"Each time the PC starts, you choose R5 or Windows. "
		L"Windows starts by itself after 10 seconds.", text, left, y,
		kTextWidth) + kBodyGap;

	// The card: what changes on this PC.
	static const wchar_t* kChanges[] = {
		L"Windows gets smaller, so R5 has its own space on the disk.",
		L"R5 adds its start menu. Windows stays in it.",
		L"Fast Startup is turned off.",
		L"You can remove R5 later in Settings > Apps > Installed apps."
	};
	TextStyle heading(13, TEXT_BOLD, kText);
	TextStyle item(12.5f, TEXT_REGULAR, kListText, 1.7f);
	float inner = width - 28;
	float height = 12 + Painter::TextHeight(L"What changes on this PC",
		heading, inner) + 6;
	for (const wchar_t* change : kChanges)
		height += Painter::TextHeight(change, item, inner - 18);
	height += 12;
	painter.Fill(left, y, left + width, y + height, kCard);
	painter.Frame(left, y, left + width, y + height, kCardBorder);
	float cy = y + 12;
	cy += painter.Text(L"What changes on this PC", heading, left + 14, cy,
		inner) + 6;
	for (const wchar_t* change : kChanges) {
		painter.Text(L"•", item, left + 14 + 5, cy, 12);
		cy += painter.Text(change, item, left + 14 + 18, cy, inner - 18);
	}
	y += height + kBodyGap;

	TextStyle small(kSmallSize, TEXT_REGULAR, kSmallText, kSmallLine);
	painter.Text(L"You need about 30 minutes, an internet connection and the "
		L"charger.", small, left, y, width);
}


void
SetupWindow::_PaintBody(Painter& painter)
{
	// Under the head and the steps line, which keeps its place when it is
	// not shown.
	float top = kTabHeight + kHeadTop + kPebble + 8
		+ Painter::TextHeight(L"1", TextStyle(kStepsSize, TEXT_REGULAR, 0),
			100) + kStepsBottom + kBodyTop;
	switch (fScreen) {
		case SCREEN_WELCOME:
			_PaintWelcome(painter, top);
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
}


void
SetupWindow::_DrawButton(const DRAWITEMSTRUCT& item)
{
	const ScreenInfo& info = kScreens[fScreen];
	RECT rect = item.rcItem;
	Painter painter(item.hDC, rect, fScale);
	if (!painter.InitCheck())
		return;
	float width = (rect.right - rect.left) / fScale;
	float height = (rect.bottom - rect.top) / fScale;
	float ring = 2;
	bool next = item.CtlID == IDC_NEXT;
	bool disabled = (item.itemState & ODS_DISABLED) != 0;
	bool pressed = (item.itemState & ODS_SELECTED) != 0;
	bool focus = (item.itemState & ODS_FOCUS) != 0;

	uint32_t face = kControl;
	uint32_t border = kControlBorder;
	uint32_t textColor = kText;
	if (next) {
		face = info.red ? kRed : kAccent;
		border = info.red ? kRedBorder : kAccentBorder;
		textColor = 0xffffff;
	}
	if (pressed) {
		face = mix(face, 0x000000, 0.88f);
	}
	if (disabled) {
		face = mix(face, kPanel, 0.45f);
		border = mix(border, kPanel, 0.45f);
		textColor = mix(textColor, kPanel, 0.45f);
	}

	painter.Fill(0, 0, width, height, kPanel);
	if (focus) {
		// The mockup's ring: the accent at 40 %.
		painter.Fill(0, 0, width, height, kAccent, 0.4f);
	}
	painter.Fill(ring, ring, width - ring, height - ring, face);
	painter.Frame(ring, ring, width - ring, height - ring, border);

	wchar_t text[64];
	GetWindowTextW(item.hwndItem, text, 64);
	TextStyle style(kButtonSize, next ? TEXT_BOLD : TEXT_REGULAR, textColor,
		0, DWRITE_TEXT_ALIGNMENT_CENTER);
	float textHeight = Painter::TextHeight(text, style, width);
	painter.Text(text, style, 0, (height - textHeight) / 2, width);
}


void
SetupWindow::_Command(int id)
{
	switch (id) {
		case IDC_LEFT:
		case IDCANCEL:
			PostMessageW(fWindow, WM_CLOSE, 0, 0);
			break;
		case IDC_BACK:
			if (fScreen > SCREEN_WELCOME)
				ShowScreen((SetupScreen)(fScreen - 1));
			break;
		case IDC_NEXT:
		case IDOK:
			if (fScreen + 1 < SCREEN_COUNT && IsWindowEnabled(fNext))
				ShowScreen((SetupScreen)(fScreen + 1));
			break;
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

		case WM_DRAWITEM:
			_DrawButton(*(const DRAWITEMSTRUCT*)lParam);
			return TRUE;

		case DM_GETDEFID:
			return MAKELONG(IDC_NEXT, DC_HASDEFID);

		case WM_COMMAND:
			_Command(LOWORD(wParam));
			return 0;

		case WM_CLOSE:
			DestroyWindow(fWindow);
			return 0;

		case WM_DESTROY:
			PostQuitMessage(0);
			return 0;
	}
	return DefWindowProcW(fWindow, message, wParam, lParam);
}
