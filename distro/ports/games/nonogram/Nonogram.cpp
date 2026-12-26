/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Nonogram: the numbers beside the field say which squares are full. The
 * puzzles come from pattern.c of Simon Tatham's Portable Puzzle
 * Collection.
 */


#include <Catalog.h>

#include <AboutPanel.h>
#include <GameController.h>
#include <R5Icons.h>

#include <GameApp.h>
#include <GameWindow.h>
#include <PuzzleMaker.h>

#include "NonogramField.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Nonogram"


namespace {


const int kSides[] = { 10, 15, 20 };


class NonogramWindow : public GameWindow {
public:
	NonogramWindow()
		:
		GameWindow(B_TRANSLATE_SYSTEM_NAME("Nonogram"), "Nonogram_settings",
			new NonogramField())
	{
		fField = static_cast<NonogramField*>(Field());
		for (size_t i = 0; i < sizeof(kSides) / sizeof(kSides[0]); i++)
			AddSize(BString() << kSides[i] << " x " << kSides[i], "");
		AddButton(kButtonUndo, R5_GLYPH_UNDO,
			B_TRANSLATE("Take the last move back"));
		AddButton(kButtonRedo, R5_GLYPH_REDO,
			B_TRANSLATE("Make the move again"));
		AddButton(kButtonNew, R5_GLYPH_RELOAD, B_TRANSLATE("New game"));
		AddButton(kButtonSizes, R5_GLYPH_GRID, B_TRANSLATE("Size"));
		UseRestart();
		UseClock();
		Begin();
	}

protected:
	virtual void NewGame()
	{
		const int side = kSides[Size()];
		fPuzzle = make_puzzle(BString() << side << "x" << side);
		fField->Start(side, fPuzzle.c_str());
	}

	virtual bool LoadGame(const BMessage& game)
	{
		fPuzzle = game.GetString("puzzle", "");
		const void* squares;
		ssize_t size;
		return game.FindData("squares", B_RAW_TYPE, &squares, &size) == B_OK
			&& fField->Start(kSides[Size()], fPuzzle.c_str(),
				(const uint8_t*)squares, size)
			&& !fField->Game().IsSolved();
	}

	virtual void SaveGame(BMessage& game)
	{
		game.AddString("puzzle", fPuzzle.c_str());
		const std::vector<uint8_t>& squares = fField->Game().Squares();
		game.AddData("squares", B_RAW_TYPE, squares.data(), squares.size());
	}

	virtual bool StepMoves(MoveStep step)
	{
		return fField->StepMoves(step);
	}

	virtual void CheckGame()
	{
		if (fField->Game().IsSolved() && !IsEnded()) {
			BString text(B_TRANSLATE("Your time is %time%."));
			text.ReplaceFirst("%time%", ClockText());
			EndGame(B_TRANSLATE("Solved!"), text, B_TRANSLATE("New game"),
				true);
		}
	}

	virtual void HandleController(uint32 pressed, int32 direction)
	{
		if (IsDown(pressed, B_CONTROLLER_BUTTON_Y))
			fField->PushCross();
		else
			GameWindow::HandleController(pressed, direction);
	}

	virtual void Update()
	{
		const NonogramGame& game = fField->Game();
		SetTop(SizeName(), B_TRANSLATE("size"), ClockText(),
			B_TRANSLATE("time"));
		EnableButton(kButtonUndo, game.CanUndo() && !IsEnded());
		EnableButton(kButtonRedo, game.CanRedo() && !IsEnded());
	}

	virtual void ShowHelp()
	{
		const HelpText kTexts[] = {
			{ B_TRANSLATE("The game"),
				B_TRANSLATE("Every number is a group of full squares, in "
					"that order. 3 1 beside a row says: three full squares, "
					"at least one open square, and one full square. The "
					"numbers above a column say the same from top to "
					"bottom.") },
			{ B_TRANSLATE("Mouse"),
				B_TRANSLATE("Click a square to fill it. The right button "
					"puts a cross where nothing can be. Drag to do several "
					"squares at once. A second click takes the mark away.") },
			{ B_TRANSLATE("Numbers in gray"),
				B_TRANSLATE("The numbers of a row or column turn gray when "
					"its squares agree with them. That does not say yet "
					"that every square is right.") },
			{ B_TRANSLATE("Keyboard"),
				B_TRANSLATE("The arrow keys move the ring, the space bar "
					"fills the square and X puts a cross. Backspace takes "
					"a move back.") },
			{ B_TRANSLATE("Game controller"),
				B_TRANSLATE("The stick moves the ring. A fills the square "
					"and Y puts a cross. B takes a move back and X makes "
					"it again.") }
		};
		ShowHelpTexts(kTexts, sizeof(kTexts) / sizeof(kTexts[0]));
	}

private:
	NonogramField*		fField;
	std::string			fPuzzle;
};


class NonogramApp : public GameApp {
public:
	NonogramApp()
		:
		GameApp("application/x-vnd.r5-Nonogram",
			B_TRANSLATE_SYSTEM_NAME("Nonogram"))
	{
	}

protected:
	virtual GameWindow* MakeWindow()
	{
		return new NonogramWindow();
	}

	virtual void FillAbout(BAppearanceKit::BAboutPanel* about)
	{
		about->SetDescription(B_TRANSLATE("Find the full squares with the "
			"numbers."));
		about->AddInfo(B_TRANSLATE("The puzzles"),
			"Simon Tatham's Portable Puzzle Collection\nSimon Tatham");
	}
};


}	// namespace


int
main()
{
	NonogramApp app;
	app.Run();
	return 0;
}
