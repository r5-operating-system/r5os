/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Device Manager. Distributed under the terms of the MIT License.
 */


#include <AboutPanel.h>
#include <Application.h>
#include <Catalog.h>

extern "C" {
#include "dm_wrapper.h"
}

#include "MainWindow.h"
#include "Messages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AboutWindow"


class DeviceManagerApp : public BApplication {
public:
	DeviceManagerApp()
		:
		BApplication(kAppSignature)
	{
	}

	virtual void ReadyToRun()
	{
		init_dm_wrapper();
		(new MainWindow())->Show();
	}

	virtual void AboutRequested()
	{
		// In the look of About R5 (libr5ui, BAboutPanel).
		BAppearanceKit::BAboutPanel* about
			= new BAppearanceKit::BAboutPanel(B_TRANSLATE("Device Manager"),
				kAppSignature);
		about->AddInfo(B_TRANSLATE("License"),
			B_TRANSLATE("MIT. Other systems may use and change it."));
		about->AddInfo(B_TRANSLATE("Copyright"),
			B_TRANSLATE("\xC2\xA9 2026 R5 Operating System Contributors"));
		about->AddInfo(B_TRANSLATE("Based on"),
			B_TRANSLATE("Devices, \xC2\xA9 2008\xE2\x80\x93"
				"2026 Haiku, Inc. (MIT)"));
		about->AddInfo(B_TRANSLATE("Hardware names"),
			B_TRANSLATE("The PCI ID and USB ID lists"));
		about->Show();
	}

	virtual bool QuitRequested()
	{
		// Asks every window, so the main window can save its place.
		if (!BApplication::QuitRequested())
			return false;
		uninit_dm_wrapper();
		return true;
	}
};


int
main()
{
	DeviceManagerApp app;
	app.Run();
	return 0;
}
