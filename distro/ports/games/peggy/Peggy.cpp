/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Peggy: find the hidden row of four colors. After Peggy by Andi
 * Machovec.
 */


#include <Catalog.h>

#include <random>

#include <AboutPanel.h>
#include <R5Icons.h>

#include <GameApp.h>
#include <GameWindow.h>

#include "PeggyField.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Peggy"


namespace {


class PeggyWindow : public GameWindow {
public:
	PeggyWindow()
		:
		GameWindow(B_TRANSLATE_SYSTEM_NAME("Peggy"), "Peggy_R5_settings",
			new PeggyField())
	{
		fField = static_cast<PeggyField*>(Field());
		AddSize("", "");
		AddButton(kButtonUndo, R5_GLYPH_UNDO,
			B_TRANSLATE("Take the last peg out"));
		AddTextButton(kButtonCheck, B_TRANSLATE("Check"),
			B_TRANSLATE("Check this row"));
		AddButton(kButtonNew, R5_GLYPH_RELOAD, B_TRANSLATE("New game"));
		AddButton(kButtonScores, R5_GLYPH_TROPHY, B_TRANSLATE("Best times"));
		UseScores(BGameKit::B_HIGH_SCORE_LOWER_FIRST, true,
			B_TRANSLATE_COMMENT("BEST TIMES", "In capitals A to Z only: the "
				"letters are drawn in pixels"),
			B_TRANSLATE_COMMENT("TIME", "In capitals A to Z only"),
			B_TRANSLATE_COMMENT("TURNS", "In capitals A to Z only"));
		UseClock();
		Begin();
	}

protected:
	virtual void NewGame()
	{
		fField->Start(std::random_device()());
	}

	virtual bool LoadGame(const BMessage& game)
	{
		const size_t kPegs = PeggyGame::kTurns * PeggyGame::kHoles;
		const void* hidden;
		const void* pegs;
		ssize_t hiddenSize;
		ssize_t size;
		return game.FindData("hidden", B_RAW_TYPE, &hidden, &hiddenSize)
				== B_OK
			&& hiddenSize == PeggyGame::kHoles
			&& game.FindData("pegs", B_RAW_TYPE, &pegs, &size) == B_OK
			&& size == (ssize_t)kPegs
			&& fField->Restore((const int8_t*)hidden, (const int8_t*)pegs,
				game.GetInt32("turn", -1));
	}

	virtual void SaveGame(BMessage& game)
	{
		const PeggyGame& peggy = fField->Game();
		int8_t hidden[PeggyGame::kHoles];
		int8_t pegs[PeggyGame::kTurns * PeggyGame::kHoles];
		for (int i = 0; i < PeggyGame::kHoles; i++)
			hidden[i] = peggy.HiddenAt(i);
		for (size_t i = 0; i < sizeof(pegs); i++) {
			pegs[i] = peggy.PegAt(i / PeggyGame::kHoles,
				i % PeggyGame::kHoles);
		}
		game.AddData("hidden", B_RAW_TYPE, hidden, sizeof(hidden));
		game.AddData("pegs", B_RAW_TYPE, pegs, sizeof(pegs));
		game.AddInt32("turn", peggy.Turn());
	}

	virtual bool StepMoves(MoveStep step)
	{
		return fField->StepMoves(step);
	}

	virtual void ButtonPressed()
	{
		fField->Check();
	}

	virtual void CheckGame()
	{
		const PeggyGame& game = fField->Game();
		if (IsEnded() || !game.IsOver())
			return;
		if (game.IsWon()) {
			BString text(B_TRANSLATE("In turn %turn%, after %time%"));
			text.ReplaceFirst("%turn%", BString() << game.Turn());
			text.ReplaceFirst("%time%", ClockText());
			EndGame(B_TRANSLATE("Found it!"), text, B_TRANSLATE("New game"),
				true, std::max((int64)1, (int64)(Clock().Elapsed()
					/ 1000000)), game.Turn());
		} else {
			EndGame(B_TRANSLATE("No turns left"),
				B_TRANSLATE("The hidden row is at the top."),
				B_TRANSLATE("New game"), false);
		}
	}

	virtual void Update()
	{
		const PeggyGame& game = fField->Game();
		BString turn(B_TRANSLATE("Turn %turn%"));
		turn.ReplaceFirst("%turn%", BString()
			<< (game.IsOver() ? game.Turn() : game.Turn() + 1));
		BString turns(B_TRANSLATE_COMMENT("of %turns%", "Under \"Turn 5\""));
		turns.ReplaceFirst("%turns%", BString() << (int)PeggyGame::kTurns);
		SetTop(turn, turns, ClockText(), B_TRANSLATE("time"));
		bool pegs = false;
		for (int i = 0; i < PeggyGame::kHoles && !game.IsOver(); i++)
			pegs |= game.PegAt(game.Turn(), i) != PeggyGame::kEmpty;
		EnableButton(kButtonUndo, pegs);
		EnableButton(kButtonCheck, game.IsRowFull());
	}

	virtual void ShowHelp()
	{
		const HelpText kTexts[] = {
			{ B_TRANSLATE("The game"),
				B_TRANSLATE("Four colors are hidden at the top. Find them "
					"in nine turns. A color can be there more than "
					"once.") },
			{ B_TRANSLATE("A turn"),
				B_TRANSLATE("Click a color, or drag it to a hole. Drag a "
					"peg to another hole to change places. The right "
					"button takes a peg out. Click \"Check\" when the row "
					"is full.") },
			{ B_TRANSLATE("The answer"),
				B_TRANSLATE("A gold dot is a right color in the right "
					"hole. A white dot is a right color in another hole. "
					"The dots do not say which peg they are for.") },
			{ B_TRANSLATE("Keyboard"),
				B_TRANSLATE("The keys 1 to 6 put a color in the row, "
					"Backspace takes one out, and Enter checks the row. "
					"With the arrow keys you choose a hole and its "
					"color.") },
			{ B_TRANSLATE("Game controller"),
				B_TRANSLATE("Left and right choose a hole, up and down its "
					"color. A checks the row, B takes a peg out and Y "
					"shows the best times.") }
		};
		ShowHelpTexts(kTexts, sizeof(kTexts) / sizeof(kTexts[0]));
	}

private:
	PeggyField*			fField;
};


class PeggyApp : public GameApp {
public:
	PeggyApp()
		:
		GameApp("application/x-vnd.BlueSky-Peggy",
			B_TRANSLATE_SYSTEM_NAME("Peggy"))
			// Peggy's own signature
	{
	}

protected:
	virtual GameWindow* MakeWindow()
	{
		return new PeggyWindow();
	}

	virtual void FillAbout(BAppearanceKit::BAboutPanel* about)
	{
		about->SetDescription(B_TRANSLATE("Find the hidden row of colors."));
		about->AddInfo("Peggy",
			B_TRANSLATE("Andi Machovec (original author)"));
	}
};


}	// namespace


int
main()
{
	PeggyApp app;
	app.Run();
	return 0;
}
