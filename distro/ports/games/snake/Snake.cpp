/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Snake: eat the eggs, and do not bite yourself. After smooth-snake by
 * Alexey Kutepov.
 */


#include <Catalog.h>

#include <random>

#include <AboutPanel.h>
#include <GameController.h>
#include <R5Icons.h>

#include <GameApp.h>
#include <GameWindow.h>

#include "SnakeField.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Snake"


namespace {


const bigtime_t kSteps[] = { 170000, 125000, 90000 };
	// microseconds for a square: slow, normal (smooth-snake's), fast


class SnakeWindow : public GameWindow {
public:
	SnakeWindow()
		:
		GameWindow(B_TRANSLATE_SYSTEM_NAME("Snake"), "Snake_settings",
			new SnakeField()),
		fEggs(0)
	{
		fField = static_cast<SnakeField*>(Field());
		fField->SetSigns(B_TRANSLATE("Ready?"),
			B_TRANSLATE("Press an arrow key"), B_TRANSLATE("Paused"),
			B_TRANSLATE("Press the space bar to go on"));
		AddSize(B_TRANSLATE("Slow"), "SLOW");
		AddSize(B_TRANSLATE("Normal"), "NORMAL");
		AddSize(B_TRANSLATE("Fast"), "FAST");
		SetDefaultSize(1);
		AddButton(kButtonNew, R5_GLYPH_RELOAD, B_TRANSLATE("New game"));
		AddButton(kButtonScores, R5_GLYPH_TROPHY,
			B_TRANSLATE("High scores"));
		UseScores(BGameKit::B_HIGH_SCORE_HIGHER_FIRST, false,
			B_TRANSLATE_COMMENT("HIGH SCORES", "In capitals A to Z only: "
				"the letters are drawn in pixels"),
			B_TRANSLATE_COMMENT("EGGS", "In capitals A to Z only"));
		Begin();
	}

protected:
	virtual void NewGame()
	{
		fEggs = 0;
		fField->Start(std::random_device()(), kSteps[Size()]);
	}

	virtual void FieldEvents(uint32 events)
	{
		if (IsEnded())
			return;
		fEggs = fField->Eggs();
		if ((events & (1 << SnakeGame::kAte)) != 0)
			Rumble(BGameKit::B_RUMBLE_TICK);
		const bool filled = (events & (1 << SnakeGame::kFilled)) != 0;
		if (filled || (events & (1 << SnakeGame::kDied)) != 0) {
			const bool best = fEggs > 0 && fEggs > BestScore();
			BString text(B_TRANSLATE("Eggs: %count%"));
			text.ReplaceFirst("%count%", BString() << fEggs);
			EndGame(filled ? B_TRANSLATE("The field is full!")
				: best ? B_TRANSLATE("A new record!")
				: B_TRANSLATE("Ouch!"), text, B_TRANSLATE("New game"),
				filled || best, fEggs);
		}
		Update();
	}

	virtual void Activated(bool active)
	{
		if (!active)
			fField->Pause();
	}

	virtual void HandleController(uint32 pressed, int32 direction)
	{
		if (direction >= 0)
			fField->Steer((SnakeGame::Direction)direction);
				// ControllerInput has the same order
		else if (IsDown(pressed, B_CONTROLLER_BUTTON_A)) {
			if (IsEnded())
				fField->PushButton();
			else
				fField->TogglePause();
		}
	}

	virtual void Update()
	{
		SetTop(BString() << fEggs, B_TRANSLATE("eggs"),
			BString() << std::max((int64)fEggs, BestScore()),
			B_TRANSLATE_COMMENT("best", "Under the best score"));
	}

	virtual void ShowHelp()
	{
		const HelpText kTexts[] = {
			{ B_TRANSLATE("The game"),
				B_TRANSLATE("Eat the golden eggs. The snake grows with "
					"every egg. Do not bite yourself.") },
			{ B_TRANSLATE("The edges"),
				B_TRANSLATE("The snake may leave the field. It comes back "
					"on the other side.") },
			{ B_TRANSLATE("Speed"),
				B_TRANSLATE("The menu has three speeds. Each has its own "
					"high scores.") },
			{ B_TRANSLATE("Keyboard"),
				B_TRANSLATE("The arrow keys steer. Two quick turns after "
					"each other both count. The space bar pauses the game. "
					"It also pauses when you go to another window.") },
			{ B_TRANSLATE("Game controller"),
				B_TRANSLATE("The stick steers and A pauses the game. Y "
					"shows the high scores.") }
		};
		ShowHelpTexts(kTexts, sizeof(kTexts) / sizeof(kTexts[0]));
	}

private:
	SnakeField*			fField;
	int32				fEggs;
};


class SnakeApp : public GameApp {
public:
	SnakeApp()
		:
		GameApp("application/x-vnd.r5-Snake",
			B_TRANSLATE_SYSTEM_NAME("Snake"))
	{
	}

protected:
	virtual GameWindow* MakeWindow()
	{
		return new SnakeWindow();
	}

	virtual void FillAbout(BAppearanceKit::BAboutPanel* about)
	{
		about->SetDescription(B_TRANSLATE("Eat the eggs and grow."));
		about->AddInfo("smooth-snake",
			B_TRANSLATE("Alexey Kutepov (the game it comes from)"));
	}
};


}	// namespace


int
main()
{
	SnakeApp app;
	app.Run();
	return 0;
}
