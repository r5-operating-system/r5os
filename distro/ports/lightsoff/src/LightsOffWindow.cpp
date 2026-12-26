/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Lights Off.
 */


#include "LightsOffWindow.h"

#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <StringFormat.h>

#include <GameController.h>
#include <R5Icons.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <string.h>

#include <algorithm>

#include <GameSettings.h>
#include <HelpWindow.h>
#include <TopView.h>

#include "LevelsView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "LightsOffWindow"


using BAppearanceKit::BToolButton;


namespace {


enum {
	kMsgUndo = 'loun',
	kMsgRedo = 'lord',
	kMsgRestart = 'lors',
	kMsgLevels = 'loll',
	kMsgMore = 'lomr',
	kMsgPlaySet = 'lops',
		// "set": int32
	kMsgBrowseSet = 'lobs',
		// "set": int32
	kMsgNewPuzzle = 'lonp',
	kMsgSounds = 'losn',
	kMsgHelp = 'lohl',
	kMsgFaded = 'lofd',
	kMsgSave = 'losv',
	kMsgPoll = 'lopl'
};

enum {
	kButtonUndo = 0,
	kButtonRedo,
	kButtonRestart,
	kButtonLevels,
	kButtonMore
};

enum {
	kSoundClick = 0,
	kSoundWin,
	kSoundTooMany,
	kSoundCount
};
const char* const kSoundFiles[kSoundCount] = { "click.wav", "fanfare.wav",
	"altwin.wav" };

const char* const kSettingsName = "LightsOff";
	// ~/config/settings/LightsOff, the file of 1.1 too
// The places in the packs, "levels" (the last random level of each side),
// "dimension", "lastpack" and "usesound" have the names and types of 1.1.
const char* const kOwnedSettings[] = { "window frame", "levels", "name",
	"dimension", "lastpack", "usesound", "finished", "level",
	"game lights", "game moves", "game at" };

const bigtime_t kSaveDelay = 1000000;
const bigtime_t kFadeLength = 190000;
	// the field, before the levels take its place
const float kInset = 14;
const float kSpacing = 10;
	// as the other games


}	// namespace


