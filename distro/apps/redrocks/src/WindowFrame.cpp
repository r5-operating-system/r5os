/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Red Rocks: what is where, the menu, the size and the full
 * screen.
 */


#include "RedRocksWindow.h"

#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <DateTimeFormat.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Screen.h>

#include <math.h>

#include <algorithm>

#include <BestTimesCard.h>
#include <GameSettings.h>
#include <HighScoreView.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include "PictureView.h"
#include "StatusView.h"
#include "WindowMessages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RedRocksWindow"


using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreView;


static const float kInset = 14;
static const float kSpacing = 10;
	// as R5's other games
static const float kFullScreenSpace = 4;
static const float kFirstZoom = 2;


void
RedRocksWindow::_BuildLayout()
{
	BAppearanceKit::set_window_glass(this, true);

	fStatus = new StatusView(*fData);
	fPicture = new PictureView();
	fScoresView = new BHighScoreView("high scores");
	fScoresView->SetTarget(BMessenger(this));
	fScoresView->SetDetail(BGameKit::B_HIGH_SCORE_DETAIL_NUMBER,
		B_TRANSLATE_COMMENT("LEVELS",
			"Column head of the high scores, in capitals A to Z only"));

	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fPicture);
	fCards->AddView(fScoresView);
	fCards->SetVisibleItem((int32)0);
	fScores = new BestTimesCard(fCards, fScoresView, BMessenger(this),
		kMsgFaded);

	fButtons[0] = new BToolButton("new game", R5_GLYPH_RELOAD,
		new BMessage(kMsgNewGame));
	fButtons[0]->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	fButtons[1] = new BToolButton("high scores button", R5_GLYPH_TROPHY,
		new BMessage(kMsgHighScores));
	fButtons[1]->SetToolTip(B_TRANSLATE("High scores (Alt+H)"));
	fButtons[2] = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	fButtons[2]->SetToolTip(
		B_TRANSLATE("More: full screen, saved games, sound, help"));

	BLayoutBuilder::Group<>(this, B_VERTICAL, kSpacing)
		.SetInsets(kInset)
		.Add(fStatus, 0)
		.Add(cards, 1)
		.AddGroup(B_HORIZONTAL, kSpacing, 0)
			.AddGlue()
			.Add(fButtons[0])
			.Add(fButtons[1])
			.Add(fButtons[2])
			.AddGlue()
			.End();

	// Alt is R5's command key.
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewGame));
	AddShortcut('H', B_COMMAND_KEY, new BMessage(kMsgHighScores));
	AddShortcut('S', B_COMMAND_KEY, new BMessage(kMsgSound));
	AddShortcut(B_ENTER, B_COMMAND_KEY, new BMessage(kMsgFullScreen));
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));
}


void
RedRocksWindow::_FitWindow()
{
	if (fSettings.frame.IsValid()) {
		MoveTo(fSettings.frame.LeftTop());
		ResizeTo(fSettings.frame.Width(), fSettings.frame.Height());
		keep_game_window_on_screen(this);
		return;
	}

	// The picture without a border: twice as large or a little less, in
	// whole pixels of the screen, and smaller where the screen has no room.
	float scale = 1;
	if (r5_window_scale(this, &scale) != B_OK || scale <= 0)
		scale = 1;
	float bar = 0;
	for (BToolButton* button : fButtons)
		bar = std::max(bar, button->PreferredSize().height);
	const BSize chrome(2 * kInset, 2 * kInset + 2 * kSpacing
		+ fStatus->PreferredSize().height + 1 + bar + 1);
	BSize room;
	const BRect usable = game_window_room(this, room);
	int32 zoom = std::max((int32)1, (int32)floorf(kFirstZoom * scale));
	BSize size;
	for (;; zoom--) {
		size = PictureView::SizeFor(zoom, scale);
		size.width += chrome.width;
		size.height += chrome.height;
		if (zoom == 1 || (size.width <= room.width
				&& size.height <= room.height))
			break;
	}
	ResizeTo(ceilf(size.width), ceilf(size.height));
	CenterIn(usable);
	keep_game_window_on_screen(this);
}


