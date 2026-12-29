/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A game board of glass tiles: its drawing, with Vulkan or without.
 * Taken out of Doubles' BoardView, so Sudoku draws with the same code.
 */


#include "GlassBoardView.h"

#include <AffineTransform.h>
#include <Bitmap.h>
#include <InterfaceDefs.h>
#include <MessageRunner.h>
#include <R5UI.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

#include "VulkanRenderer.h"


namespace {

// The BView fallback: about 60 frames a second while something moves,
// 30 while only a slow light pulses.
const bigtime_t kFrameMoving = 16000;
const bigtime_t kFramePulsing = 33000;

}	// namespace


GlassBoardView::GlassBoardView(const char* name, const char* logName)
	:
	BView(name, B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE),
	fSceneLock("glass board scene"),
	fPanel(make_color(246, 249, 253)),
	fSceneWidth(0),
	fSceneHeight(0),
	fLogName(logName),
	fThread(-1),
	fWake(-1),
	fStop(false),
	fVulkan(false),
	fSoftware(false),
	fMinimized(false),
	fResized(0),
	fFrameRunner(NULL),
	fBuffer(NULL),
	fSoftwareScale(0)
{
	fWake = create_sem(0, "glass board wake");
}


GlassBoardView::~GlassBoardView()
{
	StopAndJoin();
	delete fFrameRunner;
	delete fBuffer;
	delete_sem(fWake);
}


void
GlassBoardView::SetRendererTarget(BMessenger target)
{
	fRendererTarget = target;
}


void
GlassBoardView::StopAndJoin()
{
	fStop = true;
	release_sem(fWake);
	JoinRenderThread();
}


void
GlassBoardView::StartRendering()
{
	if (fThread >= 0)
		return;
	fStop = false;
	fThread = spawn_thread(_RenderThread, "glass board", B_DISPLAY_PRIORITY,
		this);
	if (fThread < 0 || resume_thread(fThread) != B_OK) {
		fThread = -1;
		// Without a thread the BView draws the board.
		BMessage failed(kMsgRendererFailed);
		MessageReceived(&failed);
	}
}


bool
GlassBoardView::StopRendering()
{
	if (fThread < 0)
		return true;
	// Do not wait here: a present may need the window, which is locked.
	// The thread sends kMsgRendererStopped to the target when it has let
	// go of the surface, as WavePebble 3D does before it closes.
	fStop = true;
	release_sem(fWake);
	return false;
}


void
GlassBoardView::JoinRenderThread()
{
	if (fThread < 0)
		return;
	status_t status;
	wait_for_thread(fThread, &status);
	fThread = -1;
}


bool
GlassBoardView::UsesVulkan() const
{
	return fVulkan;
}


void
GlassBoardView::SetMinimized(bool minimized)
{
	fMinimized = minimized;
	WakeScene();
}


bool
GlassBoardView::LockScene()
{
	return fSceneLock.Lock();
}


void
GlassBoardView::UnlockScene()
{
	fSceneLock.Unlock();
}


void
GlassBoardView::WakeScene()
{
	if (!fSoftware)
		release_sem(fWake);
	else if (Window() != NULL)
		Invalidate();
}


void
GlassBoardView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_UpdateColors();
	_SetSceneSize(Bounds().Width() + 1, Bounds().Height() + 1);
}


void
GlassBoardView::_SetSceneSize(float width, float height)
{
	fSceneLock.Lock();
	fSceneWidth = width;
	fSceneHeight = height;
	SceneSizeChanged(width, height);
	fSceneLock.Unlock();
}


void
GlassBoardView::_ScreenChanged()
{
	fSoftwareScale = 0;
	fResized++;
	WakeScene();
}


void
GlassBoardView::_UpdateColors()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	fSceneLock.Lock();
	fPanel = panel;
	SceneColorsChanged(panel.IsDark(), panel);
	fSceneLock.Unlock();
	// #5613: the panel colour as the view colour, so the board is a glass
	// view like the rest of the window (the window makes it one): app_server
	// erases it at alpha 0, and what the board does not cover shows the
	// window's glass. A see-through swapchain lies over it; the fallback
	// draws over it with alpha.
	SetViewColor(panel);
	SetLowColor(panel);
	WakeScene();
}


void
GlassBoardView::FrameResized(float width, float height)
{
	_SetSceneSize(width + 1, height + 1);
	// The fallback's bitmap has the old size.
	delete fBuffer;
	fBuffer = NULL;
	fResized++;
	WakeScene();
	BView::FrameResized(width, height);
}


// #pragma mark - drawing


