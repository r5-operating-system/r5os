/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window that the games share.
 */


#include "GameWindow.h"

#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>

#include <GameController.h>
#include <GameTime.h>
#include <R5Icons.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <string.h>

#include <algorithm>

#include <GameSettings.h>

#include "TopView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "GameWindow"


using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreList;
using BGameKit::BHighScoreView;


namespace {


enum {
	kMsgButton = 'gwbt',
		// "button": int32
	kMsgSize = 'gwsz',
		// "size": int32
	kMsgHelp = 'gwhl',
	kMsgScoresFaded = 'gwsf',
	kMsgTick = 'gwtk',
	kMsgSave = 'gwsv',
	kMsgPoll = 'gwpl'
};

const char* const kOwnedSettings[] = { "window frame", "size", "game" };
	// the high scores in the file are BHighScoreList's

const bigtime_t kSaveDelay = 1000000;
const float kInset = 14;
const float kSpacing = 10;
	// as the other games


}	// namespace


GameWindow::GameWindow(const char* title, const char* settingsName,
	GameField* field)
	:
	BWindow(BRect(0, 0, 399, 399), title, B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_QUIT_ON_WINDOW_CLOSE
			| B_AUTO_UPDATE_SIZE_LIMITS),
	fSettingsName(settingsName),
	fField(field),
	fTop(new TopView()),
	fCards(NULL),
	fSize(0),
	fHasScores(false),
	fOrder(BGameKit::B_HIGH_SCORE_HIGHER_FIRST),
	fScoreView(NULL),
	fScoreCard(NULL),
	fNewPlace(-1),
	fHasRestart(false),
	fHasClock(false),
	fActive(false),
	fMinimized(false),
	fEnded(false),
	fWon(false),
	fPlaced(false),
	fClosing(false),
	fSaveRunner(NULL)
{
	std::fill(fButtons, fButtons + kButtonCount, (BToolButton*)NULL);
	BAppearanceKit::set_window_glass(this, true);
	fField->SetListener(this);
	fField->SetRendererTarget(BMessenger(this));
	fClock.SetTarget(BMessenger(this), kMsgTick);
}


GameWindow::~GameWindow()
{
	delete fSaveRunner;
	delete fScoreCard;
	fController.Close();
	if (fScoreView != NULL)
		fScoreView->SetList(NULL);
	std::map<BString, BHighScoreList*>::iterator list;
	for (list = fLists.begin(); list != fLists.end(); list++)
		delete list->second;
}


void
GameWindow::AddSize(const char* name, const char* variant)
{
	GameSize size;
	size.name = name;
	size.variant = variant;
	fSizes.push_back(size);
}


void
GameWindow::AddButton(GameButton button, int32 glyph, const char* tip)
{
	BMessage* message = new BMessage(kMsgButton);
	message->AddInt32("button", button);
	fButtons[button] = new BToolButton("button", glyph, message);
	fButtons[button]->SetToolTip(tip);
	fButtonOrder.push_back(button);
}


void
GameWindow::AddTextButton(GameButton button, const char* label,
	const char* tip)
{
	BMessage* message = new BMessage(kMsgButton);
	message->AddInt32("button", button);
	fButtons[button] = new BToolButton("button", label, message);
	fButtons[button]->SetToolTip(tip);
	fButtonOrder.push_back(button);
}


void
GameWindow::UseScores(BGameKit::high_score_order order, bool times,
	const char* title, const char* scoreHead, const char* detailHead)
{
	fHasScores = true;
	fOrder = order;
	fScoreTitle = title;
	fScoreView = new BHighScoreView("best results");
	fScoreView->SetTarget(BMessenger(this));
	fScoreView->SetScoreFormat(times ? BGameKit::B_HIGH_SCORE_DETAIL_TIME
		: BGameKit::B_HIGH_SCORE_DETAIL_NUMBER, scoreHead);
	fScoreView->SetDetail(detailHead != NULL
			? BGameKit::B_HIGH_SCORE_DETAIL_NUMBER
			: BGameKit::B_HIGH_SCORE_DETAIL_NONE,
		detailHead != NULL ? detailHead : "");
}


BString
GameWindow::Variant() const
{
	return fSizes[fSize].variant;
}


