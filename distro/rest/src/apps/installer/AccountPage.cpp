/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "AccountPage.h"

#include <grp.h>
#include <string.h>

#include <Catalog.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <StringView.h>

#include <PasswordControl.h>
#include <R5Admin.h>
#include <TextField.h>

#include "InstallViews.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerWindow"


using namespace BAppearanceKit;


// A hint under a field (password strength, why a username is refused):
// wrapped, as InstallText, and always two lines high, so a long hint in
// any language is shown whole and a change of text never moves the layout
// (independent review of #5027).
static InstallText*
hint_text(const char* name, const char* text)
{
	InstallText* view = new InstallText(name, text, 11.5f, false, 160);
	float height = view->LinesHeight(2);
	view->SetExplicitMinSize(BSize(0, height));
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
	return view;
}


// A login name as Users & Accounts accepts it: a lowercase letter first,
// then lowercase letters, digits, "-" and "_", at most 32 characters.
// The login rule and the suggestion are libr5admin's, as in Settings and
// Sign in (r5_admin_valid_login_name(), r5_admin_suggest_login_name()).
static BString
suggest_username(const char* realName)
{
	char buffer[32];
	if (r5_admin_suggest_login_name(realName, buffer, sizeof(buffer)) != B_OK)
		return BString();
	return BString(buffer);
}


// #pragma mark - AccountPage


