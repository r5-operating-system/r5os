/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "ReviewWindows.h"

#include <Alert.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <Directory.h>
#include <File.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <TextView.h>

#include <AccentButton.h>
#include <Note.h>
#include <TextField.h>
#include <WindowEffects.h>

#include <algorithm>
#include <ctype.h>
#include <math.h>

#include "BitmapHolder.h"
#include "LinkView.h"
#include "RatingView.h"
#include "ReviewAccount.h"
#include "ReviewServer.h"
#include "SharedIcons.h"
#include "StoreMessages.h"
#include "StoreViews.h"
#include "WebAppInterface.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ReviewWindows"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BNote;
using BAppearanceKit::BTextField;


enum {
	kMsgChanged				= 'RWch',
	kMsgSendMail			= 'RWsm',
	kMsgMailSent			= 'RWms',
	kMsgSignIn				= 'RWsi',
	kMsgSignedIn			= 'RWsd',
	kMsgBack				= 'RWbk',
	kMsgShowTerms			= 'RWst',
	kMsgConditions			= 'RWcd',
	kMsgTerms				= 'RWtt',
	kMsgContinue			= 'RWco',
	kMsgNameSet				= 'RWns',
	kMsgAgreed				= 'RWag',
	kMsgPost				= 'RWpo',
	kMsgPosted				= 'RWpd',
	kMsgReport				= 'RWrp',
	kMsgReported			= 'RWrd',
	kMsgSignOut				= 'RWso',
	kMsgSignOutAll			= 'RWsa',
	kMsgSignedOutAll		= 'RWsb',
	kMsgSaveData			= 'RWsv',
	kMsgData				= 'RWda',
	kMsgDelete				= 'RWde',
	kMsgDeleted				= 'RWdd'
};

static const int32 kMaxComment = 2000;
	// characters, as the server's check.MaxComment
static const int32 kMinimumAge = 16;
	// until the server has said it


static void
put_on_glass(BView* view)
{
	// fields, text and notes keep their own background
	if (dynamic_cast<BTextField*>(view) != NULL || dynamic_cast<BNote*>(view) != NULL
		|| dynamic_cast<BScrollView*>(view) != NULL || dynamic_cast<BTextView*>(view) != NULL) {
		return;
	}
	if (view->ViewColor() != B_TRANSPARENT_COLOR)
		BAppearanceKit::set_view_glass(view, true);
	for (int32 i = 0; BView* child = view->ChildAt(i); i++)
		put_on_glass(child);
}


static BStringView*
heading(const char* text)
{
	BStringView* view = new BStringView("heading", text);
	BFont font = store_font(14, true);
	view->SetFont(&font);
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}


static BStringView*
quiet_text(const char* text)
{
	BStringView* view = new BStringView("text", text);
	view->SetHighUIColor(B_PANEL_TEXT_COLOR, 0.7f);
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}


/*!	A link that tells its window. */
class WindowLink : public LinkView {
public:
	WindowLink(const char* text, uint32 what)
		:
		LinkView("link", text, new BMessage(what))
	{
	}

	virtual void AttachedToWindow()
	{
		LinkView::AttachedToWindow();
		SetTarget(NULL, Window());
	}
};


static LinkView*
window_link(const char* text, uint32 what)
{
	LinkView* view = new WindowLink(text, what);
	BSize size(ceilf(view->StringWidth(text)) + 1, B_SIZE_UNSET);
	view->SetExplicitMinSize(size);
	view->SetExplicitMaxSize(size);
	return view;
}


static BNote*
error_note()
{
	BNote* note = new BNote("");
	note->SetKind(BAppearanceKit::B_NOTE_ERROR);
	note->Hide();
	return note;
}


BString
review_error_text(const BMessage* answer)
{
	if (answer->GetInt32("status", B_ERROR) != B_OK)
		return B_TRANSLATE("The server cannot be reached. Try again later.");
	BString field(answer->GetString("field", ""));
	switch (answer->GetInt32("code", 0)) {
		case ERROR_CODE_LIMITEXCEEDED:
			return B_TRANSLATE("That was a lot at once. Try again in an hour.");
		case ERROR_CODE_AUTHORIZATIONFAILURE:
			return B_TRANSLATE("You are signed out. Sign in and try again.");
		case ERROR_CODE_VALIDATION:
			if (field == "signin" || field == "writing")
				return B_TRANSLATE("This is switched off for now. Try again later.");
			break;
	}
	return B_TRANSLATE("Something went wrong on the server. Try again later.");
}


static bool
answer_ok(const BMessage* answer)
{
	return answer->GetInt32("status", B_ERROR) == B_OK && answer->GetInt32("code", 0) == 0;
}