BString
GameWindow::ScoresName() const
{
	return SizeName().ToUpper();
}


BHighScoreList*
GameWindow::_List() const
{
	BHighScoreList*& list = fLists[Variant()];
	if (list == NULL) {
		list = new BHighScoreList(fSettingsName, Variant());
		list->SetOrder(fOrder);
	}
	return list;
}


void
GameWindow::Begin()
{
	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fField);
	if (fScoreView != NULL) {
		fCards->AddView(fScoreView);
		fScoreCard = new BestTimesCard(fCards, fScoreView, BMessenger(this),
			kMsgScoresFaded);
	}
	fCards->SetVisibleItem((int32)0);

	AddButton(kButtonMore, R5_GLYPH_MORE, B_TRANSLATE("More"));
	BGroupView* bar = new BGroupView(B_HORIZONTAL, kSpacing);
	bar->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	for (size_t i = 0; i < fButtonOrder.size(); i++)
		bar->GroupLayout()->AddView(fButtons[fButtonOrder[i]]);
	bar->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());

	BLayoutBuilder::Group<>(this, B_VERTICAL, kSpacing)
		.SetInsets(kInset)
		.Add(fTop)
		.Add(cards)
		.Add(bar);

	// Alt is R5's command key.
	const struct {
		char		key;
		uint32		modifiers;
		GameButton	button;
	} kKeys[] = {
		{ 'Z', 0, kButtonUndo },
		{ 'Z', B_SHIFT_KEY, kButtonRedo },
		{ 'R', 0, kButtonRestart },
		{ 'N', 0, kButtonNew },
		{ 'H', 0, kButtonScores }
	};
	for (size_t i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++) {
		if (fButtons[kKeys[i].button] == NULL
			&& (kKeys[i].button != kButtonRestart || !fHasRestart))
			continue;
		BMessage* message = new BMessage(kMsgButton);
		message->AddInt32("button", kKeys[i].button);
		AddShortcut(kKeys[i].key, B_COMMAND_KEY | kKeys[i].modifiers,
			message);
	}
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));

	_LoadSettings();
	if (fPlaced)
		keep_game_window_on_screen(this);
	else {
		ResizeToPreferred();
		BSize largest;
		const BRect room = game_window_room(this, largest);
		ResizeTo(std::min(Frame().Width(), largest.width),
			std::min(Frame().Height(), largest.height));
		CenterIn(room);
	}
}


void
GameWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Every view lets the window's glass show through.
		BAppearanceKit::set_view_glass(fCards->Owner(), true);
		BAppearanceKit::set_view_glass(fField, true);
		BAppearanceKit::set_view_glass(fTop, true);
		if (fScoreView != NULL)
			BAppearanceKit::set_view_glass(fScoreView, true);
		BAppearanceKit::set_view_glass(fButtons[kButtonMore]->Parent(),
			true);
		for (size_t i = 0; i < fButtonOrder.size(); i++)
			BAppearanceKit::set_view_glass(fButtons[fButtonOrder[i]], true);
		fField->StartRendering();
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));
}


bool
GameWindow::QuitRequested()
{
	if (!fClosing) {
		fClosing = true;
		BGameController::StopWatching(BMessenger(this));
		if (fScoreView != NULL && fScoreView->IsEnteringName())
			fScoreView->FinishNameEntry();
		fClock.Run(false);
		_SaveSettings();
		fController.StopRumble();
	}
	// The render thread lets go of the window surface first; it sends
	// kMsgRendererStopped, and that ends the game.
	return fField->StopRendering();
}


void
GameWindow::WindowActivated(bool active)
{
	fActive = active;
	if (!active) {
		fController.StopRumble();
		fController.Reset();
	}
	_UpdateClock();
	Activated(active);
	BWindow::WindowActivated(active);
}


void
GameWindow::Minimize(bool minimize)
{
	fMinimized = minimize;
	_UpdateClock();
	if (minimize)
		Activated(false);
	fField->SetMinimized(minimize);
	BWindow::Minimize(minimize);
}


// #pragma mark - what a game may leave out


bool
GameWindow::StepMoves(MoveStep /*step*/)
{
	return false;
}


