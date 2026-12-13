// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// A red B_RGB32 bitmap drawn scaled with B_FILTER_BITMAP_BILINEAR must stay
// red (GitHub #4787: the SSE2 bilinear loop of app_server's Painter read 0
// for the red channel). A 4 x 4 bitmap of pure red is drawn 8 times larger,
// with and without bilinear filtering, in B_OP_COPY, B_OP_OVER and
// B_OP_ALPHA:
//   - into an offscreen B_RGB32 bitmap (read back from its bits), and
//   - into a window on screen (read back with BScreen::GetBitmap()).
// Every case prints the pixel in the middle as r g b.
//
// PASS: every pixel is red (r >= 240, g and b <= 15). Which app_server path
// drew the window is in the syslog: "gpu draw on ..." (Skia) or
// "gpu draw off: ..." (Painter).
//
// Build (scripts/build-stability-tests.sh):
//   x86_64-unknown-haiku-g++ -o bilinear_red_test bilinear_red_test.cpp -lbe
// Run: ./bilinear_red_test

#include <Application.h>
#include <Bitmap.h>
#include <Screen.h>
#include <View.h>
#include <Window.h>

#include <stdio.h>
#include <string.h>


static const int32 kSourceSide = 4;
static const int32 kScale = 8;
static const int32 kTargetSide = kSourceSide * kScale;


struct Case {
	const char*		name;
	drawing_mode	mode;
	uint32			options;
};


static const Case kCases[] = {
	{ "copy, nearest", B_OP_COPY, 0 },
	{ "copy, bilinear", B_OP_COPY, B_FILTER_BITMAP_BILINEAR },
	{ "over, nearest", B_OP_OVER, 0 },
	{ "over, bilinear", B_OP_OVER, B_FILTER_BITMAP_BILINEAR },
	{ "alpha, nearest", B_OP_ALPHA, 0 },
	{ "alpha, bilinear", B_OP_ALPHA, B_FILTER_BITMAP_BILINEAR },
};
static const int32 kCaseCount = sizeof(kCases) / sizeof(kCases[0]);


static BBitmap*
make_red_bitmap()
{
	BBitmap* bitmap = new BBitmap(BRect(0, 0, kSourceSide - 1,
		kSourceSide - 1), B_RGB32);
	if (bitmap->InitCheck() != B_OK)
		return bitmap;
	for (int32 y = 0; y < kSourceSide; y++) {
		uint8* row = (uint8*)bitmap->Bits() + y * bitmap->BytesPerRow();
		for (int32 x = 0; x < kSourceSide; x++) {
			// B_RGB32 in memory: blue, green, red, unused
			row[x * 4 + 0] = 0;
			row[x * 4 + 1] = 0;
			row[x * 4 + 2] = 255;
			row[x * 4 + 3] = 255;
		}
	}
	return bitmap;
}


static void
draw_case(BView* view, const BBitmap* red, const Case& testCase, BPoint at)
{
	view->SetDrawingMode(B_OP_COPY);
	view->SetHighColor(255, 255, 255);
	view->FillRect(BRect(at.x, at.y, at.x + kTargetSide - 1,
		at.y + kTargetSide - 1));
	view->SetDrawingMode(testCase.mode);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->DrawBitmap(red, red->Bounds(), BRect(at.x, at.y,
		at.x + kTargetSide - 1, at.y + kTargetSide - 1), testCase.options);
	view->SetDrawingMode(B_OP_COPY);
}


static bool
check_pixel(const char* where, const char* name, const BBitmap* bitmap,
	int32 x, int32 y)
{
	const uint8* pixel = (const uint8*)bitmap->Bits()
		+ y * bitmap->BytesPerRow() + x * 4;
	uint8 b = pixel[0];
	uint8 g = pixel[1];
	uint8 r = pixel[2];
	bool red = r >= 240 && g <= 15 && b <= 15;
	printf("%-9s %-16s %3u %3u %3u  %s\n", where, name, r, g, b,
		red ? "ok" : "NOT RED");
	return red;
}


static int32
test_offscreen(const BBitmap* red)
{
	BBitmap target(BRect(0, 0, kTargetSide * kCaseCount - 1,
		kTargetSide - 1), B_RGB32, true);
	if (target.InitCheck() != B_OK) {
		printf("offscreen: no bitmap\n");
		return 1;
	}
	BView* view = new BView(target.Bounds(), "target", B_FOLLOW_NONE,
		B_WILL_DRAW);
	target.AddChild(view);
	target.Lock();
	for (int32 i = 0; i < kCaseCount; i++)
		draw_case(view, red, kCases[i], BPoint(i * kTargetSide, 0));
	view->Sync();
	target.Unlock();

	int32 failures = 0;
	for (int32 i = 0; i < kCaseCount; i++) {
		if (!check_pixel("offscreen", kCases[i].name, &target,
				i * kTargetSide + kTargetSide / 2, kTargetSide / 2))
			failures++;
	}
	return failures;
}


class TestView : public BView {
public:
	TestView(BRect frame, const BBitmap* red)
		:
		BView(frame, "test", B_FOLLOW_ALL, B_WILL_DRAW),
		fRed(red)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual void Draw(BRect updateRect)
	{
		for (int32 i = 0; i < kCaseCount; i++)
			draw_case(this, fRed, kCases[i], BPoint(i * kTargetSide, 0));
	}

private:
	const BBitmap*	fRed;
};


static int32
test_window(const BBitmap* red)
{
	BRect frame(100, 100, 100 + kTargetSide * kCaseCount - 1,
		100 + kTargetSide - 1);
	BWindow* window = new BWindow(frame, "bilinear_red_test",
		B_NO_BORDER_WINDOW_LOOK, B_FLOATING_ALL_WINDOW_FEEL,
		B_NOT_MOVABLE | B_NOT_RESIZABLE | B_AVOID_FOCUS);
	window->AddChild(new TestView(window->Bounds(), red));
	window->Show();
	// let app_server draw and show the window (and a compositor frame)
	snooze(1500000);
	if (window->Lock()) {
		window->ChildAt(0)->Invalidate();
		window->ChildAt(0)->Sync();
		window->Unlock();
	}
	snooze(1000000);

	int32 failures = 0;
	BBitmap* screen = NULL;
	BRect area = frame;
	if (BScreen().GetBitmap(&screen, false, &area) != B_OK || screen == NULL
		|| (screen->ColorSpace() != B_RGB32
			&& screen->ColorSpace() != B_RGBA32)) {
		printf("window: no screen picture\n");
		failures = 1;
	} else {
		for (int32 i = 0; i < kCaseCount; i++) {
			if (!check_pixel("window", kCases[i].name, screen,
					i * kTargetSide + kTargetSide / 2, kTargetSide / 2))
				failures++;
		}
	}
	delete screen;

	if (window->Lock())
		window->Quit();
	return failures;
}


int
main()
{
	BApplication app("application/x-vnd.R5-bilinear-red-test");

	BBitmap* red = make_red_bitmap();
	if (red->InitCheck() != B_OK) {
		printf("FAIL: no source bitmap\n");
		delete red;
		return 1;
	}

	int32 failures = test_offscreen(red);
	failures += test_window(red);
	delete red;

	printf("%s: %d case(s) not red\n", failures == 0 ? "PASS" : "FAIL",
		(int)failures);
	return failures == 0 ? 0 : 1;
}