/*!	Whether signing in helps: no session, or no name or terms yet. */
static bool
needs_sign_in(const BMessage* answer)
{
	BString field(answer->GetString("field", ""));
	return answer->GetInt32("code", 0) == ERROR_CODE_AUTHORIZATIONFAILURE
		|| field == "nickname" || field == "userUsageConditions";
}


/*!	The stars to choose, from HaikuDepot's RatePackageWindow: they follow
	the mouse, a click keeps them. Left and Right choose with the keyboard.
*/
class StarChooser : public RatingView {
public:
	StarChooser(int32 rating)
		:
		RatingView("stars"),
		fChosen(rating)
	{
		SetFlags(Flags() | B_NAVIGABLE);
		SetRating(rating);
	}

	int32 Chosen() const
	{
		return fChosen;
	}

	virtual void MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
	{
		if (dragMessage != NULL)
			return;
		if ((transit != B_INSIDE_VIEW && transit != B_ENTERED_VIEW) || where.x > MinSize().width)
			SetRating(fChosen);
		else
			SetRating(_RatingAt(where));
	}

	virtual void MouseDown(BPoint where)
	{
		_Choose(_RatingAt(where));
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (bytes[0] == B_LEFT_ARROW)
			_Choose(std::max(fChosen - 1, static_cast<int32>(1)));
		else if (bytes[0] == B_RIGHT_ARROW)
			_Choose(std::min(fChosen + 1, static_cast<int32>(5)));
		else
			RatingView::KeyDown(bytes, numBytes);
	}

	virtual void MakeFocus(bool focus = true)
	{
		RatingView::MakeFocus(focus);
		Invalidate();
	}

	virtual void Draw(BRect updateRect)
	{
		RatingView::Draw(updateRect);
		if (IsFocus() && Window()->IsActive()) {
			SetHighUIColor(B_KEYBOARD_NAVIGATION_COLOR);
			BRect bounds = Bounds();
			StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
		}
	}

protected:
	virtual const BBitmap* StarBitmap()
	{
		if (Rating() < 1)
			return SharedIcons::IconStarGrey16Scaled()->Bitmap();
		return SharedIcons::IconStarBlue16Scaled()->Bitmap();
	}

private:
	int32 _RatingAt(BPoint where)
	{
		int32 rating = static_cast<int32>(ceilf(5 * where.x / MinSize().width));
		return std::max(static_cast<int32>(1), std::min(static_cast<int32>(5), rating));
	}

	void _Choose(int32 rating)
	{
		fChosen = rating;
		SetRating(rating);
		Window()->PostMessage(kMsgChanged);
	}

	int32	fChosen;
};


/*!	The text of the review; the window hears of every change. */
class ReviewTextView : public BTextView {
public:
	ReviewTextView()
		:
		BTextView("review", B_WILL_DRAW | B_NAVIGABLE)
	{
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		// Tab goes on to the buttons
		if (numBytes == 1 && bytes[0] == B_TAB)
			BView::KeyDown(bytes, numBytes);
		else
			BTextView::KeyDown(bytes, numBytes);
	}

protected:
	virtual void InsertText(const char* text, int32 length, int32 offset,
		const text_run_array* runs)
	{
		BTextView::InsertText(text, length, offset, runs);
		_Changed();
	}

	virtual void DeleteText(int32 from, int32 to)
	{
		BTextView::DeleteText(from, to);
		_Changed();
	}

private:
	void _Changed()
	{
		if (Window() != NULL)
			Window()->PostMessage(kMsgChanged);
	}
};


// #pragma mark - ReviewDialog


