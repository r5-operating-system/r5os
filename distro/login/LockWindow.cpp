/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * R5 lock screen. The session stays; this window only covers it.
 */


#include "LockWindow.h"

#include "AccountAdmin.h"
#include "LoginApp.h"
#include "SignInBackground.h"
#include "SignInLook.h"
#include <R5Pebble.h>

#include <AccentButton.h>
#include <Button.h>
#include <Catalog.h>
#include <Card.h>
#include <FormattingConventions.h>
#include <GroupView.h>
#include <Language.h>
#include <LayoutBuilder.h>
#include <PasswordControl.h>
#include <R5Admin.h>
#include <R5IconView.h>
#include <R5Security.h>
#include <Screen.h>
#include <String.h>
#include <TimeFormat.h>
#include <Window.h>

#include <fcntl.h>
#include <new>
#include <pwd.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Login: Lock window"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BCard;
using BAppearanceKit::BIconView;
using BAppearanceKit::BPasswordControl;


// A "Locale settings" file is a few hundred bytes.
static const off_t kMaxLocaleSettingsSize = 64 * 1024;


/*!	The time format of the locked account's own Locale setting, so the
	clock is 12- or 24-hour like that person's Deskbar clock (issue #5221).
	Login is uid 0 and the file is in the person's home: it is opened
	without following a link (r5_admin_open_nofollow()) and read only when
	it is a regular file of a sane size. Without a readable file the Locale
	Kit uses en_US (LocaleRosterData::_LoadLocaleSettings()), and so does
	this clock.
*/
static BTimeFormat*
account_time_format(const char* login)
{
	BMessage settings;
	status_t status = B_ENTRY_NOT_FOUND;
	struct passwd* pwd = login != NULL ? getpwnam(login) : NULL;
	if (pwd != NULL && pwd->pw_dir != NULL && pwd->pw_dir[0] == '/') {
		int fd = r5_admin_open_nofollow(pwd->pw_dir,
			"config/settings/Locale settings", O_RDONLY);
		if (fd >= 0) {
			struct stat st;
			if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0
				&& st.st_size <= kMaxLocaleSettingsSize) {
				size_t size = (size_t)st.st_size;
				char* buffer = new(std::nothrow) char[size];
				if (buffer != NULL) {
					ssize_t bytes = read(fd, buffer, size);
					if (bytes > 0)
						status = settings.Unflatten(buffer, (size_t)bytes);
					delete[] buffer;
				}
			}
			close(fd);
		}
	}

	if (status != B_OK) {
		return new(std::nothrow) BTimeFormat(BLanguage("en_US"),
			BFormattingConventions("en_US"));
	}

	BFormattingConventions conventions(&settings);
	const char* language = NULL;
	if (settings.FindString("language", &language) != B_OK
		|| language == NULL || language[0] == '\0') {
		language = "en";
	}
	return new(std::nothrow) BTimeFormat(BLanguage(language), conventions);
}


// The lock screen has the Sign in look (docs/design/login-mockup), with
// the one signed-in account and Log out on the bottom row.
class LockView : public BView {
public:
							LockView(const char* name);
	virtual					~LockView();

	virtual	void			AttachedToWindow();
	virtual	void			AllAttached();
	virtual	void			MessageReceived(BMessage* message);
	virtual	void			Pulse();

private:
			void			_Submit();
			void			_EnablePassword(bool enable);
			void			_SetFeedback(const char* text, bool error);
			void			_ApplyColors();
			void			_ApplyGlyphs();

			BStringView*	fTitleView;
			AvatarView*		fAvatar;
			BStringView*	fNameView;
			BStringView*	fRoleView;
			bool			fAdmin;
			BStringView*	fPasswordLabel;
			BPasswordControl* fPasswordControl;
			BAccentButton*	fUnlockButton;
			BButton*		fSwitchButton;
			BStringView*	fInfoView;
			bool			fInfoIsError;
			BIconView*		fClockIcon;
			BStringView*	fClockView;
			BButton*		fLogoutButton;
			BButton*		fRebootButton;
			BButton*		fHaltButton;
			BBitmap*		fAvatarIcon;
			BTimeFormat*	fClockFormat;
};


