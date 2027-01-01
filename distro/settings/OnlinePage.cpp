/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Online accounts page (OnlinePage.h). What each part uses:
 * ONLINE-ACCOUNTS-PAGE-INVENTORY, approved by the owner on 9-10 Dec 2026:
 * the cards are BCardStrip with the end card, the account icon is Haiku's
 * E-mail preferences icon, adding is BChoiceCard, BTextField,
 * BPasswordControl and BNote, the servers come from Haiku's AutoConfig
 * plus Thunderbird's lookup (ServerLookup.cpp), the mail account is a
 * BMailAccountSettings with the IMAP and SMTP add-ons, and the accounts
 * themselves are the Online Accounts Kit's. Microsoft and Google show
 * "Coming soon" while R5's app is not registered with them
 * (BSignInRequest::InitCheck() is B_NOT_SUPPORTED).
 */


#include "OnlinePage.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <CardStrip.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ChoiceCard.h>
#include <AccentButton.h>
#include <DateFormat.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <GridView.h>
#include <Invoker.h>
#include <LayoutBuilder.h>
#include <MailDaemon.h>
#include <MailSettings.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Note.h>
#include <NodeMonitor.h>
#include <OnlineAccounts.h>
#include <PasswordControl.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <R5Icons.h>
#include <R5Security.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <TextField.h>

#include <MailPrivate.h>

#include <math.h>
#include <new>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "NetworkPage.h"
#include "ServerLookup.h"
#include "SettingsFont.h"
#include "SettingsModule.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Online accounts"


using namespace BOnlineKit;


static const uint32 kMsgCardSelected = 'olCS';
static const uint32 kMsgAddCard = 'olAC';
static const uint32 kMsgUseMail = 'olUM';
static const uint32 kMsgNotify = 'olNt';
static const uint32 kMsgSignInAgain = 'olSA';
static const uint32 kMsgRemove = 'olRm';
static const uint32 kMsgRemoveConfirmed = 'olRc';
static const uint32 kMsgChoice = 'olCh';
static const uint32 kMsgServerSettings = 'olSS';
static const uint32 kMsgCancel = 'olCa';
static const uint32 kMsgContinue = 'olCo';
static const uint32 kMsgSignInDone = 'olSD';
static const uint32 kMsgFormChanged = 'olFC';
static const uint32 kMsgSecurity = 'olSe';

// Haiku's E-mail preferences: its icon is the icon of every account card.
static const char* kMailPrefsSignature = "application/x-vnd.Haiku-Mail";
// The program for accounts at a Mastodon server, and Haiku's People for when
// it is not installed.
static const char* kPostanSignature = "application/x-vnd.R5-Postan";
static const char* kPeopleSignature = "application/x-vnd.Be-PEPL";
// The notifier filter of mail_daemon and its "notification_method" for a
// notification (NotifierConfigView.h, NOTIFY_NOTIFICATION).
static const char* kNotifierName = "NewMailNotification";
static const int32 kNotifyNotification = 32;
// The settings field of the IMAP, POP3 and SMTP add-ons that names the
// online account whose password they take from the key store.
static const char* kOnlineAccountField = "online account";
// The online account's own setting with its mail_daemon account id.
static const char* kMailAccountField = "mail account";


// #pragma mark - helpers


static BString
domain_of(const char* address)
{
	BString text(address);
	int32 at = text.FindLast('@');
	BString domain;
	if (at >= 0)
		text.CopyInto(domain, at + 1, text.Length() - at - 1);
	domain.ToLower();
	return domain;
}


//! An account at a server that the person chose, which a program added.
static bool
is_social(const BOnlineAccount& account)
{
	return strcmp(account.Provider(), B_ONLINE_PROVIDER_MASTODON) == 0;
}


//! Waits for the server, so not in the window's thread. \a data is the id.
static status_t
sign_out(void* data)
{
	char* id = static_cast<char*>(data);
	status_t status = r5_online_sign_out(id);
	free(id);
	return status;
}


static BString
provider_label(const BOnlineAccount& account)
{
	if (strcmp(account.Provider(), B_ONLINE_PROVIDER_MICROSOFT) == 0)
		return B_TRANSLATE("Microsoft");
	if (strcmp(account.Provider(), B_ONLINE_PROVIDER_GOOGLE) == 0)
		return B_TRANSLATE("Google");
	if (is_social(account))
		return B_TRANSLATE("Mastodon");
	return domain_of(account.Address());
}


static BString
services_label(const BOnlineAccount& account)
{
	if (account.UsesService(B_ONLINE_SERVICE_MAIL))
		return B_TRANSLATE("Mail");
	if (account.UsesService(B_ONLINE_SERVICE_SOCIAL))
		return B_TRANSLATE("Social");
	return B_TRANSLATE("Not used");
}


//! The person's own name for the From line, from the account database.
static BString
own_real_name()
{
	BString name;
	struct passwd* entry = getpwuid(geteuid());
	if (entry != NULL && entry->pw_gecos != NULL) {
		name = entry->pw_gecos;
		int32 comma = name.FindFirst(',');
		if (comma >= 0)
			name.Truncate(comma);
	}
	return name;
}


static bool
find_notifier_ref(entry_ref& ref)
{
	BPath path;
	if (find_directory(B_SYSTEM_ADDONS_DIRECTORY, &path) != B_OK
		|| path.Append("mail_daemon/inbound_filters") != B_OK
		|| path.Append(kNotifierName) != B_OK) {
		return false;
	}
	return get_ref_for_path(path.Path(), &ref) == B_OK;
}


static int32
notifier_index(const BMailProtocolSettings& settings)
{
	for (int32 i = 0; i < settings.CountFilterSettings(); i++) {
		BMailAddOnSettings* filter = settings.FilterSettingsAt(i);
		if (filter != NULL && filter->AddOnRef().name != NULL
			&& strcmp(filter->AddOnRef().name, kNotifierName) == 0) {
			return i;
		}
	}
	return -1;
}


static void
set_notifier(BMailProtocolSettings& settings, bool notify)
{
	int32 index = notifier_index(settings);
	if (notify && index < 0) {
		entry_ref ref;
		if (!find_notifier_ref(ref))
			return;
		index = settings.AddFilterSettings(&ref);
		BMailAddOnSettings* filter = settings.FilterSettingsAt(index);
		if (filter != NULL)
			filter->AddInt32("notification_method", kNotifyNotification);
	} else if (!notify && index >= 0)
		settings.RemoveFilterSettings(index);
}