LightsOffWindow::LightsOffWindow()
	:
	BWindow(BRect(0, 0, 419, 539), B_TRANSLATE_SYSTEM_NAME("Lights Off"),
		B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS | B_QUIT_ON_WINDOW_CLOSE
			| B_AUTO_UPDATE_SIZE_LIMITS),
	fSet(0),
	fLevel(0),
	fSolved(false),
	fWon(false),
	fBrowsed(0),
	fLevelsShown(false),
	fSounds("media", kSoundFiles, kSoundCount),
	fActive(false),
	fClosing(false),
	fSaveRunner(NULL),
	fFadeRunner(NULL)
{
	for (int32 i = 0; i < Puzzles::kPackCount; i++) {
		fReached[i] = 0;
		fFinished[i] = false;
	}
	for (int32 i = 0; i < kSideCount; i++)
		fRandomLevel[i] = i + 1;

	BAppearanceKit::set_window_glass(this, true);

	fTop = new TopView();
	fField = new LightsView(this);
	fField->SetRendererTarget(BMessenger(this));

	BPopUpMenu* sets = new BPopUpMenu("sets");
	_FillSets(sets, kMsgBrowseSet, 0);
	fSetField = new BMenuField("set", NULL, sets);
	fLevels = new LevelsView();
	fLevelsCard = new BGroupView(B_VERTICAL, kSpacing);
	BLayoutBuilder::Group<>((BGroupView*)fLevelsCard)
		.Add(fSetField)
		.Add(fLevels);

	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fField);
	fCards->AddView(fLevelsCard);
	fCards->SetVisibleItem((int32)0);

	const struct {
		int32		glyph;
		uint32		what;
		const char*	tip;
	} kButtons[kButtonCount] = {
		{ R5_GLYPH_UNDO, kMsgUndo, B_TRANSLATE("Take a move back (Alt+Z)") },
		{ R5_GLYPH_REDO, kMsgRedo,
			B_TRANSLATE("Make the move again (Alt+Shift+Z)") },
		{ R5_GLYPH_RELOAD, kMsgRestart, B_TRANSLATE("Start again (Alt+R)") },
		{ R5_GLYPH_GRID, kMsgLevels, B_TRANSLATE("Levels (Alt+L)") },
		{ R5_GLYPH_MORE, kMsgMore,
			B_TRANSLATE("More: puzzles, sound, help") }
	};
	BGroupView* bar = new BGroupView(B_HORIZONTAL, kSpacing);
	bar->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	for (int32 i = 0; i < kButtonCount; i++) {
		fButtons[i] = new BToolButton("button", kButtons[i].glyph,
			new BMessage(kButtons[i].what));
		fButtons[i]->SetToolTip(kButtons[i].tip);
		bar->GroupLayout()->AddView(fButtons[i]);
	}
	bar->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());

	BLayoutBuilder::Group<>(this, B_VERTICAL, kSpacing)
		.SetInsets(kInset)
		.Add(fTop)
		.Add(cards)
		.Add(bar);

	// Alt is R5's command key.
	AddShortcut('Z', B_COMMAND_KEY, new BMessage(kMsgUndo));
	AddShortcut('Z', B_COMMAND_KEY | B_SHIFT_KEY, new BMessage(kMsgRedo));
	AddShortcut('R', B_COMMAND_KEY, new BMessage(kMsgRestart));
	AddShortcut('L', B_COMMAND_KEY, new BMessage(kMsgLevels));
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewPuzzle));
	AddShortcut('S', B_COMMAND_KEY, new BMessage(kMsgSounds));
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));

	if (_LoadSettings())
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


LightsOffWindow::~LightsOffWindow()
{
	delete fSaveRunner;
	delete fFadeRunner;
	fController.Close();
}


void
LightsOffWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Every view lets the window's glass show through.
		BView* glass[] = { fCards->Owner(), fField, fTop, fLevelsCard,
			fSetField, fSetField->MenuBar(), fLevels, fButtons[0]->Parent(),
			fButtons[0], fButtons[1], fButtons[2], fButtons[3],
			fButtons[4] };
		for (size_t i = 0; i < sizeof(glass) / sizeof(glass[0]); i++)
			BAppearanceKit::set_view_glass(glass[i], true);
		fField->StartRendering();
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));
}


bool
LightsOffWindow::QuitRequested()
{
	if (!fClosing) {
		fClosing = true;
		BGameController::StopWatching(BMessenger(this));
		_SaveSettings();
		fController.StopRumble();
	}
	// The render thread lets go of the window surface first; it sends
	// kMsgRendererStopped, and that ends Lights Off.
	return fField->StopRendering();
}


void
LightsOffWindow::WindowActivated(bool active)
{
	fActive = active;
	if (!active) {
		fController.StopRumble();
		fController.Reset();
	}
	BWindow::WindowActivated(active);
}


void
LightsOffWindow::Minimize(bool minimize)
{
	fField->SetMinimized(minimize);
	BWindow::Minimize(minimize);
}


// #pragma mark - packs and random puzzles


int32
LightsOffWindow::_SideOf(int32 set)
{
	return _IsPack(set) ? 5
		: LightGame::kMinSide + set - Puzzles::kPackCount;
}


int32
LightsOffWindow::_LevelsOf(int32 set)
{
	return _IsPack(set) ? Puzzles::pack_size(set)
		: Puzzles::random_levels(_SideOf(set));
}


BString
LightsOffWindow::_NameOf(int32 set)
{
	if (set == 0)
		return B_TRANSLATE_COMMENT("Classic", "A pack of puzzles");
	BString name;
	if (_IsPack(set)) {
		name = B_TRANSLATE("Puzzles of %count% moves");
		name.ReplaceFirst("%count%",
			BString() << Puzzles::pack_moves(set, 0));
	} else {
		name = B_TRANSLATE("Random %side% by %side%");
		name.ReplaceAll("%side%", BString() << _SideOf(set));
	}
	return name;
}


