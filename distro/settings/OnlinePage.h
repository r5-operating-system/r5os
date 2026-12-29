/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Online accounts page (docs/design/MAIL.md, "Settings: Online
 * accounts"; mockup docs/design/mail-mockup, scenes "Settings: Online
 * accounts" and "Add account"). Built like Printers: the accounts as cards
 * (BCardStrip) with an "Add account" end card, the chosen account under
 * them. The accounts are the Online Accounts Kit's (libr5online); an
 * account used for mail also has a mail_daemon account (BMailAccountSettings)
 * whose IMAP and SMTP settings name the online account, so the add-ons
 * take its password from the key store. Not locked: these are the person's
 * own accounts.
 */
#ifndef R5_SETTINGS_ONLINE_PAGE_H
#define R5_SETTINGS_ONLINE_PAGE_H


#include <GroupView.h>
#include <Message.h>
#include <String.h>

#include <vector>


class BButton;
class BCardLayout;
class BCheckBox;
class BMenuField;
class BStringView;
class BTextView;
class SettingsContext;

namespace BAppearanceKit {
	class BAccentButton;
	class BCardStrip;
	class BChoiceCard;
	class BNote;
	class BPasswordControl;
	class BTextField;
}

namespace BOnlineKit {
	class BServerSignInRequest;
	class BSignInRequest;
}


class ServerLookup;


class OnlinePage : public BGroupView {
public:
								OnlinePage(SettingsContext* context);
	virtual						~OnlinePage();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			status_t			Revert();
			// An account is being added or signed in.
			bool				IsBusy() const;

			// For the page that replaces this one: the chosen account and what
			// Revert puts back.
			void				SaveOpened(BMessage* state) const;
			void				RestoreOpened(const BMessage& state);

private:
			BView*				_BuildList();
			BView*				_BuildAdd();
			BMenuField*			_SecurityField(const char* name);

			void				_SetProviderIcons();
			void				_Reload();
			void				_ShowSelected();
			BString				_SelectedID() const;

			void				_ShowList();
			void				_ShowAdd(const char* againID = NULL);
			void				_UpdateAdd();
			void				_SetBusy(const char* text);

			void				_StartAdd();
			void				_ServersFound(BMessage* servers);
			void				_ShowGuessedServers(const BMessage& servers);
			void				_EndLookup();
			void				_AddPasswordAccount(const BMessage& servers);
			void				_SavePasswordAgain();
			void				_StartBrowserSignIn(const char* provider,
									const char* accountID);
			void				_BrowserSignInDone(BMessage* message);

			void				_SetUsesMail(bool use);
			void				_SetNotification(bool notify);
			void				_Remove(bool confirmed);
			void				_SignOut(const char* id);
			void				_Error(const char* what, status_t status);

			SettingsContext*	fContext;

			BCardLayout*		fDeck;
			BView*				fListCard;
			BView*				fAddCard;

			BAppearanceKit::BCardStrip* fCards;
			BView*				fDetails;
			BStringView*		fUseLabel;
			BCheckBox*			fUseMail;
			BCheckBox*			fNotify;
			BStringView*		fAccountLine;
			BButton*			fSignInAgain;
			BButton*			fRemove;

			BStringView*		fAddTitle;
			BView*				fChoices;
			BAppearanceKit::BChoiceCard* fMicrosoft;
			BAppearanceKit::BChoiceCard* fGoogle;
			BAppearanceKit::BChoiceCard* fOther;
			BAppearanceKit::BNote* fNote;
			BView*				fPasswordForm;
			BAppearanceKit::BTextField* fAddress;
			BAppearanceKit::BPasswordControl* fPassword;
			BButton*			fServerButton;
			BView*				fServerForm;
			BAppearanceKit::BTextField* fInHost;
			BAppearanceKit::BTextField* fInPort;
			BMenuField*			fInKind;
			BMenuField*			fInSecurity;
			BAppearanceKit::BTextField* fOutHost;
			BAppearanceKit::BTextField* fOutPort;
			BMenuField*			fOutSecurity;
			BAppearanceKit::BTextField* fUsername;
			BStringView*		fBusy;
			BButton*			fCancel;
			BAppearanceKit::BAccentButton* fContinue;

			BMessage			fAccounts;
				// "account" archives in the order of the cards
			BString				fSelected;
			BString				fAgainID;
			BString				fLookupAddress;
			ServerLookup*		fLookup;
			bool				fGuessed;
			BOnlineKit::BSignInRequest* fSignIn;
			BOnlineKit::BServerSignInRequest* fServerSignIn;
			std::vector<thread_id> fSignOuts;
			BMessage			fRevertAccounts;
			bool				fHaveRevert;
};


#endif	// R5_SETTINGS_ONLINE_PAGE_H