//! The mail_daemon account of an online account, or NULL.
static BMailAccountSettings*
mail_account_for(BMailAccounts& accounts, const BOnlineAccount& account)
{
	int32 id;
	if (account.Settings().FindInt32(kMailAccountField, &id) != B_OK)
		return NULL;
	BMailAccountSettings* settings = accounts.AccountByID(id);
	if (settings == NULL)
		return NULL;
	// Only one that this page made for this account.
	const char* name = settings->InboundSettings().GetString(
		kOnlineAccountField, "");
	if (strcmp(name, account.ID()) != 0)
		return NULL;
	return settings;
}


//! Tells mail_daemon that these accounts changed, as E-mail preferences do.
static void
mail_accounts_changed(int32 id)
{
	BMailDaemon daemon;
	if (!daemon.IsRunning()) {
		daemon.Launch();
		return;
	}
	BMessage changed(BPrivate::kMsgAccountsChanged);
	changed.AddInt32("account", id);
	BMessenger(B_MAIL_DAEMON_SIGNATURE).SendMessage(&changed);
}


/*!	Writes down which account sends by default, after one was added or
	removed: the one chosen before, or else the first that can send
	(BMailSettings::DefaultOutboundAccount()).
*/
static void
update_default_mail_account()
{
	BMailSettings settings;
	settings.SetDefaultOutboundAccount(settings.DefaultOutboundAccount());
	settings.Save();
}


static void
wipe_text(BString& text)
{
	int32 length = text.Length();
	if (length > 0) {
		BSecurityKit::BSecureBuffer::WipeMemory(text.LockBuffer(length),
			length);
		text.UnlockBuffer(0);
	}
	text.Truncate(0);
}


static void
add_security_item(BPopUpMenu* menu, const char* label, int32 security)
{
	BMessage* message = new BMessage(kMsgSecurity);
	message->AddInt32("security", security);
	menu->AddItem(new BMenuItem(label, message));
}


static int32
marked_security(BMenuField* field)
{
	BMenuItem* item = field->Menu()->FindMarked();
	if (item == NULL || item->Message() == NULL)
		return kSecuritySSL;
	return item->Message()->GetInt32("security", kSecuritySSL);
}


static void
mark_security(BMenuField* field, int32 security)
{
	BMenu* menu = field->Menu();
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Message() != NULL
			&& item->Message()->GetInt32("security", -1) == security) {
			item->SetMarked(true);
			return;
		}
	}
}


// #pragma mark - OnlinePage


OnlinePage::OnlinePage(SettingsContext* context)
	:
	BGroupView("online page", B_VERTICAL, 0),
	fContext(context),
	fLookup(NULL),
	fGuessed(false),
	fSignIn(NULL),
	fServerSignIn(NULL),
	fHaveRevert(false)
{
	fDeck = new BCardLayout();
	BView* deckView = new BView("online deck", 0, fDeck);
	deckView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fListCard = _BuildList();
	fAddCard = _BuildAdd();
	fDeck->AddView(fListCard);
	fDeck->AddView(fAddCard);
	fDeck->SetVisibleItem((int32)0);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(deckView);

	_Reload();
}


OnlinePage::~OnlinePage()
{
	// Stops a sign-in that still waits; no message comes after this.
	delete fSignIn;
	delete fServerSignIn;
	// These run code of this add-on too; a server that does not answer
	// holds one up for 15 seconds at most.
	for (size_t i = 0; i < fSignOuts.size(); i++)
		wait_for_thread(fSignOuts[i], NULL);
	// The lookup thread runs code of this add-on: it has to end before
	// the add-on can be unloaded (code review, 10 Dec 2026).
	_EndLookup();
}


BView*
OnlinePage::_BuildList()
{
	float unit = network_unit();
	rgb_color fill = network_box_fill();

	BStringView* title = new BStringView("accounts title",
		B_TRANSLATE("Accounts"));
	title->SetFont(r5_settings_bold_font());

	fCards = new BAppearanceKit::BCardStrip("accounts",
		new BMessage(kMsgCardSelected));
	fCards->SetEndAction(B_TRANSLATE("Add account"),
		new BMessage(kMsgAddCard));

	fUseMail = new BCheckBox("use mail", B_TRANSLATE("Mail, in Sendan"),
		new BMessage(kMsgUseMail));
	fNotify = new BCheckBox("notify",
		B_TRANSLATE("Show a notification for new mail"),
		new BMessage(kMsgNotify));
	fAccountLine = new BStringView("account line", "");
	fSignInAgain = new BButton("sign in again", B_TRANSLATE("Sign in again"),
		new BMessage(kMsgSignInAgain));
	fRemove = new BButton("remove", B_TRANSLATE("Remove…"),
		new BMessage(kMsgRemove));

	fUseLabel = new BStringView("use label",
		B_TRANSLATE("Use this account for:"));
	BStringView* accountLabel = new BStringView("account label",
		B_TRANSLATE("Account:"));

	FilledBox* box = new FilledBox("account box");
	BGridView* group = new BGridView("account grid", unit * 8, unit * 6);
	group->SetViewColor(fill);
	BLayoutBuilder::Grid<>(group)
		.SetInsets(unit * 14, unit * 10, unit * 14, unit * 10)
		.Add(fUseLabel, 0, 0)
		.Add(fUseMail, 1, 0)
		.AddGroup(B_HORIZONTAL, 0, 1, 1)
			.Add(BSpaceLayoutItem::CreateHorizontalStrut(unit * 21))
			.Add(fNotify)
			.AddGlue()
			.End()
		.Add(accountLabel, 0, 2)
		.Add(fAccountLine, 1, 2)
		.AddGroup(B_HORIZONTAL, unit * 6, 1, 3)
			.Add(fSignInAgain)
			.Add(fRemove)
			.AddGlue()
			.End();
	box->AddChild(group);
	fDetails = box;

	BGroupView* card = new BGroupView("online list", B_VERTICAL, unit * 6);
	BLayoutBuilder::Group<>(card)
		.Add(title)
		.Add(fCards)
		.AddStrut(unit * 4)
		.Add(fDetails)
		.AddGlue();
	return card;
}


BMenuField*
OnlinePage::_SecurityField(const char* name)
{
	BPopUpMenu* menu = new BPopUpMenu(name);
	add_security_item(menu, B_TRANSLATE("SSL/TLS"), kSecuritySSL);
	add_security_item(menu, B_TRANSLATE("STARTTLS"), kSecurityStartTLS);
	menu->ItemAt(0)->SetMarked(true);
	return new BMenuField(name, NULL, menu);
}


