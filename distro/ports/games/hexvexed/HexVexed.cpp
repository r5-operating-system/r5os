/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * HexVexed: lay the six-sided tiles so that all numbers side by side are the
 * same. After HexVexed by Scott McCreary, Luke (noryb009), Puck Meerburg and
 * others.
 */


#include <Catalog.h>
#include <Menu.h>
#include <MenuItem.h>

#include <random>

#include <AboutPanel.h>
#include <R5Icons.h>

#include <GameApp.h>
#include <GameWindow.h>

#include "HexField.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "HexVexed"


namespace {


enum {
	kMsgBase = 'hxbs'
		// "base": int32
};

const int kDecimal = 10;


const char*
base_name(int base)
{
	switch (base) {
		case 2:
			return B_TRANSLATE_COMMENT("Binary (0 and 1)", "Numbers");
		case 6:
			return B_TRANSLATE_COMMENT("Heximal (0 to 5)", "Numbers");
		case 8:
			return B_TRANSLATE_COMMENT("Octal (0 to 7)", "Numbers");
		case 16:
			return B_TRANSLATE_COMMENT("Hexadecimal (0 to F)", "Numbers");
	}
	return B_TRANSLATE_COMMENT("Decimal (0 to 9)", "Numbers");
}


const int kBases[] = { 2, 6, 8, kDecimal, 16 };


class HexWindow : public GameWindow {
public:
	HexWindow()
		:
		GameWindow(B_TRANSLATE_SYSTEM_NAME("HexVexed"),
			"HexVexed_R5_settings", new HexField()),
		fBase(kDecimal)
	{
		fField = static_cast<HexField*>(Field());
		for (int i = HexGame::kMinSide; i <= HexGame::kMaxSide; i++) {
			AddSize(BString() << i << " x " << i,
				BString() << i << "x" << i);
		}
		AddButton(kButtonUndo, R5_GLYPH_UNDO,
			B_TRANSLATE("Take the last move back"));
		AddButton(kButtonRedo, R5_GLYPH_REDO,
			B_TRANSLATE("Make the move again"));
		AddButton(kButtonNew, R5_GLYPH_RELOAD, B_TRANSLATE("New game"));
		AddButton(kButtonSizes, R5_GLYPH_GRID, B_TRANSLATE("Size"));
		AddButton(kButtonScores, R5_GLYPH_TROPHY, B_TRANSLATE("Best times"));
		UseScores(BGameKit::B_HIGH_SCORE_LOWER_FIRST, true,
			B_TRANSLATE_COMMENT("BEST TIMES", "In capitals A to Z only: the "
				"letters are drawn in pixels"),
			B_TRANSLATE_COMMENT("TIME", "In capitals A to Z only"));
		UseRestart();
		UseClock();
		Begin();
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == kMsgBase) {
			const int base = message->GetInt32("base", kDecimal);
			if (base != fBase) {
				fBase = base;
				StartNewGame();
			}
			return;
		}
		GameWindow::MessageReceived(message);
	}

protected:
	virtual BString Variant() const
	{
		// Fewer numbers make an easier puzzle: each has its own list.
		BString variant(GameWindow::Variant());
		if (fBase != kDecimal)
			variant << " 0-" << "0123456789ABCDEF"[fBase - 1];
		return variant;
	}

	virtual BString ScoresName() const
	{
		return Variant();
	}

	virtual void NewGame()
	{
		fField->Start(Size() + HexGame::kMinSide, fBase,
			std::random_device()());
	}

	virtual void LoadChoices(const BMessage& game)
	{
		const int base = game.GetInt32("base", kDecimal);
		for (size_t i = 0; i < sizeof(kBases) / sizeof(kBases[0]); i++) {
			if (kBases[i] == base)
				fBase = base;
		}
	}

	virtual void SaveChoices(BMessage& game)
	{
		game.AddInt32("base", fBase);
	}

	virtual bool LoadGame(const BMessage& game)
	{
		const void* numbers;
		const void* places;
		ssize_t numberCount;
		ssize_t placeCount;
		return game.FindData("numbers", B_RAW_TYPE, &numbers, &numberCount)
				== B_OK
			&& game.FindData("places", B_RAW_TYPE, &places, &placeCount)
				== B_OK
			&& fField->Restore(Size() + HexGame::kMinSide, fBase,
				(const int8_t*)numbers, numberCount, (const int8_t*)places,
				placeCount)
			&& !fField->Game().IsSolved();
	}