ReviewDialog::ReviewDialog(BWindow* parent, const char* title, uint32 flags)
	:
	BWindow(BRect(0, 0, 100, 100), title, B_TITLED_WINDOW_LOOK, B_FLOATING_SUBSET_WINDOW_FEEL,
		flags | B_NOT_MINIMIZABLE | B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fStore(parent)
{
	AddToSubset(parent);
}


void
ReviewDialog::Show()
{
	BWindow::Show();
	if (Lock()) {
		BAppearanceKit::set_window_glass(this, true);
		for (int32 i = 0; BView* child = ChildAt(i); i++)
			put_on_glass(child);
		Unlock();
	}
}


/*static*/ void
ReviewDialog::SetError(BNote* note, const char* text)
{
	if (text != NULL)
		note->SetText(text);
	set_view_shown(note, text != NULL);
}


// #pragma mark - SignInWindow


SignInWindow::SignInWindow(BWindow* parent)
	:
	ReviewDialog(parent, B_TRANSLATE("Sign in")),
	fStep(STEP_MAIL),
	fBusy(false),
	fExpiresAt(0),
	fKept(false)
{
	BView* steps = new BView("steps", 0);
	fSteps = new BCardLayout();
	steps->SetLayout(fSteps);
	steps->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fSteps->AddView(_BuildMail());
	fSteps->AddView(_BuildCode());
	fSteps->AddView(_BuildName());

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(steps);

	_ShowStep(STEP_MAIL);
	CenterIn(parent->Frame());
}


BView*
SignInWindow::_BuildMail()
{
	float u = store_unit();
	fMailField = new BTextField("mail", NULL);
	fMailField->SetModificationMessage(new BMessage(kMsgChanged));
	fMailField->SetExplicitMinSize(BSize(roundf(290 * u), B_SIZE_UNSET));
	fMailError = error_note();
	fSendButton = new BAccentButton("send", B_TRANSLATE("Send code"),
		new BMessage(kMsgSendMail));

	BGroupView* view = new BGroupView("mail step", B_VERTICAL);
	BLayoutBuilder::Group<>(view)
		.Add(heading(B_TRANSLATE("Sign in to write a review")))
		.Add(quiet_text(B_TRANSLATE("We send you a code. You do not need a password.")))
		.AddGroup(B_HORIZONTAL)
			.Add(new BStringView("mail label", B_TRANSLATE("E-mail:")))
			.Add(fMailField)
		.End()
		.Add(fMailError)
		.AddGlue()
		.AddGroup(B_HORIZONTAL)
			.Add(window_link(B_TRANSLATE("Terms and privacy"), kMsgShowTerms))
			.AddGlue()
			.Add(new BButton("cancel", B_TRANSLATE("Cancel"), new BMessage(B_QUIT_REQUESTED)))
			.Add(fSendButton)
		.End();
	return view;
}


BView*
SignInWindow::_BuildCode()
{
	fSentTo = quiet_text("");
	fCodeField = new BTextField("code", NULL);
	fCodeField->SetModificationMessage(new BMessage(kMsgChanged));
	fCodeError = error_note();
	fSendAgain = window_link(B_TRANSLATE("Send again"), kMsgSendMail);
	fBackButton = new BButton("back", B_TRANSLATE("Back"), new BMessage(kMsgBack));
	fSignInButton = new BAccentButton("sign in", B_TRANSLATE("Sign in"),
		new BMessage(kMsgSignIn));

	BGroupView* view = new BGroupView("code step", B_VERTICAL);
	BLayoutBuilder::Group<>(view)
		.Add(heading(B_TRANSLATE("Check your mail")))
		.Add(fSentTo)
		.AddGroup(B_HORIZONTAL)
			.Add(new BStringView("code label", B_TRANSLATE("Code:")))
			.Add(fCodeField)
		.End()
		.Add(fCodeError)
		.AddGroup(B_HORIZONTAL)
			.Add(quiet_text(B_TRANSLATE("No mail? Look in your spam folder.")))
			.Add(fSendAgain)
		.End()
		.AddGlue()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fBackButton)
			.Add(fSignInButton)
		.End();
	return view;
}


BView*
SignInWindow::_BuildName()
{
	fNameTitle = heading(B_TRANSLATE("Choose a name"));
	fNameText = quiet_text(
		B_TRANSLATE("Everyone sees it with your reviews. You cannot change it later."));
	fNameField = new BTextField("name", NULL);
	fNameField->SetPlaceholder(B_TRANSLATE("4 to 16 small letters and digits"));
	fNameField->SetModificationMessage(new BMessage(kMsgChanged));
	fNameRow = new BGroupView("name row", B_HORIZONTAL);
	BLayoutBuilder::Group<>(fNameRow)
		.Add(new BStringView("name label", B_TRANSLATE("Name:")))
		.Add(fNameField);
	fAgree = new BCheckBox("agree", "", new BMessage(kMsgChanged));
	fNameError = error_note();
	fContinueButton = new BAccentButton("continue", B_TRANSLATE("Continue"),
		new BMessage(kMsgContinue));

	BGroupView* view = new BGroupView("name step", B_VERTICAL);
	BLayoutBuilder::Group<>(view)
		.Add(fNameTitle)
		.Add(fNameText)
		.Add(fNameRow)
		.Add(fAgree)
		.Add(fNameError)
		.AddGlue()
		.AddGroup(B_HORIZONTAL)
			.Add(window_link(B_TRANSLATE("Read the terms"), kMsgShowTerms))
			.AddGlue()
			.Add(new BButton("cancel", B_TRANSLATE("Cancel"), new BMessage(B_QUIT_REQUESTED)))
			.Add(fContinueButton)
		.End();
	return view;
}


bool
SignInWindow::QuitRequested()
{
	// stopped after the code: that session is of no use to anyone
	if (!fToken.IsEmpty() && !fKept) {
		ReviewCall call("session/end");
		call.token = fToken;
		ReviewServer::Start(call, BMessenger(), BMessage());
	}
	return true;
}


