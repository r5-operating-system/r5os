/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The add-on settings_printers: the Printers page (PrintersPage.cpp). It
 * replaced the launcher row of Haiku's Printers program (LegacyPrinters.cpp)
 * on 30 Nov 2026, with the same id, "printers". The page does not require
 * an administrator as a whole: adding, removing, renaming and the driver
 * are gray while the lock is closed (as Bluetooth's switch); the cards, the
 * status, one's own jobs and one's own default printer work for everyone.
 * Revert puts back the default-printer choice from when the page was
 * opened; Defaults is "the printer I used last".
 */


#include "PrintersPage.h"
#include "SettingsModule.h"

#include <Catalog.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Printers"


class PrintersModule : public SettingsModule,
	public SettingsRemadePage {
public:
	PrintersModule()
		:
		fPage(NULL)
	{
	}

	virtual	const char*			Identifier() const { return "printers"; }
	virtual	const char*			Name() const { return B_TRANSLATE("Printers"); }
	virtual	const char*			Category() const { return "devices"; }
	virtual	const char*			Description() const
									{ return B_TRANSLATE("Printers and print jobs"); }
	virtual	const char*			Keywords() const
									{ return B_TRANSLATE_COMMENT("print printer pdf queue "
										"ink toner paper scanner",
										"Search words, separated by spaces. Keep the English "
										"words and add words in your language."); }
	virtual	bool				CanSave() const { return true; }

	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame)
								{
									(void)frame;
									fPage = new PrintersPage(context);
									return fPage;
								}
	virtual	status_t			LoadSettings(SettingsContext* context)
									{ (void)context; return B_OK; }
	// Every change goes to print_server when it is made.
	virtual	status_t			SaveSettings(SettingsContext* context)
									{ (void)context; return B_OK; }
	virtual	status_t			RevertSettings(SettingsContext* context)
								{
									(void)context;
									if (fPage == NULL || !fPage->LockLooper())
										return B_OK;
									status_t status = fPage->Revert();
									fPage->UnlockLooper();
									return status;
								}
	virtual	bool				CanApplyDefaults() const { return true; }
	virtual	status_t			ApplyDefaults(SettingsContext* context)
								{
									(void)context;
									if (fPage == NULL || !fPage->LockLooper())
										return B_OK;
									status_t status = fPage->ApplyDefaults();
									fPage->UnlockLooper();
									return status;
								}
	virtual	void				SavePageState(BView* page,
									BMessage* state) const
								{
									(void)page;
									if (fPage != NULL)
										fPage->SaveOpened(state);
								}
	virtual	void				RestorePageState(BView* page,
									const BMessage& state)
								{
									(void)page;
									if (fPage != NULL)
										fPage->RestoreOpened(state);
								}

private:
			PrintersPage*		fPage;
};


extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new PrintersModule();
}
