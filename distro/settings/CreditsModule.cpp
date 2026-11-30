/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Credits page under About R5 in Settings (issue #4720).
 */


#include "AboutTextPage.h"
#include "SettingsModule.h"

#include <Catalog.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Credits"


static void
fill_credits(HyperTextView* view, const R5About::TextColors& colors)
{
	R5About::FillCredits(view, colors, true, false);
}


class CreditsModule : public SettingsModule {
public:
	virtual	const char*			Identifier() const { return "credits"; }
	virtual	const char*			Name() const { return B_TRANSLATE("Credits"); }
	virtual	const char*			Category() const { return "about"; }
	virtual	const char*			Description() const
		{ return B_TRANSLATE("The people who made R5"); }
	virtual	const char*			Keywords() const
		{ return B_TRANSLATE_COMMENT(
			"credits authors contributors maintainers haiku thanks",
			"Search words, separated by spaces. Keep the English words and add "
			"words in your language."); }
	virtual	bool				CanSave() const { return false; }

	virtual	BView*				CreateView(SettingsContext*, BRect)
	{
		return new AboutTextPageView("credits-page", fill_credits);
	}

	virtual	status_t			LoadSettings(SettingsContext*) { return B_OK; }
	virtual	status_t			SaveSettings(SettingsContext*) { return B_OK; }
	virtual	status_t			RevertSettings(SettingsContext*) { return B_OK; }
};


extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new CreditsModule();
}