void
GameWindow::CheckGame()
{
}


void
GameWindow::FieldEvents(uint32 /*events*/)
{
}


void
GameWindow::ButtonPressed()
{
}


bool
GameWindow::LoadGame(const BMessage& /*game*/)
{
	return false;
}


void
GameWindow::SaveGame(BMessage& /*game*/)
{
}


void
GameWindow::LoadChoices(const BMessage& /*game*/)
{
}


void
GameWindow::SaveChoices(BMessage& /*game*/)
{
}


void
GameWindow::AddToMenu(BMenu* /*menu*/)
{
}


void
GameWindow::Activated(bool /*active*/)
{
}


void
GameWindow::HandleController(uint32 pressed, int32 direction)
{
	switch (direction) {
		case kStickLeft:
			fField->PushCursor(-1, 0);
			break;
		case kStickRight:
			fField->PushCursor(1, 0);
			break;
		case kStickUp:
			fField->PushCursor(0, -1);
			break;
		case kStickDown:
			fField->PushCursor(0, 1);
			break;
	}
	if (IsDown(pressed, B_CONTROLLER_BUTTON_A))
		fField->PushButton();
	else if (IsDown(pressed, B_CONTROLLER_BUTTON_B))
		GoThroughMoves(kOneBack);
	else if (IsDown(pressed, B_CONTROLLER_BUTTON_X))
		GoThroughMoves(kOneForward);
}


// #pragma mark - the game


void
GameWindow::FieldChanged()
{
	CheckGame();
	Update();
	SaveSoon();
}


void
GameWindow::GoThroughMoves(MoveStep step)
{
	// A lost game goes on from an earlier move; a won one is done.
	if ((fEnded && fWon) || !StepMoves(step))
		return;
	if (fEnded) {
		fEnded = false;
		fField->HideCard();
		_UpdateClock();
	}
	FieldChanged();
}


void
GameWindow::SetTop(const char* left, const char* leftNote, const char* right,
	const char* rightNote)
{
	fTop->SetTexts(left, leftNote, right, rightNote);
}


void
GameWindow::EnableButton(GameButton button, bool enabled)
{
	if (fButtons[button] != NULL)
		fButtons[button]->SetEnabled(enabled);
}


BString
GameWindow::SizeName() const
{
	return fSizes.empty() ? BString() : fSizes[fSize].name;
}


int64
GameWindow::BestScore() const
{
	BGameKit::high_score_entry entry;
	if (!fHasScores || _List()->GetEntry(0, &entry) != B_OK)
		return 0;
	return entry.score;
}


BString
GameWindow::ClockText() const
{
	char text[32];
	BGameKit::format_game_time(fClock.Elapsed() / 1000000, text,
		sizeof(text));
	return text;
}


void
GameWindow::Rumble(BGameKit::rumble_pattern pattern, float strength)
{
	if (fActive)
		fController.Rumble(pattern, strength);
}


void
GameWindow::ShowHelpTexts(const HelpText* texts, size_t count)
{
	(new HelpWindow(Frame(), texts, count))->Show();
}


void
GameWindow::StartNewGame()
{
	_CloseScores();
	fNewPlace = -1;
	fEnded = false;
	fField->HideCard();
	fClock.Reset();
	NewGame();
	_UpdateClock();
	Update();
	SaveSoon();
}


void
GameWindow::EndGame(const char* title, const char* text, const char* action,
	bool won, int64 score, int64 detail)
{
	fEnded = true;
	fWon = won;
	_UpdateClock();
	Rumble(won ? BGameKit::B_RUMBLE_WAVE : BGameKit::B_RUMBLE_DOUBLE_PULSE);
	if (fHasScores && score > 0) {
		char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
		BHighScoreList* list = _List();
		fNewPlace = BestTimesCard::ListWin(list, score, detail, name,
			sizeof(name));
		if (fNewPlace >= 0) {
			// Saved at once, so it is not lost when the window closes
			// before a name is typed.
			fNewName = name;
			list->Save();
		}
	}
	fField->ShowCard(title, text, action, won);
}


void
GameWindow::CardChosen()
{
	if (fNewPlace >= 0)
		_ShowScores();
	else
		StartNewGame();
}


