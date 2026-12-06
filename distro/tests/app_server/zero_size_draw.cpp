// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Draws into windows, views and bitmaps that are 0 or 1 pixel wide or
// high, and with masks that have no pixels of their own (6 Dec 2026, the
// follow-up of the Skia memory fix #4917). Each target gets the same set of
// drawing calls: full-size gradients in B_OP_COPY and B_OP_OVER, a thick
// ellipse, a pattern fill, bitmaps drawn plain, scaled and rotated, a
// bitmap through ClipToShape() and ClipToInverseShape(), a shape mask that
// lies outside the view (a mask without bits), and a layer with an opacity
// (BeginLayer(), drawn back through a mask without bits). Windows are then
// resized to 0 pixels and drawn again.
//
// PASS: app_server is the same team at the end and every window answered
// Sync() (no hang).
//
// Build (scripts/build-stability-tests.sh):
//   x86_64-unknown-haiku-g++ -o zero_size_draw zero_size_draw.cpp -lbe
// Run: ./zero_size_draw [rounds]

#include <Application.h>
#include <Bitmap.h>
#include <GradientLinear.h>
#include <GradientRadial.h>
#include <OS.h>
#include <Shape.h>
#include <View.h>
#include <Window.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static team_id
find_app_server()
{
	team_info info;
	int32 cookie = 0;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (strstr(info.args, "app_server") != NULL)
			return info.team;
	}
	return -1;
}


static BBitmap* sImage;


/*!	The set of drawing calls, inside \a view's bounds (which may be empty). */
static void
draw_all(BView* view)
{
	BRect bounds = view->Bounds();
	rgb_color red = { 220, 30, 30, 255 };
	rgb_color blue = { 30, 60, 220, 255 };
	rgb_color clear = { 0, 200, 0, 0 };

	// gradients: opaque, with an alpha stop, in COPY and OVER
	for (int mode = 0; mode < 2; mode++) {
		view->SetDrawingMode(mode == 0 ? B_OP_COPY : B_OP_OVER);
		BGradientLinear opaque(bounds.LeftTop(), bounds.RightBottom());
		opaque.AddColor(red, 0);
		opaque.AddColor(blue, 255);
		view->FillRect(bounds, opaque);
		BGradientLinear alpha(bounds.LeftTop(), bounds.RightTop());
		alpha.AddColor(red, 0);
		alpha.AddColor(clear, 255);
		view->FillRect(bounds, alpha);
		BGradientRadial radial(bounds.LeftTop(), 40);
		radial.AddColor(blue, 0);
		radial.AddColor(red, 255);
		view->FillEllipse(bounds, radial);
		view->FillRoundRect(bounds, 6, 6, alpha);
	}
	view->SetDrawingMode(B_OP_COPY);
	view->SetPenSize(9);
	view->SetHighColor(0, 120, 0);
	view->StrokeEllipse(bounds);
	view->SetPenSize(1);
	view->FillRect(bounds, B_MIXED_COLORS);

	// bitmaps: plain, scaled, rotated, over and alpha
	if (sImage != NULL) {
		view->DrawBitmap(sImage, bounds);
		view->DrawBitmap(sImage, BRect(0, 0, 0, 0));
		view->SetDrawingMode(B_OP_ALPHA);
		view->DrawBitmap(sImage, bounds.OffsetByCopy(1, 1));
		view->SetDrawingMode(B_OP_COPY);
		BAffineTransform rotate;
		rotate.RotateBy(0.5);
		view->SetTransform(rotate);
		view->DrawBitmap(sImage, bounds);
		view->SetTransform(BAffineTransform());
	}

	// masks: a shape inside, the inverse, and one entirely outside
	BShape inside;
	inside.MoveTo(BPoint(0, 0));
	inside.LineTo(BPoint(bounds.right, 0));
	inside.LineTo(BPoint(0, bounds.bottom));
	inside.Close();
	BShape outside;
	outside.MoveTo(BPoint(-500, -500));
	outside.LineTo(BPoint(-400, -500));
	outside.LineTo(BPoint(-400, -400));
	outside.Close();
	for (int mask = 0; mask < 3; mask++) {
		view->PushState();
		if (mask == 0)
			view->ClipToShape(&inside);
		else if (mask == 1)
			view->ClipToInverseShape(&inside);
		else
			view->ClipToShape(&outside);
		if (sImage != NULL)
			view->DrawBitmap(sImage, bounds);
		BGradientLinear gradient(bounds.LeftTop(), bounds.RightBottom());
		gradient.AddColor(red, 0);
		gradient.AddColor(blue, 255);
		view->FillRect(bounds, gradient);
		view->StrokeLine(bounds.LeftTop(), bounds.RightBottom());
		view->PopState();
	}

	// a layer with an opacity: drawn back through a mask without bits
	view->BeginLayer(128);
	view->SetHighColor(red);
	view->FillRect(bounds.InsetByCopy(-2, -2));
	if (sImage != NULL)
		view->DrawBitmap(sImage, bounds);
	view->EndLayer();
	view->Sync();
}


