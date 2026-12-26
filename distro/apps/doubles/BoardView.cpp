/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the board and its input; GlassBoardView draws it.
 */


#include "BoardView.h"

#include <Input.h>
#include <InterfaceDefs.h>
#include <Window.h>

#include <algorithm>
#include <math.h>


namespace {

// A drag shorter than this is a click, not a swipe.
const float kSwipeDistance = 24;
// Wheel steps of a two-finger swipe on a touchpad before it is a move.
const float kWheelSwipe = 1.5f;

}	// namespace


BoardView::BoardView()
	:
	GlassBoardView("board", "Doubles"),
	fPressed(false),
	fWheelX(0),
	fWheelY(0),
	fWheelUsed(false)
{
	// a swipe with a finger is the drag of the mouse
	SetFlags(Flags() | B_TOUCH_DRAGS);
}


BoardView::~BoardView()
{
	// The render thread must not build this scene while it goes.
	StopAndJoin();
}


void
BoardView::SetTarget(BMessenger target)
{
	fTarget = target;
	SetRendererTarget(target);
}


void
BoardView::ShowBoard(const Board& board)
{
	LockScene();
	fScene.ShowBoard(board);
	UnlockScene();
	WakeScene();
}


void
BoardView::AnimateMove(const Board& board, Direction direction,
	const Board::MoveResult& result, const TileSpawn* spawn)
{
	LockScene();
	fScene.AnimateMove(board, direction, result, spawn, system_time());
	UnlockScene();
	WakeScene();
}


void
BoardView::Nudge(Direction direction)
{
	LockScene();
	fScene.Nudge(direction, system_time());
	UnlockScene();
	WakeScene();
}


void
BoardView::StartParty(int32 x, int32 y, int32 value)
{
	LockScene();
	fScene.StartParty(x, y, value, system_time());
	UnlockScene();
	WakeScene();
}


bool
BoardView::IsPartying()
{
	LockScene();
	bool partying = fScene.IsPartying(system_time());
	UnlockScene();
	return partying;
}


void
BoardView::SetCardTexts(const char* won, const char* lost,
	const char* fromR5, const char* keepGoing, const char* newGame)
{
	LockScene();
	fScene.SetCardTexts(won, lost, fromR5, keepGoing, newGame);
	UnlockScene();
}


void
BoardView::ShowCard(CardKind kind)
{
	LockScene();
	fScene.ShowCard(kind, system_time());
	UnlockScene();
	WakeScene();
}


CardKind
BoardView::Card()
{
	LockScene();
	CardKind kind = fScene.Card();
	UnlockScene();
	return kind;
}


void
BoardView::MoveCardSelection(int32 step)
{
	LockScene();
	fScene.SetCardSelection(fScene.CardSelection() + step);
	UnlockScene();
	WakeScene();
}


void
BoardView::ChooseCard()
{
	LockScene();
	CardKind card = fScene.Card();
	int32 choice = fScene.CardSelection();
	UnlockScene();
	if (card != kCardNone)
		_SendCardChoice(choice);
}


void
BoardView::FadeBoard(bool out)
{
	LockScene();
	fScene.FadeBoard(out, system_time());
	UnlockScene();
	WakeScene();
}


SceneState
BoardView::BuildScene(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	return fScene.Build(now, atlas, quads);
}


void
BoardView::SceneSizeChanged(float width, float height)
{
	fScene.SetSize(width, height);
}


void
BoardView::SceneColorsChanged(bool dark, rgb_color panel)
{
	fScene.SetDark(dark, panel);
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

	LockScene();
	CardKind card = fScene.Card();
	int32 button = card != kCardNone ? fScene.CardButtonAt(where) : -1;
	int32 pressedButton = card != kCardNone
		? fScene.CardButtonAt(fPressPoint) : -1;
	UnlockScene();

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
			GlassBoardView::MessageReceived(message);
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
	// Square is what the window asks for, not what it must be: on a wide
	// screen the zoomed window is lower. The scene then keeps the board square
	// in the middle, with room at the sides.
	if (min != NULL)
		*min = MinSize().height;
	if (max != NULL)
		*max = B_SIZE_UNLIMITED;
	if (preferred != NULL)
		*preferred = width;
}