BView*
OnlinePage::_BuildAdd()
{
	float unit = network_unit();

	fAddTitle = new BStringView("add title", B_TRANSLATE("Add an account"));
	fAddTitle->SetFont(r5_settings_bold_font());

	fMicrosoft = new BAppearanceKit::BChoiceCard("microsoft",
		B_TRANSLATE("Microsoft"),
		B_TRANSLATE("Outlook.com, Hotmail, Microsoft 365"),
		new BMessage(kMsgChoice));
	fGoogle = new BAppearanceKit::BChoiceCard("google", B_TRANSLATE("Google"),
		B_TRANSLATE("Gmail"), new BMessage(kMsgChoice));
	fOther = new BAppearanceKit::BChoiceCard("other",
		B_TRANSLATE("Other account"),
		B_TRANSLATE("iCloud, Yahoo, Fastmail, GMX, WEB.DE, IMAP"),
		new BMessage(kMsgChoice));

	BAppearanceKit::BChoiceCard* cards[] = { fMicrosoft, fGoogle, fOther };
	const char* providers[] = { B_ONLINE_PROVIDER_MICROSOFT,
		B_ONLINE_PROVIDER_GOOGLE, NULL };
	_SetProviderIcons();
	BGroupView* choices = new BGroupView("choices", B_HORIZONTAL, unit * 8);
	for (int32 i = 0; i < 3; i++) {
		// As high as the row: a card with less text is as high as the one
		// with the most, and not centered beside it.
		cards[i]->SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH,
			B_ALIGN_USE_FULL_HEIGHT));
		if (providers[i] != NULL) {
			BSignInRequest probe(providers[i]);
			if (probe.InitCheck() == B_NOT_SUPPORTED) {
				cards[i]->SetTag(B_TRANSLATE("Coming soon"));
				cards[i]->SetEnabled(false);
			}
		}
		choices->GroupLayout()->AddView(cards[i], 1.0f);
	}
	fChoices = choices;

	fNote = new BAppearanceKit::BNote("");

	fAddress = new BAppearanceKit::BTextField("address",
		new BMessage(kMsgFormChanged));
	fAddress->SetModificationMessage(new BMessage(kMsgFormChanged));
	fAddress->SetPlaceholder(B_TRANSLATE("name@example.com"));
	fPassword = new BAppearanceKit::BPasswordControl("password", NULL, NULL,
		new BMessage(kMsgFormChanged));
	fPassword->SetModificationMessage(new BMessage(kMsgFormChanged));
	fServerButton = new BButton("server settings",
		B_TRANSLATE("Server settings…"), new BMessage(kMsgServerSettings));

	BGridView* passwordForm = new BGridView("password form", unit * 8,
		unit * 6);
	BLayoutBuilder::Grid<>(passwordForm)
		.Add(new BStringView("address label", B_TRANSLATE("Address:")), 0, 0)
		.Add(fAddress, 1, 0)
		.Add(new BStringView("password label", B_TRANSLATE("Password:")),
			0, 1)
		.Add(fPassword, 1, 1)
		.AddGroup(B_HORIZONTAL, 0, 1, 2)
			.Add(fServerButton)
			.AddGlue()
			.End();
	fPasswordForm = passwordForm;

	// The fields by hand; POP3 is offered only here (MAIL.md).
	BPopUpMenu* kindMenu = new BPopUpMenu("incoming kind");
	kindMenu->AddItem(new BMenuItem("IMAP", new BMessage(kMsgFormChanged)));
	kindMenu->AddItem(new BMenuItem("POP3", new BMessage(kMsgFormChanged)));
	kindMenu->ItemAt(0)->SetMarked(true);
	fInKind = new BMenuField("incoming kind", NULL, kindMenu);
	fInHost = new BAppearanceKit::BTextField("incoming host");
	fInHost->SetPlaceholder(B_TRANSLATE("Server"));
	fInPort = new BAppearanceKit::BTextField("incoming port");
	fInPort->SetPlaceholder(B_TRANSLATE("Port"));
	fInSecurity = _SecurityField("incoming security");
	fOutHost = new BAppearanceKit::BTextField("outgoing host");
	fOutHost->SetPlaceholder(B_TRANSLATE("Server"));
	fOutPort = new BAppearanceKit::BTextField("outgoing port");
	fOutPort->SetPlaceholder(B_TRANSLATE("Port"));
	fOutSecurity = _SecurityField("outgoing security");
	fUsername = new BAppearanceKit::BTextField("username");
	fUsername->SetPlaceholder(B_TRANSLATE("The address"));
	fInPort->SetExplicitMaxSize(BSize(unit * 60, B_SIZE_UNSET));
	fOutPort->SetExplicitMaxSize(BSize(unit * 60, B_SIZE_UNSET));

	BGridView* serverForm = new BGridView("server form", unit * 6, unit * 6);
	BLayoutBuilder::Grid<>(serverForm)
		.Add(new BStringView("incoming label", B_TRANSLATE("Incoming:")), 0, 0)
		.Add(fInKind, 1, 0)
		.Add(fInHost, 2, 0)
		.Add(fInPort, 3, 0)
		.Add(fInSecurity, 4, 0)
		.Add(new BStringView("outgoing label",
			B_TRANSLATE("Outgoing (SMTP):")), 0, 1)
		.Add(fOutHost, 2, 1)
		.Add(fOutPort, 3, 1)
		.Add(fOutSecurity, 4, 1)
		.Add(new BStringView("username label", B_TRANSLATE("User name:")),
			0, 2)
		.Add(fUsername, 2, 2);
	fServerForm = serverForm;
	fServerForm->Hide();

	fBusy = new BStringView("busy", "");
	fBusy->SetHighColor(network_quiet_color(130));
	fCancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(kMsgCancel));
	fContinue = new BAppearanceKit::BAccentButton("continue",
		B_TRANSLATE("Add account"), new BMessage(kMsgContinue));

	BGroupView* card = new BGroupView("online add", B_VERTICAL, unit * 8);
	BLayoutBuilder::Group<>(card)
		.Add(fAddTitle)
		.Add(fChoices, 0.0f)
		.Add(fNote)
		.Add(fPasswordForm)
		.Add(fServerForm)
		.AddGlue()
		.AddGroup(B_HORIZONTAL, unit * 6)
			.Add(fBusy)
			.AddGlue()
			.Add(fCancel)
			.Add(fContinue)
			.End();

	// Microsoft and Google are chosen first when they work, as in the
	// mockup; while they are "Coming soon" Other account is.
	if (fMicrosoft->IsEnabled())
		fMicrosoft->SetValue(B_CONTROL_ON);
	else
		fOther->SetValue(B_CONTROL_ON);
	return card;
}