int32
LightsOffWindow::_Fewest() const
{
	return _IsPack(fSet) ? Puzzles::pack_moves(fSet, fLevel) : fLevel + 1;
}


int32
LightsOffWindow::_Limit() const
{
	return _IsPack(fSet) ? _Fewest() + Puzzles::kExtraMoves : 0;
}


int32
LightsOffWindow::_LastLevel(int32 set) const
{
	return _IsPack(set) ? fReached[set]
		: fRandomLevel[set - Puzzles::kPackCount];
}


// #pragma mark - the game


void
LightsOffWindow::_StartLevel(int32 set, int32 level)
{
	fSet = std::max((int32)0, std::min(set, (int32)kSetCount - 1));
	fLevel = std::max((int32)0, std::min(level, _LevelsOf(fSet) - 1));
	uint64 lights;
	if (_IsPack(fSet))
		lights = Puzzles::pack_lights(fSet, fLevel);
	else {
		fRandomLevel[fSet - Puzzles::kPackCount] = fLevel;
		lights = Puzzles::random_puzzle(_SideOf(fSet), _Fewest(),
			(uint64)system_time() ^ ((uint64)real_time_clock_usecs() << 20));
	}
	fGame.Start(_SideOf(fSet), lights);
	fSolved = false;
	fWon = false;
	fField->ShowGame(fGame, true);
	_ShowLevels(false);
	_UpdateTop();
	_UpdateButtons();
	_SaveSoon();
}


void
LightsOffWindow::LightPressed(int32 index)
{
	if (fSolved || fLevelsShown || !fGame.Press(index))
		return;
	fSounds.Play(kSoundClick);
	fField->Pressed(index);
	_AfterChange();
}


void
LightsOffWindow::GoThroughMoves(MoveStep step)
{
	if (fLevelsShown || (fSolved && step != kToStart))
		return;
	if (fSolved) {
		// The same puzzle once more, also a random one.
		fSolved = false;
		fWon = false;
		fField->HideCard();
	}
	bool changed = false;
	switch (step) {
		case kOneBack:
			changed = fGame.Undo();
			break;
		case kOneForward:
			changed = fGame.Redo();
			break;
		case kToStart:
			changed = fGame.Restart();
			break;
		case kToEnd:
			changed = fGame.Restore();
			break;
	}
	if (changed)
		_AfterChange();
}


void
LightsOffWindow::_AfterChange()
{
	fField->ShowGame(fGame, false);
	_UpdateTop();
	if (fGame.IsSolved())
		_Solved();
	_UpdateButtons();
	_SaveSoon();
}


void
LightsOffWindow::_Solved()
{
	fSolved = true;
	fWon = _Limit() == 0 || fGame.Moves() <= _Limit();
	BString text;
	if (!fWon) {
		fSounds.Play(kSoundTooMany);
		if (fActive)
			fController.Rumble(BGameKit::B_RUMBLE_BUMP, 1);
		text = B_TRANSLATE("Solve it in %limit% moves or fewer to go "
			"on.");
		text.ReplaceFirst("%limit%", BString() << _Limit());
		fField->ShowCard(B_TRANSLATE("Solved, but in too many moves"), text,
			B_TRANSLATE("Try again"), false);
		return;
	}

	fSounds.Play(kSoundWin);
	if (fActive)
		fController.Rumble(BGameKit::B_RUMBLE_WAVE, 1);
	const char* action = B_TRANSLATE("Another puzzle");
	if (_IsPack(fSet)) {
		if (fLevel + 1 < _LevelsOf(fSet)) {
			fReached[fSet] = std::max(fReached[fSet], fLevel + 1);
			action = B_TRANSLATE("Next level");
		} else {
			fFinished[fSet] = true;
			action = B_TRANSLATE("Choose a level");
		}
	}
	if (fGame.Moves() <= _Fewest())
		text = B_TRANSLATE("It cannot be done in fewer moves.");
	else {
		BStringFormat format(B_TRANSLATE("{0, plural,"
			"=1{It can be done in one move.}"
			"other{It can be done in # moves.}}"));
		format.Format(text, _Fewest());
	}
	fField->ShowCard(B_TRANSLATE("All lights are off!"), text, action, true);
}


