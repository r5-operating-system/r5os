/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Lights Off for R5: the application and About Lights Off.
 */


#include <Application.h>
#include <Catalog.h>

#include <AboutPanel.h>

#include "LightsOffWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "LightsOffApp"


static const char* const kSignature = "application/x-vnd.wgp-LightsOff";
	// Lights Off's own signature, so what opens it keeps opening it


class LightsOffApp : public BApplication {
public:
	LightsOffApp()
		:
		BApplication(kSignature)
	{
	}

	virtual void ReadyToRun()
	{
		(new LightsOffWindow())->Show();
	}

	virtual void AboutRequested()
	{
		BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
			B_TRANSLATE_SYSTEM_NAME("Lights Off"), kSignature);
		about->SetVersionNote(
			B_TRANSLATE("Enhanced for R5 Operating System"),
			LIGHTSOFF_VERSION);
		about->SetDescription(B_TRANSLATE("Turn all the lights off."));
		about->AddInfo("Lights Off", B_TRANSLATE("DarkWyrm (original "
			"author)\nOwen Pan (random puzzles)\nHumdinger (icon)"));
		about->AddInfo(B_TRANSLATE("The version for R5"),
			"R5 Operating System Contributors");
		about->AddInfo(B_TRANSLATE("License"), "MIT");
		about->Show();
	}
};


int
main()
{
	LightsOffApp app;
	app.Run();
	return 0;
}