void
GameWindow::_UpdateClock()
{
	fClock.Run(fHasClock && fActive && !fMinimized && !fEnded && !fClosing
		&& (fScoreCard == NULL || !fScoreCard->IsShown()));
}


// #pragma mark - the best results


void
GameWindow::_ShowScores()
{
	if (fScoreCard == NULL || fScoreCard->IsShown())
		return;
	BString title(fScoreTitle);
	if (fSizes.size() > 1)
		title << " " << ScoresName();
	fScoreCard->Show(_List(), title);
	fField->Fade(true);
	if (fNewPlace >= 0)
		fScoreView->StartNameEntry(fNewPlace, fNewName);
	fNewPlace = -1;
	_UpdateClock();
	Activated(false);
}


void
GameWindow::_CloseScores()
{
	if (fScoreCard == NULL || !fScoreCard->Close())
		return;
	fField->Fade(false);
	fField->MakeFocus(true);
	_UpdateClock();
}


// #pragma mark - menus


void
GameWindow::_FillSizes(BMenu* menu) const
{
	for (size_t i = 0; i < fSizes.size(); i++) {
		BMessage* message = new BMessage(kMsgSize);
		message->AddInt32("size", i);
		BMenuItem* item = new BMenuItem(fSizes[i].name, message);
		item->SetMarked((int32)i == fSize);
		menu->AddItem(item);
	}
}


void
GameWindow::_OpenUnder(BMenu* menu, GameButton button)
{
	menu->SetTargetForItems(this);
	BPopUpMenu* popUp = static_cast<BPopUpMenu*>(menu);
	popUp->SetAsyncAutoDestruct(true);
	const BRect frame = fButtons[button]->ConvertToScreen(
		fButtons[button]->Bounds());
	popUp->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}


void
GameWindow::_ShowSizes()
{
	BPopUpMenu* menu = new BPopUpMenu("sizes", false, false);
	_FillSizes(menu);
	_OpenUnder(menu, kButtonSizes);
}


void
GameWindow::_ShowMore()
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	const size_t own = fSizes.size() > 1 && fButtons[kButtonSizes] == NULL
		? 1 : 0;
	if (own > 0) {
		_FillSizes(menu);
		menu->AddSeparatorItem();
	}
	const int32 before = menu->CountItems();
	if (fHasRestart) {
		BMessage* restart = new BMessage(kMsgButton);
		restart->AddInt32("button", kButtonRestart);
		menu->AddItem(new BMenuItem(B_TRANSLATE("Start again"), restart,
			'R'));
	}
	AddToMenu(menu);
	if (menu->CountItems() > before)
		menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Help"),
		new BMessage(kMsgHelp)));
	BString about(B_TRANSLATE("About %game%" B_UTF8_ELLIPSIS));
	about.ReplaceFirst("%game%", Title());
	menu->AddItem(new BMenuItem(about, new BMessage(B_ABOUT_REQUESTED),
		'?'));
	_OpenUnder(menu, kButtonMore);
}


void
GameWindow::_ChooseSize(int32 size)
{
	if (size < 0 || size >= (int32)fSizes.size() || size == fSize)
		return;
	fSize = size;
	StartNewGame();
}


// #pragma mark - settings


void
GameWindow::_LoadSettings()
{
	BMessage settings;
	load_game_settings(fSettingsName, settings);
	fSize = std::max((int32)0, std::min(settings.GetInt32("size", fSize),
		(int32)fSizes.size() - 1));
	BMessage game;
	settings.FindMessage("game", &game);
	LoadChoices(game);
	if (LoadGame(game))
		fClock.Reset(std::max((int64)0, game.GetInt64("clock", 0)));
	else
		NewGame();
	CheckGame();
	Update();

	BRect frame;
	fPlaced = settings.FindRect("window frame", &frame) == B_OK
		&& frame.IsValid() && frame.Width() >= 200;
	if (fPlaced) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}
}