void
OnlinePage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fCards->SetTarget(this);
	fUseMail->SetTarget(this);
	fNotify->SetTarget(this);
	fSignInAgain->SetTarget(this);
	fRemove->SetTarget(this);
	fMicrosoft->SetTarget(this);
	fGoogle->SetTarget(this);
	fOther->SetTarget(this);
	fAddress->SetTarget(this);
	fPassword->SetTarget(this);
	fServerButton->SetTarget(this);
	fInKind->Menu()->SetTargetForItems(this);
	fInSecurity->Menu()->SetTargetForItems(this);
	fOutSecurity->Menu()->SetTargetForItems(this);
	fCancel->SetTarget(this);
	fContinue->SetTarget(this);

	BOnlineAccountRoster::Default()->StartWatching(BMessenger(this));

	if (!fHaveRevert) {
		// The accounts as the page was opened, each with whether it
		// showed a notification for new mail ("notify", same index).
		fRevertAccounts = fAccounts;
		BMailAccounts mailAccounts;
		BMessage archive;
		for (int32 i = 0; fAccounts.FindMessage("account", i, &archive)
				== B_OK; i++) {
			BOnlineAccount account(&archive);
			BMailAccountSettings* mail = mail_account_for(mailAccounts,
				account);
			fRevertAccounts.AddBool("notify", mail != NULL
				&& notifier_index(mail->InboundSettings()) >= 0);
		}
		fHaveRevert = true;
	}
	_UpdateAdd();
}


bool
OnlinePage::IsBusy() const
{
	return fLookup != NULL || fSignIn != NULL || fServerSignIn != NULL
		|| !fAddCard->IsHidden(fAddCard);
}


void
OnlinePage::SaveOpened(BMessage* state) const
{
	state->AddString("selected", fSelected);
	if (fHaveRevert)
		state->AddMessage("opened", &fRevertAccounts);
}


void
OnlinePage::RestoreOpened(const BMessage& state)
{
	BMessage opened;
	if (state.FindMessage("opened", &opened) == B_OK) {
		fRevertAccounts = opened;
		fHaveRevert = true;
	}
	fSelected = state.GetString("selected", "");
	_Reload();
}


void
OnlinePage::DetachedFromWindow()
{
	BOnlineAccountRoster::Default()->StopWatching(BMessenger(this));
	BGroupView::DetachedFromWindow();
}


// #pragma mark - the list


void
OnlinePage::_SetProviderIcons()
{
	float side = roundf(be_plain_font->Size() / 13.0f * 32.0f);
	BBitmap* icon = r5_mime_icon_bitmap(kMailPrefsSignature, side);
	fMicrosoft->SetIcon(icon);
	fGoogle->SetIcon(icon);
	fOther->SetIcon(icon);
	delete icon;
}


void
OnlinePage::_Reload()
{
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	fAccounts.MakeEmpty();
	int32 count = roster->CountAccounts();
	for (int32 i = 0; i < count; i++) {
		BOnlineAccount account;
		if (roster->GetAccountAt(i, &account) != B_OK)
			continue;
		BMessage archive;
		if (account.Archive(&archive) == B_OK)
			fAccounts.AddMessage("account", &archive);
	}

	BBitmap* picture = r5_mime_icon_bitmap(kMailPrefsSignature,
		fCards->PictureSize().Height());
	BBitmap* socialPicture = r5_mime_icon_bitmap(kPostanSignature,
		fCards->PictureSize().Height());
	if (socialPicture == NULL) {
		socialPicture = r5_mime_icon_bitmap(kPeopleSignature,
			fCards->PictureSize().Height());
	}
	fCards->MakeEmpty();
	int32 selection = -1;
	BMessage archive;
	for (int32 i = 0; fAccounts.FindMessage("account", i, &archive) == B_OK;
			i++) {
		BOnlineAccount account(&archive);
		BString subtitle;
		subtitle << provider_label(account) << " · "
			<< services_label(account);
		BAppearanceKit::BCardStripItem* item
			= new BAppearanceKit::BCardStripItem(account.Address(),
				subtitle.String(),
				is_social(account) ? socialPicture : picture);
		if (account.SignedInSince() > 0)
			item->SetStatusColor(ui_color(B_SUCCESS_COLOR));
		fCards->AddItem(item);
		if (fSelected == account.ID())
			selection = i;
	}
	delete picture;
	delete socialPicture;

	if (selection < 0 && fCards->CountItems() > 0)
		selection = 0;
	fCards->Select(selection);
	fSelected = _SelectedID();
	_ShowSelected();
}


BString
OnlinePage::_SelectedID() const
{
	BMessage archive;
	if (fAccounts.FindMessage("account", fCards->CurrentSelection(),
			&archive) != B_OK) {
		return BString();
	}
	return archive.GetString("id", "");
}


void
OnlinePage::_ShowSelected()
{
	BOnlineAccount account;
	bool have = !fSelected.IsEmpty() && BOnlineAccountRoster::Default()
		->GetAccount(fSelected.String(), &account) == B_OK;
	if (!have) {
		if (!fDetails->IsHidden(fDetails))
			fDetails->Hide();
		return;
	}
	if (fDetails->IsHidden(fDetails))
		fDetails->Show();

	// Such an account has no mail; its program says what it notifies about.
	bool social = is_social(account);
	BView* mailParts[] = { fUseLabel, fUseMail, fNotify };
	for (size_t i = 0; i < sizeof(mailParts) / sizeof(mailParts[0]); i++) {
		if (social != mailParts[i]->IsHidden(mailParts[i])) {
			if (social)
				mailParts[i]->Hide();
			else
				mailParts[i]->Show();
		}
	}

	bool usesMail = account.UsesService(B_ONLINE_SERVICE_MAIL);
	fUseMail->SetValue(usesMail ? B_CONTROL_ON : B_CONTROL_OFF);

	BMailAccounts mailAccounts;
	BMailAccountSettings* mail = mail_account_for(mailAccounts, account);
	fNotify->SetValue(mail != NULL
		&& notifier_index(mail->InboundSettings()) >= 0
		? B_CONTROL_ON : B_CONTROL_OFF);
	fNotify->SetEnabled(usesMail && mail != NULL);
	// A browser account fetches mail once its add-on exists (MAIL.md:
	// Graph for Microsoft, XOAUTH2 for Google).
	fUseMail->SetEnabled(account.SignIn() == B_ONLINE_SIGN_IN_PASSWORD);

	BString date;
	BDateFormat().Format(date, (time_t)(account.SignedInSince() / 1000000),
		B_LONG_DATE_FORMAT);
	BString line;
	if (account.SignIn() == B_ONLINE_SIGN_IN_BROWSER) {
		line = B_TRANSLATE("%provider%, signed in through the browser on "
			"%date%");
	} else
		line = B_TRANSLATE("%provider%, signed in with a password on %date%");
	line.ReplaceFirst("%provider%", provider_label(account));
	line.ReplaceFirst("%date%", date);
	fAccountLine->SetText(line.String());
}


