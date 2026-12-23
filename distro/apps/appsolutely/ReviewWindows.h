/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef REVIEW_WINDOWS_H
#define REVIEW_WINDOWS_H


#include <FilePanel.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <Window.h>


class BButton;
class BCardLayout;
class BCheckBox;
class BGroupView;
class BStringView;
class BTextView;
class LinkView;
class StarChooser;

namespace BAppearanceKit {
	class BAccentButton;
	class BNote;
	class BTextField;
}


/*!	What went wrong, for the errors every call to the review server can have;
	\a answer is ReviewServer's.
*/
BString review_error_text(const BMessage* answer);


/*!	The small windows of signing in and reviewing (the approved sketch of
	23 Dec 2026): on glass where the effects show, over the store window,
	Escape closes them.
*/
class ReviewDialog : public BWindow {
public:
								ReviewDialog(BWindow* parent, const char* title,
									uint32 flags = B_NOT_RESIZABLE | B_NOT_ZOOMABLE);

	virtual	void				Show();

protected:
			// Shows \a text in the red note, or takes the note away.
	static	void				SetError(BAppearanceKit::BNote* note, const char* text);

			BMessenger			fStore;
};


/*!	Signing in: the address, the code from the mail and, the first time,
	a name and the terms. Sends the store MSG_STORE_SIGNED_IN.
*/
class SignInWindow : public ReviewDialog {
public:
								SignInWindow(BWindow* parent);

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);

private:
	enum step {
		STEP_MAIL = 0,
		STEP_CODE,
		STEP_NAME
	};

			BView*				_BuildMail();
			BView*				_BuildCode();
			BView*				_BuildName();
			void				_ShowStep(step which);
			void				_SetBusy(bool busy);
			void				_UpdateButtons();
			void				_SendMail();
			void				_CodeAccepted(BMessage* answer);
			void				_NeedNameOrTerms();
			void				_Continue();
			void				_Agree();
			void				_Finish();

private:
			BCardLayout*		fSteps;
			step				fStep;
			bool				fBusy;

			BAppearanceKit::BTextField*
								fMailField;
			BAppearanceKit::BAccentButton*
								fSendButton;
			BAppearanceKit::BNote*
								fMailError;

			BStringView*		fSentTo;
			BAppearanceKit::BTextField*
								fCodeField;
			LinkView*			fSendAgain;
			BButton*			fBackButton;
			BAppearanceKit::BAccentButton*
								fSignInButton;
			BAppearanceKit::BNote*
								fCodeError;

			BStringView*		fNameTitle;
			BStringView*		fNameText;
			BGroupView*			fNameRow;
			BAppearanceKit::BTextField*
								fNameField;
			BCheckBox*			fAgree;
			BAppearanceKit::BAccentButton*
								fContinueButton;
			BAppearanceKit::BNote*
								fNameError;

			BString				fRequestId;
			BString				fToken;
			double				fExpiresAt;
			BString				fNickname;
			BString				fConditionsCode;
				// of the terms the check box is about
			bool				fKept;
				// the session is this computer's; else it ends with the window
};


/*!	Writing a review, or changing the one there is. \a review has the app:
	"name", "title" and the fields of the server's create call under "app";
	and for a change "code", "rating" and "comment". Sends the store
	MSG_STORE_REVIEW_CHANGED with "name".
*/
class ReviewWindow : public ReviewDialog {
public:
								ReviewWindow(BWindow* parent, const BMessage& review,
									const char* nickname);

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Update();
			void				_Post();

private:
			BString				fName;
			BMessage			fApp;
			BString				fCode;
			StarChooser*		fStars;
			BTextView*			fText;
			BStringView*		fCount;
			BAppearanceKit::BAccentButton*
								fPostButton;
			BAppearanceKit::BNote*
								fError;
			bool				fBusy;
};


/*!	Tells the people who read the reviews what is wrong with one. */
class ReportWindow : public ReviewDialog {
public:
								ReportWindow(BWindow* parent, const char* code,
									const char* nickname);

	virtual	void				MessageReceived(BMessage* message);

private:
			BString				fCode;
			BAppearanceKit::BTextField*
								fReason;
			BAppearanceKit::BAccentButton*
								fReportButton;
			BAppearanceKit::BNote*
								fError;
			bool				fBusy;
};


/*!	File > Account…: signing out, the person's data and deleting it all.
	Sends the store MSG_STORE_SIGNED_OUT.
*/
class AccountWindow : public ReviewDialog {
public:
								AccountWindow(BWindow* parent, const char* nickname);

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_SetBusy(bool busy);
			void				_SignedOut();
			void				_Save(const BString& text);

private:
			BButton*			fButtons[4];
			BAppearanceKit::BNote*
								fError;
			BFilePanel			fSavePanel;
			entry_ref			fSaveDirectory;
			BString				fSaveName;
};


/*!	The terms, as the server has them now. */
class TermsWindow : public ReviewDialog {
public:
								TermsWindow(BWindow* parent);

	virtual	void				MessageReceived(BMessage* message);

private:
			BTextView*			fText;
};


#endif // REVIEW_WINDOWS_H