void
LightsOffWindow::CardChosen()
{
	if (!fSolved || fLevelsShown)
		return;
	if (!fWon) {
		// The same puzzle from the start.
		_StartLevel(fSet, fLevel);
	} else if (!_IsPack(fSet))
		_StartLevel(fSet, fLevel);
	else if (fLevel + 1 < _LevelsOf(fSet))
		_StartLevel(fSet, fLevel + 1);
	else
		_ShowLevels(true);
}


void
LightsOffWindow::_UpdateTop()
{
	BString moves;
	moves << fGame.Moves();
	BString note;
	if (_Limit() > 0) {
		note = B_TRANSLATE_COMMENT("of %limit% moves",
			"Under a large number, such as 4: 4 of 16 moves");
		note.ReplaceFirst("%limit%", BString() << _Limit());
	} else {
		BStringFormat format(B_TRANSLATE("{0, plural,"
			"=1{possible in 1 move}other{possible in # moves}}"));
		format.Format(note, _Fewest());
	}
	BString level(B_TRANSLATE("Level %number%"));
	level.ReplaceFirst("%number%", BString() << fLevel + 1);
	fTop->SetTexts(moves, note, level, _NameOf(fSet));
}


void
LightsOffWindow::_UpdateButtons()
{
	const bool playing = !fLevelsShown && !fSolved;
	fButtons[kButtonUndo]->SetEnabled(playing && fGame.CanUndo());
	fButtons[kButtonRedo]->SetEnabled(playing && fGame.CanRedo());
	fButtons[kButtonRestart]->SetEnabled(!fLevelsShown && fGame.CanUndo());
	fButtons[kButtonLevels]->SetValue(fLevelsShown ? B_CONTROL_ON
		: B_CONTROL_OFF);
}


// #pragma mark - the levels


void
LightsOffWindow::_ShowLevels(bool show)
{
	if (show == fLevelsShown)
		return;
	fLevelsShown = show;
	delete fFadeRunner;
	fFadeRunner = NULL;
	fField->Fade(show);
	if (show) {
		_BrowseLevels(fSet);
		// The field fades out before the boxes take its place, because
		// its surface lies over the window.
		BMessage faded(kMsgFaded);
		fFadeRunner = new BMessageRunner(BMessenger(this), &faded,
			kFadeLength, 1);
	} else {
		fCards->SetVisibleItem((int32)0);
		fField->MakeFocus(true);
	}
	_UpdateButtons();
}


void
LightsOffWindow::_BrowseLevels(int32 set)
{
	fBrowsed = set;
	const int32 count = _LevelsOf(set);
	const int32 current = set == fSet ? fLevel : -1;
	if (_IsPack(set)) {
		fLevels->SetLevels(count, fReached[set] + 1,
			fFinished[set] ? count : fReached[set], current);
	} else
		fLevels->SetLevels(count, count, 0, current);
	for (int32 i = 0; i < fSetField->Menu()->CountItems(); i++) {
		BMenuItem* item = fSetField->Menu()->ItemAt(i);
		if (item->Message() != NULL
			&& item->Message()->GetInt32("set", -1) == set)
			item->SetMarked(true);
	}
}