AccountPage::AccountPage()
	:
	BView("account", 0),
	fUsernameEdited(false)
{
	// T14, P11. The hint under the strength bar comes from
	// BPasswordStrengthBar::HintFor().
	fNameField = new BTextField("name", NULL);
	fNameField->SetCompact(true);
	fNameField->SetModificationMessage(new BMessage(kMsgNameChanged));
	fUsernameField = new BTextField("username", NULL);
	fUsernameField->SetCompact(true);
	fUsernameField->SetModificationMessage(
		new BMessage(kMsgUsernameChanged));
	fPasswordField = new BPasswordControl("password", "", "", NULL);
	fPasswordField->SetModificationMessage(
		new BMessage(kMsgPasswordChanged));
	fConfirmField = new BPasswordControl("confirm", "", "", NULL);
	fConfirmField->SetPlaceholder(B_TRANSLATE("Type it again"));
	// The mockup (n3) has the eye only on the first password.
	fConfirmField->SetShowsRevealButton(false);
	fConfirmField->SetModificationMessage(
		new BMessage(kMsgPasswordChanged));
	// All four fields have the height of the compact name field; the eye
	// stays inside (it is centered in the field).
	float fieldHeight = fNameField->MinSize().height;
	fPasswordField->SetExplicitMinSize(BSize(B_SIZE_UNSET, fieldHeight));
	fPasswordField->SetExplicitMaxSize(BSize(B_SIZE_UNSET, fieldHeight));
	fConfirmField->SetExplicitMinSize(BSize(B_SIZE_UNSET, fieldHeight));
	fConfirmField->SetExplicitMaxSize(BSize(B_SIZE_UNSET, fieldHeight));
	fNameField->SetExplicitMaxSize(BSize(B_SIZE_UNSET, fieldHeight));

	fStrength = new BPasswordStrengthBar("strength");
	fStrength->SetExplicitMinSize(BSize(B_SIZE_UNSET, install_px(4)));
	fStrength->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, install_px(4)));
	fStrengthHint = hint_text("hint", BPasswordStrengthBar::HintFor(0));

	BView* passwordColumn = new BView("passwordColumn", 0);
	// The field's frame sits inside its focus ring: the frame inset plus
	// the ring's outer pixel, which the control look draws inside the
	// frame rect (libr5ui, #5321). The bar is inset the same, so it starts
	// and ends with the frame.
	float frameLeft, frameRight;
	fPasswordField->GetFrameInsets(&frameLeft, NULL, &frameRight, NULL);
	BLayoutBuilder::Group<>(passwordColumn, B_VERTICAL, 0)
		.Add(fPasswordField)
		.AddStrut(install_px(6))
		.AddGroup(B_HORIZONTAL, 0)
			.SetInsets(frameLeft + 1, 0, frameRight + 1, 0)
			.Add(fStrength)
		.End()
		.AddStrut(install_px(4))
		.Add(fStrengthHint);
	// Each column is exactly as high as its parts. Without a maximum the
	// grid gave these two rows part of the page's free height, and the
	// rows under them moved down (lead's review of the mockups, 8 Dec
	// 2026: about 50 pixels too much under Username and the hint).
	float passwordHeight = fieldHeight + install_px(6) + install_px(4)
		+ install_px(4) + fStrengthHint->ExplicitMinSize().height;
	passwordColumn->SetExplicitMinSize(BSize(B_SIZE_UNSET, passwordHeight));
	passwordColumn->SetExplicitMaxSize(BSize(B_SIZE_UNSET, passwordHeight));

	// Why a username is refused, in the style of the strength hint
	// (owner, 7 Dec 2026): the reason comes from libr5admin. The hint is
	// never hidden: an empty hint keeps its two lines, so the rows below
	// do not move when a reason appears or goes (owner, 8 Dec 2026).
	fUsernameHint = hint_text("usernameHint", "");
	BView* usernameColumn = new BView("usernameColumn", 0);
	BLayoutBuilder::Group<>(usernameColumn, B_VERTICAL, 0)
		.Add(fUsernameField)
		.AddStrut(install_px(4))
		.Add(fUsernameHint);
	float usernameHeight = fieldHeight + install_px(4)
		+ fUsernameHint->ExplicitMinSize().height;
	usernameColumn->SetExplicitMinSize(BSize(B_SIZE_UNSET, usernameHeight));
	usernameColumn->SetExplicitMaxSize(BSize(B_SIZE_UNSET, usernameHeight));

	BGridView* form = new BGridView(install_px(14), install_px(12));
	BGridLayout* grid = form->GridLayout();
	BStringView* labels[4] = {
		install_form_label(B_TRANSLATE("Your name")),
		install_form_label(B_TRANSLATE("Username")),
		install_form_label(B_TRANSLATE("Password")),
		install_form_label(B_TRANSLATE("Confirm password"))
	};
	// Each label keeps its own height (BStringView draws its baseline at
	// the bottom of its frame, it does not centre the text) and sits in
	// the middle of a box exactly as high as a field, at the top of its
	// row: the text is centred on the field, not on the hint under it
	// (lead's review of build w29, 8 Dec 2026).
	BGroupView* labelBoxes[4];
	for (int32 i = 0; i < 4; i++) {
		labels[i]->SetExplicitAlignment(
			BAlignment(B_ALIGN_RIGHT, B_ALIGN_MIDDLE));
		labelBoxes[i] = new BGroupView(B_VERTICAL, 0);
		labelBoxes[i]->GroupLayout()->AddView(labels[i]);
		labelBoxes[i]->SetExplicitMinSize(
			BSize(install_px(150), fieldHeight));
		labelBoxes[i]->SetExplicitMaxSize(
			BSize(install_px(150), fieldHeight));
		labelBoxes[i]->SetExplicitAlignment(
			BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));
	}
	grid->AddView(labelBoxes[0], 0, 0);
	grid->AddView(fNameField, 1, 0);
	grid->AddView(labelBoxes[1], 0, 1);
	grid->AddView(usernameColumn, 1, 1);
	grid->AddView(labelBoxes[2], 0, 2);
	grid->AddView(passwordColumn, 1, 2);
	grid->AddView(labelBoxes[3], 0, 3);
	grid->AddView(fConfirmField, 1, 3);
	// The form keeps one width and the label column keeps its 150 pixels,
	// so the fields do not move when a hint under them changes (lead's
	// QEMU test, 8 Dec 2026: they moved about 30 pixels to the right once
	// text was typed). Before, the form took the width the longest hint
	// asked for and the grid gave part of it to the label column.
	grid->SetColumnWeight(0, 0.0f);
	grid->SetColumnWeight(1, 1.0f);
	for (int32 i = 0; i < 4; i++)
		grid->SetMinRowHeight(i, fieldHeight);
	form->SetExplicitMinSize(BSize(install_px(560), B_SIZE_UNSET));
	form->SetExplicitMaxSize(BSize(install_px(560), B_SIZE_UNSET));

	// The form starts 6 pixels lower (".form" margin-top in the mockup).
	BLayoutBuilder::Group<>(this, B_VERTICAL, install_px(12))
		.SetInsets(0, install_px(6), 0, 0)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(form)
			.AddGlue()
		.End()
		.AddGlue()
		.Add(install_small_text("adminNote", B_TRANSLATE("This account is an "
			"administrator. You can add more accounts later in Settings.")));
}


void
AccountPage::NameChanged()
{
	if (!fUsernameEdited) {
		BString suggestion = suggest_username(fNameField->Text());
		fUsernameField->SetText(suggestion.String());
	}
	_UpdateUsernameHint();
}


void
AccountPage::UsernameChanged()
{
	// Typed by the person, not the suggestion: keep it from now on.
	BString suggestion = suggest_username(fNameField->Text());
	if (suggestion != fUsernameField->Text())
		fUsernameEdited = true;
	if (strlen(fUsernameField->Text()) == 0)
		fUsernameEdited = false;
	_UpdateUsernameHint();
}