void
SignInWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChanged:
			_UpdateButtons();
			break;

		case kMsgSendMail:
			if (!fBusy)
				_SendMail();
			break;

		case kMsgMailSent:
		{
			_SetBusy(false);
			BNote* note = fStep == STEP_MAIL ? fMailError : fCodeError;
			BMessage result;
			if (!answer_ok(message) || message->FindMessage("result", &result) != B_OK) {
				if (BString(message->GetString("field", "")) == "email")
					SetError(note, B_TRANSLATE("This is not an e-mail address."));
				else
					SetError(note, review_error_text(message));
				break;
			}
			fRequestId = result.GetString("requestId", "");
			SetError(fCodeError, NULL);
			fCodeField->SetText("");
			BString text(B_TRANSLATE("We sent a code to %address%."));
			text.ReplaceFirst("%address%", fMailField->Text());
			fSentTo->SetText(text);
			_ShowStep(STEP_CODE);
			break;
		}

		case kMsgBack:
			SetError(fMailError, NULL);
			_ShowStep(STEP_MAIL);
			break;

		case kMsgSignIn:
		{
			BString code(fCodeField->Text());
			code.RemoveSet(" -");
			SetError(fCodeError, NULL);
			_SetBusy(true);
			ReviewCall call("sign-in/mail-finish");
			call.request.AddString("requestId", fRequestId);
			call.request.AddString("code", code);
			ReviewServer::Start(call, this, BMessage(kMsgSignedIn));
			break;
		}

		case kMsgSignedIn:
			_CodeAccepted(message);
			break;

		case kMsgConditions:
		{
			_SetBusy(false);
			BMessage result;
			if (!answer_ok(message) || message->FindMessage("result", &result) != B_OK) {
				SetError(fNameError, review_error_text(message));
				break;
			}
			fConditionsCode = result.GetString("code", "");
			BString text(B_TRANSLATE("I am %age% or older and agree to the terms"));
			text.ReplaceFirst("%age%", BString()
				<< static_cast<int32>(result.GetDouble("minimumAge", kMinimumAge)));
			fAgree->SetLabel(text);
			_UpdateButtons();
			break;
		}

		case kMsgShowTerms:
			// the store's: a window over this one cannot have its own
			fStore.SendMessage(MSG_STORE_SHOW_TERMS);
			break;

		case kMsgContinue:
			_Continue();
			break;

		case kMsgNameSet:
			if (answer_ok(message)) {
				fNickname = fNameField->Text();
				_Agree();
				break;
			}
			_SetBusy(false);
			if (BString(message->GetString("field", "")) == "nickname") {
				if (BString(message->GetString("why", "")) == "notunique") {
					SetError(fNameError,
						B_TRANSLATE("Someone else has this name. Choose another one."));
				} else {
					SetError(fNameError, B_TRANSLATE("This name is not possible. Use 4 to 16 "
						"small letters and digits."));
				}
			} else
				SetError(fNameError, review_error_text(message));
			break;

		case kMsgAgreed:
			_SetBusy(false);
			if (answer_ok(message)) {
				_Finish();
				break;
			}
			if (BString(message->GetString("why", "")) == "notlatest") {
				_NeedNameOrTerms();
				SetError(fNameError,
					B_TRANSLATE("The terms have just changed. Read them again."));
			} else
				SetError(fNameError, review_error_text(message));
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
SignInWindow::_ShowStep(step which)
{
	fStep = which;
	fSteps->SetVisibleItem(static_cast<int32>(which));
	switch (which) {
		case STEP_MAIL:
			SetDefaultButton(fSendButton);
			fMailField->MakeFocus(true);
			break;
		case STEP_CODE:
			SetDefaultButton(fSignInButton);
			fCodeField->MakeFocus(true);
			break;
		case STEP_NAME:
			SetDefaultButton(fContinueButton);
			if (fNickname.IsEmpty())
				fNameField->MakeFocus(true);
			else
				fAgree->MakeFocus(true);
			break;
	}
	_UpdateButtons();
}


void
SignInWindow::_SetBusy(bool busy)
{
	fBusy = busy;
	_UpdateButtons();
}


void
SignInWindow::_UpdateButtons()
{
	BString mail(fMailField->Text());
	fMailField->SetEnabled(!fBusy);
	fSendButton->SetEnabled(!fBusy && mail.FindFirst('@') > 0);

	BString code(fCodeField->Text());
	code.RemoveSet(" -");
	fCodeField->SetEnabled(!fBusy);
	fSendAgain->SetEnabled(!fBusy);
	fBackButton->SetEnabled(!fBusy);
	fSignInButton->SetEnabled(!fBusy && code.Length() == 8);

	fNameField->SetEnabled(!fBusy);
	fAgree->SetEnabled(!fBusy && !fConditionsCode.IsEmpty());
	fContinueButton->SetEnabled(!fBusy && fAgree->Value() == B_CONTROL_ON
		&& (!fNickname.IsEmpty() || strlen(fNameField->Text()) >= 4));
}