LockView::LockView(const char* name)
	:
	BView("LockView", B_WILL_DRAW | B_PULSE_NEEDED | B_SUPPORTS_LAYOUT),
	fTitleView(NULL),
	fAvatar(NULL),
	fNameView(NULL),
	fRoleView(NULL),
	fAdmin(false),
	fPasswordLabel(NULL),
	fPasswordControl(NULL),
	fUnlockButton(NULL),
	fSwitchButton(NULL),
	fInfoView(NULL),
	fInfoIsError(false),
	fClockIcon(NULL),
	fClockView(NULL),
	fLogoutButton(NULL),
	fRebootButton(NULL),
	fHaltButton(NULL),
	fAvatarIcon(NULL),
	fClockFormat(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	float width = px_side(440) - 2;
	SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
	SetExplicitMaxSize(BSize(width, B_SIZE_UNSET));

	// Who is signed in: the full name, the login and the role.
	const char* login = name != NULL ? name : "";
	BString display(login);
	struct passwd* pwd = getpwnam(login);
	if (pwd != NULL) {
		if (pwd->pw_gecos != NULL && pwd->pw_gecos[0] != '\0')
			display = pwd->pw_gecos;
		fAdmin = is_admin_user(pwd);
	}
	// After the last use of pwd: account_time_format() calls getpwnam().
	fClockFormat = account_time_format(login);

	const color_which document = B_DOCUMENT_BACKGROUND_COLOR;
	const color_which panel = B_PANEL_BACKGROUND_COLOR;

	// Header card: the pebble and "Locked".
	BCard* header = new BCard("header", BAppearanceKit::B_CARD_DOCUMENT,
		B_HORIZONTAL);
	BBitmap* pebble = r5_pebble_bitmap(px_side(44));
	BIconView* logo = new BIconView("logo", pebble);
	delete pebble;

	fTitleView = make_label("title", B_TRANSLATE("Locked"),
		font_px(be_bold_font, 18), document);

	fTitleView->SetExplicitAlignment(
		BAlignment(B_ALIGN_LEFT, B_ALIGN_VERTICAL_CENTER));

	BGroupLayout* headerLayout = (BGroupLayout*)header->GetLayout();
	headerLayout->SetSpacing(px(14));
	BLayoutBuilder::Group<>(headerLayout)
		.SetInsets(px(16), px(14), px(16), px(14))
		.Add(logo)
		.Add(fTitleView)
		.AddGlue();

	// Form card: the account, the password, Unlock.
	BCard* form = new BCard("form", BAppearanceKit::B_CARD_DOCUMENT,
		B_VERTICAL);

	fAvatarIcon = person_icon(r5_avatar_icon_side(px_side(44)));
	fAvatar = new AvatarView((const BBitmap**)&fAvatarIcon, px_side(44));
	fAvatar->SetHighlighted(fAdmin);
	fNameView = make_label("name", display.String(),
		font_px(be_bold_font, 15), document);
	BString role;
	role.SetToFormat("@%s \xc2\xb7 %s", login,
		fAdmin ? B_TRANSLATE("Administrator") : B_TRANSLATE("Standard"));
	fRoleView = make_label("role", role.String(),
		font_px(fAdmin ? be_bold_font : be_plain_font, 11.5f), document);

	BGroupView* banner = new BGroupView(B_HORIZONTAL, px(12));
	banner->SetViewUIColor(document);
	BLayoutBuilder::Group<>(banner)
		.SetInsets(0, px(6), 0, px(6))
		.Add(fAvatar)
		.AddGroup(B_VERTICAL, px(1))
			.Add(fNameView)
			.Add(fRoleView)
		.End()
		.AddGlue();

	fPasswordLabel = make_label("pwLabel", B_TRANSLATE("Password"),
		font_px(be_bold_font, 12), document);
	fPasswordControl = new BPasswordControl("password", "", "",
		login_local_message(kUnlockAction));
	fPasswordControl->SetPlaceholder(B_TRANSLATE("Enter password"));

	fUnlockButton = new BAccentButton("unlock", B_TRANSLATE("Unlock"),
		login_local_message(kUnlockAction));
	fUnlockButton->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BFont switchFont = font_px(be_bold_font, 12.5f);
	fSwitchButton = new BButton("switchUser", B_TRANSLATE("Other account"),
		login_local_message(kSwitchUserAction));
	fSwitchButton->SetFont(&switchFont);
	fSwitchButton->SetExplicitMinSize(BSize(B_SIZE_UNSET, px_side(32) - 1));
	fSwitchButton->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, px_side(32) - 1));
	if (count_listed_accounts() <= 1)
		fSwitchButton->Hide();

	fInfoView = make_label("info", "", font_px(be_plain_font, 12.5f),
		document);
	fInfoView->SetAlignment(B_ALIGN_CENTER);
	fInfoView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	float ring = floorf(px(2) + 0.5f);
	BGroupLayout* formLayout = (BGroupLayout*)form->GetLayout();
	formLayout->SetSpacing(px(12));
	BLayoutBuilder::Group<>(formLayout)
		.SetInsets(px(16), px(16), px(16), px(16))
		.Add(banner)
		.AddGroup(B_VERTICAL, px(5) - ring)
			.Add(fPasswordLabel)
			.Add(fPasswordControl)
		.End()
		.AddGroup(B_VERTICAL, px(8))
			.SetInsets(ring, 0, ring, 0)
			.Add(fUnlockButton)
			.Add(fSwitchButton)
		.End()
		.Add(fInfoView);

	// The bottom row: clock, Log out, Restart, Shut down.
	fClockIcon = new BIconView("clockIcon");
	fClockView = make_label("clock", "00:00", font_px(be_bold_font, 12.5f),
		panel);

	BFont buttonFont = font_px(be_bold_font, 12.5f);
	BSize buttonHeight(B_SIZE_UNSET, px_side(32) - 1);
	fLogoutButton = new BButton("logout", B_TRANSLATE("Log out"),
		login_local_message(kLogoutAction));
	fRebootButton = new BButton("reboot", B_TRANSLATE("Restart"),
		login_local_message(kRebootAction));
	fHaltButton = new BButton("halt", B_TRANSLATE("Shut down"),
		login_local_message(kHaltAction));
	BButton* buttons[] = { fLogoutButton, fRebootButton, fHaltButton };
	for (BButton* button : buttons) {
		button->SetFont(&buttonFont);
		button->SetExplicitMinSize(buttonHeight);
		button->SetExplicitMaxSize(buttonHeight);
	}

	BLayoutBuilder::Group<>(this, B_VERTICAL, px(14))
		.SetInsets(px(16), px(16), px(16), px(16))
		.Add(header)
		.Add(form)
		.AddGroup(B_HORIZONTAL, px(8))
			.SetInsets(px(4), px(2), 0, 0)
			.AddGroup(B_HORIZONTAL, px(6))
				.Add(fClockIcon)
				.Add(fClockView)
			.End()
			.AddGlue()
			.Add(fLogoutButton)
			.Add(fRebootButton)
			.Add(fHaltButton)
		.End();
}


