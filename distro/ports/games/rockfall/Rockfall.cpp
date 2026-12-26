/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Rockfall: break the rocks before they hit your ship. After "asteroids" by
 * Tsotchke.
 */


#include <Catalog.h>
#include <NumberFormat.h>

#include <math.h>

#include <random>

#include <AboutPanel.h>
#include <GameController.h>
#include <R5Icons.h>

#include <GameApp.h>
#include <GameWindow.h>

#include "RockField.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Rockfall"


namespace {


class RockWindow : public GameWindow {
public:
	RockWindow()
		:
		GameWindow(B_TRANSLATE_SYSTEM_NAME("Rockfall"), "Rockfall_settings",
			new RockField())
	{
		fField = static_cast<RockField*>(Field());
		fField->SetSigns(B_TRANSLATE("Ready?"),
			B_TRANSLATE("Press the space bar"), B_TRANSLATE("Paused"),
			B_TRANSLATE("Press the space bar to go on"));
		AddSize("", "");
		AddButton(kButtonNew, R5_GLYPH_RELOAD, B_TRANSLATE("New game"));
		AddButton(kButtonScores, R5_GLYPH_TROPHY,
			B_TRANSLATE("High scores"));
		UseScores(BGameKit::B_HIGH_SCORE_HIGHER_FIRST, false,
			B_TRANSLATE_COMMENT("HIGH SCORES", "In capitals A to Z only: "
				"the letters are drawn in pixels"),
			B_TRANSLATE_COMMENT("POINTS", "In capitals A to Z only"),
			B_TRANSLATE_COMMENT("WAVE", "In capitals A to Z only"));
		Begin();
	}

protected:
	virtual void NewGame()
	{
		fField->Start(std::random_device()());
	}

	virtual void FieldEvents(uint32 events)
	{
		if (IsEnded())
			return;
		if ((events & RockWorld::kShipLost) != 0)
			Rumble(BGameKit::B_RUMBLE_DOUBLE_PULSE);
		else if ((events & RockWorld::kRockBroke) != 0)
			Rumble(BGameKit::B_RUMBLE_TICK, 0.6f);
		if ((events & RockWorld::kOver) != 0) {
			const RockField::Score score = fField->GetScore();
			const bool best = score.points > 0
				&& score.points > BestScore();
			BString text(B_TRANSLATE("%points% points, wave %wave%"));
			text.ReplaceFirst("%points%", _Number(score.points));
			text.ReplaceFirst("%wave%", BString() << score.wave);
			EndGame(best ? B_TRANSLATE("A new record!")
				: B_TRANSLATE("No ships left"), text,
				B_TRANSLATE("New game"), best, score.points, score.wave);
		}
		Update();
	}

	virtual void Activated(bool active)
	{
		if (!active) {
			fField->ForgetKeys();
			fField->Pause();
		}
	}

	virtual void HandleController(uint32 pressed, int32 /*direction*/)
	{
		if (IsEnded()) {
			if (IsDown(pressed, B_CONTROLLER_BUTTON_A))
				fField->PushButton();
			return;
		}
		if (IsDown(pressed, B_CONTROLLER_BUTTON_B))
			fField->Pause();
		else if (IsDown(pressed, B_CONTROLLER_BUTTON_A))
			fField->Run();
		BGameController* controller = Controller().Controller();
		if (controller == NULL)
			return;
		RockWorld::Input input = { 0, 0, false };
		const float turn = controller->AxisValue(B_CONTROLLER_AXIS_LEFT_X)
			/ 32767.0f;
		const float push = -controller->AxisValue(B_CONTROLLER_AXIS_LEFT_Y)
			/ 32767.0f;
		// The middle of a stick is never quite 0.
		if (fabsf(turn) > 0.2f)
			input.turn = turn;
		if (push > 0.35f)
			input.push = push;
		if (controller->IsButtonDown(B_CONTROLLER_BUTTON_DPAD_LEFT))
			input.turn = -1;
		if (controller->IsButtonDown(B_CONTROLLER_BUTTON_DPAD_RIGHT))
			input.turn = 1;
		if (controller->IsButtonDown(B_CONTROLLER_BUTTON_DPAD_UP)
			|| controller->IsButtonDown(B_CONTROLLER_BUTTON_X))
			input.push = 1;
		input.fire = controller->IsButtonDown(B_CONTROLLER_BUTTON_A);
		fField->SetController(input);
	}

	virtual void Update()
	{
		const RockField::Score score = fField->GetScore();
		BString wave(B_TRANSLATE("Wave %wave%"));
		wave.ReplaceFirst("%wave%", BString() << score.wave);
		BString ships(B_TRANSLATE_COMMENT("ships left: %count%",
			"Under the wave"));
		ships.ReplaceFirst("%count%", BString() << score.ships);
		SetTop(_Number(score.points), B_TRANSLATE("points"), wave, ships);
	}

	virtual void ShowHelp()
	{
		const HelpText kTexts[] = {
			{ B_TRANSLATE("The game"),
				B_TRANSLATE("Shoot the rocks before they hit your ship. A "
					"large rock breaks into two smaller ones. When all are "
					"gone, the next wave comes, with more of them.") },
			{ B_TRANSLATE("Points"),
				B_TRANSLATE("A large rock gives 20 points, a middle one 50 "
					"and a small one 100. You have three ships, and get "
					"another one for every 10,000 points.") },
			{ B_TRANSLATE("The edges"),
				B_TRANSLATE("Everything that leaves the field comes back on "
					"the other side, your ship and your shots too.") },
			{ B_TRANSLATE("Keyboard"),
				B_TRANSLATE("The left and right arrow keys turn the ship, "
					"the up arrow pushes it and the space bar shoots. P "
					"pauses the game. It also pauses when you go to "
					"another window.") },
			{ B_TRANSLATE("Game controller"),
				B_TRANSLATE("The stick turns the ship, and pushes it when "
					"you hold it up. X pushes too. A shoots, B pauses and "
					"Y shows the high scores.") }
		};
		ShowHelpTexts(kTexts, sizeof(kTexts) / sizeof(kTexts[0]));
	}

private:
	BString _Number(int32 number)
	{
		BString text;
		if (fFormat.Format(text, number) != B_OK)
			text.SetTo("") << number;
		return text;
	}

	RockField*			fField;
	BNumberFormat		fFormat;
};


class RockApp : public GameApp {
public:
	RockApp()
		:
		GameApp("application/x-vnd.r5-Rockfall",
			B_TRANSLATE_SYSTEM_NAME("Rockfall"))
	{
	}

protected:
	virtual GameWindow* MakeWindow()
	{
		return new RockWindow();
	}

	virtual void FillAbout(BAppearanceKit::BAboutPanel* about)
	{
		about->SetDescription(B_TRANSLATE("Break the rocks before they hit "
			"your ship."));
		about->AddInfo("asteroids",
			B_TRANSLATE("Tsotchke (the game it comes from)"));
	}
};


}	// namespace


int
main()
{
	RockApp app;
	app.Run();
	return 0;
}
