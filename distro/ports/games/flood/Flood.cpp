/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Flood: give the whole field one color, in as few moves as you can.
 * The puzzles come from flood.c of Simon Tatham's Portable Puzzle
 * Collection.
 */


#include <Catalog.h>

#include <AboutPanel.h>
#include <R5Icons.h>

#include <GameApp.h>
#include <GameWindow.h>
#include <PuzzleMaker.h>

#include "FloodField.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Flood"


namespace {


const struct {
	const char*		name;
	int				side;
	const char*		parameters;
		// width, height, colors, and moves more than flood.c's own
		// solution needs
} kSizes[] = {
	{ "12 x 12", 12, "12x12c6m5" },
	{ "16 x 16", 16, "16x16c6m3" },
	{ "20 x 20", 20, "20x20c6m2" }
};


class FloodWindow : public GameWindow {
public:
	FloodWindow()
		:
		GameWindow(B_TRANSLATE_SYSTEM_NAME("Flood"), "Flood_settings",
			new FloodField())
	{
		fField = static_cast<FloodField*>(Field());
		for (size_t i = 0; i < sizeof(kSizes) / sizeof(kSizes[0]); i++)
			AddSize(kSizes[i].name, "");
		AddButton(kButtonUndo, R5_GLYPH_UNDO,
			B_TRANSLATE("Take the last move back"));
		AddButton(kButtonRedo, R5_GLYPH_REDO,
			B_TRANSLATE("Make the move again"));
		AddButton(kButtonNew, R5_GLYPH_RELOAD, B_TRANSLATE("New game"));
		AddButton(kButtonSizes, R5_GLYPH_GRID, B_TRANSLATE("Size"));
		UseRestart();
		Begin();
	}

protected:
	virtual void NewGame()
	{
		fPuzzle = make_puzzle(kSizes[Size()].parameters);
		fField->Start(kSizes[Size()].side, fPuzzle.c_str());
	}

	virtual bool LoadGame(const BMessage& game)
	{
		fPuzzle = game.GetString("puzzle", "");
		return fField->Start(kSizes[Size()].side, fPuzzle.c_str(),
			game.GetString("fills", ""));
	}

	virtual void SaveGame(BMessage& game)
	{
		game.AddString("puzzle", fPuzzle.c_str());
		game.AddString("fills", fField->Game().Fills().c_str());
	}

	virtual bool StepMoves(MoveStep step)
	{
		return fField->StepMoves(step);
	}

	virtual void CheckGame()
	{
		const FloodGame& game = fField->Game();
		if (IsEnded())
			return;
		if (game.IsSolved()) {
			BString text(B_TRANSLATE("%moves% of %limit% moves used"));
			text.ReplaceFirst("%moves%", BString() << game.Moves());
			text.ReplaceFirst("%limit%", BString() << game.Limit());
			EndGame(B_TRANSLATE("One color!"), text,
				B_TRANSLATE("New game"), true);
		} else if (game.IsLost()) {
			EndGame(B_TRANSLATE("No moves left"),
				B_TRANSLATE("The same puzzle can still be done."),
				B_TRANSLATE("Try again"), false);
		}
	}

	virtual void CardChosen()
	{
		if (fField->Game().IsLost())
			GoThroughMoves(kToStart);
		else
			GameWindow::CardChosen();
	}

	virtual void Update()
	{
		const FloodGame& game = fField->Game();
		BString limit(B_TRANSLATE_COMMENT("of %limit% moves",
			"Under the number of moves so far"));
		limit.ReplaceFirst("%limit%", BString() << game.Limit());
		SetTop(BString() << game.Moves(), limit, SizeName(),
			B_TRANSLATE("size"));
		EnableButton(kButtonUndo, game.CanUndo() && !game.IsSolved());
		EnableButton(kButtonRedo, game.CanRedo() && !game.IsSolved());
	}

	virtual void ShowHelp()
	{
		const HelpText kTexts[] = {
			{ B_TRANSLATE("The game"),
				B_TRANSLATE("Give the whole field one color. The area in "
					"the left top corner is yours. Click any square, and "
					"your area takes its color. Squares of that color "
					"beside it join in.") },
			{ B_TRANSLATE("The moves"),
				B_TRANSLATE("The top of the window shows how many moves "
					"you have. A move that you take back does not "
					"count.") },
			{ B_TRANSLATE("Keyboard"),
				B_TRANSLATE("The arrow keys move the ring and the space "
					"bar takes that color. The keys 1 to 6 are the "
					"colors red, yellow, green, blue, purple and orange. "
					"Backspace takes a move back.") },
			{ B_TRANSLATE("Game controller"),
				B_TRANSLATE("The stick moves the ring and A takes the "
					"color. B takes a move back and X makes it again.") }
		};
		ShowHelpTexts(kTexts, sizeof(kTexts) / sizeof(kTexts[0]));
	}

private:
	FloodField*			fField;
	std::string			fPuzzle;
};


class FloodApp : public GameApp {
public:
	FloodApp()
		:
		GameApp("application/x-vnd.r5-Flood",
			B_TRANSLATE_SYSTEM_NAME("Flood"))
	{
	}

protected:
	virtual GameWindow* MakeWindow()
	{
		return new FloodWindow();
	}

	virtual void FillAbout(BAppearanceKit::BAboutPanel* about)
	{
		about->SetDescription(B_TRANSLATE("Give the field one color."));
		about->AddInfo(B_TRANSLATE("The puzzles"),
			"Simon Tatham's Portable Puzzle Collection\nSimon Tatham");
	}
};


}	// namespace


int
main()
{
	FloodApp app;
	app.Run();
	return 0;
}
