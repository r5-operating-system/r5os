/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the board, its drawing and its input.
 */


#include "BoardView.h"

#include <AffineTransform.h>
#include <Bitmap.h>
#include <ControlLook.h>
#include <Input.h>
#include <InterfaceDefs.h>
#include <MessageRunner.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <stdio.h>

#include "VulkanRenderer.h"


namespace {

// A drag shorter than this is a click, not a swipe.
const float kSwipeDistance = 24;
// Wheel steps of a two-finger swipe on a touchpad before it is a move.
const float kWheelSwipe = 1.5f;
// The BView fallback: about 60 frames a second while something moves,
// 30 while only a 2048 tile pulses.
const bigtime_t kFrameMoving = 16000;
const bigtime_t kFramePulsing = 33000;

}	// namespace


BoardView::BoardView()
	:
	BView("board", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE),
	fSceneLock("doubles scene"),
	fThread(-1),
	fWake(-1),
	fStop(false),
	fVulkan(false),
	fSoftware(false),
	fMinimized(false),
	fResized(0),
	fFrameRunner(NULL),
	fBuffer(NULL),
	fPressed(false),
	fWheelX(0),
	fWheelY(0),
	fWheelUsed(false)
{
	fWake = create_sem(0, "doubles wake");
}


BoardView::~BoardView()
{
	fStop = true;
	release_sem(fWake);
	JoinRenderThread();
	delete fFrameRunner;
	delete fBuffer;
	delete_sem(fWake);
}


void
BoardView::SetTarget(BMessenger target)
{
	fTarget = target;
}


void
BoardView::StartRendering()
{
	if (fThread >= 0)
		return;
	fStop = false;
	fThread = spawn_thread(_RenderThread, "doubles board", B_DISPLAY_PRIORITY,
		this);
	if (fThread < 0 || resume_thread(fThread) != B_OK) {
		fThread = -1;
		// Without a thread the BView draws the board.
		BMessage failed(kMsgRendererFailed);
		MessageReceived(&failed);
	}
}


bool
BoardView::StopRendering()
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
BoardView::JoinRenderThread()
{
	if (fThread < 0)
		return;
	status_t status;
	wait_for_thread(fThread, &status);
	fThread = -1;
}


bool
BoardView::UsesVulkan() const
{
	return fVulkan;
}


void
BoardView::_Wake()
{
	if (!fSoftware)
		release_sem(fWake);
	else if (Window() != NULL)
		Invalidate();
}


void
BoardView::ShowBoard(const Board& board)
{
	fSceneLock.Lock();
	fScene.ShowBoard(board);
	fSceneLock.Unlock();
	_Wake();
}


void
BoardView::AnimateMove(const Board& board, Direction direction,
	const Board::MoveResult& result, const TileSpawn* spawn)
{
	fSceneLock.Lock();
	fScene.AnimateMove(board, direction, result, spawn, system_time());
	fSceneLock.Unlock();
	_Wake();
}


void
BoardView::Nudge(Direction direction)
{
	fSceneLock.Lock();
	fScene.Nudge(direction, system_time());
	fSceneLock.Unlock();
	_Wake();
}


void
BoardView::StartParty(int32 x, int32 y, int32 value)
{
	fSceneLock.Lock();
	fScene.StartParty(x, y, value, system_time());
	fSceneLock.Unlock();
	_Wake();
}


bool
BoardView::IsPartying()
{
	fSceneLock.Lock();
	bool partying = fScene.IsPartying(system_time());
	fSceneLock.Unlock();
	return partying;
}


void
BoardView::SetCardTexts(const char* won, const char* lost,
	const char* fromR5, const char* keepGoing, const char* newGame)
{
	fSceneLock.Lock();
	fScene.SetCardTexts(won, lost, fromR5, keepGoing, newGame);
	fSceneLock.Unlock();
}


void
BoardView::ShowCard(CardKind kind)
{
	fSceneLock.Lock();
	fScene.ShowCard(kind, system_time());
	fSceneLock.Unlock();
	_Wake();
}


CardKind
BoardView::Card()
{
	fSceneLock.Lock();
	CardKind kind = fScene.Card();
	fSceneLock.Unlock();
	return kind;
}


void
BoardView::MoveCardSelection(int32 step)
{
	fSceneLock.Lock();
	fScene.SetCardSelection(fScene.CardSelection() + step);
	fSceneLock.Unlock();
	_Wake();
}


void
BoardView::ChooseCard()
{
	fSceneLock.Lock();
	CardKind card = fScene.Card();
	int32 choice = fScene.CardSelection();
	fSceneLock.Unlock();
	if (card != kCardNone)
		_SendCardChoice(choice);
}


void
BoardView::FadeBoard(bool out)
{
	fSceneLock.Lock();
	fScene.FadeBoard(out, system_time());
	fSceneLock.Unlock();
	_Wake();
}


