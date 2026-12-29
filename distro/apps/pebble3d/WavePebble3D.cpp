/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * WavePebble 3D: glass R5 pebbles drifting in a dark space; drag one to
 * throw it, click empty space to add one, R starts over, Space adds one.
 * Design: docs/design/PEBBLE-3D.md. The window thread only collects input;
 * a render thread runs the physics and draws as fast as it can.
 */


#include <Application.h>
#include <Autolock.h>
#include <InterfaceDefs.h>
#include <Locker.h>
#include <OS.h>
#include <View.h>
#include <Window.h>

#include <algorithm>
#include <atomic>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "Counter.h"
#include "Math3D.h"
#include "Renderer.h"
#include "World.h"


static const char* kSignature = "application/x-vnd.R5-WavePebble3D";

// The camera and the box, as in the mockup.
static const float kFieldOfView = 32.0f * (float)M_PI / 180.0f;
static const float kDistance = 14.0f;
static const float kDepth = 1.4f;		// half depth of the box
static const float kTilt = 0.22f;
static const float kClickMove = 5.0f;	// units
static const bigtime_t kClickPebble = 300000;
static const bigtime_t kClickSpace = 400000;


struct InputEvent {
	enum Kind {
		kDown,
		kMove,
		kUp,
		kStartOver,
		kAddPebble
	};

	Kind		kind;
	float		x;
	float		y;
	float		shareX;
	float		shareY;
		// the same place, 0 to 1 over the view: the pointer counts in units
		// and the picture in pixels (docs/design/SCALING.md)
	bigtime_t	when;
};


class InputQueue {
public:
	void Push(InputEvent::Kind kind, BPoint where = BPoint(0, 0),
		BRect view = BRect(0, 0, 0, 0))
	{
		InputEvent event = {kind, where.x, where.y,
			(where.x + 0.5f) / (view.Width() + 1),
			(where.y + 0.5f) / (view.Height() + 1), system_time()};
		BAutolock locker(fLock);
		// Only the newest of a row of moves counts.
		if (kind == InputEvent::kMove && !fEvents.empty()
			&& fEvents.back().kind == InputEvent::kMove)
			fEvents.back() = event;
		else
			fEvents.push_back(event);
	}

	void Take(std::vector<InputEvent>& events)
	{
		events.clear();
		BAutolock locker(fLock);
		events.swap(fEvents);
	}

private:
	BLocker						fLock;
	std::vector<InputEvent>		fEvents;
};


class PebbleView : public BView {
public:
	PebbleView(BRect frame, InputQueue& queue, std::atomic<uint32>& resized,
		std::atomic<float>& height)
		:
		BView(frame, "pebbles", B_FOLLOW_ALL,
			B_WILL_DRAW | B_FRAME_EVENTS | B_TOUCH_DRAGS),
		fQueue(queue),
		fResized(resized),
		fHeight(height),
		fPressed(false)
	{
		fHeight = frame.Height() + 1;
	}

	virtual void AttachedToWindow()
	{
		MakeFocus(true);
	}

	virtual void MouseDown(BPoint where)
	{
		// Keep the drag when the pointer leaves the window; only the newest
		// position counts. A finger on a touch screen comes as the same
		// messages, so it works the same way.
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY);
		fPressed = true;
		fQueue.Push(InputEvent::kDown, where, Bounds());
	}

	virtual void MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
	{
		if (fPressed)
			fQueue.Push(InputEvent::kMove, where, Bounds());
		else
			BView::MouseMoved(where, transit, dragMessage);
	}

	virtual void MouseUp(BPoint where)
	{
		if (!fPressed)
			return;
		fPressed = false;
		fQueue.Push(InputEvent::kUp, where, Bounds());
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && (bytes[0] == 'r' || bytes[0] == 'R'))
			fQueue.Push(InputEvent::kStartOver);
		else if (numBytes == 1 && bytes[0] == B_SPACE)
			fQueue.Push(InputEvent::kAddPebble);
		else
			BView::KeyDown(bytes, numBytes);
	}

	virtual void FrameResized(float width, float height)
	{
		fHeight = height + 1;
		fResized++;
		BView::FrameResized(width, height);
	}

private:
	InputQueue&				fQueue;
	std::atomic<uint32>&	fResized;
	std::atomic<float>&		fHeight;
	bool					fPressed;
};