void
GameWindow::_SaveSettings()
{
	delete fSaveRunner;
	fSaveRunner = NULL;
	BMessage settings;
	settings.AddRect("window frame", Frame());
	settings.AddInt32("size", fSize);
	BMessage game;
	SaveChoices(game);
	// A game that is over is not taken up again.
	if (!fEnded)
		SaveGame(game);
	if (fHasClock && !fEnded)
		game.AddInt64("clock", fClock.Elapsed());
	settings.AddMessage("game", &game);
	save_game_settings(fSettingsName, settings, kOwnedSettings,
		sizeof(kOwnedSettings) / sizeof(kOwnedSettings[0]));
}


void
GameWindow::SaveSoon()
{
	// One write for a row of quick moves.
	if (fSaveRunner != NULL || fClosing)
		return;
	BMessage save(kMsgSave);
	fSaveRunner = new BMessageRunner(BMessenger(this), &save, kSaveDelay, 1);
}


// #pragma mark - messages


void
GameWindow::_PollController()
{
	if (!fController.IsOpen() || !fActive)
		return;
	uint32 pressed;
	int32 stick;
	if (!fController.Poll(pressed, stick))
		return;
	if (fScoreCard != NULL && fScoreCard->IsShown()) {
		if (IsDown(pressed, B_CONTROLLER_BUTTON_A)
			|| IsDown(pressed, B_CONTROLLER_BUTTON_B)) {
			if (fEnded)
				StartNewGame();
			else
				_CloseScores();
		}
		return;
	}
	if (IsDown(pressed, B_CONTROLLER_BUTTON_Y) && fScoreCard != NULL) {
		_ShowScores();
		return;
	}
	HandleController(pressed, ControllerInput::Direction(pressed, stick));
}


void
GameWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgButton:
		{
			const int32 button = message->GetInt32("button", -1);
			if (button != kButtonScores && button != kButtonMore)
				_CloseScores();
			switch (button) {
				case kButtonUndo:
					GoThroughMoves(kOneBack);
					break;
				case kButtonRedo:
					GoThroughMoves(kOneForward);
					break;
				case kButtonRestart:
					GoThroughMoves(kToStart);
					break;
				case kButtonNew:
					StartNewGame();
					break;
				case kButtonCheck:
					ButtonPressed();
					break;
				case kButtonSizes:
					_ShowSizes();
					break;
				case kButtonScores:
					if (fScoreCard == NULL)
						break;
					if (!fScoreCard->IsShown())
						_ShowScores();
					else if (fEnded)
						StartNewGame();
					else
						_CloseScores();
					break;
				case kButtonMore:
					_ShowMore();
					break;
			}
			break;
		}
		case kMsgSize:
			_ChooseSize(message->GetInt32("size", -1));
			break;
		case kMsgHelp:
			ShowHelp();
			break;
		case B_ABOUT_REQUESTED:
			be_app->PostMessage(B_ABOUT_REQUESTED);
			break;

		case kMsgScoresFaded:
			if (fScoreCard != NULL)
				fScoreCard->Faded();
			break;
		case BGameKit::B_HIGH_SCORE_NEW_GAME_REQUESTED:
			StartNewGame();
			break;
		case BGameKit::B_HIGH_SCORE_CLOSE_REQUESTED:
			if (fEnded)
				StartNewGame();
			else
				_CloseScores();
			break;

		case GameField::kMsgFieldEvents:
			FieldEvents(message->GetUInt32("events", 0));
			break;
		case kMsgTick:
			Update();
			break;
		case kMsgSave:
			_SaveSettings();
			break;

		case kMsgPoll:
			_PollController();
			break;
		case B_GAME_CONTROLLER_ADDED:
			fController.Open(BMessenger(this), kMsgPoll);
			break;
		case B_GAME_CONTROLLER_REMOVED:
		{
			const char* device;
			if (fController.IsOpen()
				&& message->FindString("device", &device) == B_OK
				&& strcmp(device, fController.DeviceName()) == 0) {
				fController.Close();
				fController.Open(BMessenger(this), kMsgPoll);
			}
			break;
		}

		case kMsgRendererStopped:
			fField->JoinRenderThread();
			// The surface is let go: now the application may quit, which
			// asks this window again. This also finishes a quit that came
			// from the application (Alt+Q, shut down).
			if (fClosing)
				be_app->PostMessage(B_QUIT_REQUESTED);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