// #pragma mark - adding and signing in again


void
OnlinePage::_ShowList()
{
	fAgainID.Truncate(0);
	fLookupAddress.Truncate(0);
	fGuessed = false;
	if (fLookup != NULL)
		fLookup->Cancel();
	BString password(fPassword->Text());
	fPassword->SetText("");
	wipe_text(password);
	_SetBusy(NULL);
	fDeck->SetVisibleItem(fDeck->IndexOfView(fListCard));
}


void
OnlinePage::_ShowAdd(const char* againID)
{
	fAgainID = againID;
	fAddress->SetText("");
	fPassword->SetText("");
	fGuessed = false;
	if (!fServerForm->IsHidden(fServerForm))
		fServerForm->Hide();
	if (!fAgainID.IsEmpty()) {
		BOnlineAccount account;
		if (BOnlineAccountRoster::Default()->GetAccount(fAgainID.String(),
				&account) == B_OK) {
			fAddress->SetText(account.Address());
		}
	}
	_SetBusy(NULL);
	_UpdateAdd();
	fDeck->SetVisibleItem(fDeck->IndexOfView(fAddCard));
	if (fAgainID.IsEmpty())
		fAddress->MakeFocus(true);
	else
		fPassword->MakeFocus(true);
}


//! Shows the parts that go with the chosen card, and the button's label.
void
OnlinePage::_UpdateAdd()
{
	bool again = !fAgainID.IsEmpty();
	BOnlineAccount againAccount;
	bool againBrowser = again && BOnlineAccountRoster::Default()->GetAccount(
			fAgainID.String(), &againAccount) == B_OK
		&& againAccount.SignIn() == B_ONLINE_SIGN_IN_BROWSER;
	bool browser = againBrowser || (!again
		&& (fMicrosoft->Value() == B_CONTROL_ON
			|| fGoogle->Value() == B_CONTROL_ON));

	fAddTitle->SetText(again ? B_TRANSLATE("Sign in again")
		: B_TRANSLATE("Add an account"));
	if (again == !fChoices->IsHidden(fChoices)) {
		if (again)
			fChoices->Hide();
		else
			fChoices->Show();
	}
	if (browser == !fPasswordForm->IsHidden(fPasswordForm)) {
		if (browser)
			fPasswordForm->Hide();
		else
			fPasswordForm->Show();
	}
	if (browser && !fServerForm->IsHidden(fServerForm))
		fServerForm->Hide();
	fAddress->SetEnabled(!again);
	if (again == !fServerButton->IsHidden(fServerButton)) {
		if (again)
			fServerButton->Hide();
		else
			fServerButton->Show();
	}

	bool microsoft = again
		? strcmp(againAccount.Provider(), B_ONLINE_PROVIDER_MICROSOFT) == 0
		: fMicrosoft->Value() == B_CONTROL_ON;
	if (browser && again && is_social(againAccount)) {
		BString note(B_TRANSLATE("The sign-in page of %server% opens in your "
			"browser. When you are done there, the account shows up here."));
		note.ReplaceFirst("%server%",
			againAccount.Settings().GetString("server", ""));
		fNote->SetText(note.String());
	} else if (browser && microsoft) {
		fNote->SetText(B_TRANSLATE("Microsoft's sign-in page opens in your "
			"browser. When you are done there, the account shows up here."));
	} else if (browser) {
		fNote->SetText(B_TRANSLATE("Google's sign-in page opens in your "
			"browser. When you are done there, the account shows up here."));
	} else if (fGuessed) {
		fNote->SetText(B_TRANSLATE("These servers were guessed from the "
			"address. Check them under Server settings before your password "
			"is sent, then choose Add account."));
	} else {
		fNote->SetText(B_TRANSLATE("Use the password of your mail account. "
			"Gmail, iCloud, Yahoo and other providers with two-step "
			"verification want an app password instead, which you make in "
			"the security settings of your account on their website."));
	}

	if (browser)
		fContinue->SetLabel(B_TRANSLATE("Continue in your browser"));
	else if (again)
		fContinue->SetLabel(B_TRANSLATE("Save password"));
	else
		fContinue->SetLabel(B_TRANSLATE("Add account"));

	bool busy = fSignIn != NULL || fServerSignIn != NULL
		|| !fLookupAddress.IsEmpty();
	bool ready = browser
		|| (fPassword->Text()[0] != '\0'
			&& (again || domain_of(fAddress->Text()).Length() > 0));
	fContinue->SetEnabled(ready && !busy);
}


void
OnlinePage::_SetBusy(const char* text)
{
	fBusy->SetText(text != NULL ? text : "");
	bool busy = text != NULL;
	fMicrosoft->SetEnabled(!busy && fMicrosoft->Tag()[0] == '\0');
	fGoogle->SetEnabled(!busy && fGoogle->Tag()[0] == '\0');
	fOther->SetEnabled(!busy);
	fPassword->SetEnabled(!busy);
	fServerButton->SetEnabled(!busy);
	_UpdateAdd();
	if (busy)
		fAddress->SetEnabled(false);
}


