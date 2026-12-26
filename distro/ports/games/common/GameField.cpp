/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of a game.
 */


#include "GameField.h"

#include <Application.h>
#include <Message.h>
#include <Window.h>

#include <math.h>

#include <algorithm>

#include <Themes.h>


using namespace GlassTiles;


namespace {


const bigtime_t kCardAfterParty = 1100000;
const bigtime_t kCardAfterMove = 450000;
const bigtime_t kKeyWait = 600000;
const bigtime_t kFadeTime = 180000;
	// as the other games


}	// namespace


FieldListener::~FieldListener()
{
}


GameField::GameField(const char* logName, float width, float height)
	:
	GlassBoardView("field", logName),
	fListener(NULL),
	fLikedWidth(width),
	fLikedHeight(height),
	fWidth(0),
	fHeight(0),
	fDark(false),
	fBoardCorner(0),
	fTileCorner(0),
	fCursorShown(false),
	fEvents(0),
	fPartying(false),
	fFadeOut(false),
	fFadeStart(0)
{
}


void
GameField::SetListener(FieldListener* listener)
{
	fListener = listener;
}


float
GameField::Unit()
{
	return be_plain_font->Size() / 12;
}


float
GameField::TileCorner(float side) const
{
	return std::min(fTileCorner, side / 4);
}


// #pragma mark - the card, the party and the fade


void
GameField::ShowCard(const char* title, const char* text, const char* action,
	bool party)
{
	const bigtime_t now = system_time();
	LockScene();
	if (party) {
		start_party(fParty, BPoint((fBoard.left + fBoard.right) / 2,
			(fBoard.top + fBoard.bottom) / 2), fBoard, Room(), now);
		fPartying = true;
	}
	fCard.Set(title, text, action,
		now + (party ? kCardAfterParty : kCardAfterMove));
	UnlockScene();
	WakeScene();
}


void
GameField::HideCard()
{
	LockScene();
	fCard.Clear();
	fPartying = false;
	UnlockScene();
	WakeScene();
}


bool
GameField::HasCard()
{
	LockScene();
	const bool card = fCard.IsSet();
	UnlockScene();
	return card;
}


bool
GameField::ChooseCard(bigtime_t after)
{
	LockScene();
	const bool card = fCard.IsSet();
	const bool shown = fCard.IsShown(system_time() - after);
	UnlockScene();
	if (shown)
		fListener->CardChosen();
	return card;
}


void
GameField::Fade(bool out)
{
	LockScene();
	fFadeOut = out;
	fFadeStart = system_time();
	UnlockScene();
	WakeScene();
}


SceneState
GameField::BuildScene(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	SceneState state = kSceneStill;
	if (!_Build(now, atlas, quads, state)) {
		// The atlas was full of texts of other sizes: again, with only
		// what this frame needs.
		atlas.Reset();
		state = kSceneStill;
		_Build(now, atlas, quads, state);
	}
	if (fEvents != 0) {
		// The window may wait for the scene, so never wait for the window:
		// what does not fit goes with a later frame.
		BMessage events(kMsgFieldEvents);
		events.AddUInt32("events", fEvents);
		if (BMessenger(this).SendMessage(&events, (BHandler*)NULL, 0) == B_OK)
			fEvents = 0;
		else
			state = kSceneMoving;
	}
	return state;
}


bool
GameField::_Build(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads,
	SceneState& state)
{
	quads.clear();
	if (fWidth < 1 || fHeight < 1)
		return true;
	float alpha = 1;
	if (fFadeStart != 0) {
		const float t = progress(now, fFadeStart, kFadeTime);
		alpha = fFadeOut ? 1 - t : t;
		if (t < 1)
			state = kSceneMoving;
	}
	if (alpha > 0 && !DrawField(now, alpha, atlas, quads, state))
		return false;
	if (fPartying) {
		if (fParty.IsRunning(now)) {
			state = kSceneMoving;
			add_party(quads, fParty, now);
		} else
			fPartying = false;
	}
	return fCard.Add(fBoard, now, alpha, atlas, quads, state);
}


void
GameField::SceneSizeChanged(float width, float height)
{
	fWidth = width;
	fHeight = height;
	LayoutField();
}


void
GameField::SceneColorsChanged(bool dark, rgb_color /*panel*/)
{
	fDark = dark;
	fBoardCorner = BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CARD);
	fTileCorner = BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CONTROL);
	fCard.SetLook(dark, fBoardCorner, fTileCorner);
	LayoutField();
}


// #pragma mark - input


void
GameField::PushCursor(int32 dx, int32 dy)
{
	if (HasCard())
		return;
	if (fCursorShown)
		MoveCursor(dx, dy);
	_ShowCursor(true);
}


void
GameField::PushButton()
{
	// Who was still pressing keys when the game ended sees the card first.
	if (ChooseCard(kKeyWait))
		return;
	if (fCursorShown)
		PressCursor();
	else
		_ShowCursor(true);
}


void
GameField::_ShowCursor(bool show)
{
	LockScene();
	fCursorShown = show;
	UnlockScene();
	WakeScene();
}


bool
GameField::IsKeyRepeat()
{
	const BMessage* message = Window()->CurrentMessage();
	return message != NULL && message->GetInt32("be:key_repeat", 0) > 0;
}


bool
GameField::FieldKey(char /*key*/)
{
	return false;
}


void
GameField::MoveCursor(int32 /*dx*/, int32 /*dy*/)
{
}


void
GameField::PressCursor()
{
}


void
GameField::FieldMouseDown(BPoint /*where*/, uint32 /*buttons*/)
{
}


void
GameField::AttachedToWindow()
{
	GlassBoardView::AttachedToWindow();
	MakeFocus(true);
}


void
GameField::MouseDown(BPoint where)
{
	MakeFocus(true);
	if (fCursorShown)
		_ShowCursor(false);
	if (ChooseCard())
		return;
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	FieldMouseDown(where, buttons);
}


void
GameField::KeyDown(const char* bytes, int32 numBytes)
{
	if (!HasCard() && FieldKey(bytes[0])) {
		be_app->ObscureCursor();
		return;
	}
	switch (bytes[0]) {
		case B_LEFT_ARROW:
		case B_RIGHT_ARROW:
		case B_UP_ARROW:
		case B_DOWN_ARROW:
			be_app->ObscureCursor();
			PushCursor(bytes[0] == B_LEFT_ARROW ? -1
					: bytes[0] == B_RIGHT_ARROW ? 1 : 0,
				bytes[0] == B_UP_ARROW ? -1
					: bytes[0] == B_DOWN_ARROW ? 1 : 0);
			return;
		case B_SPACE:
		case B_ENTER:
			be_app->ObscureCursor();
			if (!IsKeyRepeat())
				PushButton();
			return;
		case B_BACKSPACE:
			fListener->GoThroughMoves(kOneBack);
			return;
		case B_HOME:
			fListener->GoThroughMoves(kToStart);
			return;
	}
	GlassBoardView::KeyDown(bytes, numBytes);
}


// #pragma mark - layout


BSize
GameField::MinSize()
{
	return BSize(roundf(fLikedWidth * Unit() * 0.62f) - 1,
		roundf(fLikedHeight * Unit() * 0.62f) - 1);
}


BSize
GameField::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


BSize
GameField::PreferredSize()
{
	return BSize(roundf(fLikedWidth * Unit()) - 1,
		roundf(fLikedHeight * Unit()) - 1);
}