class DrawView : public BView {
public:
	DrawView(BRect frame)
		:
		BView(frame, "zero", B_FOLLOW_NONE, B_WILL_DRAW)
	{
	}

	void Draw(BRect)
	{
		draw_all(this);
	}
};


/*!	A window with \a frame (in Haiku's inclusive coordinates; right < left
	is a window 0 pixels wide), drawn, resized to 0 and drawn again.
*/
static bool
window_round(BRect frame, window_look look)
{
	BWindow* window = new BWindow(frame, "zero_size_draw", look,
		B_NORMAL_WINDOW_FEEL, B_NOT_ZOOMABLE | B_ASYNCHRONOUS_CONTROLS);
	window->SetSizeLimits(-1, 10000, -1, 10000);
	DrawView* view = new DrawView(window->Bounds());
	window->AddChild(view);
	// a view 0 pixels wide and one 0 pixels high inside it
	window->AddChild(new DrawView(BRect(2, 2, 1, 40)));
	window->AddChild(new DrawView(BRect(2, 2, 40, 1)));
	window->Show();
	bool ok = window->Lock();
	if (ok) {
		draw_all(view);
		window->ResizeTo(-1, frame.Height());
		draw_all(view);
		window->ResizeTo(frame.Width(), -1);
		draw_all(view);
		window->ResizeTo(0, 0);
		view->Invalidate();
		window->Sync();
		window->Quit();
	}
	return ok;
}


/*!	A bitmap that accepts views, of \a bounds; one that cannot be made
	(InitCheck()) is skipped. It is then drawn into \a into.
*/
static void
bitmap_round(BRect bounds, BView* into)
{
	BBitmap* bitmap = new BBitmap(bounds, B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	if (bitmap->InitCheck() == B_OK && bitmap->IsValid()) {
		BView* view = new BView(bitmap->Bounds(), "bitmap view", B_FOLLOW_NONE,
			0);
		bitmap->AddChild(view);
		if (bitmap->Lock()) {
			draw_all(view);
			bitmap->Unlock();
		}
		if (into != NULL && into->LockLooper()) {
			into->DrawBitmap(bitmap, BRect(0, 0, 30, 30));
			into->Sync();
			into->UnlockLooper();
		}
	}
	delete bitmap;
}


int
main(int argc, char** argv)
{
	int rounds = argc > 1 ? atoi(argv[1]) : 10;
	BApplication app("application/x-vnd.R5-zero-size-draw");

	team_id appServer = find_app_server();
	if (appServer < 0) {
		printf("FAIL zero_size_draw: app_server not found\n");
		return 1;
	}

	sImage = new BBitmap(BRect(0, 0, 15, 15), B_RGBA32);
	uint32* bits = (uint32*)sImage->Bits();
	for (int32 i = 0; i < 16 * 16; i++)
		bits[i] = (i % 3 == 0) ? 0x80ff0000 : 0xff00a0ff;

	// a normal window to draw the bitmaps into
	BWindow* host = new BWindow(BRect(600, 100, 799, 299), "zero_size_draw host",
		B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, 0);
	DrawView* hostView = new DrawView(host->Bounds());
	host->AddChild(hostView);
	host->Show();

	int hung = 0;
	for (int round = 0; round < rounds; round++) {
		static const BRect kFrames[] = {
			BRect(100, 100, 99, 300),	// 0 pixels wide
			BRect(100, 100, 300, 99),	// 0 pixels high
			BRect(100, 100, 99, 99),	// neither
			BRect(100, 100, 100, 300),	// 1 pixel wide
			BRect(100, 100, 300, 100),	// 1 pixel high
		};
		for (const BRect& frame : kFrames) {
			if (!window_round(frame, B_NO_BORDER_WINDOW_LOOK))
				hung++;
			if (!window_round(frame, B_TITLED_WINDOW_LOOK))
				hung++;
		}
		static const BRect kBitmaps[] = {
			BRect(0, 0, 0, 0),			// 1 by 1
			BRect(0, 0, 0, 99),			// 1 wide
			BRect(0, 0, 99, 0),			// 1 high
			BRect(0, 0, -1, -1),		// 0 by 0: refused by BBitmap
			BRect(0, 0, 99999, 99999),	// too large: no memory
		};
		for (const BRect& bounds : kBitmaps)
			bitmap_round(bounds, hostView);
		if (host->Lock()) {
			draw_all(hostView);
			host->Unlock();
		}
		team_info info;
		if (get_team_info(appServer, &info) != B_OK)
			break;
		printf("zero_size_draw: round %d done\n", round + 1);
		fflush(stdout);
	}
	if (host->Lock())
		host->Quit();

	team_id appServerNow = find_app_server();
	bool pass = appServerNow == appServer && hung == 0;
	printf("%s zero_size_draw: %d rounds, hung %d, app_server %" B_PRId32
		" -> %" B_PRId32 "\n", pass ? "PASS" : "FAIL", rounds, hung, appServer,
		appServerNow);
	fflush(stdout);
	return pass ? 0 : 1;
}