void
AccountPage::PasswordChanged()
{
	int32 strength = BPasswordStrengthBar::StrengthOf(fPasswordField->Text());
	fStrength->SetStrength(strength);
	if (fPasswordField->Text()[0] != '\0')
		fPasswordAgain = "";
	fStrengthHint->SetLabelText(fPasswordAgain.IsEmpty()
		? BPasswordStrengthBar::HintFor(strength) : fPasswordAgain.String());
	const char* confirm = fConfirmField->Text();
	fConfirmField->SetInvalid(confirm[0] != '\0'
		&& strncmp(confirm, fPasswordField->Text(), strlen(confirm)) != 0);
}


bool
AccountPage::IsValid() const
{
	BString name(fNameField->Text());
	name.Trim();
	// The rules of libr5admin, the same that sudo_server checks before it
	// writes the account: nothing is refused after the disk is erased.
	return name.Length() > 0 && r5_admin_valid_real_name(name.String())
		&& r5_admin_valid_login_name(fUsernameField->Text())
		&& getgrnam(fUsernameField->Text()) == NULL
		&& fPasswordField->Text()[0] != '\0'
		&& strcmp(fPasswordField->Text(), fConfirmField->Text()) == 0;
}


/*!	To the password when only that is asked again, else to the name.
*/
void
AccountPage::Focus()
{
	if (!fPasswordAgain.IsEmpty() && !RealName().IsEmpty())
		fPasswordField->MakeFocus(true);
	else
		fNameField->MakeFocus(true);
}


/*!	Clears a password that was typed on another keyboard and asks for it
	again. False when nothing was typed yet.
*/
bool
AccountPage::KeymapChanged()
{
	if (fPasswordField->Text()[0] == '\0'
		&& fConfirmField->Text()[0] == '\0') {
		return false;
	}
	ClearPassword();
	fPasswordAgain
		= B_TRANSLATE("The keyboard changed. Type your password again.");
	PasswordChanged();
	return true;
}


BString
AccountPage::RealName() const
{
	BString name(fNameField->Text());
	name.Trim();
	return name;
}


const char*
AccountPage::LoginName() const
{
	return fUsernameField->Text();
}


const char*
AccountPage::Password() const
{
	return fPasswordField->Text();
}


void
AccountPage::ClearPassword()
{
	fPasswordField->SetText("");
	fConfirmField->SetText("");
}


/*!	Fills the fields, as when a person types them (the test switch).
*/
void
AccountPage::SetAccount(const char* realName, const char* login,
	const char* password)
{
	fNameField->SetText(realName);
	fUsernameField->SetText(login);
	fUsernameEdited = true;
	fPasswordField->SetText(password);
	fConfirmField->SetText(password);
}


/*!	The password is not kept: it is typed again (owner, 7 Dec 2026). Only
	that it was typed is kept, for the hint and the focus.
*/
void
AccountPage::SaveState(BMessage& state) const
{
	state.AddString("name", fNameField->Text());
	state.AddString("login", fUsernameField->Text());
	state.AddBool("loginEdited", fUsernameEdited);
	state.AddBool("passwordAgain", !fPasswordAgain.IsEmpty()
		|| fPasswordField->Text()[0] != '\0'
		|| fConfirmField->Text()[0] != '\0');
}


void
AccountPage::RestoreState(const BMessage& state)
{
	fUsernameEdited = state.GetBool("loginEdited", false);
	fNameField->SetText(state.GetString("name", ""));
	fUsernameField->SetText(state.GetString("login", ""));
	if (state.GetBool("passwordAgain", false)) {
		fPasswordAgain = B_TRANSLATE("Type your password again.");
		PasswordChanged();
	}
}


void
AccountPage::_UpdateUsernameHint()
{
	// Nothing under an empty field: Next stays off without a reason.
	const char* text = NULL;
	if (fUsernameField->Text()[0] != '\0') {
		switch (r5_admin_check_login_name(fUsernameField->Text())) {
			case B_OK:
				// Nor the name of a group (#5046); sudo_server checks the
				// new disk's group file again when the account is made.
				if (getgrnam(fUsernameField->Text()) != NULL) {
					text = B_TRANSLATE("That username is already the name "
						"of a group.");
				}
				break;
			case B_NAME_IN_USE:
				text = B_TRANSLATE("This name is reserved for the system.");
				break;
			default:
				text = B_TRANSLATE("Use lowercase letters, digits, - or _.");
				break;
		}
	}
	fUsernameHint->SetLabelText(text);
}