void
BoardView::SetMinimized(bool minimized)
{
	fMinimized = minimized;
	_Wake();
}


void
BoardView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_UpdateColors();
	fSceneLock.Lock();
	fScene.SetSize(Bounds().Width() + 1, Bounds().Height() + 1);
	fSceneLock.Unlock();
}


void
BoardView::_UpdateColors()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	fSceneLock.Lock();
	fScene.SetDark(panel.IsDark(), panel);
	fSceneLock.Unlock();
	// With Vulkan the surface covers the view; app_server must not paint
	// over it. The fallback paints everything itself as well.
	SetViewColor(B_TRANSPARENT_COLOR);
	SetLowColor(panel);
	_Wake();
}


void
BoardView::FrameResized(float width, float height)
{
	fSceneLock.Lock();
	fScene.SetSize(width + 1, height + 1);
	fSceneLock.Unlock();
	// The fallback's bitmap has the old size.
	delete fBuffer;
	fBuffer = NULL;
	fResized++;
	_Wake();
	BView::FrameResized(width, height);
}


// #pragma mark - drawing


int32
BoardView::_RenderThread(void* data)
{
	static_cast<BoardView*>(data)->_Render();
	return 0;
}


void
BoardView::_Render()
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
		fTarget.SendMessage(kMsgRendererStopped);
	else {
		// Vulkan cannot draw: the BView draws the board from now on.
		BMessenger(this).SendMessage(kMsgRendererFailed);
	}
}


void
BoardView::_RenderLoop(VulkanRenderer& renderer)
{
	std::vector<Quad> quads;
	uint32 seenResize = fResized;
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

		fSceneLock.Lock();
		bigtime_t now = system_time();
		SceneState state = fScene.Build(now, fAtlas, quads);
		rgb_color clear = fScene.ClearColor();
		fSceneLock.Unlock();

		if (renderer.Draw(quads, fAtlas, clear) != B_OK)
			break;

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
BoardView::_ScheduleFrame(SceneState state)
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
BoardView::Draw(BRect updateRect)
{
	if (!fSoftware) {
		// Vulkan draws, or is starting: only the panel colour until it
		// shows its first frame. The atlas belongs to the render thread.
		if (!fVulkan) {
			SetHighColor(ui_color(B_PANEL_BACKGROUND_COLOR));
			FillRect(updateRect);
		}
		return;
	}

	fSceneLock.Lock();
	SceneState state = fScene.Build(system_time(), fAtlas, fSoftwareQuads);
	rgb_color clear = fScene.ClearColor();
	fSceneLock.Unlock();

	// Into a bitmap first, so a frame never flickers. The bitmap is kept
	// and made again only when the size changes.
	BRect bounds = Bounds();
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
	if (fBuffer != NULL && fBuffer->Lock()) {
		BView* view = fBuffer->ChildAt(0);
		view->SetHighColor(clear);
		view->FillRect(bounds);
		_DrawSoftware(view, fSoftwareQuads);
		view->Sync();
		fBuffer->Unlock();
		DrawBitmap(fBuffer, B_ORIGIN);
	} else {
		SetHighColor(clear);
		FillRect(bounds);
		_DrawSoftware(this, fSoftwareQuads);
	}
	_ScheduleFrame(state);
}


void
BoardView::_DrawSoftware(BView* view, const std::vector<Quad>& quads)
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


// #pragma mark - input


void
BoardView::_SendMove(Direction direction)
{
	BMessage message(kMsgMove);
	message.AddInt32("direction", direction);
	fTarget.SendMessage(&message);
}


void
BoardView::_SendCardChoice(int32 choice)
{
	BMessage message(kMsgCardChoice);
	message.AddInt32("choice", choice);
	fTarget.SendMessage(&message);
}


void
BoardView::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes != 1) {
		BView::KeyDown(bytes, numBytes);
		return;
	}

	// A held key does not repeat moves: each move needs a new press.
	int32 repeat = 0;
	BMessage* current = Window() != NULL ? Window()->CurrentMessage() : NULL;
	if (current != NULL)
		current->FindInt32("be:key_repeat", &repeat);

	CardKind card = Card();
	if (card != kCardNone) {
		switch (bytes[0]) {
			case B_LEFT_ARROW:
			case B_UP_ARROW:
				if (repeat == 0)
					MoveCardSelection(-1);
				return;
			case B_RIGHT_ARROW:
			case B_DOWN_ARROW:
				if (repeat == 0)
					MoveCardSelection(1);
				return;
			case B_ENTER:
			case B_SPACE:
				if (repeat == 0)
					ChooseCard();
				return;
			case B_BACKSPACE:
				if (repeat == 0)
					fTarget.SendMessage(kMsgUndo);
				return;
		}
		BView::KeyDown(bytes, numBytes);
		return;
	}

	Direction direction;
	switch (bytes[0]) {
		case B_LEFT_ARROW:
		case 'a':
		case 'A':
			direction = kDirectionLeft;
			break;
		case B_RIGHT_ARROW:
		case 'd':
		case 'D':
			direction = kDirectionRight;
			break;
		case B_UP_ARROW:
		case 'w':
		case 'W':
			direction = kDirectionUp;
			break;
		case B_DOWN_ARROW:
		case 's':
		case 'S':
			direction = kDirectionDown;
			break;
		case B_BACKSPACE:
			if (repeat == 0)
				fTarget.SendMessage(kMsgUndo);
			return;
		default:
			BView::KeyDown(bytes, numBytes);
			return;
	}
	if (repeat == 0)
		_SendMove(direction);
}