void
LightsOffWindow::_FillSets(BMenu* menu, uint32 what, int32 marked) const
{
	for (int32 i = 0; i < kSetCount; i++) {
		if (i == Puzzles::kPackCount)
			menu->AddSeparatorItem();
		BMessage* message = new BMessage(what);
		message->AddInt32("set", i);
		BMenuItem* item = new BMenuItem(_NameOf(i), message);
		item->SetMarked(i == marked);
		menu->AddItem(item);
	}
	menu->SetTargetForItems(this);
}


void
LightsOffWindow::_ShowMoreMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	BMenuItem* puzzle = new BMenuItem(B_TRANSLATE("New random puzzle"),
		new BMessage(kMsgNewPuzzle), 'N');
	menu->AddItem(puzzle);
	BMenu* sets = new BMenu(B_TRANSLATE("Puzzles"));
	_FillSets(sets, kMsgPlaySet, fSet);
	menu->AddItem(sets);
	menu->AddSeparatorItem();
	BMenuItem* sounds = new BMenuItem(B_TRANSLATE("Sound effects"),
		new BMessage(kMsgSounds), 'S');
	sounds->SetMarked(fSounds.IsEnabled());
	menu->AddItem(sounds);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Help"),
		new BMessage(kMsgHelp)));
	menu->AddSeparatorItem();
	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About Lights Off" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED), '?');
	menu->AddItem(about);
	menu->SetTargetForItems(this);
	about->SetTarget(be_app);
	menu->SetAsyncAutoDestruct(true);
	BView* button = fButtons[kButtonMore];
	const BRect frame = button->ConvertToScreen(button->Bounds());
	menu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}


void
LightsOffWindow::_ShowHelp()
{
	const HelpText kTexts[] = {
		{ B_TRANSLATE("The game"),
			B_TRANSLATE("Turn all the lights off. A light that you press "
				"goes on or off, and so do the lights above, below and "
				"beside it. The order does not matter.") },
		{ B_TRANSLATE("Puzzle packs"),
			B_TRANSLATE("Solve a puzzle with at most ten moves more than "
				"it needs, and the next level opens. Every pack keeps its "
				"own place. Classic is a good one to begin with.") },
		{ B_TRANSLATE("Random puzzles"),
			B_TRANSLATE("New puzzles, on a field from 3 by 3 to 8 by 8. "
				"The level is the number of moves that the puzzle needs.") },
		{ B_TRANSLATE("Going back"),
			B_TRANSLATE("Press the last light again, or use the buttons "
				"under the field. A move that you take back does not "
				"count.") },
		{ B_TRANSLATE("Keyboard"),
			B_TRANSLATE("The arrow keys move the ring and the space bar "
				"presses the light. Backspace takes a move back. Home goes "
				"to the start and End to your last move.") },
		{ B_TRANSLATE("Game controller"),
			B_TRANSLATE("The stick moves the ring and A presses the light. "
				"B takes a move back, X makes it again and Y shows the "
				"levels.") }
	};
	(new HelpWindow(Frame(), kTexts, sizeof(kTexts) / sizeof(kTexts[0])))
		->Show();
}


// #pragma mark - settings