void
OnlinePage::_StartAdd()
{
	if (!fAgainID.IsEmpty()) {
		BOnlineAccount account;
		if (BOnlineAccountRoster::Default()->GetAccount(fAgainID.String(),
				&account) == B_OK
			&& account.SignIn() == B_ONLINE_SIGN_IN_BROWSER) {
			_StartBrowserSignIn(account.Provider(), account.ID());
		} else
			_SavePasswordAgain();
		return;
	}
	if (fMicrosoft->Value() == B_CONTROL_ON) {
		_StartBrowserSignIn(B_ONLINE_PROVIDER_MICROSOFT, NULL);
		return;
	}
	if (fGoogle->Value() == B_CONTROL_ON) {
		_StartBrowserSignIn(B_ONLINE_PROVIDER_GOOGLE, NULL);
		return;
	}

	BString address(fAddress->Text());
	address.Trim();
	if (address.FindFirst('@') <= 0 || domain_of(address).IsEmpty()) {
		_Error(B_TRANSLATE("This is not a mail address."), B_BAD_VALUE);
		return;
	}

	if (!fServerForm->IsHidden(fServerForm) && fInHost->Text()[0] != '\0'
		&& fOutHost->Text()[0] != '\0') {
		// The servers typed by hand.
		BMessage servers(kMsgServersFound);
		int32 inSecurity = marked_security(fInSecurity);
		int32 outSecurity = marked_security(fOutSecurity);
		bool pop = fInKind->Menu()->IndexOf(fInKind->Menu()->FindMarked())
			== 1;
		int32 inPort = atoi(fInPort->Text());
		int32 outPort = atoi(fOutPort->Text());
		if (inPort <= 0 || inPort > 65535) {
			inPort = pop ? (inSecurity == kSecuritySSL ? 995 : 110)
				: default_imap_port(inSecurity);
		}
		if (outPort <= 0 || outPort > 65535)
			outPort = default_smtp_port(outSecurity);
		servers.AddString("source", "hand");
		servers.AddBool("pop3", pop);
		servers.AddString("imap host", fInHost->Text());
		servers.AddInt32("imap port", inPort);
		servers.AddInt32("imap security", inSecurity);
		servers.AddString("smtp host", fOutHost->Text());
		servers.AddInt32("smtp port", outPort);
		servers.AddInt32("smtp security", outSecurity);
		servers.AddString("username", fUsername->Text()[0] != '\0'
			? fUsername->Text() : address.String());
		servers.AddString("address", address);
		servers.AddInt32("status", B_OK);
		fLookupAddress = address;
		_ServersFound(&servers);
		return;
	}

	_EndLookup();
	fLookupAddress = address;
	_SetBusy(B_TRANSLATE("Looking up the servers…"));
	fLookup = new(std::nothrow) ServerLookup(address.String(),
		BMessenger(this));
	status_t status = fLookup != NULL ? fLookup->Start() : B_NO_MEMORY;
	if (status != B_OK) {
		_EndLookup();
		fLookupAddress.Truncate(0);
		_SetBusy(NULL);
		_Error(B_TRANSLATE("Couldn't look up the servers."), status);
	}
}


void
OnlinePage::_ServersFound(BMessage* servers)
{
	if (fLookupAddress.IsEmpty()
		|| fLookupAddress != servers->GetString("address", "")) {
		// An answer nobody waits for any more.
		return;
	}
	if (servers->what == kMsgServersFound && fLookup != NULL) {
		// The thread has sent its last message and is ending.
		_EndLookup();
	}
	status_t status = servers->GetInt32("status", B_ERROR);
	BString source = servers->GetString("source", "");
	if (status == B_OK && (source == "mx" || source == "guess")) {
		// Nobody the person trusts named these servers; a spoofed DNS
		// answer could. They are shown to be checked, and the password
		// goes only after Add account again (code review, 10 Dec 2026),
		// as Thunderbird does with a guessed setup.
		fLookupAddress.Truncate(0);
		_SetBusy(NULL);
		_ShowGuessedServers(*servers);
		return;
	}
	if (status != B_OK) {
		fLookupAddress.Truncate(0);
		_SetBusy(NULL);
		// Let the person type them.
		if (fServerForm->IsHidden(fServerForm))
			fServerForm->Show();
		_Error(B_TRANSLATE("The servers of this address were not found. "
			"Type them under Server settings."), status);
		return;
	}
	_AddPasswordAccount(*servers);
}


void
OnlinePage::_ShowGuessedServers(const BMessage& servers)
{
	fInKind->Menu()->ItemAt(0)->SetMarked(true);
	fInHost->SetText(servers.GetString("imap host", ""));
	BString port;
	port << servers.GetInt32("imap port", 0);
	fInPort->SetText(port);
	mark_security(fInSecurity, servers.GetInt32("imap security",
		kSecuritySSL));
	fOutHost->SetText(servers.GetString("smtp host", ""));
	port.Truncate(0);
	port << servers.GetInt32("smtp port", 0);
	fOutPort->SetText(port);
	mark_security(fOutSecurity, servers.GetInt32("smtp security",
		kSecuritySSL));
	fUsername->SetText(servers.GetString("username", ""));
	if (fServerForm->IsHidden(fServerForm))
		fServerForm->Show();
	fGuessed = true;
	_UpdateAdd();
}


void
OnlinePage::_EndLookup()
{
	// Stops the lookup and waits until its thread has ended.
	delete fLookup;
	fLookup = NULL;
}