void
BoardView::MakeFocus(bool focus)
{
	BView::MakeFocus(focus);
}


void
BoardView::MouseDown(BPoint where)
{
	MakeFocus(true);
	// A finger on a touch screen comes as the same messages (the touch
	// screen is an absolute pointer); keep the drag outside the view.
	SetMouseEventMask(B_POINTER_EVENTS,
		B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY);
	fPressed = true;
	fPressPoint = where;
}


void
BoardView::MouseUp(BPoint where)
{
	if (!fPressed)
		return;
	fPressed = false;
	float dx = where.x - fPressPoint.x;
	float dy = where.y - fPressPoint.y;

	fSceneLock.Lock();
	CardKind card = fScene.Card();
	int32 button = card != kCardNone ? fScene.CardButtonAt(where) : -1;
	int32 pressedButton = card != kCardNone
		? fScene.CardButtonAt(fPressPoint) : -1;
	fSceneLock.Unlock();

	if (card != kCardNone) {
		if (button >= 0 && button == pressedButton)
			_SendCardChoice(button);
		return;
	}
	if (std::max(fabsf(dx), fabsf(dy)) < kSwipeDistance)
		return;
	if (fabsf(dx) > fabsf(dy))
		_SendMove(dx < 0 ? kDirectionLeft : kDirectionRight);
	else
		_SendMove(dy < 0 ? kDirectionUp : kDirectionDown);
}


void
BoardView::MessageReceived(BMessage* message)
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
				fTarget.SendMessage(kMsgRendererStopped);
				break;
			}
			fVulkan = false;
			fSoftware = true;
			fprintf(stderr, "Doubles: the board is drawn without Vulkan\n");
			Invalidate();
			break;
		}

		case B_COLORS_UPDATED:
			_UpdateColors();
			BView::MessageReceived(message);
			break;

		case B_MOUSE_WHEEL_CHANGED:
		{
			// A two-finger swipe on a touchpad (R5's wheel phase): one move
			// per swipe, in the direction the fingers went. A mouse wheel
			// sends no phase and does nothing here.
			int32 phase;
			float dx = 0;
			float dy = 0;
			if (message->FindInt32("be:wheel_phase", &phase) != B_OK)
				break;
			message->FindFloat("be:wheel_precise_delta_x", &dx);
			message->FindFloat("be:wheel_precise_delta_y", &dy);
			if (phase == B_WHEEL_PHASE_BEGAN) {
				fWheelX = 0;
				fWheelY = 0;
				fWheelUsed = false;
			}
			fWheelX += dx;
			fWheelY += dy;
			if (!fWheelUsed && Card() == kCardNone
				&& std::max(fabsf(fWheelX), fabsf(fWheelY)) >= kWheelSwipe) {
				fWheelUsed = true;
				if (fabsf(fWheelX) > fabsf(fWheelY))
					_SendMove(fWheelX < 0 ? kDirectionLeft : kDirectionRight);
				else
					_SendMove(fWheelY < 0 ? kDirectionUp : kDirectionDown);
			}
			if (phase == B_WHEEL_PHASE_ENDED) {
				fWheelX = 0;
				fWheelY = 0;
				fWheelUsed = false;
			}
			break;
		}

		default:
			BView::MessageReceived(message);
			break;
	}
}


// #pragma mark - layout


BSize
BoardView::MinSize()
{
	return BSize(239, 239);
}


BSize
BoardView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


BSize
BoardView::PreferredSize()
{
	float side = roundf(be_plain_font->Size() / 12 * 440) - 1;
	return BSize(side, side);
}


bool
BoardView::HasHeightForWidth()
{
	return true;
}


void
BoardView::GetHeightForWidth(float width, float* min, float* max,
	float* preferred)
{
	// The board stays square.
	if (min != NULL)
		*min = width;
	if (max != NULL)
		*max = width;
	if (preferred != NULL)
		*preferred = width;
}
