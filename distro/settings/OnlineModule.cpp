/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The add-on settings_online: the Online accounts page (OnlinePage.cpp,
 * docs/design/MAIL.md, "Settings: Online accounts"). Under Accounts, not
 * locked: these are the signed-in person's own accounts. A change applies
 * at once; Revert puts back the accounts from when the page was opened,
 * as far as that can be done; Defaults stays gray (no factory setup).
 */


#include "OnlinePage.h"
#include "SettingsModule.h"

#include <Catalog.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Online accounts"


class OnlineModule : public SettingsModule,
	public SettingsRemadePage {
public:
	OnlineModule()
		:
		fPage(NULL)
	{
	}

	virtual	const char*			Identifier() const { return "online"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Online accounts"); }
	virtual	const char*			Category() const { return "accounts"; }
	virtual	const char*			Description() const
									{ return B_TRANSLATE("Mail and other online services"); }
	virtual	const char*			Keywords() const
									{ return B_TRANSLATE_COMMENT("mail e-mail email "
										"account online microsoft outlook "
										"hotmail google gmail icloud yahoo imap "
										"smtp pop3 sign in password",
										"Search words, separated by spaces. Keep the English "
										"words and add words in your language."); }
	virtual	bool				CanSave() const { return true; }

	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame)
								{
									(void)frame;
									fPage = new OnlinePage(context);
									return fPage;
								}
	virtual	status_t			LoadSettings(SettingsContext* context)
									{ (void)context; return B_OK; }
	// Every change is written when it is made.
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
	virtual	bool				CanRemakePage(BView* page) const
								{
									(void)page;
									return fPage == NULL || !fPage->IsBusy();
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
			OnlinePage*			fPage;
};


extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new OnlineModule();
}