int32
GlassBoardView::_RenderThread(void* data)
{
	static_cast<GlassBoardView*>(data)->_Render();
	return 0;
}


void
GlassBoardView::_Render()
{
	{
		VulkanRenderer renderer;
		if (renderer.Init(this) == B_OK) {
			fVulkan = true;
			_RenderLoop(renderer);
		}
		// The renderer lets go of the surface here.
	}
	fVulkan = false;
	if (fStop)
		fRendererTarget.SendMessage(kMsgRendererStopped);
	else {
		// Vulkan cannot draw: the BView draws the board from now on.
		BMessenger(this).SendMessage(kMsgRendererFailed);
	}
}


void
GlassBoardView::_RenderLoop(VulkanRenderer& renderer)
{
	std::vector<Quad> quads;
	uint32 seenResize = fResized;
	float scale = 1;
	while (!fStop) {
		if (fMinimized) {
			acquire_sem_etc(fWake, 1, B_RELATIVE_TIMEOUT, 250000);
			continue;
		}
		uint32 resized = fResized;
		if (resized != seenResize) {
			seenResize = resized;
			if (renderer.Resize() != B_OK)
				break;
		}

		// The swapchain has the size of the view in pixels, so it says how
		// many pixels a unit has: also on a screen with another scale, and
		// always the one of the images that are drawn.
		uint32 width = renderer.Width();
		uint32 height = renderer.Height();
		fSceneLock.Lock();
		scale = board_scale(width, height, fSceneWidth, fSceneHeight, scale);
		fAtlas.SetScale(scale);
		bigtime_t now = system_time();
		SceneState state = BuildScene(now, fAtlas, quads);
		rgb_color clear = fPanel;
		fSceneLock.Unlock();

		scale_quads(quads, scale, Atlas::kSize);
		if (renderer.Draw(quads, fAtlas, clear) != B_OK)
			break;
		// Made again for another size: that size gets its frame at once,
		// also when nothing moves.
		if (renderer.Width() != width || renderer.Height() != height)
			continue;

		// FIFO paces the frames while something moves; otherwise wait for
		// a change, or for the next step of the slow pulse.
		if (state == kSceneStill)
			acquire_sem_etc(fWake, 1, B_RELATIVE_TIMEOUT, 1000000);
		else if (state == kScenePulsing)
			acquire_sem_etc(fWake, 1, B_RELATIVE_TIMEOUT, kFramePulsing);
		// Several changes need only one frame.
		while (acquire_sem_etc(fWake, 1, B_RELATIVE_TIMEOUT, 0) == B_OK)
			;
	}
}


void
GlassBoardView::_ScheduleFrame(SceneState state)
{
	if (fFrameRunner != NULL || state == kSceneStill || !fSoftware)
		return;
	BMessage frame(kMsgFrame);
	fFrameRunner = new BMessageRunner(BMessenger(this), &frame,
		state == kSceneMoving ? kFrameMoving : kFramePulsing, 1);
	if (fFrameRunner->InitCheck() != B_OK) {
		delete fFrameRunner;
		fFrameRunner = NULL;
	}
}


void
GlassBoardView::Draw(BRect updateRect)
{
	if (!fSoftware) {
		// Vulkan draws, or is starting: app_server's erase (the window's
		// glass) until it shows its first frame. The atlas belongs to the
		// render thread.
		return;
	}

	if (fSoftwareScale == 0
		&& (r5_window_scale(Window(), &fSoftwareScale) != B_OK
			|| fSoftwareScale <= 0))
		fSoftwareScale = 1;
	const float scale = fSoftwareScale;

	fSceneLock.Lock();
	fAtlas.SetScale(scale);
	SceneState state = BuildScene(system_time(), fAtlas, fSoftwareQuads);
	fSceneLock.Unlock();
	scale_quads(fSoftwareQuads, scale, Atlas::kSize);

	// Into a bitmap first, so a frame never flickers. The bitmap has the
	// pixels of the screen; it is kept and made again only when the size
	// changes.
	BRect bounds = Bounds();
	if (scale != 1) {
		bounds.Set(0, 0, floorf((bounds.Width() + 1) * scale) - 1,
			floorf((bounds.Height() + 1) * scale) - 1);
	}
	if (fBuffer != NULL && fBuffer->Bounds() != bounds) {
		delete fBuffer;
		fBuffer = NULL;
	}
	if (fBuffer == NULL) {
		fBuffer = new(std::nothrow) BBitmap(bounds, B_BITMAP_ACCEPTS_VIEWS,
			B_RGBA32);
		if (fBuffer != NULL && fBuffer->InitCheck() == B_OK) {
			fBuffer->AddChild(new BView(bounds, "buffer", B_FOLLOW_NONE,
				B_SUBPIXEL_PRECISE));
		} else {
			delete fBuffer;
			fBuffer = NULL;
		}
	}
	// #5613: a transparent frame, drawn with alpha, then onto the view's
	// erase (the window's glass), as Patience's table does: the board's
	// corners and what it does not cover show the glass.
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	if (fBuffer != NULL && fBuffer->Lock()) {
		memset(fBuffer->Bits(), 0, fBuffer->BitsLength());
		BView* view = fBuffer->ChildAt(0);
		_DrawSoftware(view, fSoftwareQuads);
		view->Sync();
		fBuffer->Unlock();
		GlassTiles::draw_frame(this, fBuffer, scale);
	} else {
		if (scale != 1) {
			// The quads are in pixels, this view counts in units.
			BAffineTransform units;
			units.ScaleBy(1 / scale);
			SetTransform(units);
		}
		_DrawSoftware(this, fSoftwareQuads);
	}
	PopState();
	_ScheduleFrame(state);
}


