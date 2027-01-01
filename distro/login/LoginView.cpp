/*
 * Copyright 2008, François Revol, <revol@free.fr>. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "LoginView.h"

#include "LoginApp.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "AccountAdmin.h"
#include "SignInLook.h"
#include "SignInClock.h"
#include <FindDirectory.h>
#include <Path.h>
#include <R5Pebble.h>

#include <AccentButton.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <Card.h>
#include <Font.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupView.h>
#include <R5IconView.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <Note.h>
#include <PasswordControl.h>
#include <PopUpMenu.h>
#include <R5Admin.h>
#include <R5Icons.h>
#include <R5Security.h>
#include <R5UI.h>
#include <ScrollView.h>
#include <String.h>
#include <StringFormat.h>
#include <StringView.h>

#include <TextControl.h>
#include <UserCard.h>
#include <UserListItem.h>
#include <Window.h>

#include <math.h>
#include <pwd.h>
#include <string.h>
#include <time.h>
#include <vector>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Login: Sign in view"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BCard;
using BAppearanceKit::BIconView;
using BAppearanceKit::BPasswordControl;
using BAppearanceKit::BPasswordStrengthBar;
using BAppearanceKit::BUserCard;
using BAppearanceKit::BUserListItem;


// The "@login" pill after "Signing in as".
class BadgeView : public BView {
public:
	BadgeView()
		:
		BView("badge", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
	{
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		BFont font = font_px(be_bold_font, 10.5f);
		SetFont(&font);
	}

	void SetText(const char* text)
	{
		fText = text;
		InvalidateLayout();
		Invalidate();
	}

	virtual BSize MinSize()
	{
		BFont font;
		GetFont(&font);
		font_height height;
		font.GetHeight(&height);
		return BSize(ceilf(font.StringWidth(fText.String()) + px(14)),
			ceilf(height.ascent + height.descent + px(2)));
	}

	virtual BSize MaxSize()
	{
		return MinSize();
	}

	virtual BSize PreferredSize()
	{
		return MinSize();
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		BRect bounds = Bounds();
		rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
		rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		float radius = bounds.Height() / 2;
		SetHighColor(mix_color(document, accent, 40));
		r5_fill_round_rect(this, bounds, radius, radius);

		BFont font;
		GetFont(&font);
		font_height height;
		font.GetHeight(&height);
		SetHighColor(tint_color(accent, B_DARKEN_2_TINT));
		SetDrawingMode(B_OP_OVER);
		DrawString(fText.String(), BPoint(floorf(px(7)),
			floorf((bounds.Height() + 1 - height.ascent - height.descent) / 2
				+ height.ascent)));
		SetDrawingMode(B_OP_COPY);
	}

private:
	BString			fText;
};


static bool
is_valid_shell(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_shell == NULL)
		return true;
	return strcmp(pwd->pw_shell, "false") != 0
		&& strcmp(pwd->pw_shell, "true") != 0
		&& strcmp(pwd->pw_shell, "/bin/false") != 0
		&& strcmp(pwd->pw_shell, "/bin/true") != 0;
}


// The role of the guest. A role stays in English, so it can be compared; it
// is translated only where this view shows it.
static const char* const kRoleNoPassword = "No password";


static const char*
shown_role(const char* role)
{
	if (strcmp(role, kRoleAdministrator) == 0)
		return B_TRANSLATE("Administrator");
	if (strcmp(role, kRoleStandard) == 0)
		return B_TRANSLATE("Standard");
	if (strcmp(role, kRoleNoPassword) == 0)
		return B_TRANSLATE("No password");
	return role;
}


struct AccountInfo {
	BString		login;
	BString		displayName;
	BString		role;
};


// #pragma mark - Safe mode password reset (#4778)


static const uint32 kMsgResetPick = 'srpk';
static const uint32 kMsgResetApply = 'srap';
static const uint32 kMsgResetCancel = 'srcn';


class SafeModeResetWindow : public BWindow {
public:
	SafeModeResetWindow(const BMessenger& loginView, const char* preferredLogin,
		BWindow* parent)
		:
		BWindow(BRect(0, 0, px(420), px(360)),
			B_TRANSLATE("Reset administrator password"),
			B_TITLED_WINDOW_LOOK, B_MODAL_ALL_WINDOW_FEEL,
			B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE | B_NOT_RESIZABLE
				| B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
				| B_CLOSE_ON_ESCAPE,
			B_ALL_WORKSPACES),
		fLoginView(loginView),
		fMenu(NULL),
		fPassword(NULL),
		fRepeat(NULL),
		fStrength(NULL),
		fHint(NULL),
		fFeedback(NULL),
		fResetButton(NULL)
	{
		const color_which document = B_DOCUMENT_BACKGROUND_COLOR;

		fMenu = new BPopUpMenu(B_TRANSLATE("Choose administrator"));
		BMenuItem* firstItem = NULL;
		BMenuItem* preferredItem = NULL;
		setpwent();
		for (;;) {
			struct passwd* pwd = getpwent();
			if (pwd == NULL)
				break;
			if (!is_listed_account(pwd) || !is_admin_user(pwd)
				|| is_disabled_user(pwd->pw_name)) {
				continue;
			}
			BString label;
			if (pwd->pw_gecos != NULL && pwd->pw_gecos[0] != '\0'
				&& strcmp(pwd->pw_gecos, pwd->pw_name) != 0) {
				label.SetToFormat("%s (%s)", pwd->pw_gecos, pwd->pw_name);
			} else {
				label.SetTo(pwd->pw_name);
			}
			BMessage* pick = login_local_message(kMsgResetPick);
			pick->AddString("login", pwd->pw_name);
			BMenuItem* item = new BMenuItem(label.String(), pick);
			fMenu->AddItem(item);
			if (firstItem == NULL) {
				firstItem = item;
				fSelectedLogin = pwd->pw_name;
			}
			if (preferredLogin != NULL
				&& strcmp(pwd->pw_name, preferredLogin) == 0) {
				preferredItem = item;
				fSelectedLogin = pwd->pw_name;
			}
		}
		endpwent();

		if (preferredItem != NULL)
			preferredItem->SetMarked(true);
		else if (firstItem != NULL)
			firstItem->SetMarked(true);

		BMenuField* adminField = new BMenuField("adminField",
			B_TRANSLATE("Administrator:"), fMenu);

		fPassword = new BPasswordControl("resetPassword", "", "",
			login_local_message(kMsgResetApply));
		fPassword->SetPlaceholder(B_TRANSLATE("New password"));
		fRepeat = new BPasswordControl("resetRepeat", "", "",
			login_local_message(kMsgResetApply));
		fRepeat->SetPlaceholder(B_TRANSLATE("Repeat password"));
		fStrength = new BPasswordStrengthBar("resetStrength");
		fStrength->SetViewUIColor(document);
		fHint = make_label("resetHint", BPasswordStrengthBar::HintFor(0),
			font_px(be_plain_font, 11.5f), document);

		BAppearanceKit::BNote* note = new BAppearanceKit::BNote(
			B_TRANSLATE("Saved passwords in the old key store cannot be "
				"opened with the new password. The old key store is moved "
				"aside and a new empty key store is created."));
		note->SetSignInMetrics();

		fFeedback = make_label("resetFeedback", "",
			font_px(be_plain_font, 12.0f), document);
		fFeedback->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

		BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
			login_local_message(kMsgResetCancel));
		fResetButton = new BAccentButton("reset",
			B_TRANSLATE("Reset password"),
			login_local_message(kMsgResetApply));
		fResetButton->SetEnabled(false);

		BCard* card = new BCard("resetCard", BAppearanceKit::B_CARD_DOCUMENT,
			B_VERTICAL);
		BGroupLayout* cardLayout = (BGroupLayout*)card->GetLayout();
		cardLayout->SetSpacing(px(8));
		BLayoutBuilder::Group<>(cardLayout)
			.SetInsets(px(16), px(16), px(16), px(16))
			.Add(make_label("resetTitle",
				B_TRANSLATE("Reset administrator password (Safe mode)"),
				font_px(be_bold_font, 14), document))
			.Add(adminField)
			.Add(make_label("resetPwLabel", B_TRANSLATE("New password"),
				font_px(be_bold_font, 12), document))
			.Add(fPassword)
			.Add(fRepeat)
			.Add(fStrength)
			.Add(fHint)
			.Add(note)
			.Add(fFeedback)
			.AddGroup(B_HORIZONTAL, px(8))
				.AddGlue()
				.Add(cancel)
				.Add(fResetButton)
			.End();

		BGroupView* root = new BGroupView(B_VERTICAL, 0);
		root->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		BLayoutBuilder::Group<>(root)
			.SetInsets(px(14), px(14), px(14), px(14))
			.Add(card);

		BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
			.Add(root);

		AddCommonFilter(r5_admin_new_input_filter());
		SetDefaultButton(fResetButton);
		Layout(true);
		ResizeToPreferred();
		if (parent != NULL)
			CenterIn(parent->Frame());
		else
			CenterOnScreen();
		fPassword->MakeFocus(true);
	}

	virtual void DispatchMessage(BMessage* message, BHandler* target)
	{
		uint32 what = message->what;
		BWindow::DispatchMessage(message, target);
		if (what == B_KEY_DOWN || what == B_PASTE || what == B_CUT
			|| what == B_UNDO || what == B_INPUT_METHOD_EVENT) {
			_UpdateState();
		}
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgResetPick:
				if (!r5_admin_is_local(message))
					return;
				fSelectedLogin = message->GetString("login", "");
				_UpdateState();
				break;
			case kMsgResetCancel:
				if (!r5_admin_is_local(message))
					return;
				PostMessage(B_QUIT_REQUESTED);
				break;
			case kMsgResetApply:
				if (!r5_admin_is_local(message))
					return;
				_Apply();
				break;
			default:
				BWindow::MessageReceived(message);
				break;
		}
	}

private:
	void _UpdateState()
	{
		const char* pw = fPassword->Text();
		const char* rep = fRepeat->Text();
		int32 strength = BPasswordStrengthBar::StrengthOf(pw);
		fStrength->SetStrength(strength);
		fHint->SetText(BPasswordStrengthBar::HintFor(strength));

		bool nonEmpty = pw != NULL && pw[0] != '\0';
		bool matches = nonEmpty && rep != NULL && strcmp(pw, rep) == 0;
		if (nonEmpty && rep != NULL && rep[0] != '\0' && !matches) {
			fFeedback->SetHighColor(ui_color(B_FAILURE_COLOR));
			fFeedback->SetText(B_TRANSLATE("The passwords do not match."));
		} else {
			fFeedback->SetText("");
		}
		fResetButton->SetEnabled(fSelectedLogin.Length() > 0 && matches);
	}

	void _Apply()
	{
		const char* pw = fPassword->Text();
		const char* rep = fRepeat->Text();
		if (fSelectedLogin.Length() == 0 || pw == NULL || pw[0] == '\0'
			|| rep == NULL || strcmp(pw, rep) != 0) {
			_UpdateState();
			return;
		}
		BMessage* req = login_local_message(kSafeModeResetPassword);
		req->AddString("login", fSelectedLogin);
		req->AddString("new password", pw);
		fPassword->SetText("");
		fRepeat->SetText("");
		fResetButton->SetEnabled(false);

		BMessage reply;
		status_t sendStatus = be_app_messenger.SendMessage(req, &reply,
			10000000, 10000000);
		// MakeEmpty() frees without wiping (issue #5043).
		BSecurityKit::BSecureBuffer::WipeMessageField(*req, "new password");
		req->MakeEmpty();
		delete req;

		status_t result = sendStatus == B_OK
			? reply.GetInt32("error", B_ERROR) : sendStatus;
		if (result != B_OK) {
			fFeedback->SetHighColor(ui_color(B_FAILURE_COLOR));
			fFeedback->SetText(reply.GetString("text",
				B_TRANSLATE("The password could not be reset.")));
			fPassword->MakeFocus(true);
			return;
		}

		BMessage* done = login_local_message(kSafeModeResetDone);
		done->AddString("login", fSelectedLogin);
		fLoginView.SendMessage(done);
		delete done;
		PostMessage(B_QUIT_REQUESTED);
	}

	BMessenger				fLoginView;
	BPopUpMenu*				fMenu;
	BString					fSelectedLogin;
	BPasswordControl*		fPassword;
	BPasswordControl*		fRepeat;
	BPasswordStrengthBar*	fStrength;
	BStringView*			fHint;
	BStringView*			fFeedback;
	BAccentButton*			fResetButton;
};


LoginView::LoginView()
	:
	BView("LoginView", B_WILL_DRAW | B_PULSE_NEEDED | B_SUPPORTS_LAYOUT),
	fHeaderCard(NULL),
	fWelcomeView(NULL),
	fSubtitleView(NULL),
	fUserSection(NULL),
	fSelectPersonLabel(NULL),
	fAccountCountLabel(NULL),
	fUserCardsGrid(NULL),
	fUserList(NULL),
	fUserScroll(NULL),
	fFormCard(NULL),
	fSingleBanner(NULL),
	fBannerAvatar(NULL),
	fBannerName(NULL),
	fBannerRole(NULL),
	fActiveLine(NULL),
	fActiveCaption(NULL),
	fActiveName(NULL),
	fActiveBadge(NULL),
	fPasswordLabel(NULL),
	fPasswordControl(NULL),
	fPasswordGroup(NULL),
	fGuestNote(NULL),
	fSetupGroup(NULL),
	fSetupName(NULL),
	fSetupPassword(NULL),
	fSetupRepeat(NULL),
	fSetupStrength(NULL),
	fSetupHint(NULL),
	fLiveNote(NULL),
	fSetupMode(false),
	fLiveMode(false),
	fBannerAdmin(false),
	fLoginButton(NULL),
	fForgotButton(NULL),
	fInfoView(NULL),
	fInfoIsError(false),
	fClockIcon(NULL),
	fClockView(NULL),
	fRebootButton(NULL),
	fHaltButton(NULL),
	fCardAvatar(NULL),
	fListAvatar(NULL),
	fBannerIcon(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	// The window is 440 mockup pixels wide.
	float width = px_side(440) - 2;
	SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
	SetExplicitMaxSize(BSize(width, B_SIZE_UNSET));

	// Each picture is rendered at the size it is shown, so none of them
	// is scaled.
	fCardAvatar = person_icon(r5_avatar_icon_side(px_side(38)));
	fListAvatar = person_icon(r5_avatar_icon_side(px_side(32)));
	fBannerIcon = person_icon(r5_avatar_icon_side(px_side(44)));

	const color_which document = B_DOCUMENT_BACKGROUND_COLOR;
	const color_which panel = B_PANEL_BACKGROUND_COLOR;

	// Header card: the pebble, "Welcome to R5" and the subtitle.
	fHeaderCard = new BCard("header", BAppearanceKit::B_CARD_DOCUMENT,
		B_HORIZONTAL);
	BBitmap* pebble = r5_pebble_bitmap(px_side(44));
	BIconView* logo = new BIconView("logo", pebble);
	delete pebble;

	fWelcomeView = make_label("welcome", B_TRANSLATE("Welcome to R5"),
		font_px(be_bold_font, 18), document);
	fSubtitleView = make_label("subtitle",
		B_TRANSLATE("Sign in to start your session"),
		font_px(be_plain_font, 12.5f), document);

	BGroupLayout* headerLayout = (BGroupLayout*)fHeaderCard->GetLayout();
	headerLayout->SetSpacing(px(14));
	BLayoutBuilder::Group<>(headerLayout)
		.SetInsets(px(16), px(14), px(16), px(14))
		.Add(logo)
		.AddGroup(B_VERTICAL, px(2))
			.Add(fWelcomeView)
			.Add(fSubtitleView)
		.End()
		.AddGlue();

	// The account picker, shown when there are two accounts or more.
	fUserSection = new BGroupView(B_VERTICAL, px(6));
	fUserSection->SetViewUIColor(panel);

	fSelectPersonLabel = make_label("personLabel", B_TRANSLATE("SELECT ACCOUNT"),
		font_px(be_bold_font, 11.5f), panel);
	fAccountCountLabel = make_label("accountCount", "",
		font_px(be_plain_font, 11), panel);

	fUserCardsGrid = new BGridView(px(8), px(8));
	fUserCardsGrid->SetViewUIColor(panel);

	fUserList = new BListView("users");
	fUserList->SetSelectionMessage(new BMessage(kUserSelected));
	fUserList->SetInvocationMessage(new BMessage(kUserInvoked));
	fUserScroll = new BScrollView("userssv", fUserList, 0, false, true);
	fUserScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, px(120)));
	fUserScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, px(148)));

	BLayoutBuilder::Group<>(fUserSection)
		.AddGroup(B_HORIZONTAL, px(8))
			.Add(fSelectPersonLabel)
			.AddGlue()
			.Add(fAccountCountLabel)
		.End()
		.Add(fUserCardsGrid)
		.Add(fUserScroll);

	// The form card.
	fFormCard = new BCard("form", BAppearanceKit::B_CARD_DOCUMENT, B_VERTICAL);

	// One account: its picture, name and role.
	fSingleBanner = new BGroupView(B_HORIZONTAL, px(12));
	fSingleBanner->SetViewUIColor(document);
	fBannerAvatar = new AvatarView((const BBitmap**)&fBannerIcon,
		px_side(44));
	fBannerName = make_label("bannerName", "",
		font_px(be_bold_font, 15), document);
	fBannerRole = make_label("bannerRole", "",
		font_px(be_bold_font, 11.5f), document);
	BLayoutBuilder::Group<>(fSingleBanner)
		.SetInsets(0, px(6), 0, px(6))
		.Add(fBannerAvatar)
		.AddGroup(B_VERTICAL, px(1))
			.Add(fBannerName)
			.Add(fBannerRole)
		.End()
		.AddGlue();

	// Several accounts: "Signing in as: Name @login".
	fActiveLine = new BGroupView(B_HORIZONTAL, px(8));
	fActiveLine->SetViewUIColor(document);
	fActiveCaption = make_label("activeCaption", B_TRANSLATE("Signing in as:"),
		font_px(be_plain_font, 12), document);
	fActiveName = make_label("activeName", "",
		font_px(be_bold_font, 13), document);
	fActiveBadge = new BadgeView();
	BLayoutBuilder::Group<>(fActiveLine)
		.Add(fActiveCaption)
		.Add(fActiveName)
		.Add(fActiveBadge)
		.AddGlue();

	fPasswordLabel = make_label("pwLabel", B_TRANSLATE("Password"),
		font_px(be_bold_font, 12), document);

	fPasswordControl = new BPasswordControl("password", "", "",
		login_local_message(kAttemptLogin));
	fPasswordControl->SetPlaceholder(B_TRANSLATE("Enter password"));

	fLoginButton = new BAccentButton("signin", B_TRANSLATE("Sign in"),
		login_local_message(kAttemptLogin));
	fLoginButton->SetExplicitMinSize(BSize(B_SIZE_UNSET, px_side(32) - 1));
	fLoginButton->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, px_side(32) - 1));

	fInfoView = make_label("info", "", font_px(be_plain_font, 12.5f),
		document);
	fInfoView->SetAlignment(B_ALIGN_CENTER);
	fInfoView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	// The password field keeps room for its focus ring around the field.
	// The button is inset by the same ring so both line up. The ring is
	// the frame inset plus the ring's outer pixel, which the control look
	// draws inside the frame rect (libr5ui, #5321).
	float ring;
	fPasswordControl->GetFrameInsets(NULL, &ring, NULL, NULL);
	ring += 1;
	fPasswordGroup = new BGroupView(B_VERTICAL, px(5) - ring);
	fPasswordGroup->SetViewUIColor(document);
	BLayoutBuilder::Group<>(fPasswordGroup)
		.Add(fPasswordLabel)
		.Add(fPasswordControl);

	BAppearanceKit::BNote* guestNote = new BAppearanceKit::BNote(
		B_TRANSLATE("Everything you make as Guest is deleted when you log out. "
		"Save what you want to keep on a USB stick or in the Shared folder."));
	guestNote->SetSignInMetrics();
	fGuestNote = guestNote;
	fGuestNote->Hide();

	// Accounts step 5: an installed R5 asks an account without a password
	// for its name and a password once, before its first desktop.
	fSetupName = new BTextControl("setupName", NULL, "", NULL);
	fSetupPassword = new BPasswordControl("setupPassword", "", "",
		login_local_message(kAttemptLogin));
	fSetupPassword->SetPlaceholder(B_TRANSLATE("New password"));
	fSetupRepeat = new BPasswordControl("setupRepeat", "", "",
		login_local_message(kAttemptLogin));
	fSetupRepeat->SetPlaceholder(B_TRANSLATE("Repeat password"));
	fSetupStrength = new BPasswordStrengthBar("setupStrength");
	fSetupStrength->SetViewUIColor(document);
	fSetupHint = make_label("setupHint", BPasswordStrengthBar::HintFor(0),
		font_px(be_plain_font, 11.5f), document);
	fSetupGroup = new BGroupView(B_VERTICAL, px(5) - ring);
	fSetupGroup->SetViewUIColor(document);
	BLayoutBuilder::Group<>(fSetupGroup)
		.Add(make_label("setupIntro",
			B_TRANSLATE("Choose a password for this account."),
			font_px(be_plain_font, 12.5f), document))
		.Add(make_label("setupNameLabel", B_TRANSLATE("Your name"),
			font_px(be_bold_font, 12), document))
		.Add(fSetupName)
		.Add(make_label("setupPasswordLabel", B_TRANSLATE("Password"),
			font_px(be_bold_font, 12), document))
		.Add(fSetupPassword)
		.Add(fSetupRepeat)
		.Add(fSetupStrength)
		.Add(fSetupHint);
	fSetupGroup->Hide();

	// Try R5: the account has no password and its key store is in memory.
	BAppearanceKit::BNote* liveNote = new BAppearanceKit::BNote(
		B_TRANSLATE("You're trying R5. Passwords for mail and online accounts "
			"are forgotten when you shut down."));
	liveNote->SetSignInMetrics();
	fLiveNote = liveNote;
	fLiveNote->Hide();

	BGroupLayout* formLayout = (BGroupLayout*)fFormCard->GetLayout();
	formLayout->SetSpacing(px(12));
	BLayoutBuilder::Group<>(formLayout)
		.SetInsets(px(16), px(16), px(16), px(16))
		.Add(fSingleBanner)
		.Add(fActiveLine)
		.Add(fPasswordGroup)
		.Add(fSetupGroup)
		.Add(fGuestNote)
		.Add(fLiveNote)
		.AddGroup(B_VERTICAL, 0)
			.SetInsets(ring, 0, ring, 0)
			.Add(fLoginButton)
		.End()
		.Add(fInfoView);

	// Safe mode password reset (#4778): offered only when started in Safe mode.
	if (is_safe_mode()) {
		fForgotButton = new BButton("forgot", B_TRANSLATE("Forgot password…"),
			login_local_message(kForgotPassword));
		fForgotButton->SetFlat(true);
		BGroupView* forgotRow = new BGroupView(B_HORIZONTAL, 0);
		forgotRow->SetViewUIColor(document);
		BLayoutBuilder::Group<>(forgotRow)
			.AddGlue()
			.Add(fForgotButton)
			.AddGlue();
		formLayout->AddView(forgotRow);
	}

	// The bottom row: clock, Restart, Shut down.
	fClockIcon = new BIconView("clockIcon");
	fClockView = make_label("clock", "00:00", font_px(be_bold_font, 12.5f),
		panel);

	BFont buttonFont = font_px(be_bold_font, 12.5f);
	BSize buttonHeight(B_SIZE_UNSET, px_side(32) - 1);
	fRebootButton = new BButton("reboot", B_TRANSLATE("Restart"),
		login_local_message(kRebootAction));
	fHaltButton = new BButton("halt", B_TRANSLATE("Shut down"),
		login_local_message(kHaltAction));
	BButton* buttons[] = { fRebootButton, fHaltButton };
	for (BButton* button : buttons) {
		button->SetFont(&buttonFont);
		button->SetExplicitMinSize(buttonHeight);
		button->SetExplicitMaxSize(buttonHeight);
	}

	BLayoutBuilder::Group<>(this, B_VERTICAL, px(14))
		.SetInsets(px(16), px(16), px(16), px(16))
		.Add(fHeaderCard)
		.Add(fUserSection)
		.Add(fFormCard)
		.AddGroup(B_HORIZONTAL, px(8))
			.SetInsets(px(4), px(2), 0, 0)
			.AddGroup(B_HORIZONTAL, px(6))
				.Add(fClockIcon)
				.Add(fClockView)
			.End()
			.AddGlue()
			.Add(fRebootButton)
			.Add(fHaltButton)
		.End();
}


LoginView::~LoginView()
{
	delete fCardAvatar;
	delete fListAvatar;
	delete fBannerIcon;
}


void
LoginView::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	fUserList->SetTarget(this);
	fPasswordControl->SetTarget(this);
	fLoginButton->SetTarget(this);
	if (fForgotButton != NULL)
		fForgotButton->SetTarget(this);
	fHaltButton->SetTarget(be_app_messenger);
	fRebootButton->SetTarget(be_app_messenger);
	Window()->SetDefaultButton(fLoginButton);

	_ApplyColors();
	_ApplyGlyphs();
	_FillUsers();
	Pulse();
}


void
LoginView::AllAttached()
{
	BView::AllAttached();
	_ApplyColors();
	// The field that is shown: on the first-start screen the password field
	// is hidden, and keys typed there were lost (QEMU, 24 Nov 2026).
	_FocusField();
}


void
LoginView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCardSelected:
		{
			const char* login = NULL;
			const char* display = NULL;
			const char* role = NULL;
			if (message->FindString("login", &login) == B_OK) {
				message->FindString("displayName", &display);
				message->FindString("role", &role);
				_ShowSelected(login, display, role);
			}
			break;
		}
		case kUserSelected:
		case kUserInvoked:
		{
			int32 selection = fUserList->CurrentSelection();
			BUserListItem* item = dynamic_cast<BUserListItem*>(
				fUserList->ItemAt(selection));
			if (item != NULL) {
				_ShowSelected(item->Login(), item->DisplayName(),
					item->Role());
			}
			if (message->what == kUserInvoked)
				_FocusField();
			break;
		}
		case kAttemptLogin:
			_AttemptLogin();
			break;
		case kForgotPassword:
			if (r5_admin_is_local(message) && is_safe_mode()) {
				(new SafeModeResetWindow(BMessenger(this),
					fSelectedLogin.String(), Window()))->Show();
			}
			break;
		case kSafeModeResetDone:
			if (r5_admin_is_local(message)) {
				_FillUsers();
				fPasswordControl->SetText("");
				_SetFeedback(B_TRANSLATE("Password reset. Sign in with your "
					"new password."), false);
				_FocusField();
			}
			break;
		case kLoginBad:
		{
			const char* text = NULL;
			if (message->FindString("text", &text) != B_OK || text == NULL)
				text = B_TRANSLATE("That password is not right.");
			fPasswordControl->SetText("");
			// Accounts step 5: the first password may be saved while the
			// sign-in itself failed (the desktop did not start). Then the
			// account has a password, and the next try uses the plain field.
			if (fSetupMode && !needs_first_password(fSelectedLogin.String())) {
				fSetupMode = false;
				_SetVisible(fSetupGroup, false);
				_SetVisible(fPasswordGroup, true);
				fLoginButton->SetLabel(B_TRANSLATE("Sign in"));
			}
			_SetFeedback(text, true);
			_EnableControls(true);
			_FocusField();
			break;
		}
		case kLoginProgress:
		{
			// Issue #4644: the first walk of /boot/home (LoginApp).
			const char* text = NULL;
			if (r5_admin_is_local(message)
				&& message->FindString("text", &text) == B_OK && text != NULL)
				_SetFeedback(text, false);
			break;
		}
		case kLoginOk:
			fPasswordControl->SetText("");
			if (Window() != NULL)
				Window()->Hide();
			break;
		case B_COLORS_UPDATED:
			_ApplyColors();
			_ApplyGlyphs();
			BView::MessageReceived(message);
			break;
		case B_SCREEN_CHANGED:
			_RenewIcons();
			BView::MessageReceived(message);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}
// SPDX-SnippetEnd


void
LoginView::PrepareForSignIn()
{
	fPasswordControl->SetText("");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	_FillUsers();
	_EnableControls(true);
	_FocusField();
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
LoginView::Pulse()
{
	// The computer's own Locale setting (#5221): Login is uid 0, whose
	// settings folder holds the language and formats FirstBootPrompt or
	// the installer wrote for the computer.
	static SignInClock* sClock = NULL;
	if (sClock == NULL)
		sClock = new SignInClock(NULL);
	BString text;
	sClock->Format(text, time(NULL));
	if (text != fClockView->Text())
		fClockView->SetText(text.String());
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
LoginView::_FillUsers()
{
	std::vector<AccountInfo> accounts;

	setpwent();
	for (;;) {
		struct passwd* pwd = getpwent();
		if (pwd == NULL)
			break;
		if (!is_listed_account(pwd) || !is_valid_shell(pwd)
			|| is_disabled_user(pwd->pw_name)) {
			continue;
		}

		AccountInfo info;
		info.login = pwd->pw_name;
		if (pwd->pw_gecos != NULL && pwd->pw_gecos[0] != '\0')
			info.displayName = pwd->pw_gecos;
		else
			info.displayName = pwd->pw_name;

		info.role = is_admin_user(pwd) ? kRoleAdministrator : kRoleStandard;
		accounts.push_back(info);
	}
	endpwent();

	if (is_guest_enabled()) {
		AccountInfo guest;
		guest.login = kGuestAccountName;
		guest.displayName = B_TRANSLATE("Guest");
		guest.role = kRoleNoPassword;
		accounts.push_back(guest);
	}

	while (fUserCardsGrid->CountChildren() > 0) {
		BView* child = fUserCardsGrid->ChildAt(0);
		fUserCardsGrid->RemoveChild(child);
		delete child;
	}
	for (int32 i = fUserList->CountItems() - 1; i >= 0; i--)
		delete fUserList->RemoveItem(i);

	bool several = accounts.size() > 1;
	_SetVisible(fUserSection, several);
	_SetVisible(fSingleBanner, !several);
	_SetVisible(fActiveLine, several);

	if (accounts.size() > 1 && accounts.size() <= 4) {
		// Two to four accounts: cards, two on a row.
		_SetVisible(fUserCardsGrid, true);
		_SetVisible(fUserScroll, false);
		_SetVisible(fAccountCountLabel, false);

		BGridLayout* grid = fUserCardsGrid->GridLayout();
		for (size_t i = 0; i < accounts.size(); i++) {
			BMessage* message = new BMessage(kCardSelected);
			message->AddString("login", accounts[i].login);
			message->AddString("displayName", accounts[i].displayName);
			message->AddString("role", accounts[i].role);

			BUserCard* card = new BUserCard(accounts[i].login.String(),
				accounts[i].login.String(), accounts[i].displayName.String(),
				accounts[i].role.String(), fCardAvatar, message);
			card->SetSignedIn(is_user_signed_in(accounts[i].login.String()));
			// the account's own photo (libr5ui, #5695), read once per list
			BBitmap* picture = r5_account_picture(
				accounts[i].login.String(), 0);
			card->SetPicture(picture);
			delete picture;
			card->SetTarget(this);
			grid->AddView(card, (int32)(i % 2), (int32)(i / 2));
		}
	} else if (accounts.size() > 4) {
		// Five or more: a two-line list that scrolls.
		_SetVisible(fUserCardsGrid, false);
		_SetVisible(fUserScroll, true);
		_SetVisible(fAccountCountLabel, true);

		BString count;
		BStringFormat format(B_TRANSLATE("{0, plural, one{# account available} "
			"other{# accounts available}}"));
		format.Format(count, (int32)accounts.size());
		fAccountCountLabel->SetText(count.String());

		for (size_t i = 0; i < accounts.size(); i++) {
			BUserListItem* item = new BUserListItem(accounts[i].login.String(),
				accounts[i].displayName.String(), accounts[i].role.String(),
				fListAvatar);
			item->SetSignedIn(is_user_signed_in(accounts[i].login.String()));
			BBitmap* picture = r5_account_picture(
				accounts[i].login.String(), 0);
			item->SetPicture(picture);
			delete picture;
			fUserList->AddItem(item);
		}
		fUserList->Select(0);
	}

	if (!accounts.empty()) {
		_ShowSelected(accounts[0].login.String(),
			accounts[0].displayName.String(), accounts[0].role.String());
	}
}


void
LoginView::_ShowSelected(const char* login, const char* displayName,
	const char* role)
{
	if (login == NULL || login[0] == '\0')
		return;

	fSelectedLogin = login;

	for (int32 i = 0; i < fUserCardsGrid->CountChildren(); i++) {
		BUserCard* card = dynamic_cast<BUserCard*>(
			fUserCardsGrid->ChildAt(i));
		if (card != NULL)
			card->SetSelected(strcmp(card->Login(), login) == 0);
	}

	for (int32 i = 0; i < fUserList->CountItems(); i++) {
		BUserListItem* item = dynamic_cast<BUserListItem*>(
			fUserList->ItemAt(i));
		if (item != NULL && strcmp(item->Login(), login) == 0) {
			if (fUserList->CurrentSelection() != i)
				fUserList->Select(i);
			break;
		}
	}

	const char* display = (displayName != NULL && displayName[0] != '\0')
		? displayName : login;
	const char* effectiveRole = (role != NULL && role[0] != '\0')
		? role : kRoleStandard;
	bool admin = strcmp(effectiveRole, kRoleAdministrator) == 0;
	fBannerAdmin = admin;

	fBannerName->SetText(display);
	BString roleText;
	roleText.SetToFormat("@%s \xc2\xb7 %s", login, shown_role(effectiveRole));
	fBannerRole->SetText(roleText.String());
	fBannerAvatar->SetHighlighted(admin);
	BBitmap* picture = r5_account_picture(login, 0);
	fBannerAvatar->SetPicture(picture);
	delete picture;

	fActiveName->SetText(display);
	BString badge;
	badge.SetToFormat("@%s", login);
	fActiveBadge->SetText(badge.String());

	bool guest = is_guest_account(login);
	// Accounts step 5: the first-start screen of an installed R5, and Try R5
	// (an account without a password on the live medium).
	fSetupMode = !guest && needs_first_password(login);
	bool live = false;
	if (!guest && !fSetupMode && r5_is_live_medium()) {
		struct passwd* pwd = getpwnam(login);
		live = pwd != NULL && account_has_no_password(pwd);
	}
	fLiveMode = live;
	_SetVisible(fPasswordGroup, !guest && !fSetupMode && !live);
	_SetVisible(fSetupGroup, fSetupMode);
	_SetVisible(fGuestNote, guest);
	_SetVisible(fLiveNote, live);
	if (fSetupMode) {
		fSetupName->SetText(display);
		fSetupPassword->SetText("");
		fSetupRepeat->SetText("");
		_UpdateSetup();
	}
	bool signedIn = is_user_signed_in(login);
	if (guest)
		fLoginButton->SetLabel(signedIn ? B_TRANSLATE("Return to Guest")
			: B_TRANSLATE("Sign in as Guest"));
	else if (fSetupMode)
		fLoginButton->SetLabel(B_TRANSLATE("Save and sign in"));
	else if (signedIn)
		fLoginButton->SetLabel(B_TRANSLATE("Unlock"));
	else
		fLoginButton->SetLabel(B_TRANSLATE("Sign in"));

	_ApplyColors();

	fPasswordControl->SetText("");
	BString ready;
	if (guest)
		ready = signedIn ? B_TRANSLATE("Guest is already signed in")
			: B_TRANSLATE("Ready to sign in as Guest");
	else if (fSetupMode)
		ready = B_TRANSLATE("This account has no password yet.");
	else if (signedIn) {
		ready = B_TRANSLATE("Signed in. Enter password to unlock %name%");
		ready.ReplaceFirst("%name%", display);
	} else {
		ready = B_TRANSLATE("Ready to sign in as %name%");
		ready.ReplaceFirst("%name%", display);
	}
	_SetFeedback(ready.String(), false);
	if (Window() != NULL && !Window()->IsHidden())
		_FocusField();
}


void
LoginView::_SetFeedback(const char* text, bool error)
{
	fInfoIsError = error;
	BFont font = font_px(error ? be_bold_font : be_plain_font, 12.5f);
	fInfoView->SetFont(&font);
	fInfoView->SetText(text);
	_ApplyColors();
}


void
LoginView::_AttemptLogin()
{
	if (fSelectedLogin.Length() == 0) {
		_SetFeedback(B_TRANSLATE("Choose an account first."), true);
		return;
	}

	const char* password = is_guest_account(fSelectedLogin.String())
		? "" : fPasswordControl->Text();
	if (password == NULL)
		password = "";

	BMessage* message = login_local_message(kAttemptLogin);
	message->AddString("login", fSelectedLogin.String());
	if (fSetupMode) {
		BString newPassword(fSetupPassword->Text());
		BString repeat(fSetupRepeat->Text());
		bool empty = newPassword.Length() == 0;
		bool ok = !empty && newPassword == repeat;
		if (ok) {
			message->AddString("password", "");
			message->AddString("new password", newPassword.String());
			message->AddString("real name", fSetupName->Text());
		}
		newPassword.SetTo('\0', newPassword.Length());
		repeat.SetTo('\0', repeat.Length());
		if (!ok) {
			delete message;
			_SetFeedback(empty ? B_TRANSLATE("Choose a password first.")
				: B_TRANSLATE("The two passwords are not the same."), true);
			return;
		}
		fSetupPassword->SetText("");
		fSetupRepeat->SetText("");
		_UpdateSetup();
	} else
		message->AddString("password", password);
	fPasswordControl->SetText("");
	_EnableControls(false);
	_SetFeedback(is_guest_account(fSelectedLogin.String())
		? B_TRANSLATE("Signing in as Guest\xe2\x80\xa6")
		: B_TRANSLATE("Checking\xe2\x80\xa6"), false);
	be_app->PostMessage(message, NULL, this);
	// PostMessage() queues a copy, which Login wipes. This one is wiped here
	// and freed (issue #5043).
	BSecurityKit::BSecureBuffer::WipeMessageField(*message, "password");
	BSecurityKit::BSecureBuffer::WipeMessageField(*message, "new password");
	delete message;
}
// SPDX-SnippetEnd


void
LoginView::_EnableControls(bool enable)
{
	fPasswordControl->SetEnabled(enable);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fSetupName->SetEnabled(enable);
	fSetupPassword->SetEnabled(enable);
	fSetupRepeat->SetEnabled(enable);
// SPDX-SnippetEnd
	fLoginButton->SetEnabled(enable);
	fHaltButton->SetEnabled(enable);
	fRebootButton->SetEnabled(enable);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
LoginView::_FocusField()
{
	// The field a key goes to: none for the guest and Try R5 (the button),
	// the new password on the first-start screen, else the password.
	if (is_guest_account(fSelectedLogin.String()) || fLiveMode)
		fLoginButton->MakeFocus(true);
	else if (fSetupMode)
		fSetupPassword->MakeFocus(true);
	else
		fPasswordControl->MakeFocus(true);
}


void
LoginView::FieldsChanged()
{
	if (fSetupMode)
		_UpdateSetup();
}


void
LoginView::_UpdateSetup()
{
	BString password(fSetupPassword->Text());
	BString repeat(fSetupRepeat->Text());
	int32 strength = BPasswordStrengthBar::StrengthOf(password.String());
	fSetupStrength->SetStrength(strength);
	if (repeat.Length() > 0 && password != repeat)
		fSetupHint->SetText(B_TRANSLATE("The two passwords are not the same."));
	else
		fSetupHint->SetText(BPasswordStrengthBar::HintFor(strength));
	password.SetTo('\0', password.Length());
	repeat.SetTo('\0', repeat.Length());
}


void
LoginView::_ApplyColors()
{
	rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color documentText = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color panelText = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);

	// The mockup's three grays: strong, muted, and soft.
	rgb_color muted = mix_color(documentText, document, 100);
	rgb_color soft = mix_color(documentText, document, 125);

	fWelcomeView->SetHighColor(documentText);
	fSubtitleView->SetHighColor(muted);
	fSelectPersonLabel->SetHighColor(mix_color(panelText, panel, 100));
	fAccountCountLabel->SetHighColor(mix_color(panelText, panel, 125));
	fBannerName->SetHighColor(documentText);
	fBannerRole->SetHighColor(fBannerAdmin ? accent : soft);

	fActiveCaption->SetHighColor(soft);
	fActiveName->SetHighColor(documentText);
	fPasswordLabel->SetHighColor(mix_color(documentText, document, 60));
	fSetupHint->SetHighColor(soft);
	if (fInfoIsError)
		fInfoView->SetHighUIColor(B_FAILURE_COLOR);
	else
		fInfoView->SetHighColor(soft);
	fClockView->SetHighColor(mix_color(panelText, panel, 60));
}


void
LoginView::_ApplyGlyphs()
{
	// The glyphs take the current text color.
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color panelText = ui_color(B_PANEL_TEXT_COLOR);
	BBitmap* clock = r5_glyph_bitmap(R5_GLYPH_CLOCK, px_side(14),
		mix_color(panelText, panel, 125));
	fClockIcon->SetIcon(clock);
	delete clock;
	r5_button_set_glyph(fRebootButton, R5_GLYPH_RESTART);
	r5_button_set_glyph(fHaltButton, R5_GLYPH_POWER);
}


void
LoginView::_RenewIcons()
{
	delete fCardAvatar;
	delete fListAvatar;
	delete fBannerIcon;
	fCardAvatar = person_icon(r5_avatar_icon_side(px_side(38)));
	fListAvatar = person_icon(r5_avatar_icon_side(px_side(32)));
	fBannerIcon = person_icon(r5_avatar_icon_side(px_side(44)));
	fBannerAvatar->Invalidate();
	for (int32 i = 0; i < fUserCardsGrid->CountChildren(); i++) {
		BUserCard* card = dynamic_cast<BUserCard*>(
			fUserCardsGrid->ChildAt(i));
		if (card != NULL)
			card->SetAvatar(fCardAvatar);
	}
	for (int32 i = 0; i < fUserList->CountItems(); i++) {
		BUserListItem* item = dynamic_cast<BUserListItem*>(
			fUserList->ItemAt(i));
		if (item != NULL)
			item->SetAvatar(fListAvatar);
	}
	fUserList->Invalidate();
	renew_logo(FindView("logo"));
	_ApplyGlyphs();
}


void
LoginView::_SetVisible(BView* view, bool visible)
{
	if (view == NULL)
		return;

	if (visible) {
		while (view->IsHidden(view))
			view->Show();
	} else {
		if (!view->IsHidden(view))
			view->Hide();
	}
}
// SPDX-SnippetEnd