void
SignInWindow::_SendMail()
{
	BString address(fMailField->Text());
	address.Trim();
	fMailField->SetText(address);
	SetError(fMailError, NULL);
	SetError(fCodeError, NULL);
	_SetBusy(true);
	ReviewCall call("sign-in/mail-start");
	call.request.AddString("email", address);
	ReviewServer::Start(call, this, BMessage(kMsgMailSent));
}


void
SignInWindow::_CodeAccepted(BMessage* answer)
{
	_SetBusy(false);
	BMessage result;
	if (!answer_ok(answer) || answer->FindMessage("result", &result) != B_OK) {
		if (BString(answer->GetString("field", "")) == "code") {
			SetError(fCodeError, B_TRANSLATE("This code is wrong or too old. Check it, or send "
				"a new one."));
		} else
			SetError(fCodeError, review_error_text(answer));
		fCodeField->MakeFocus(true);
		return;
	}

	fToken = result.GetString("token", "");
	fExpiresAt = result.GetDouble("expiresAt", 0);
	BMessage user;
	BMessage agreement;
	result.FindMessage("user", &user);
	user.FindMessage("userUsageConditionsAgreement", &agreement);
	fNickname = user.GetString("nickname", "");
	if (!fNickname.IsEmpty() && agreement.GetBool("isLatest", false))
		_Finish();
	else
		_NeedNameOrTerms();
}


void
SignInWindow::_NeedNameOrTerms()
{
	if (!fNickname.IsEmpty()) {
		fNameTitle->SetText(B_TRANSLATE("Agree to the terms"));
		fNameText->SetText(B_TRANSLATE("Read them before you go on."));
	}
	set_view_shown(fNameRow, fNickname.IsEmpty());
	fConditionsCode = "";
	fAgree->SetValue(B_CONTROL_OFF);
	_SetBusy(true);
	_ShowStep(STEP_NAME);
	ReviewServer::Start(ReviewCall("user/get-user-usage-conditions"), this,
		BMessage(kMsgConditions));
}


void
SignInWindow::_Continue()
{
	SetError(fNameError, NULL);
	_SetBusy(true);
	if (!fNickname.IsEmpty()) {
		_Agree();
		return;
	}
	ReviewCall call("sign-in/set-name");
	call.token = fToken;
	call.request.AddString("nickname", fNameField->Text());
	ReviewServer::Start(call, this, BMessage(kMsgNameSet));
}


void
SignInWindow::_Agree()
{
	ReviewCall call("user/agree-user-usage-conditions");
	call.token = fToken;
	call.request.AddString("userUsageConditionsCode", fConditionsCode);
	ReviewServer::Start(call, this, BMessage(kMsgAgreed));
}


void
SignInWindow::_Finish()
{
	// The key store can ask the person for permission: this window is done,
	// its thread can wait for that.
	Hide();
	ReviewAccount::Set(fToken, static_cast<uint64>(fExpiresAt), fNickname);
	fKept = true;
	fStore.SendMessage(MSG_STORE_SIGNED_IN);
	PostMessage(B_QUIT_REQUESTED);
}


// #pragma mark - ReviewWindow


ReviewWindow::ReviewWindow(BWindow* parent, const BMessage& review, const char* nickname)
	:
	ReviewDialog(parent, "", B_NOT_ZOOMABLE),
	fName(review.GetString(STORE_KEY_NAME, "")),
	fCode(review.GetString("code", "")),
	fBusy(false)
{
	float u = store_unit();
	BString title(B_TRANSLATE("Review %app%"));
	title.ReplaceFirst("%app%", review.GetString("title", ""));
	SetTitle(title);
	review.FindMessage("app", &fApp);

	fStars = new StarChooser(static_cast<int32>(review.GetDouble("rating", 0)));
	fText = new ReviewTextView();
	fText->SetInsets(roundf(6 * u), roundf(6 * u), roundf(6 * u), roundf(6 * u));
	fText->SetText(review.GetString("comment", ""));
	BScrollView* scroll = new BScrollView("review scroll", fText, 0, false, true);
	scroll->SetExplicitMinSize(BSize(roundf(290 * u), roundf(94 * u)));
	fCount = quiet_text("");
	fCount->SetAlignment(B_ALIGN_RIGHT);
	fError = error_note();
	fPostButton = new BAccentButton("post", B_TRANSLATE("Post"), new BMessage(kMsgPost));
	BString as(B_TRANSLATE("as %nickname%"));
	as.ReplaceFirst("%nickname%", nickname);

	BStringView* textLabel = new BStringView("text label", B_TRANSLATE("Review:"));
	textLabel->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_TOP));
	BStringView* starsLabel = new BStringView("stars label", B_TRANSLATE("Stars:"));
	starsLabel->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_VERTICAL_CENTER));
	fStars->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_VERTICAL_CENTER));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(starsLabel, 0, 0)
			.Add(fStars, 1, 0)
			.Add(textLabel, 0, 1)
			.Add(scroll, 1, 1)
			.Add(fCount, 1, 2)
			.SetColumnWeight(0, 0)
		.End()
		.Add(quiet_text(B_TRANSLATE("Your first review appears after we have read it.")))
		.Add(fError)
		.AddGroup(B_HORIZONTAL)
			.Add(quiet_text(as))
			.AddGlue()
			.Add(new BButton("cancel", B_TRANSLATE("Cancel"), new BMessage(B_QUIT_REQUESTED)))
			.Add(fPostButton)
		.End();

	// no default button: Return starts a new line in the text
	_Update();
	fText->MakeFocus(true);
	CenterIn(parent->Frame());
}