LockView::~LockView()
{
	delete fAvatarIcon;
	delete fClockFormat;
}


void
LockView::AttachedToWindow()
{
	BView::AttachedToWindow();
	fPasswordControl->SetTarget(this);
	fUnlockButton->SetTarget(this);
	fSwitchButton->SetTarget(be_app_messenger);
	fLogoutButton->SetTarget(be_app_messenger);
	fRebootButton->SetTarget(be_app_messenger);
	fHaltButton->SetTarget(be_app_messenger);
	Window()->SetDefaultButton(fUnlockButton);
	_ApplyGlyphs();
	_SetFeedback(B_TRANSLATE("Enter your password to unlock"), false);
	Pulse();
}


void
LockView::AllAttached()
{
	BView::AllAttached();
	_ApplyColors();
	fPasswordControl->MakeFocus(true);
}


void
LockView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kUnlockAction:
			_Submit();
			break;
		case kLoginBad:
		{
			const char* text = NULL;
			if (message->FindString("text", &text) != B_OK || text == NULL)
				text = B_TRANSLATE("That password is not right.");
			fPasswordControl->SetText("");
			_SetFeedback(text, true);
			_EnablePassword(true);
			fPasswordControl->MakeFocus(true);
			break;
		}
		case kLoginOk:
			fPasswordControl->SetText("");
			break;
		case B_COLORS_UPDATED:
			_ApplyColors();
			_ApplyGlyphs();
			BView::MessageReceived(message);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}


void
LockView::Pulse()
{
	// The locked account's setting, read when the screen locks: the
	// window is made new for every lock, and nobody changes the setting
	// while the account is locked.
	BString text;
	if (fClockFormat == NULL
		|| fClockFormat->Format(text, time(NULL), B_SHORT_TIME_FORMAT) != B_OK
		|| text.Length() == 0) {
		return;
	}
	if (text != fClockView->Text())
		fClockView->SetText(text.String());
}


