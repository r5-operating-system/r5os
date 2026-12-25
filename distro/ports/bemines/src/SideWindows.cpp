/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small windows of BeMines.
 */


#include "SideWindows.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <SpaceLayoutItem.h>
#include <Spinner.h>
#include <StringView.h>
#include <TextView.h>

#include <AccentButton.h>
#include <GlassTiles.h>
#include <R5Icons.h>
#include <R5UI.h>

#include <math.h>

#include <algorithm>

#include "MineGame.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SideWindows"


using BAppearanceKit::BAccentButton;


namespace {


const uint32 kMsgSizeChanged = 'bmsz';
const uint32 kMsgUse = 'bmus';

const uint32 kSideWindowFlags = B_NOT_RESIZABLE | B_NOT_ZOOMABLE
	| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE;


BStringView*
make_title(const char* text)
{
	BStringView* view = new BStringView("title", text);
	view->SetFont(be_bold_font);
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}


// Text over more lines, `width` wide.
BTextView*
make_text(const char* text, float width)
{
	BTextView* view = new BTextView("text");
	view->MakeEditable(false);
	view->MakeSelectable(false);
	view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	view->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &ink);
	view->SetText(text);
	view->SetExplicitSize(BSize(width, B_SIZE_UNSET));
	return view;
}


// R5's trophy, gold when the achievement was unlocked.
class TrophyView : public BView {
public:
	TrophyView(bool unlocked)
		:
		BView("trophy", B_WILL_DRAW),
		fUnlocked(unlocked)
	{
		const float side = roundf(be_plain_font->Size() * 2);
		SetExplicitSize(BSize(side - 1, side - 1));
		SetToolTip(unlocked ? B_TRANSLATE("Unlocked!")
			: B_TRANSLATE("Locked!"));
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		AdoptParentColors();
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		rgb_color color = GlassTiles::kGold;
		if (!fUnlocked) {
			color = mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
				ui_color(B_PANEL_TEXT_COLOR), 90);
		}
		BBitmap* glyph = r5_glyph_bitmap(R5_GLYPH_TROPHY,
			Bounds().Width() + 1, color);
		if (glyph == NULL)
			return;
		r5_draw_bitmap_1to1(this, glyph, Bounds());
		delete glyph;
	}

private:
	bool	fUnlocked;
};


}	// namespace


// #pragma mark - CustomWindow