void
ReviewWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChanged:
			_Update();
			break;

		case kMsgPost:
			_Post();
			break;

		case kMsgPosted:
		{
			fBusy = false;
			_Update();
			if (answer_ok(message)) {
				BMessage changed(MSG_STORE_REVIEW_CHANGED);
				changed.AddString(STORE_KEY_NAME, fName);
				fStore.SendMessage(&changed);
				PostMessage(B_QUIT_REQUESTED);
				break;
			}
			BString field(message->GetString("field", ""));
			if (needs_sign_in(message)) {
				// the text stays here; Post works again after it
				SetError(fError, B_TRANSLATE("Sign in, and choose Post again."));
				fStore.SendMessage(MSG_STORE_SIGN_IN);
			} else if (field == "comment") {
				SetError(fError, B_TRANSLATE("The review has characters that cannot be shown. "
					"Use plain text."));
			} else if (field == "pkgName"
				|| message->GetInt32("code", 0) == ERROR_CODE_OBJECTNOTFOUND) {
				SetError(fError, B_TRANSLATE("This review was changed on another computer. "
					"Close this window and open the app again."));
			} else
				SetError(fError, review_error_text(message));
			break;
		}

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
ReviewWindow::_Update()
{
	int32 count = BString(fText->Text()).CountChars();
	BString text(B_TRANSLATE("%count% of %most%"));
	text.ReplaceFirst("%count%", BString() << count);
	text.ReplaceFirst("%most%", BString() << kMaxComment);
	fCount->SetText(text);
	fPostButton->SetEnabled(!fBusy && fStars->Chosen() > 0 && count <= kMaxComment);
}


void
ReviewWindow::_Post()
{
	SetError(fError, NULL);
	fBusy = true;
	_Update();

	ReviewCall call(fCode.IsEmpty() ? "user-rating/create-user-rating"
		: "user-rating/update-user-rating");
	call.signedIn = true;
	if (fCode.IsEmpty())
		call.request = fApp;
	else {
		call.request.AddString("code", fCode);
		call.request.AddString("naturalLanguageCode", fApp.GetString("naturalLanguageCode", ""));
		call.request.AddString("filter", "RATING");
		call.request.AddString("filter", "COMMENT");
		call.request.AddString("filter", "NATURALLANGUAGE");
	}
	call.request.AddInt32("rating", fStars->Chosen());
	call.request.AddString("comment", fText->Text());
	ReviewServer::Start(call, this, BMessage(kMsgPosted));
}


// #pragma mark - ReportWindow


ReportWindow::ReportWindow(BWindow* parent, const char* code, const char* nickname)
	:
	ReviewDialog(parent, B_TRANSLATE("Report a review")),
	fCode(code),
	fBusy(false)
{
	BString text(B_TRANSLATE("What is wrong with the review of %nickname%?"));
	text.ReplaceFirst("%nickname%", nickname);
	fReason = new BTextField("reason", NULL);
	fReason->SetModificationMessage(new BMessage(kMsgChanged));
	fReason->SetExplicitMinSize(BSize(roundf(340 * store_unit()), B_SIZE_UNSET));
	fError = error_note();
	fReportButton = new BAccentButton("report", B_TRANSLATE("Report"),
		new BMessage(kMsgReport));
	fReportButton->SetEnabled(false);

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(heading(text))
		.Add(fReason)
		.Add(fError)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton("cancel", B_TRANSLATE("Cancel"), new BMessage(B_QUIT_REQUESTED)))
			.Add(fReportButton)
		.End();

	SetDefaultButton(fReportButton);
	fReason->MakeFocus(true);
	CenterIn(parent->Frame());
}