void
RedRocksWindow::_SetFullScreen(bool full)
{
	if (full == fFullScreen)
		return;
	fFullScreen = full;
	BGroupLayout* layout = dynamic_cast<BGroupLayout*>(GetLayout());
	if (layout != NULL) {
		layout->SetInsets(full ? kFullScreenSpace : kInset);
		layout->SetSpacing(full ? kFullScreenSpace : kSpacing);
	}
	if (full) {
		fWindowedFrame = Frame();
		SetLook(B_NO_BORDER_WINDOW_LOOK);
		SetFlags(Flags() | B_NOT_RESIZABLE | B_NOT_MOVABLE);
		const BRect screen = BScreen(this).Frame();
		MoveTo(screen.LeftTop());
		ResizeTo(screen.Width(), screen.Height());
	} else {
		SetFlags(Flags() & ~(B_NOT_RESIZABLE | B_NOT_MOVABLE));
		SetLook(B_TITLED_WINDOW_LOOK);
		MoveTo(fWindowedFrame.LeftTop());
		ResizeTo(fWindowedFrame.Width(), fWindowedFrame.Height());
		keep_game_window_on_screen(this);
	}
}


void
RedRocksWindow::_ShowMoreMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	const bool playing = fSession.IsPlaying();

	BMenuItem* pause = new BMenuItem(B_TRANSLATE("Pause"),
		new BMessage(kMsgPause));
	pause->SetMarked(fShown == kPause);
	pause->SetEnabled(playing && fShown == kPause);
	menu->AddItem(pause);
	BMenuItem* full = new BMenuItem(B_TRANSLATE("Full screen"),
		new BMessage(kMsgFullScreen), B_ENTER);
	full->SetMarked(fFullScreen);
	menu->AddItem(full);
	menu->AddSeparatorItem();

	const struct {
		const char*	label;
		uint32		message;
	} kMenus[] = {
		{ B_TRANSLATE("Save game"), kMsgSaveGame },
		{ B_TRANSLATE("Open game"), kMsgOpenGame }
	};
	for (const auto& entry : kMenus) {
		const bool save = entry.message == kMsgSaveGame;
		BMenu* places = new BMenu(entry.label);
		for (int32 i = 0; i < kSavedGameCount; i++) {
			const SavedGame& saved = fSettings.places[i];
			BString label;
			if (saved.used) {
				BString date;
				BDateTimeFormat().Format(date, (time_t)saved.time,
					B_SHORT_DATE_FORMAT, B_SHORT_TIME_FORMAT);
				label = B_TRANSLATE("%number%. %score% points, %date%");
				label.ReplaceFirst("%score%",
					BString() << saved.game.score);
				label.ReplaceFirst("%date%", date);
			} else
				label = B_TRANSLATE("%number%. Empty");
			label.ReplaceFirst("%number%", BString() << i + 1);
			BMessage* message = new BMessage(entry.message);
			message->AddInt32("place", i);
			BMenuItem* item = new BMenuItem(label, message);
			item->SetEnabled(save || saved.used);
			places->AddItem(item);
		}
		places->SetTargetForItems(this);
		menu->AddItem(places);
		places->Superitem()->SetEnabled(!save || playing);
	}
	menu->AddSeparatorItem();

	BMenuItem* sound = new BMenuItem(B_TRANSLATE("Sound"),
		new BMessage(kMsgSound), 'S');
	sound->SetMarked(fSettings.sound);
	menu->AddItem(sound);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Story"),
		new BMessage(kMsgStory)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Help"),
		new BMessage(kMsgHelp)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(
		B_TRANSLATE("Choose other game files" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOtherFiles)));
	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About Red Rocks" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED), '?');
	menu->AddItem(about);
	menu->SetTargetForItems(this);
	about->SetTarget(be_app);
	menu->SetAsyncAutoDestruct(true);
	const BRect frame = fButtons[2]->ConvertToScreen(fButtons[2]->Bounds());
	menu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}