bool
LightsOffWindow::_LoadSettings()
{
	BMessage settings;
	const bool loaded = load_game_settings(kSettingsName, settings) == B_OK;

	// Every number is brought within what there is, also in a damaged file.
	for (int32 i = 0; i < Puzzles::kPackCount; i++) {
		fReached[i] = std::max((int32)0, std::min(
			(int32)settings.GetInt8(Puzzles::pack_key(i), 0),
			Puzzles::pack_size(i) - 1));
		const char* key;
		for (int32 j = 0; settings.FindString("finished", j, &key) == B_OK;
				j++) {
			if (strcmp(key, Puzzles::pack_key(i)) == 0)
				fFinished[i] = true;
		}
		if (fFinished[i])
			fReached[i] = Puzzles::pack_size(i) - 1;
	}
	for (int32 i = 0; i < kSideCount; i++) {
		fRandomLevel[i] = std::max((int32)0, std::min(
			(int32)settings.GetInt8("levels", i, fRandomLevel[i]),
			Puzzles::random_levels(LightGame::kMinSide + i) - 1));
	}
	fSounds.SetEnabled(settings.GetBool("usesound", true));

	int32 set = 0;
	const char* last = settings.GetString("lastpack", "");
	if (loaded && !settings.HasString("lastpack")) {
		const int32 side = settings.GetInt8("dimension", 5);
		set = Puzzles::kPackCount + std::max((int32)0,
			std::min(side - LightGame::kMinSide, (int32)kSideCount - 1));
	}
	for (int32 i = 0; i < Puzzles::kPackCount; i++) {
		if (strcmp(last, Puzzles::pack_key(i)) == 0)
			set = i;
	}
	int32 level = _LastLevel(set);
	if (_IsPack(set))
		level = std::max((int32)0, std::min(level,
			settings.GetInt32("level", level)));
	_StartLevel(set, level);
	if (_RestoreGame(settings)) {
		fField->ShowGame(fGame, true);
		_UpdateTop();
		_UpdateButtons();
	}

	BRect frame;
	const bool placed = settings.FindRect("window frame", &frame) == B_OK
		&& frame.IsValid() && frame.Width() >= 200;
	if (placed) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}
	return placed;
}


bool
LightsOffWindow::_RestoreGame(const BMessage& settings)
{
	uint64 lights;
	int32 at;
	const void* moves;
	ssize_t size;
	if (settings.FindUInt64("game lights", &lights) != B_OK
		|| settings.FindInt32("game at", &at) != B_OK)
		return false;
	if (settings.FindData("game moves", B_RAW_TYPE, &moves, &size) != B_OK) {
		moves = NULL;
		size = 0;
	}
	// Only a puzzle of this level: the same one of the pack, or a random
	// one that needs as many moves.
	if (_IsPack(fSet) ? lights != fGame.StartLights()
			: Puzzles::fewest_moves(fGame.Side(), lights) != _Fewest())
		return false;
	return fGame.Restore(_SideOf(fSet), lights, (const uint8*)moves, size,
		at);
}


void
LightsOffWindow::_SaveSettings()
{
	delete fSaveRunner;
	fSaveRunner = NULL;
	BMessage settings;
	settings.AddRect("window frame", Frame());
	for (int32 i = 0; i < kSideCount; i++)
		settings.AddInt8("levels", fRandomLevel[i]);
	for (int32 i = 0; i < Puzzles::kPackCount; i++) {
		settings.AddInt8(Puzzles::pack_key(i), fReached[i]);
		if (fFinished[i])
			settings.AddString("finished", Puzzles::pack_key(i));
	}
	settings.AddInt8("dimension", _SideOf(fSet));
	if (_IsPack(fSet))
		settings.AddString("lastpack", Puzzles::pack_key(fSet));
	settings.AddBool("usesound", fSounds.IsEnabled());

	// A solved puzzle is not started again: the next time is where the
	// card would have gone.
	int32 level = fLevel;
	if (fSolved && fWon && _IsPack(fSet) && fLevel + 1 < _LevelsOf(fSet))
		level++;
	settings.AddInt32("level", level);
	if (!fSolved) {
		const std::vector<uint8_t>& moves = fGame.AllMoves();
		settings.AddUInt64("game lights", fGame.StartLights());
		if (!moves.empty()) {
			settings.AddData("game moves", B_RAW_TYPE, moves.data(),
				moves.size());
		}
		settings.AddInt32("game at", fGame.Moves());
	}

	const char* owned[sizeof(kOwnedSettings) / sizeof(kOwnedSettings[0])
		+ Puzzles::kPackCount];
	int32 count = 0;
	for (const char* name : kOwnedSettings)
		owned[count++] = name;
	for (int32 i = 0; i < Puzzles::kPackCount; i++)
		owned[count++] = Puzzles::pack_key(i);
	save_game_settings(kSettingsName, settings, owned, count);
}