void
GlassBoardView::_DrawSoftware(BView* view, const std::vector<Quad>& quads)
{
	// The fallback: the same quads in the same colours, without the light
	// (no shadow, glow or streak), and the glass as a plain fill.
	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	const BBitmap* atlas = fAtlas.Bitmap();
	for (size_t i = 0; i < quads.size(); i++) {
		const Quad& quad = quads[i];
		int32 kind = (int32)(quad.shape[1] + 0.5f);
		if (kind == kQuadShadow || kind == kQuadGlow || kind == kQuadStreak)
			continue;
		if (quad.color[3] <= 0.02f)
			continue;
		BRect frame(quad.rect[0], quad.rect[1],
			quad.rect[0] + quad.rect[2], quad.rect[1] + quad.rect[3]);
		BPoint center((frame.left + frame.right) / 2,
			(frame.top + frame.bottom) / 2);
		bool turned = fabsf(quad.shape[2]) > 0.001f;
		if (turned) {
			BAffineTransform transform;
			transform.RotateBy(center, quad.shape[2]);
			view->SetTransform(transform);
		}
		rgb_color color = make_color(
			(uint8)(quad.color[0] * 255 + 0.5f),
			(uint8)(quad.color[1] * 255 + 0.5f),
			(uint8)(quad.color[2] * 255 + 0.5f),
			(uint8)(std::min(1.0f, quad.color[3]) * 255 + 0.5f));
		float radius = std::min(quad.shape[0],
			std::min(frame.Width(), frame.Height()) / 2);
		switch (kind) {
			case kQuadRing:
				view->SetHighColor(color);
				view->SetPenSize(std::max(1.0f, quad.shape[3]));
				view->StrokeRoundRect(frame, radius, radius);
				view->SetPenSize(1);
				break;
			case kQuadImage:
				if (atlas != NULL && quad.color[3] > 0.3f) {
					BRect source(quad.uv[0] * Atlas::kSize,
						quad.uv[1] * Atlas::kSize,
						quad.uv[2] * Atlas::kSize - 1,
						quad.uv[3] * Atlas::kSize - 1);
					view->DrawBitmap(atlas, source, frame,
						B_FILTER_BITMAP_BILINEAR);
				}
				break;
			default:
				view->SetHighColor(color);
				if (radius >= 0.5f)
					view->FillRoundRect(frame, radius, radius);
				else
					view->FillRect(frame);
				break;
		}
		if (turned)
			view->SetTransform(BAffineTransform());
	}
	view->PopState();
}


void
GlassBoardView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFrame:
			delete fFrameRunner;
			fFrameRunner = NULL;
			if (fSoftware)
				Invalidate();
			break;

		case kMsgRendererFailed:
		{
			// The thread has ended (or never ran): the BView draws now.
			JoinRenderThread();
			if (fStop) {
				// The window is closing and waits for this.
				fRendererTarget.SendMessage(kMsgRendererStopped);
				break;
			}
			fVulkan = false;
			fSoftware = true;
			fprintf(stderr, "%s: the board is drawn without Vulkan\n",
				fLogName);
			Invalidate();
			break;
		}

		case B_SCREEN_CHANGED:
			// Another scale, or the window went to a screen with another
			// one.
			_ScreenChanged();
			BView::MessageReceived(message);
			break;

		case B_COLORS_UPDATED:
			_UpdateColors();
			BView::MessageReceived(message);
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}