CustomWindow::CustomWindow(BWindow* game, int32 width, int32 height,
	int32 mines, int32 maxWidth, int32 maxHeight)
	:
	BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Level settings"),
		B_TITLED_WINDOW, kSideWindowFlags),
	fGame(game)
{
	fWidth = new BSpinner("width", B_TRANSLATE("Width:"),
		new BMessage(kMsgSizeChanged));
	fWidth->SetRange(MineGame::kMinSide, maxWidth);
	fWidth->SetValue(width);
	fHeight = new BSpinner("height", B_TRANSLATE("Height:"),
		new BMessage(kMsgSizeChanged));
	fHeight->SetRange(MineGame::kMinSide, maxHeight);
	fHeight->SetValue(height);
	fMines = new BSpinner("mines", B_TRANSLATE("Mines:"), NULL);
	_UpdateMines();
	fMines->SetValue(mines);

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BAccentButton* use = new BAccentButton("use", B_TRANSLATE("New game"),
		new BMessage(kMsgUse));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(fWidth->CreateLabelLayoutItem(), 0, 0)
			.Add(fWidth->CreateTextViewLayoutItem(), 1, 0)
			.Add(fHeight->CreateLabelLayoutItem(), 0, 1)
			.Add(fHeight->CreateTextViewLayoutItem(), 1, 1)
			.Add(fMines->CreateLabelLayoutItem(), 0, 2)
			.Add(fMines->CreateTextViewLayoutItem(), 1, 2)
			.End()
		.AddStrut(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(use)
			.End();
	SetDefaultButton(use);
	CenterIn(game->Frame());
}


void
CustomWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSizeChanged:
			_UpdateMines();
			break;
		case kMsgUse:
		{
			// A number still being typed counts too.
			fWidth->SetValueFromText();
			fHeight->SetValueFromText();
			_UpdateMines();
			fMines->SetValueFromText();
			BMessage level(kMsgCustomLevel);
			level.AddInt32("width", fWidth->Value());
			level.AddInt32("height", fHeight->Value());
			level.AddInt32("mines", fMines->Value());
			fGame.SendMessage(&level);
			PostMessage(B_QUIT_REQUESTED);
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
CustomWindow::_UpdateMines()
{
	// At least one tile has no mine.
	fMines->SetRange(1, fWidth->Value() * fHeight->Value() - 1);
	if (fMines->Value() > fMines->MaxValue())
		fMines->SetValue(fMines->MaxValue());
}


// #pragma mark - AchievementsWindow


AchievementsWindow::AchievementsWindow(BWindow* game,
	const Achievements& achievements)
	:
	BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Achievements"),
		B_TITLED_WINDOW, kSideWindowFlags),
	fGame(game)
{
	// Two columns, so that the window fits a small screen.
	BGroupView* list = new BGroupView(B_HORIZONTAL, B_USE_WINDOW_SPACING);
	BGroupView* columns[2];
	for (int32 i = 0; i < 2; i++) {
		columns[i] = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
		list->GroupLayout()->AddView(columns[i]);
	}
	const int32 kOrder[Achievements::kGroupCount] = {
		Achievements::kAnyLevel, kLevelBeginner, kLevelIntermediate,
		kLevelExpert };
	for (int32 i = 0; i < Achievements::kGroupCount; i++) {
		const int32 group = kOrder[i];
		BLayoutBuilder::Group<> rows(
			columns[i * 2 / Achievements::kGroupCount]->GroupLayout());
		BLayoutBuilder::Group<>::GroupBuilder box
			= rows.AddGroup(B_VERTICAL, B_USE_HALF_ITEM_SPACING);
		box.Add(make_title(Achievements::GroupTitle(group)));
		for (int32 j = 0; j < Achievements::kPerGroup; j++) {
			BString name;
			BString task;
			Achievements::GetText(group, j, name, task);
			box.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
				.Add(new TrophyView(achievements.IsUnlocked(group, j)))
				.AddGroup(B_VERTICAL, 0)
					.Add(new BStringView("name", name))
					.Add(new BStringView("task", task))
					.End()
				.AddGlue()
				.End();
		}
	}

	BButton* reset = new BButton("reset", B_TRANSLATE("Reset"),
		new BMessage(kMsgResetAchievements));
	BButton* close = new BButton("ok", B_TRANSLATE("OK"),
		new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(list)
		.AddGroup(B_HORIZONTAL)
			.Add(reset)
			.AddGlue()
			.Add(close)
			.End();
	SetDefaultButton(close);
	CenterIn(game->Frame());
}


void
AchievementsWindow::MessageReceived(BMessage* message)
{
	if (message->what == kMsgResetAchievements) {
		// The game keeps them; it opens this window again.
		fGame.SendMessage(kMsgResetAchievements);
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	BWindow::MessageReceived(message);
}


// #pragma mark - HelpWindow


HelpWindow::HelpWindow(BWindow* game)
	:
	BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Help"), B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_CLOSE_ON_ESCAPE)
{
	const char* const kTexts[][2] = {
		{ B_TRANSLATE("Left click:"),
			B_TRANSLATE("Reveal what's under a tile. If it's a mine, the "
				"game is over!") },
		{ B_TRANSLATE("Right click:"),
			B_TRANSLATE("Flag a tile as a mine, set a question mark if "
				"you're unsure, or unmark an already flagged tile.") },
		{ B_TRANSLATE("Middle click (or ALT + left click):"),
			B_TRANSLATE("A sonar ping reveals all mines in a 3x3 tile area "
				"without the danger of setting them off. It comes with a 20 "
				"second cost added to your time.") },
		{ B_TRANSLATE("Clicking with both buttons (or SHIFT + left "
				"click):"),
			B_TRANSLATE("If the tile is a number and the appropriate number "
				"of mines around it have been flagged, it will clear all "
				"the other tiles around the number. Of course, if you've "
				"made a mistake, you'll probably set off a mine...") },
		{ B_TRANSLATE("One button or a finger:"),
			B_TRANSLATE("Choose the flag under the field, and a click sets "
				"a flag. Choose it again to open tiles.") },
		{ B_TRANSLATE("Keyboard:"),
			B_TRANSLATE("The arrow keys move, the space bar opens a tile, F "
				"sets a flag and S is the sonar.") },
		{ B_TRANSLATE("Game controller:"),
			B_TRANSLATE("The stick moves, A opens a tile, B sets a flag and "
				"X is the sonar.") },
		{ B_TRANSLATE("Best times:"),
			B_TRANSLATE("A game with the sonar does not count for the best "
				"times and the achievements.") }
	};

	// Two columns, so that the window fits a small screen.
	const float width = roundf(be_plain_font->Size() * 32);
	BGroupView* columns[2];
	for (int32 i = 0; i < 2; i++)
		columns[i] = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	columns[0]->GroupLayout()->AddView(make_text(B_TRANSLATE("The goal of the game is to flag all "
		"mines that are hidden on the board. The counter on the top left "
		"shows the number of still hidden mines, the one on the right "
		"counts up the seconds."), width), 0);
	for (size_t i = 0; i < sizeof(kTexts) / sizeof(kTexts[0]); i++) {
		BLayoutBuilder::Group<>(columns[i < 3 ? 0 : 1]->GroupLayout())
			.AddGroup(B_VERTICAL, 0, 0)
				.Add(make_title(kTexts[i][0]))
				.Add(make_text(kTexts[i][1], width))
				.End();
	}
	for (int32 i = 0; i < 2; i++)
		columns[i]->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());

	BButton* close = new BButton("ok", B_TRANSLATE("OK"),
		new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_INSETS)
		.AddGroup(B_HORIZONTAL, B_USE_WINDOW_SPACING)
			.Add(columns[0])
			.Add(columns[1])
			.End()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(close)
			.End();
	SetDefaultButton(close);
	// The height follows the wrapped text, which the smallest size of the
	// layout does not know (as in BFirstStartWindow::FitHeight()).
	BLayout* layout = GetLayout();
	const float windowWidth = layout->MinSize().width;
	float height = layout->PreferredSize().height;
	if (layout->HasHeightForWidth()) {
		float minimum;
		float maximum;
		layout->GetHeightForWidth(windowWidth, &minimum, &maximum, &height);
	}
	ResizeTo(windowWidth, ceilf(height));
	CenterIn(game->Frame());
}