	virtual void SaveGame(BMessage& game)
	{
		const HexGame& hex = fField->Game();
		std::vector<int8_t> numbers;
		for (int i = 0; i < hex.CountTiles(); i++) {
			numbers.insert(numbers.end(), hex.TileOf(i).numbers,
				hex.TileOf(i).numbers + HexGame::kSides);
		}
		game.AddData("numbers", B_RAW_TYPE, numbers.data(), numbers.size());
		game.AddData("places", B_RAW_TYPE, hex.Places().data(),
			hex.Places().size());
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
				true, std::max((int64)1, (int64)(Clock().Elapsed()
					/ 1000000)));
		}
	}

	virtual void Update()
	{
		const HexGame& game = fField->Game();
		BString note(B_TRANSLATE_COMMENT("of %count% in place",
			"Under the number of tiles in place"));
		note.ReplaceFirst("%count%", BString() << game.CountTiles());
		SetTop(BString() << game.CountPlaced(), note, ClockText(),
			B_TRANSLATE("time"));
		EnableButton(kButtonUndo, game.CanUndo() && !IsEnded());
		EnableButton(kButtonRedo, game.CanRedo() && !IsEnded());
	}

	virtual void AddToMenu(BMenu* menu)
	{
		BMenu* bases = new BMenu(B_TRANSLATE("Numbers"));
		for (size_t i = 0; i < sizeof(kBases) / sizeof(kBases[0]); i++) {
			BMessage* message = new BMessage(kMsgBase);
			message->AddInt32("base", kBases[i]);
			BMenuItem* item = new BMenuItem(base_name(kBases[i]), message);
			item->SetMarked(kBases[i] == fBase);
			bases->AddItem(item);
		}
		bases->SetTargetForItems(this);
		menu->AddItem(bases);
	}

	virtual void ShowHelp()
	{
		const HelpText kTexts[] = {
			{ B_TRANSLATE("The game"),
				B_TRANSLATE("Drag the tiles from the right to the grid at "
					"the left. Where two tiles touch, both sides must have "
					"the same number. All tiles have a place.") },
			{ B_TRANSLATE("A tile that does not fit"),
				B_TRANSLATE("The outline under a tile is green when it fits "
					"there and red when it does not. A tile that fits can "
					"still be the wrong one. The right button puts a tile "
					"back with the others.") },
			{ B_TRANSLATE("Sizes and numbers"),
				B_TRANSLATE("Choose a grid from 3 by 3 to 7 by 7. In the "
					"menu you can also choose other numbers. Each choice "
					"has its own best times.") },
			{ B_TRANSLATE("Keyboard"),
				B_TRANSLATE("The arrow keys go to a tile. The space bar "
					"picks a tile up and puts it down. Backspace takes a "
					"move back.") },
			{ B_TRANSLATE("Game controller"),
				B_TRANSLATE("The stick goes to a tile, and A picks it "
					"up and puts it down. B takes a move back, X makes it "
					"again and Y shows the best times.") }
		};
		ShowHelpTexts(kTexts, sizeof(kTexts) / sizeof(kTexts[0]));
	}

private:
	HexField*			fField;
	int					fBase;
};


class HexApp : public GameApp {
public:
	HexApp()
		:
		GameApp("application/x-vnd.wgp-HexVexed",
			B_TRANSLATE_SYSTEM_NAME("HexVexed"))
			// HexVexed's own signature
	{
	}

protected:
	virtual GameWindow* MakeWindow()
	{
		return new HexWindow();
	}

	virtual void FillAbout(BAppearanceKit::BAboutPanel* about)
	{
		about->SetDescription(B_TRANSLATE("Lay the tiles so that the "
			"numbers match."));
		about->AddInfo("HexVexed", B_TRANSLATE("Scott McCreary, Luke "
			"(noryb009) and Puck Meerburg\nDarkWyrm (BeVexed, the game it "
			"comes from)"));
	}
};


}	// namespace


int
main()
{
	HexApp app;
	app.Run();
	return 0;
}