void
LockView::_Submit()
{
	BMessage* message = login_local_message(kUnlockAction);
	message->AddString("password", fPasswordControl->Text());
	fPasswordControl->SetText("");
	_EnablePassword(false);
	_SetFeedback(B_TRANSLATE("Checking\xe2\x80\xa6"), false);
	be_app->PostMessage(message, NULL, this);
	// PostMessage() queues a copy, which Login wipes. This one is wiped here
	// and freed (issue #5043).
	BSecurityKit::BSecureBuffer::WipeMessageField(*message, "password");
	delete message;
}


void
LockView::_EnablePassword(bool enable)
{
	fPasswordControl->SetEnabled(enable);
	fUnlockButton->SetEnabled(enable);
}


void
LockView::_SetFeedback(const char* text, bool error)
{
	fInfoIsError = error;
	BFont font = font_px(error ? be_bold_font : be_plain_font, 12.5f);
	fInfoView->SetFont(&font);
	fInfoView->SetText(text);
	_ApplyColors();
}


void
LockView::_ApplyColors()
{
	rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color documentText = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color panelText = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color soft = mix_color(documentText, document, 125);

	fTitleView->SetHighColor(documentText);
	fNameView->SetHighColor(documentText);
	if (fAdmin)
		fRoleView->SetHighUIColor(B_STATUS_BAR_COLOR);
	else
		fRoleView->SetHighColor(soft);
	fPasswordLabel->SetHighColor(mix_color(documentText, document, 60));
	if (fInfoIsError)
		fInfoView->SetHighUIColor(B_FAILURE_COLOR);
	else
		fInfoView->SetHighColor(soft);
	fClockView->SetHighColor(mix_color(panelText, panel, 60));
}


void
LockView::_ApplyGlyphs()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color panelText = ui_color(B_PANEL_TEXT_COLOR);
	BBitmap* clock = r5_glyph_bitmap(R5_GLYPH_CLOCK, px_side(14),
		mix_color(panelText, panel, 125));
	fClockIcon->SetIcon(clock);
	delete clock;
	r5_button_set_glyph(fLogoutButton, R5_GLYPH_LOG_OUT);
	r5_button_set_glyph(fRebootButton, R5_GLYPH_RESTART);
	r5_button_set_glyph(fHaltButton, R5_GLYPH_POWER);
}


class LockCover : public BWindow {
public:
							LockCover(BRect frame);
	virtual	bool			QuitRequested();
	virtual	void			ScreenChanged(BRect frame, color_space mode);
};


LockCover::LockCover(BRect frame)
	:
	BWindow(frame, "Lock cover", B_NO_BORDER_WINDOW_LOOK,
		B_FLOATING_ALL_WINDOW_FEEL,
		B_NOT_MOVABLE | B_NOT_CLOSABLE | B_NOT_ZOOMABLE
			| B_NOT_MINIMIZABLE | B_NOT_RESIZABLE
			| B_ASYNCHRONOUS_CONTROLS,
		B_ALL_WORKSPACES)
{
	// The same background as Sign in.
	AddChild(new SignInBackground(Bounds()));
}


bool
LockCover::QuitRequested()
{
	return false;
}


void
LockCover::ScreenChanged(BRect frame, color_space mode)
{
	BWindow::ScreenChanged(frame, mode);
	MoveTo(frame.LeftTop());
	ResizeTo(frame.Width(), frame.Height());
}


LockWindow::LockWindow(const char* name)
	:
	BWindow(BRect(0, 0, 360, 240), B_TRANSLATE("Locked"), B_TITLED_WINDOW_LOOK,
		B_MODAL_ALL_WINDOW_FEEL,
		B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
			| B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS,
		B_ALL_WORKSPACES),
	fCover(NULL)
{
	BScreen screen;
	fCover = new LockCover(screen.Frame());
	fCover->Show();

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(new LockView(name));
	SetPulseRate(1000000LL);
	ResizeToPreferred();
	CenterOnScreen();
}


LockWindow::~LockWindow()
{
	if (fCover == NULL)
		return;
	BWindow* cover = fCover;
	fCover = NULL;
	if (cover->Lock())
		cover->Quit();
}


bool
LockWindow::QuitRequested()
{
	return false;
}


void
LockWindow::ScreenChanged(BRect frame, color_space mode)
{
	BWindow::ScreenChanged(frame, mode);
	CenterOnScreen();
}
