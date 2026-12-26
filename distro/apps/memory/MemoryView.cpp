/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the board.
 */


#include "MemoryView.h"

#include <Application.h>
#include <Window.h>

#include <math.h>
#include <string.h>


MemoryBoardListener::~MemoryBoardListener()
{
}


MemoryView::MemoryView(MemoryBoardListener* listener,
	const MemoryIcons* icons)
	:
	GlassBoardView("memory board", "Memory"),
	fListener(listener),
	fGame(NULL),
	fRing(0),
	fShowRing(false)
{
	fScene.SetIcons(icons);
}


MemoryView::~MemoryView()
{
	// The render thread must not build this scene while it goes.
	StopAndJoin();
}


void
MemoryView::SetGame(const MemoryPlay::Game* game)
{
	fGame = game;
	fRing = 0;
	Sync(false);
}


void
MemoryView::Sync(bool animate)
{
	MemorySnapshot snapshot;
	memset(&snapshot, 0, sizeof(snapshot));
	snapshot.side = MemoryPlay::kBeginnerSide;
	snapshot.ring = -1;
	if (fGame != NULL && fGame->Side() != 0) {
		snapshot.side = fGame->Side();
		for (uint32 i = 0; i < fGame->CardCount(); i++) {
			snapshot.faces[i] = fGame->Face(i);
			if (fGame->IsOpen(i))
				snapshot.flags[i] |= kCardOpen;
			if (fGame->IsFound(i))
				snapshot.flags[i] |= kCardFound;
		}
		if (fRing < 0 || (uint32)fRing >= fGame->CardCount())
			fRing = 0;
		if (fShowRing)
			snapshot.ring = fRing;
	}

	LockScene();
	fScene.SetSnapshot(snapshot, animate, system_time());
	UnlockScene();
	WakeScene();
}


void
MemoryView::Match(int32 first, int32 second)
{
	LockScene();
	fScene.Match(first, second, system_time());
	UnlockScene();
	WakeScene();
}


void
MemoryView::Miss(int32 first, int32 second)
{
	LockScene();
	fScene.Miss(first, second, system_time());
	UnlockScene();
	WakeScene();
}


void
MemoryView::StartParty(int32 card)
{
	LockScene();
	fScene.StartParty(card, system_time());
	UnlockScene();
	WakeScene();
}


void
MemoryView::FadeBoard(bool out)
{
	LockScene();
	fScene.FadeBoard(out, system_time());
	UnlockScene();
	WakeScene();
}


void
MemoryView::MoveRing(int32 dx, int32 dy)
{
	if (fGame == NULL)
		return;
	// The first push only shows the ring where it is.
	if (fShowRing)
		fRing = MemoryPlay::move_ring(fRing, dx, dy, fGame->Side());
	fShowRing = true;
	Sync(true);
}


void
MemoryView::ChooseRing()
{
	if (!fShowRing) {
		fShowRing = true;
		Sync(true);
		return;
	}
	if (fListener != NULL)
		fListener->BoardChoose(fRing);
}


// #pragma mark - input


void
MemoryView::AttachedToWindow()
{
	GlassBoardView::AttachedToWindow();
	Sync(false);
	MakeFocus(true);
}


void
MemoryView::MouseDown(BPoint where)
{
	// A click picks a card; a finger on a touch screen comes as the same
	// messages (docs/design/PAIRS.md, "Controls").
	MakeFocus(true);
	LockScene();
	int32 card = fScene.Layout().CardAt(where.x, where.y);
	UnlockScene();
	if (card < 0)
		return;
	fRing = card;
	if (fShowRing) {
		// The mouse takes over from the keyboard.
		fShowRing = false;
		Sync(true);
	}
	if (fListener != NULL)
		fListener->BoardChoose(card);
}


void
MemoryView::KeyDown(const char* bytes, int32 numBytes)
{
	// The arrows move the yellow ring, Space or Enter turn the card.
	switch (bytes[0]) {
		case B_UP_ARROW:
			be_app->ObscureCursor();
			MoveRing(0, -1);
			return;
		case B_DOWN_ARROW:
			be_app->ObscureCursor();
			MoveRing(0, 1);
			return;
		case B_LEFT_ARROW:
			be_app->ObscureCursor();
			MoveRing(-1, 0);
			return;
		case B_RIGHT_ARROW:
			be_app->ObscureCursor();
			MoveRing(1, 0);
			return;
		case B_SPACE:
		case B_ENTER:
			be_app->ObscureCursor();
			ChooseRing();
			return;
	}
	GlassBoardView::KeyDown(bytes, numBytes);
}


// #pragma mark - the scene


SceneState
MemoryView::BuildScene(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	return fScene.Build(now, atlas, quads);
}


void
MemoryView::SceneSizeChanged(float width, float height)
{
	fScene.SetSize(width, height);
}


void
MemoryView::SceneColorsChanged(bool dark, rgb_color /*panel*/)
{
	fScene.SetDark(dark);
}


// #pragma mark - layout


BSize
MemoryView::MinSize()
{
	return BSize(299, 299);
}


BSize
MemoryView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


BSize
MemoryView::PreferredSize()
{
	// The board of the sketch, 480 at font size 12.
	float side = roundf(be_plain_font->Size() / 12 * 480) - 1;
	return BSize(side, side);
}


bool
MemoryView::HasHeightForWidth()
{
	return true;
}


void
MemoryView::GetHeightForWidth(float width, float* min, float* max,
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