void
OnlinePage::_AddPasswordAccount(const BMessage& servers)
{
	BString address = fLookupAddress;
	fLookupAddress.Truncate(0);
	BString password(fPassword->Text());
	if (password.IsEmpty()) {
		_SetBusy(NULL);
		return;
	}

	bool pop = servers.GetBool("pop3", false);
	BMessage settings;
	settings.AddString("source", servers.GetString("source", ""));
	settings.AddString(pop ? "pop3 host" : "imap host",
		servers.GetString("imap host", ""));
	settings.AddInt32(pop ? "pop3 port" : "imap port",
		servers.GetInt32("imap port", 0));
	settings.AddString("smtp host", servers.GetString("smtp host", ""));
	settings.AddInt32("smtp port", servers.GetInt32("smtp port", 0));

	BOnlineAccount account(B_ONLINE_PROVIDER_OTHER, address.String());
	account.SetUsesService(B_ONLINE_SERVICE_MAIL, true);
	account.SetSettings(settings);
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	status_t status = roster->AddAccount(&account, password.String());
	wipe_text(password);
	if (status != B_OK) {
		_SetBusy(NULL);
		_Error(B_TRANSLATE("Couldn't add the account."), status);
		return;
	}

	// The mail_daemon account, as E-mail preferences' AutoConfigWindow makes
	// one, without a password: the add-ons ask the key store.
	BMailAccountSettings mail;
	mail.SetName(address.String());
	mail.SetRealName(own_real_name().String());
	mail.SetReturnAddress(address.String());
	mail.SetInboundAddOn(pop ? "POP3" : "IMAP");
	mail.SetOutboundAddOn("SMTP");

	BMailProtocolSettings& inbound = mail.InboundSettings();
	inbound.AddString("server", servers.GetString("imap host", ""));
	inbound.AddInt32("port", servers.GetInt32("imap port", 0));
	inbound.AddInt32("flavor", servers.GetInt32("imap security",
		kSecuritySSL));
	inbound.AddInt32("auth_method", 0);
	inbound.AddString("username", servers.GetString("username",
		address.String()));
	inbound.AddString(kOnlineAccountField, account.ID());
	inbound.AddBool("leave_mail_on_server", true);
	inbound.AddBool("delete_remote_when_local", true);
	set_notifier(inbound, true);

	BMailProtocolSettings& outbound = mail.OutboundSettings();
	outbound.AddString("server", servers.GetString("smtp host", ""));
	outbound.AddInt32("port", servers.GetInt32("smtp port", 0));
	outbound.AddInt32("flavor", servers.GetInt32("smtp security",
		kSecuritySSL));
	// ESMTP: sign in with the user name and password.
	outbound.AddInt32("auth_method", 1);
	outbound.AddString("username", servers.GetString("username",
		address.String()));
	outbound.AddString(kOnlineAccountField, account.ID());

	status = mail.Save();
	if (status != B_OK) {
		roster->RemoveAccount(account.ID());
		_SetBusy(NULL);
		_Error(B_TRANSLATE("Couldn't save the mail account."), status);
		return;
	}

	settings.AddInt32(kMailAccountField, mail.AccountID());
	account.SetSettings(settings);
	roster->UpdateAccount(account);
	update_default_mail_account();
	mail_accounts_changed(mail.AccountID());

	fSelected = account.ID();
	_ShowList();
	_Reload();
}


void
OnlinePage::_SavePasswordAgain()
{
	BString password(fPassword->Text());
	status_t status = BOnlineAccountRoster::Default()->SetPassword(
		fAgainID.String(), password.String());
	wipe_text(password);
	if (status != B_OK) {
		_Error(B_TRANSLATE("Couldn't save the password."), status);
		return;
	}

	BOnlineAccount account;
	if (BOnlineAccountRoster::Default()->GetAccount(fAgainID.String(),
			&account) == B_OK) {
		BMailAccounts mailAccounts;
		BMailAccountSettings* mail = mail_account_for(mailAccounts, account);
		if (mail != NULL)
			mail_accounts_changed(mail->AccountID());
	}
	fSelected = fAgainID;
	_ShowList();
	_Reload();
}


void
OnlinePage::_StartBrowserSignIn(const char* provider, const char* accountID)
{
	if (fSignIn != NULL || fServerSignIn != NULL)
		return;
	BInvoker* invoker = new BInvoker(new BMessage(kMsgSignInDone), this);
	status_t status;
	if (strcmp(provider, B_ONLINE_PROVIDER_MASTODON) == 0) {
		fServerSignIn = new BServerSignInRequest(provider, NULL, accountID);
		status = fServerSignIn->Go(invoker);
	} else {
		fSignIn = new BSignInRequest(provider, accountID);
		status = fSignIn->Go(invoker);
	}
	if (status != B_OK) {
		delete fSignIn;
		fSignIn = NULL;
		delete fServerSignIn;
		fServerSignIn = NULL;
		_Error(B_TRANSLATE("Couldn't start the sign-in."), status);
		return;
	}
	if (accountID != NULL)
		_ShowAdd(accountID);
	_SetBusy(B_TRANSLATE("Waiting for your browser…"));
}


void
OnlinePage::_BrowserSignInDone(BMessage* message)
{
	bool atServer = fServerSignIn != NULL;
	delete fSignIn;
	fSignIn = NULL;
	delete fServerSignIn;
	fServerSignIn = NULL;
	status_t status = message->GetInt32("status", B_ERROR);
	if (status == B_CANCELED) {
		_SetBusy(NULL);
		return;
	}
	if (status != B_OK) {
		_SetBusy(NULL);
		if (atServer && status == B_NOT_ALLOWED) {
			_Error(B_TRANSLATE("You signed in with another account."), B_OK);
			return;
		}
		_Error(status == B_NOT_ALLOWED && !fAgainID.IsEmpty()
			? B_TRANSLATE("You signed in with another address. To add it, "
				"use Add account.")
			: B_TRANSLATE("The sign-in did not work."), status);
		return;
	}
	fSelected = message->GetString("account id", "");
	_ShowList();
	_Reload();
}


// #pragma mark - the chosen account


void
OnlinePage::_SetUsesMail(bool use)
{
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	BOnlineAccount account;
	if (roster->GetAccount(fSelected.String(), &account) != B_OK)
		return;
	account.SetUsesService(B_ONLINE_SERVICE_MAIL, use);
	status_t status = roster->UpdateAccount(account);
	if (status != B_OK) {
		_Error(B_TRANSLATE("Couldn't change the account."), status);
		return;
	}

	BMailAccounts mailAccounts;
	BMailAccountSettings* mail = mail_account_for(mailAccounts, account);
	if (mail != NULL) {
		mail->SetInboundEnabled(use);
		mail->SetOutboundEnabled(use);
		if (mail->Save() == B_OK)
			mail_accounts_changed(mail->AccountID());
	}
	_Reload();
}


void
OnlinePage::_SetNotification(bool notify)
{
	BOnlineAccount account;
	if (BOnlineAccountRoster::Default()->GetAccount(fSelected.String(),
			&account) != B_OK) {
		return;
	}
	BMailAccounts mailAccounts;
	BMailAccountSettings* mail = mail_account_for(mailAccounts, account);
	if (mail == NULL)
		return;
	set_notifier(mail->InboundSettings(), notify);
	status_t status = mail->Save();
	if (status != B_OK) {
		_Error(B_TRANSLATE("Couldn't change the account."), status);
		return;
	}
	mail_accounts_changed(mail->AccountID());
}


