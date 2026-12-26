/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Untangle: move the points until no lines cross. The puzzles come from
 * untangle.c of Simon Tatham's Portable Puzzle Collection.
 */


#include <Catalog.h>

#include <AboutPanel.h>
#include <R5Icons.h>

#include <GameApp.h>
#include <GameWindow.h>
#include <PuzzleMaker.h>

#include "UntangleField.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Untangle"


namespace {


const int kPoints[] = { 8, 12, 16, 20, 25 };


class UntangleWindow : public GameWindow {
public:
	UntangleWindow()
		:
		GameWindow(B_TRANSLATE_SYSTEM_NAME("Untangle"), "Untangle_settings",
			new UntangleField())
	{
		fField = static_cast<UntangleField*>(Field());
		for (size_t i = 0; i < sizeof(kPoints) / sizeof(kPoints[0]); i++) {
			BString name(B_TRANSLATE("%count% points"));
			name.ReplaceFirst("%count%", BString() << kPoints[i]);
			AddSize(name, "");
		}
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
		fPuzzle = make_puzzle(BString() << kPoints[Size()]);
		fField->Start(kPoints[Size()], fPuzzle.c_str());
	}

	virtual bool LoadGame(const BMessage& game)
	{
		fPuzzle = game.GetString("puzzle", "");
		UntangleField::PlaceList places;
		BPoint point;
		for (int32 i = 0; game.FindPoint("places", i, &point) == B_OK; i++) {
			const UntangleGame::Place place = { (int32_t)point.x,
				(int32_t)point.y };
			places.push_back(place);
		}
		return fField->Start(kPoints[Size()], fPuzzle.c_str(), &places)
			&& !fField->Game().IsSolved();
	}

	virtual void SaveGame(BMessage& game)
	{
		game.AddString("puzzle", fPuzzle.c_str());
		const UntangleField::PlaceList& places = fField->Game().Places();
		for (size_t i = 0; i < places.size(); i++)
			game.AddPoint("places", BPoint(places[i].x, places[i].y));
	}

	virtual bool StepMoves(MoveStep step)
	{
		return fField->StepMoves(step);
	}

	virtual void CheckGame()
	{
		if (fField->Game().IsSolved() && !IsEnded()) {
			EndGame(B_TRANSLATE("Untangled!"),
				B_TRANSLATE("No lines cross any more."),
				B_TRANSLATE("New game"), true);
		}
	}

	virtual void Update()
	{
		const UntangleGame& game = fField->Game();
		SetTop(BString() << game.Crossings(), B_TRANSLATE("crossings left"),
			BString() << game.CountPoints(), B_TRANSLATE("points"));
		EnableButton(kButtonUndo, game.CanUndo() && !IsEnded());
		EnableButton(kButtonRedo, game.CanRedo() && !IsEnded());
	}

	virtual void ShowHelp()
	{
		const HelpText kTexts[] = {
			{ B_TRANSLATE("The game"),
				B_TRANSLATE("Drag the points until no lines cross. An "
					"orange line still crosses another one, a green line "
					"is free. There is always a way.") },
			{ B_TRANSLATE("Going back"),
				B_TRANSLATE("The buttons under the field take a move back "
					"or make it again. \"Start again\" in the menu puts "
					"all points back on the circle.") },
			{ B_TRANSLATE("Keyboard"),
				B_TRANSLATE("The arrow keys go to another point. The space "
					"bar picks it up, the arrow keys move it, and the "
					"space bar puts it down. Backspace takes a move "
					"back.") },
			{ B_TRANSLATE("Game controller"),
				B_TRANSLATE("The stick goes to another point, and A picks "
					"it up and puts it down. B takes a move back and X "
					"makes it again.") }
		};
		ShowHelpTexts(kTexts, sizeof(kTexts) / sizeof(kTexts[0]));
	}

private:
	UntangleField*		fField;
	std::string			fPuzzle;
};


class UntangleApp : public GameApp {
public:
	UntangleApp()
		:
		GameApp("application/x-vnd.r5-Untangle",
			B_TRANSLATE_SYSTEM_NAME("Untangle"))
	{
	}

protected:
	virtual GameWindow* MakeWindow()
	{
		return new UntangleWindow();
	}

	virtual void FillAbout(BAppearanceKit::BAboutPanel* about)
	{
		about->SetDescription(B_TRANSLATE("Move the points until no lines "
			"cross."));
		about->AddInfo(B_TRANSLATE("The puzzles"),
			"Simon Tatham's Portable Puzzle Collection\nSimon Tatham");
	}
};


}	// namespace


int
main()
{
	UntangleApp app;
	app.Run();
	return 0;
}
