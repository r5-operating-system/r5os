/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BeMines for R5: the application and About BeMines.
 */


#include <Application.h>
#include <Catalog.h>
#include <Roster.h>

#include <AboutPanel.h>

#include <string.h>

#include "BeMinesWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "BeMinesApp"


static const char* const kSignature = "application/x-vnd.dw-BeMines";
	// BeMines' own signature, so what opens BeMines keeps opening it


class BeMinesApp : public BApplication {
public:
	BeMinesApp(bool cheat)
		:
		BApplication(kSignature),
		fCheat(cheat)
	{
	}

	virtual void ReadyToRun()
	{
		(new BeMinesWindow(fCheat))->Show();
	}

	virtual void AboutRequested()
	{
		BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
			B_TRANSLATE_SYSTEM_NAME("BeMines"), kSignature);
		about->SetVersionNote(
			B_TRANSLATE("Enhanced for R5 Operating System"),
			BEMINES_VERSION);
		about->SetDescription(B_TRANSLATE("Find the mines without stepping "
			"on one."));
		about->AddInfo("BeMines", B_TRANSLATE("DarkWyrm "
			"(original author)"));
		about->AddInfo("HaikuArchives", "Adrien Destugues, Diver,\n"
			"Humdinger, Janus, Johan Wagenheim,\n"
			"Justin Stressman, Kevin Adams,\n"
			"Raheem Idowu");
		about->AddInfo(B_TRANSLATE("The version for R5"),
			"R5 Operating System Contributors");
		about->AddInfo(B_TRANSLATE("Sounds (CC BY 3.0)"),
			B_TRANSLATE("Click sound by Sebastian\n"
				"Lose and win sounds by Mike Koenig"));
		about->AddInfo(B_TRANSLATE("License"), "MIT");
		about->Show();
	}

private:
	bool	fCheat;
};


int
main(int argc, char** argv)
{
	BeMinesApp app(argc == 2 && strcmp(argv[1], "-cheat") == 0);
	app.Run();
	return 0;
}
