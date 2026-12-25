/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the window's More menu, the saved games in it, and the full
 * screen.
 */


#include "TinRocketWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <GroupLayout.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Screen.h>

#include "GameView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TinRocketWindow"


using namespace TinRocket;


BMenu*
TinRocketWindow::_MakeSlotMenu(const char* label, uint32 what)
{
	BMenu* menu = new BMenu(label);
	for (int32 slot = SavedGames::kFirstSlot; slot <= SavedGames::kLastSlot;
			slot++) {
		BString text(fSaves.Has(slot)
			? B_TRANSLATE("%slot%: score %score%, levels done: %levels%")
			: B_TRANSLATE("%slot%: empty"));
		BString number;
		text.ReplaceFirst("%slot%", number << slot);
		if (fSaves.Has(slot)) {
			number = "";
			text.ReplaceFirst("%score%", number << fSaves.At(slot).score);
			number = "";
			text.ReplaceFirst("%levels%",
				number << fSaves.At(slot).CountLevels());
		}
		BMessage* message = new BMessage(what);
		message->AddInt32("slot", slot);
		BMenuItem* item = new BMenuItem(text, message);
		item->SetEnabled(what == kMsgSaveGame || fSaves.Has(slot));
		menu->AddItem(item);
	}
	menu->SetTargetForItems(this);
	return menu;
}


void
TinRocketWindow::_ShowMoreMenu()
{
	const bool wasPaused = fCard == kPauseCard;
	_Pause();
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	// The game stands still while the menu is open, and stays so after it.
	BMessage* pauseMessage = new BMessage(kMsgPause);
	pauseMessage->AddBool("stay", !wasPaused);
	BMenuItem* pause = new BMenuItem(wasPaused ? B_TRANSLATE("Continue")
		: B_TRANSLATE("Pause"), pauseMessage, 'P');
	pause->SetEnabled(fCard == kPauseCard);
	menu->AddItem(pause);
	BMenuItem* full = new BMenuItem(B_TRANSLATE("Full screen"),
		new BMessage(kMsgFullScreen), B_ENTER);
	full->SetMarked(fFullScreen);
	menu->AddItem(full);
	menu->AddSeparatorItem();

	BMenu* save = _MakeSlotMenu(B_TRANSLATE("Save game"), kMsgSaveGame);
	save->SetEnabled(!fGame.IsOnTitle() && !fEnded);
	menu->AddItem(save);
	menu->AddItem(_MakeSlotMenu(B_TRANSLATE("Open game"), kMsgOpenGame));
	menu->AddSeparatorItem();

	BMenuItem* sound = new BMenuItem(B_TRANSLATE("Sound"),
		new BMessage(kMsgSound));
	sound->SetMarked(fSound.IsEnabled());
	menu->AddItem(sound);
	BMenuItem* folder = new BMenuItem(
		B_TRANSLATE("Choose other game files" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOtherFolder));
	menu->AddItem(folder);
	menu->AddSeparatorItem();
	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About Tin Rocket" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED));
	menu->AddItem(about);

	menu->SetTargetForItems(this);
	folder->SetTarget(be_app);
	about->SetTarget(be_app);
	menu->SetAsyncAutoDestruct(true);
	BRect frame = fButtons[2]->ConvertToScreen(fButtons[2]->Bounds());
	menu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}


void
TinRocketWindow::_ToggleFullScreen()
{
	// As Haiku's MediaPlayer: the window as large as the screen, its tab and
	// border outside it. The row with the score stays.
	fFullScreen = !fFullScreen;
	BGroupLayout* layout = (BGroupLayout*)ChildAt(0)->GetLayout();
	if (fFullScreen) {
		fFrame = Frame();
		fButtonRow->Hide();
		layout->SetInsets(0);
		layout->SetSpacing(0);
		SetFlags(Flags() | B_NOT_RESIZABLE | B_NOT_MOVABLE);
		BRect screen = BScreen(this).Frame();
		MoveTo(screen.LeftTop());
		ResizeTo(screen.Width(), screen.Height());
		Activate();
	} else {
		SetFlags(Flags() & ~(B_NOT_RESIZABLE | B_NOT_MOVABLE));
		fButtonRow->Show();
		layout->SetInsets(kWindowInset);
		layout->SetSpacing(kWindowSpacing);
		MoveTo(fFrame.LeftTop());
		ResizeTo(fFrame.Width(), fFrame.Height());
	}
}


bool
TinRocketWindow::_HasGame() const
{
	return !fEnded && (!fGame.IsOnTitle() || fSaves.Has(SavedGames::kCurrent));
}


void
TinRocketWindow::_Ask(const char* text, const char* button,
	const BMessage& then)
{
	BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Tin Rocket"), text,
		B_TRANSLATE("Cancel"), button, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	BMessage* answer = new BMessage(kMsgAnswer);
	answer->AddMessage("then", &then);
	alert->Go(new BInvoker(answer, this));
}