class PebbleWindow : public BWindow {
public:
	PebbleWindow()
		:
		BWindow(BRect(100, 80, 100 + 799, 80 + 599), "WavePebble 3D",
			B_TITLED_WINDOW, B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS),
		fStop(false),
		fFinished(false),
		fMinimized(false),
		fResized(0),
		fHeight(0)
	{
		SetSizeLimits(320, 4096, 240, 4096);
		fView = new PebbleView(Bounds(), fQueue, fResized, fHeight);
		AddChild(fView);
	}

	// Closing waits for the render thread, which lets go of the window
	// surface first (as VulkanTeapot does).
	virtual bool QuitRequested()
	{
		fStop = true;
		return fFinished;
	}

	virtual void Minimize(bool minimize)
	{
		fMinimized = minimize;
		BWindow::Minimize(minimize);
	}

	BView*					View() { return fView; }
	InputQueue&				Queue() { return fQueue; }

	std::atomic<bool>		fStop;
	std::atomic<bool>		fFinished;
	std::atomic<bool>		fMinimized;
	std::atomic<uint32>		fResized;
	std::atomic<float>		fHeight;
		// of the view, in units

private:
	InputQueue				fQueue;
	PebbleView*				fView;
};


struct Camera {
	float		viewProj[16];
	Point3		eye;
	Point3		forward;
	Point3		right;
	Point3		up;
	float		halfHeight;		// tan of half the field of view
	float		aspect;
	uint32		width;
	uint32		height;
};


// The window edges are the walls: placed where the camera's view meets the
// front of the box, so a pebble never leaves the picture.
static void
layout(uint32 width, uint32 height, Camera& camera, Room& room)
{
	camera.width = width;
	camera.height = height;
	camera.aspect = height > 0 ? (float)width / height : 1.0f;
	camera.halfHeight = tanf(kFieldOfView / 2);
	float atFront = kDistance - kDepth;
	float visibleHeight = 2 * atFront * camera.halfHeight;
	float visibleWidth = visibleHeight * camera.aspect;
	Point3 target = make3(0, visibleHeight / 2 - 0.25f, 0);
	camera.eye = make3(0, target.y + kDistance * kTilt, kDistance);
	Point3 worldUp = make3(0, 1, 0);
	camera.forward = normalize3(sub3(target, camera.eye));
	camera.right = normalize3(cross3(camera.forward, worldUp));
	camera.up = cross3(camera.right, camera.forward);
	float view[16];
	float projection[16];
	look_at(view, camera.eye, target, worldUp);
	perspective_vulkan(projection, kFieldOfView, camera.aspect, 0.1f, 100.0f);
	multiply4(camera.viewProj, projection, view);

	room.left = -visibleWidth / 2 + 0.05f;
	room.right = visibleWidth / 2 - 0.05f;
	room.top = visibleHeight - 0.35f;
	room.depth = kDepth;
}


// The ray from the eye through the place of an event in the view.
static Point3
ray_through(const Camera& camera, const InputEvent& event)
{
	float ndcX = event.shareX * 2 - 1;
	float ndcY = event.shareY * 2 - 1;
	Point3 direction = add3(camera.forward,
		add3(scale3(camera.right, ndcX * camera.halfHeight * camera.aspect),
			scale3(camera.up, -ndcY * camera.halfHeight)));
	return normalize3(direction);
}