void
LightsOffWindow::_SaveSoon()
{
	// One write for a row of quick moves.
	if (fSaveRunner != NULL || fClosing)
		return;
	BMessage save(kMsgSave);
	fSaveRunner = new BMessageRunner(BMessenger(this), &save, kSaveDelay, 1);
}


// #pragma mark - the game controller


void
LightsOffWindow::_PollController()
{
	if (!fController.IsOpen() || !fActive)
		return;
	uint32 pressed;
	int32 stick;
	if (!fController.Poll(pressed, stick))
		return;
	int32 dx = 0;
	int32 dy = 0;
	switch (ControllerInput::Direction(pressed, stick)) {
		case kStickLeft:
			dx = -1;
			break;
		case kStickRight:
			dx = 1;
			break;
		case kStickUp:
			dy = -1;
			break;
		case kStickDown:
			dy = 1;
			break;
	}
	const bool moved = dx != 0 || dy != 0;
	const bool buttonA = (pressed & (1u << B_CONTROLLER_BUTTON_A)) != 0;
	const bool buttonB = (pressed & (1u << B_CONTROLLER_BUTTON_B)) != 0;
	const bool buttonX = (pressed & (1u << B_CONTROLLER_BUTTON_X)) != 0;
	const bool buttonY = (pressed & (1u << B_CONTROLLER_BUTTON_Y)) != 0;

	if (fLevelsShown) {
		if (moved)
			fLevels->MoveCursor(dx, dy);
		if (buttonA)
			fLevels->ChooseCursor();
		else if (buttonB || buttonY)
			_ShowLevels(false);
		return;
	}
	if (moved)
		fField->MoveCursor(dx, dy);
	if (buttonA)
		fField->PressCursor();
	else if (buttonB)
		GoThroughMoves(kOneBack);
	else if (buttonX)
		GoThroughMoves(kOneForward);
	else if (buttonY)
		_ShowLevels(true);
}


// #pragma mark - messages


void
LightsOffWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgUndo:
			GoThroughMoves(kOneBack);
			break;
		case kMsgRedo:
			GoThroughMoves(kOneForward);
			break;
		case kMsgRestart:
			GoThroughMoves(kToStart);
			break;
		case kMsgNewPuzzle:
			// Of the side played last; a pack has a field of 5 by 5.
			if (_IsPack(fSet)) {
				const int32 set = Puzzles::kPackCount + 5
					- LightGame::kMinSide;
				_StartLevel(set, _LastLevel(set));
			} else
				_StartLevel(fSet, fLevel);
			break;
		case kMsgPlaySet:
		{
			const int32 set = message->GetInt32("set", -1);
			if (set >= 0 && set < kSetCount)
				_StartLevel(set, _LastLevel(set));
			break;
		}

		case kMsgLevels:
			_ShowLevels(!fLevelsShown);
			break;
		case kMsgFaded:
			delete fFadeRunner;
			fFadeRunner = NULL;
			if (fLevelsShown) {
				fCards->SetVisibleItem((int32)1);
				fLevels->MakeFocus(true);
			}
			break;
		case kMsgBrowseSet:
		{
			const int32 set = message->GetInt32("set", -1);
			if (set >= 0 && set < kSetCount)
				_BrowseLevels(set);
			break;
		}
		case kMsgLevelChosen:
			if (fLevelsShown)
				_StartLevel(fBrowsed, message->GetInt32("level", 0));
			break;
		case kMsgCloseLevels:
			_ShowLevels(false);
			break;

		case kMsgMore:
			_ShowMoreMenu();
			break;
		case kMsgSounds:
			fSounds.SetEnabled(!fSounds.IsEnabled());
			_SaveSoon();
			break;
		case kMsgHelp:
			_ShowHelp();
			break;
		case B_ABOUT_REQUESTED:
			be_app->PostMessage(B_ABOUT_REQUESTED);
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
