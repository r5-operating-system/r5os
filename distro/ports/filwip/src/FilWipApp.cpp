/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * FilWip for R5.
 */


#include <Application.h>
#include <Catalog.h>
#include <String.h>

#include <AboutPanel.h>

#include "FilWipWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FilWipApp"


static const char* const kSignature = "application/x-vnd.Ram-FilWip";
	// FilWip's own signature, so what opens FilWip keeps opening it


class FilWipApp : public BApplication {
public:
	FilWipApp()
		:
		BApplication(kSignature)
	{
	}

	virtual void ReadyToRun()
	{
		(new FilWipWindow())->Show();
	}

	virtual void AboutRequested()
	{
		BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
			B_TRANSLATE_SYSTEM_NAME("FilWip"), kSignature);
		about->SetVersionNote(
			B_TRANSLATE("Enhanced for R5 Operating System"),
			FILWIP_VERSION);
		about->SetDescription(B_TRANSLATE("Erases the files that programs "
			"leave behind."));
		about->AddInfo("FilWip", B_TRANSLATE("Ramshankar "
			"(original author)"));
		about->AddInfo("HaikuArchives", "Humdinger, Janus, Puck Meerburg, "
			"Robert Mercer, Sergei Reznikov");
		about->AddInfo(B_TRANSLATE("The version for R5"),
			"R5 Operating System Contributors");
		// what the Somebody Public License asks for, section 2.2.1
		BString license(
			B_TRANSLATE("Somebody Public License, and MIT for R5's parts."));
		license << "\n" << B_TRANSLATE("This is a changed version, not a "
				"distribution of the original author,")
			<< "\n" << B_TRANSLATE("who is not responsible or liable for it.");
		about->AddInfo(B_TRANSLATE("License"), license);
		about->Show();
	}
};


int
main()
{
	FilWipApp app;
	app.Run();
	return 0;
}