static void
run(PebbleWindow* window)
{
	if (!window->Lock())
		return;
	BView* view = window->View();
	window->Unlock();

	Renderer renderer;
	if (renderer.Init(view) != B_OK)
		return;
	// At most 30 pebbles on a GPU and 12 on Lavapipe; the oldest goes when
	// one more is added.
	World world(renderer.IsCPU() ? 12 : 30);
	if (world.InitCheck() != B_OK) {
		fprintf(stderr, "WavePebble 3D: the physics did not start\n");
		return;
	}

	Camera camera;
	Room room;
	layout(renderer.Width(), renderer.Height(), camera, room);
	world.SetRoom(room);
	world.StartOver();

	// From the front and the upper left, so a soft shadow falls on the back
	// wall beside each pebble.
	const Point3 light = normalize3(make3(-6, 7, 12));

	std::vector<InputEvent> events;
	std::vector<PebbleDraw> pebbles(Renderer::kMaxPebbles);
	std::vector<PixelRect> squares(Renderer::kMaxSquares);
	int32 squareCount = 0;
	char drawnLine[32] = "-- DRAWN";
	char shownLine[32] = "-- FPS";
	bool squaresStale = true;

	uint32 seenResize = window->fResized;
	bigtime_t last = system_time();
	bigtime_t windowStart = last;
	int32 drawn = 0;
	float downX = 0;
	float downY = 0;
	bigtime_t downWhen = 0;
	bool holding = false;

	while (!window->fStop) {
		if (window->fMinimized) {
			// Nothing to see: wait, and do not count the time away.
			snooze(50000);
			last = system_time();
			windowStart = last;
			drawn = 0;
			continue;
		}

		uint32 resized = window->fResized;
		if (resized != seenResize) {
			seenResize = resized;
			if (renderer.Resize() != B_OK)
				break;
		}
		if (renderer.Width() == 0 || renderer.Height() == 0) {
			bool ignored;
			FrameScene empty = {};
			if (renderer.DrawFrame(empty, ignored) != B_OK)
				break;
			snooze(20000);
			continue;
		}
		if (renderer.Width() != camera.width || renderer.Height() != camera.height) {
			layout(renderer.Width(), renderer.Height(), camera, room);
			world.SetRoom(room);
			squaresStale = true;
		}

		window->Queue().Take(events);
		for (const InputEvent& event : events) {
			switch (event.kind) {
				case InputEvent::kDown:
					downX = event.x;
					downY = event.y;
					downWhen = event.when;
					holding = world.Grab(camera.eye,
						ray_through(camera, event), camera.forward);
					break;
				case InputEvent::kMove:
					if (holding)
						world.MoveGrab(camera.eye, ray_through(camera, event));
					break;
				case InputEvent::kUp:
				{
					float moved = hypotf(event.x - downX, event.y - downY);
					bigtime_t held = event.when - downWhen;
					if (holding) {
						world.Release(moved < kClickMove && held < kClickPebble);
						holding = false;
					} else if (moved < kClickMove && held < kClickSpace) {
						// A click on empty space adds a pebble there.
						world.AddPebble(world.PointInRoom(camera.eye,
							ray_through(camera, event)));
					}
					break;
				}
				case InputEvent::kStartOver:
					holding = false;
					world.StartOver();
					break;
				case InputEvent::kAddPebble:
					world.AddRandomPebble();
					break;
			}
		}
		if (holding && !world.IsHolding())
			holding = false;

		bigtime_t now = system_time();
		world.Advance((now - last) / 1000000.0f);
		last = now;

		if (squaresStale) {
			const char* lines[2] = {drawnLine, shownLine};
			squareCount = counter_layout(lines, 2, camera.width, camera.height,
				camera.height / std::max(1.0f, (float)window->fHeight),
				squares.data(), (int32)squares.size());
			squaresStale = false;
		}

		FrameScene scene;
		memcpy(scene.viewProj, camera.viewProj, sizeof(scene.viewProj));
		scene.camera = camera.eye;
		scene.light = light;
		scene.wallZ = -room.depth;
		scene.pebbles = pebbles.data();
		scene.pebbleCount = world.Draw(pebbles.data(), (int32)pebbles.size());
		scene.squares = squares.data();
		scene.squareCount = squareCount;
		bool presented = false;
		if (renderer.DrawFrame(scene, presented) != B_OK)
			break;
		if (presented)
			drawn++;

		// The counter, twice a second (docs/design/PEBBLE-3D.md, "Frame
		// rate"). DRAWN: presents per second. FPS: frames that reached the
		// screen; only known for sure with FIFO, until the R5 WSI reports
		// which presents were shown. Never a guess.
		float elapsed = (now - windowStart) / 1000000.0f;
		if (elapsed >= 0.5f) {
			int perSecond = (int)(drawn / elapsed + 0.5f);
			snprintf(drawnLine, sizeof(drawnLine), "%d DRAWN", perSecond);
			if (renderer.EveryPresentShown())
				snprintf(shownLine, sizeof(shownLine), "%d FPS", perSecond);
			else
				snprintf(shownLine, sizeof(shownLine), "-- FPS");
			squaresStale = true;
			drawn = 0;
			windowStart = now;
		}
	}
}


static int32
render_thread(void* data)
{
	PebbleWindow* window = (PebbleWindow*)data;
	run(window);
	// The surface is gone; now the window may close.
	window->fFinished = true;
	be_app->PostMessage(B_QUIT_REQUESTED);
	return 0;
}


int
main()
{
	BApplication application(kSignature);
	PebbleWindow* window = new PebbleWindow();
	window->Show();
	thread_id thread = spawn_thread(render_thread, "pebbles", B_NORMAL_PRIORITY,
		window);
	if (thread < 0)
		return 1;
	resume_thread(thread);
	application.Run();
	status_t status;
	wait_for_thread(thread, &status);
	return 0;
}