void
OnlinePage::_Remove(bool confirmed)
{
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	BOnlineAccount account;
	if (roster->GetAccount(fSelected.String(), &account) != B_OK)
		return;

	if (!confirmed) {
		BString text;
		if (is_social(account)) {
			text.SetToFormat(B_TRANSLATE("Remove %s from this computer? The "
				"account itself stays at its server."), account.Address());
		} else {
			text.SetToFormat(B_TRANSLATE("Remove %s from this computer? The "
				"mail that was fetched stays in your mail folder, and the "
				"account itself stays with its provider."),
				account.Address());
		}
		BAlert* alert = new BAlert(B_TRANSLATE("Remove account"),
			text.String(), B_TRANSLATE("Cancel"), B_TRANSLATE("Remove"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		BMessage* message = new BMessage(kMsgRemoveConfirmed);
		message->AddString("id", account.ID());
		alert->Go(new BInvoker(message, this));
		return;
	}

	if (is_social(account)) {
		// The list tells this page when the account is gone.
		_SignOut(account.ID());
		return;
	}

	BMailAccounts mailAccounts;
	BMailAccountSettings* mail = mail_account_for(mailAccounts, account);
	int32 mailID = -1;
	if (mail != NULL) {
		mailID = mail->AccountID();
		// Only the account file; the mail folders stay.
		mail->Delete();
		update_default_mail_account();
	}
	status_t status = roster->RemoveAccount(account.ID());
	if (mailID >= 0)
		mail_accounts_changed(mailID);
	if (status != B_OK)
		_Error(B_TRANSLATE("Couldn't remove the account."), status);
	fSelected.Truncate(0);
	_Reload();
}


/*!	Puts back the accounts from when the page was opened, as far as that
	can be done here: an account added since is removed, and an account
	that is still there gets back its services and notification. A removed
	account cannot come back, and a sign-out at the provider is not undone
	(MAIL.md).
*/
status_t
OnlinePage::Revert()
{
	if (!fHaveRevert)
		return B_OK;
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();

	BMessage archive;
	for (int32 i = 0; fAccounts.FindMessage("account", i, &archive) == B_OK;
			i++) {
		const char* id = archive.GetString("id", "");
		bool wasThere = false;
		bool notified = false;
		BMessage before;
		for (int32 j = 0; fRevertAccounts.FindMessage("account", j, &before)
				== B_OK; j++) {
			if (strcmp(before.GetString("id", ""), id) == 0) {
				wasThere = true;
				notified = fRevertAccounts.GetBool("notify", j, false);
				break;
			}
		}
		BOnlineAccount account;
		if (roster->GetAccount(id, &account) != B_OK)
			continue;
		BMailAccounts mailAccounts;
		BMailAccountSettings* mail = mail_account_for(mailAccounts, account);

		if (!wasThere && is_social(account)) {
			_SignOut(id);
			continue;
		}

		if (!wasThere) {
			int32 mailID = -1;
			if (mail != NULL) {
				mailID = mail->AccountID();
				mail->Delete();
				update_default_mail_account();
			}
			roster->RemoveAccount(id);
			if (mailID >= 0)
				mail_accounts_changed(mailID);
			continue;
		}

		BOnlineAccount old(&before);
		bool use = old.UsesService(B_ONLINE_SERVICE_MAIL);
		if (use != account.UsesService(B_ONLINE_SERVICE_MAIL)) {
			account.SetUsesService(B_ONLINE_SERVICE_MAIL, use);
			roster->UpdateAccount(account);
		}
		if (mail != NULL) {
			mail->SetInboundEnabled(use);
			mail->SetOutboundEnabled(use);
			set_notifier(mail->InboundSettings(), notified);
			if (mail->Save() == B_OK)
				mail_accounts_changed(mail->AccountID());
		}
	}
	_ShowList();
	_Reload();
	return B_OK;
}


//!	Removes an account here and ends its token at its server.
void
OnlinePage::_SignOut(const char* id)
{
	char* copy = strdup(id);
	thread_id thread = copy != NULL ? spawn_thread(&sign_out, "sign out",
		B_NORMAL_PRIORITY, copy) : (thread_id)B_NO_MEMORY;
	if (thread < 0) {
		free(copy);
		BOnlineAccountRoster::Default()->RemoveAccount(id);
		return;
	}
	fSignOuts.push_back(thread);
	resume_thread(thread);
}


void
OnlinePage::_Error(const char* what, status_t status)
{
	BString text(what);
	if (status != B_OK && status != B_BAD_VALUE)
		text << "\n\n" << strerror(status);
	BAlert* alert = new BAlert(B_TRANSLATE("Online accounts"), text.String(),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


void
OnlinePage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_SCREEN_CHANGED:
			// the icons, sharp for the scale the desktop has now
			_SetProviderIcons();
			if (fDeck->VisibleIndex() == fDeck->IndexOfView(fListCard))
				_Reload();
			break;

		case B_NODE_MONITOR:
			// The list changed, here or in another program.
			if (fDeck->VisibleIndex() == fDeck->IndexOfView(fListCard))
				_Reload();
			return;

		case kMsgCardSelected:
			fSelected = _SelectedID();
			_ShowSelected();
			return;

		case kMsgAddCard:
			_ShowAdd(NULL);
			return;

		case kMsgUseMail:
			_SetUsesMail(fUseMail->Value() == B_CONTROL_ON);
			return;

		case kMsgNotify:
			_SetNotification(fNotify->Value() == B_CONTROL_ON);
			return;

		case kMsgSignInAgain:
		{
			BOnlineAccount account;
			if (BOnlineAccountRoster::Default()->GetAccount(
					fSelected.String(), &account) != B_OK) {
				return;
			}
			if (account.SignIn() == B_ONLINE_SIGN_IN_BROWSER)
				_StartBrowserSignIn(account.Provider(), account.ID());
			else
				_ShowAdd(account.ID());
			return;
		}

		case kMsgRemove:
			_Remove(false);
			return;

		case kMsgRemoveConfirmed:
			if (message->GetInt32("which", 0) == 1
				&& fSelected == message->GetString("id", "")) {
				_Remove(true);
			}
			return;

		case kMsgChoice:
		case kMsgFormChanged:
		case kMsgSecurity:
			_UpdateAdd();
			return;

		case kMsgServerSettings:
			if (fServerForm->IsHidden(fServerForm))
				fServerForm->Show();
			else
				fServerForm->Hide();
			return;

		case kMsgContinue:
			_StartAdd();
			return;

		case kMsgCancel:
			if (fServerSignIn != NULL) {
				fServerSignIn->Cancel();
				return;
			}
			if (fSignIn != NULL) {
				// The answer B_CANCELED comes as kMsgSignInDone.
				fSignIn->Cancel();
				return;
			}
			_ShowList();
			return;

		case kMsgServersFound:
			_ServersFound(message);
			return;

		case kMsgSignInDone:
			_BrowserSignInDone(message);
			return;
	}
	BGroupView::MessageReceived(message);
}