void
ReportWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChanged:
			fReportButton->SetEnabled(!fBusy && BString(fReason->Text()).Trim().Length() > 0);
			break;

		case kMsgReport:
		{
			SetError(fError, NULL);
			fBusy = true;
			fReportButton->SetEnabled(false);
			ReviewCall call("user-rating/report");
			call.signedIn = true;
			call.request.AddString("code", fCode);
			call.request.AddString("reason", fReason->Text());
			ReviewServer::Start(call, this, BMessage(kMsgReported));
			break;
		}

		case kMsgReported:
			fBusy = false;
			fReportButton->SetEnabled(true);
			// a review that is gone meanwhile needs no report
			if (answer_ok(message)
				|| message->GetInt32("code", 0) == ERROR_CODE_OBJECTNOTFOUND) {
				PostMessage(B_QUIT_REQUESTED);
			} else if (needs_sign_in(message)) {
				SetError(fError, B_TRANSLATE("Sign in, and choose Report again."));
				fStore.SendMessage(MSG_STORE_SIGN_IN);
			} else
				SetError(fError, review_error_text(message));
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


// #pragma mark - AccountWindow


AccountWindow::AccountWindow(BWindow* parent, const char* nickname)
	:
	ReviewDialog(parent, B_TRANSLATE("Account")),
	fSavePanel(B_SAVE_PANEL)
{
	struct {
		const char*	title;
		const char*	text;
		const char*	button;
		uint32		what;
	} const rows[] = {
		{ B_TRANSLATE("This computer"), NULL, B_TRANSLATE("Sign out"), kMsgSignOut },
		{ B_TRANSLATE("All computers"), NULL, B_TRANSLATE("Sign out all"), kMsgSignOutAll },
		{ B_TRANSLATE("Your data"), B_TRANSLATE("Your name and reviews, in a file"),
			B_TRANSLATE("Save…"), kMsgSaveData },
		{ B_TRANSLATE("Delete account"), B_TRANSLATE("Also deletes your reviews"),
			B_TRANSLATE("Delete…"), kMsgDelete }
	};

	fError = error_note();
	BGroupView* list = new BGroupView("rows", B_VERTICAL, B_USE_SMALL_SPACING);
	float width = 0;
	for (int32 i = 0; i < 4; i++) {
		if (rows[i].what == kMsgDelete) {
			BAccentButton* remove = new BAccentButton("button", rows[i].button,
				new BMessage(rows[i].what));
			remove->SetDestructive(true);
			fButtons[i] = remove;
		} else {
			fButtons[i] = new BButton("button", rows[i].button, new BMessage(rows[i].what));
		}
		width = std::max(width, fButtons[i]->PreferredSize().width);

		BGroupView* text = new BGroupView(B_VERTICAL, 0);
		text->AddChild(new BStringView("row title", rows[i].title));
		if (rows[i].text != NULL) {
			BStringView* small = quiet_text(rows[i].text);
			BFont font = store_font(10.5f, false);
			small->SetFont(&font);
			text->AddChild(small);
		}
		if (i > 0)
			list->AddChild(new BSeparatorView(B_HORIZONTAL));
		BLayoutBuilder::Group<>(list->GroupLayout())
			.AddGroup(B_HORIZONTAL)
				.Add(text)
				.AddGlue()
				.Add(fButtons[i])
			.End();
	}
	for (int32 i = 0; i < 4; i++) {
		fButtons[i]->SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
		fButtons[i]->SetExplicitMaxSize(BSize(width, B_SIZE_UNSET));
	}
	list->SetExplicitMinSize(BSize(roundf(340 * store_unit()), B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(heading(nickname))
		.Add(list)
		.Add(fError);

	fSavePanel.SetTarget(BMessenger(this));
	fSavePanel.SetSaveText("appsolutely-reviews.json");
	CenterIn(parent->Frame());
}


void
AccountWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSignOut:
		{
			// signed out here whatever the server answers
			ReviewCall call("session/end");
			call.token = ReviewAccount::Token();
			ReviewServer::Start(call, BMessenger(), BMessage());
			_SignedOut();
			break;
		}

		case kMsgSignOutAll:
		{
			_SetBusy(true);
			ReviewCall call("session/end-all");
			call.signedIn = true;
			ReviewServer::Start(call, this, BMessage(kMsgSignedOutAll));
			break;
		}

		case kMsgSaveData:
			fSavePanel.Show();
			break;

		case B_SAVE_REQUESTED:
		{
			if (message->FindRef("directory", &fSaveDirectory) != B_OK
				|| message->FindString("name", &fSaveName) != B_OK) {
				break;
			}
			_SetBusy(true);
			ReviewCall call("user/export-data");
			call.signedIn = true;
			call.wantBody = true;
			ReviewServer::Start(call, this, BMessage(kMsgData));
			break;
		}

		case kMsgData:
			_SetBusy(false);
			if (answer_ok(message))
				_Save(message->GetString("body", ""));
			else
				SetError(fError, review_error_text(message));
			break;

		case kMsgDelete:
		{
			BAlert* alert = new BAlert(B_TRANSLATE("Delete account"),
				B_TRANSLATE("Delete your account and all your reviews? You cannot undo this."),
				B_TRANSLATE("Cancel"), B_TRANSLATE("Delete"), NULL, B_WIDTH_AS_USUAL,
				B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			if (alert->Go() != 1)
				break;
			_SetBusy(true);
			ReviewCall call("user/delete-account");
			call.signedIn = true;
			ReviewServer::Start(call, this, BMessage(kMsgDeleted));
			break;
		}

		case kMsgSignedOutAll:
		case kMsgDeleted:
			_SetBusy(false);
			if (answer_ok(message)
				|| message->GetInt32("code", 0) == ERROR_CODE_AUTHORIZATIONFAILURE) {
				_SignedOut();
			} else if (BString(message->GetString("why", "")) == "signinagain") {
				SetError(fError, B_TRANSLATE("To be sure it is you: sign out, sign in again, "
					"and delete the account within ten minutes."));
			} else
				SetError(fError, review_error_text(message));
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
AccountWindow::_SetBusy(bool busy)
{
	if (busy)
		SetError(fError, NULL);
	for (int32 i = 0; i < 4; i++)
		fButtons[i]->SetEnabled(!busy);
}


void
AccountWindow::_SignedOut()
{
	Hide();
	ReviewAccount::Forget(ReviewAccount::Token());
	fStore.SendMessage(MSG_STORE_SIGNED_OUT);
	PostMessage(B_QUIT_REQUESTED);
}


void
AccountWindow::_Save(const BString& text)
{
	// {"result":…}: only what is in it
	BString data(text);
	data.Trim();
	const BString start("{\"result\":");
	if (data.StartsWith(start) && data.EndsWith("}")) {
		data.Truncate(data.Length() - 1);
		data.Remove(0, start.Length());
	}
	data << '\n';

	BDirectory directory(&fSaveDirectory);
	BFile file;
	status_t status = directory.InitCheck();
	if (status == B_OK) {
		status = file.SetTo(&directory, fSaveName,
			B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	}
	if (status == B_OK)
		status = file.WriteExactly(data.String(), data.Length());
	if (status != B_OK) {
		BString error(B_TRANSLATE("The file could not be saved: %error%"));
		error.ReplaceFirst("%error%", strerror(status));
		SetError(fError, error);
	}
}


// #pragma mark - TermsWindow


TermsWindow::TermsWindow(BWindow* parent)
	:
	ReviewDialog(parent, B_TRANSLATE("Terms and privacy"), 0)
{
	float u = store_unit();
	fText = new BTextView("terms");
	fText->MakeEditable(false);
	fText->SetInsets(roundf(10 * u), roundf(10 * u), roundf(10 * u), roundf(10 * u));
	fText->SetText(B_TRANSLATE("Loading…"));
	BScrollView* scroll = new BScrollView("terms scroll", fText, 0, false, true);
	scroll->SetExplicitMinSize(BSize(roundf(420 * u), roundf(280 * u)));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(scroll);
	CenterIn(parent->Frame());

	ReviewServer::Start(ReviewCall("user/get-user-usage-conditions"), this,
		BMessage(kMsgConditions));
}


void
TermsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgConditions:
		{
			BMessage result;
			message->FindMessage("result", &result);
			BString code(result.GetString("code", ""));
			// it becomes a part of an address
			bool good = !code.IsEmpty() && code.Length() <= 32;
			for (int32 i = 0; i < code.Length(); i++) {
				unsigned char c = code[i];
				good = good && (islower(c) || isdigit(c) || c == '-');
			}
			if (!answer_ok(message) || !good) {
				fText->SetText(review_error_text(message));
				break;
			}
			ReviewCall call("usage conditions");
			call.document = code;
			ReviewServer::Start(call, this, BMessage(kMsgTerms));
			break;
		}

		case kMsgTerms:
		{
			if (!answer_ok(message)) {
				fText->SetText(review_error_text(message));
				break;
			}
			// Markdown, of which the terms use headings and lists
			BString text(message->GetString("body", ""));
			text.ReplaceAll("\r\n", "\n");
			text.Prepend("\n");
			text.ReplaceAll("\n# ", "\n");
			text.ReplaceAll("\n## ", "\n");
			text.ReplaceAll("\n- ", "\n• ");
			text.Trim();
			fText->SetText(text);
			break;
		}

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
