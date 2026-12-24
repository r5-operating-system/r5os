/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RecoveryWindow.h"

#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <R5UI.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <fs_info.h>

#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <DateFormat.h>
#include <GradientLinear.h>
#include <GridLayout.h>
#include <GroupLayout.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Resources.h>
#include <Roster.h>
#include <SpaceLayoutItem.h>
#include <StatusBar.h>
#include <StringList.h>
#include <StringView.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <AccentButton.h>
#include <Card.h>
#include <ChoiceCard.h>
#include <Note.h>
#include <PasswordControl.h>
#include <R5Admin.h>
#include <R5IconView.h>
#include <R5Icons.h>
#include <R5InstallerDeskbar.h>
#include <R5Security.h>
#include <TextField.h>
#include <WindowEffects.h>

#include <RosterPrivate.h>
#include <StringForSize.h>
#include <syscalls.h>

#include "EraseAlert.h"
#include "SystemRestore.h"
#include "InstallerDefs.h"
#include "InstallViews.h"
#include "WorkerThread.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RecoveryWindow"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BChoiceCard;
using BAppearanceKit::BIconView;
using BAppearanceKit::BNote;
using BAppearanceKit::BPasswordControl;
using BAppearanceKit::BTextField;
using BAppearanceKit::B_WINDOW_EFFECTS_CHANGED;


static const char* kDeskbarSignature = "application/x-vnd.Be-TSKB";

// The pages, in the order of the mockup (r1 to r5), then the copy or
// install and its end.
enum {
	kPageSignIn = 0,
	kPageHome,
	kPageRollBack,
	kPageRestore,
	kPageCopy,
	kPageWorking,
	kPageDone
};

enum {
	kActionNone = 0,
	kActionRollBack,
	kActionRestore,
	kActionCopy,
	kActionErase
};

enum {
	kMsgNext			= 'rvNx',
	kMsgBack			= 'rvBk',
	kMsgForgot			= 'rvFg',
	kMsgEraseConfirmed	= 'rvEc',
	kMsgSignInResult	= 'rvSr',
	kMsgActionChosen	= 'rvAc',
	kMsgStateChosen		= 'rvSt',
	kMsgTargetChosen	= 'rvTc',
	kMsgHomeTicked		= 'rvHt',
	kMsgHomeSize		= 'rvHs',
	kMsgActionDone		= 'rvAd',
	kMsgPasswordChanged	= 'rvPw'
};


// #pragma mark - helpers


// The gray small text of the mockup (#64748b), as the installer's.
static InstallLabel*
small_text(const char* name, const char* text)
{
	return new InstallLabel(name, text, 11.5f, false, 160);
}


// small_text() for a sentence: wrapped inside the page (the installer's
// InstallText, Haiku's BTextView), so a long sentence in any language never
// widens the page past its right margin.
static InstallText*
small_paragraph(const char* name, const char* text)
{
	return new InstallText(name, text, 11.5f, false, 160);
}


static BString
size_text(off_t bytes)
{
	char buffer[64];
	return BString(BPrivate::string_for_size((double)bytes, buffer,
		sizeof(buffer)));
}


// "8 December", the day as the mockup writes it.
static BString
day_text(time_t when)
{
	BString day;
	BDateFormat format;
	format.SetDateFormat(B_LONG_DATE_FORMAT, "d MMMM");
	if (format.Format(day, when, B_LONG_DATE_FORMAT) != B_OK)
		day = "";
	return day;
}


static BBitmap*
app_vector_icon(const char* name, float side)
{
	size_t size = 0;
	const void* data = be_app->AppResources()->LoadResource(
		B_VECTOR_ICON_TYPE, name, &size);
	if (data == NULL)
		return NULL;
	return r5_vector_icon_bitmap((const uint8*)data, size, side);
}


// A card of the recovery home (r2): the icon above, the title, the
// summary, the marker in its corner, as the welcome screen's cards.
static BChoiceCard*
home_card(const char* name, const char* title, const char* summary,
	BBitmap* icon, int32 action)
{
	BMessage* message = new BMessage(kMsgActionChosen);
	message->AddInt32("action", action);
	BChoiceCard* card = new BChoiceCard(name, title, summary, message);
	card->SetIconAbove(true);
	card->SetShowsMarker(true);
	if (icon != NULL)
		card->SetIcon(icon);
	delete icon;
	// One height for the three (".wcards3 .wopt", 232 pixels), so they
	// are equal and level, as the welcome screen's two.
	card->SetExplicitMinSize(BSize(B_SIZE_UNSET, install_px(232)));
	card->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, install_px(232)));
	return card;
}


static void
remove_children(BView* parent)
{
	while (BView* child = parent->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
}


// #pragma mark - sign-in thread


namespace {

// The password is wiped when the job goes, on every path: after the check,
// and when the thread could not be started (audit A8). WipeMemory() is a
// wipe the compiler does not leave out, unlike memset() before a delete.
struct SignInJob {
	~SignInJob()
	{
		WipePassword();
	}

	void WipePassword()
	{
		int32 length = password.Length();
		if (length <= 0)
			return;
		char* buffer = password.LockBuffer(0);
		if (buffer != NULL)
			BSecurityKit::BSecureBuffer::WipeMemory(buffer, length);
		password.UnlockBuffer(0);
		password.Truncate(0);
	}

	BString		root;
	BString		login;
	BString		password;
	BMessenger	target;
};


status_t
sign_in_thread(void* data)
{
	SignInJob* job = (SignInJob*)data;
	bool ok = r5_admin_verify_volume_password(job->root.String(),
		job->login.String(), job->password.String());

	// The password goes as soon as it has been checked.
	job->WipePassword();

	BMessage result(kMsgSignInResult);
	result.AddBool("ok", ok);
	result.AddString("login", job->login);
	job->target.SendMessage(&result);
	delete job;
	return B_OK;
}


struct SizeJob {
	BStringList	homes;
	BList		skipUsers;
	BMessenger	target;
};


status_t
size_thread(void* data)
{
	SizeJob* job = (SizeJob*)data;
	for (int32 i = 0; i < job->homes.CountStrings(); i++) {
		off_t size = recovery_folder_size(job->homes.StringAt(i).String(),
			job->skipUsers.ItemAt(i) != NULL);
		BMessage message(kMsgHomeSize);
		message.AddInt32("index", i);
		message.AddInt64("size", size);
		if (job->target.SendMessage(&message) != B_OK)
			break;
	}
	delete job;
	return B_OK;
}


struct ActionJob {
	int32		action;
	int32		partition;
	BString		state;
	BMessenger	target;
};


status_t
action_thread(void* data)
{
	ActionJob* job = (ActionJob*)data;
	status_t status = B_BAD_VALUE;
	int32 replaced = 0;
	switch (job->action) {
		case kActionRollBack:
			status = recovery_roll_back(job->partition, job->state.String(),
				replaced);
			break;
		case kActionRestore:
			if (job->state.IsEmpty())
				status = recovery_restore(job->partition, replaced);
			else
				status = recovery_install_newest();
			break;
	}
	BMessage done(kMsgActionDone);
	done.AddInt32("replaced", replaced);
	done.AddInt32("status", status);
	job->target.SendMessage(&done);
	delete job;
	return B_OK;
}

}	// namespace


// #pragma mark - Recovery backdrop


namespace {

// The dark backdrop (mockup .recbg) with the orange mark: Haiku's warning
// icon on an amber square in the top left corner.
class BackdropView : public BView {
public:
	BackdropView(BRect frame)
		:
		BView(frame, "backdrop", B_FOLLOW_NONE, B_WILL_DRAW),
		fIcon(install_system_icon("dialog-warning", install_px(32)))
	{
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual ~BackdropView()
	{
		delete fIcon;
	}

	virtual void Draw(BRect updateRect)
	{
		BRect bounds = Bounds();
		BGradientLinear gradient(bounds.LeftTop(), bounds.LeftBottom());
		gradient.AddColor(make_color(0x2a, 0x34, 0x46), 0);
		gradient.AddColor(make_color(0x1b, 0x22, 0x30), 255);
		FillRect(bounds, gradient);

		BRect mark(0, 0, install_px(72) - 1, install_px(44) - 1);
		mark.OffsetTo(install_px(14), install_px(14));
		SetHighColor(make_color(0xf5, 0x9e, 0x0b));
		r5_fill_round_rect(this, mark, install_px(6), install_px(6));
		if (fIcon != NULL) {
			BRect icon = fIcon->Bounds();
			BPoint where(
				mark.left + floorf((mark.Width() - icon.Width()) / 2),
				mark.top + floorf((mark.Height() - icon.Height()) / 2));
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			DrawBitmap(fIcon, where);
			SetDrawingMode(B_OP_COPY);
		}
	}

private:
	BBitmap*	fIcon;
};

}	// namespace


BView*
recovery_backdrop_view(BRect frame)
{
	return new BackdropView(frame);
}


// #pragma mark - RecoveryWindow


RecoveryWindow::RecoveryWindow(MainVolume& volume)
	:
	// The yellow tab reads "Recovery mode · R5 Operating System" (mockup
	// .rectab); full screen it cannot be moved or closed.
	BWindow(BRect(0, 0, install_px(800) - 1, install_px(580) - 1),
		B_TRANSLATE("Recovery mode \xc2\xb7 R5 Operating System"),
		B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
		install_window_flags(B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_ASYNCHRONOUS_CONTROLS | B_QUIT_ON_WINDOW_CLOSE)),
	fVolume(volume),
	fPage(-1),
	fAction(kActionNone),
	fBusy(false),
	fWorker(NULL),
	fCancelSemaphore(-1),
	fDoneRestarts(false),
	fSignedIn(false)
{
	fHeader = new InstallHeader();
	fHeader->SetSubtitle(B_TRANSLATE("RECOVERY MODE"));
	fHeader->SetSubtitleColor(make_color(0xb4, 0x53, 0x09));

	BView* body = new BView("body", 0);
	fPages = new BCardLayout();
	body->SetLayout(fPages);
	fPages->AddView(_BuildSignIn());
	fPages->AddView(_BuildHome());
	fPages->AddView(_BuildRollBack());
	fPages->AddView(_BuildRestore());
	fPages->AddView(_BuildCopy());
	fPages->AddView(_BuildWorking());
	fPages->AddView(_BuildDone());
	// The body takes all the height between the header and the buttons, as
	// the installer's: Haiku's BCardLayout takes the smallest maximum height
	// of all its pages, so one page with a limited height kept the working
	// page from growing, and erase's pebble and bar sat as one block in the
	// middle (lead's review of build w30, 8 Dec 2026). The pages keep their
	// own alignment (full height): with B_ALIGN_TOP, Haiku's
	// BLayoutItem::AlignInFrame() caps a page with height for width (the
	// home page's cards) at its minimum height (lead's QEMU test of build
	// w31).
	body->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
	body->SetExplicitAlignment(
		BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_USE_FULL_HEIGHT));

	fBackButton = new BButton("back", B_TRANSLATE("Back"),
		new BMessage(kMsgBack));
	fNextButton = new BAccentButton("next", B_TRANSLATE("Sign in"),
		new BMessage(kMsgNext));
	install_footer_button(fBackButton);
	install_footer_button(fNextButton);

	InstallPanelView* panel = new InstallPanelView();
	BLayoutBuilder::Group<>(panel)
		.Add(fHeader)
		.AddGroup(B_VERTICAL, 0, 1.0f)
			.SetInsets(install_px(28), install_px(12), install_px(28), 0)
			.Add(body)
		.End()
		// Weight 0: on erase every button is hidden and only the glue is
		// left, which would otherwise take half the free height from the
		// body (lead's QEMU test of build w30, 8 Dec 2026).
		.AddGroup(B_HORIZONTAL, install_px(10), 0.0f)
			.GetLayout(&fButtonRow)
			.SetInsets(install_px(28), install_px(14), install_px(28),
				install_px(22))
			.Add(fBackButton)
			.AddGlue()
			.Add(fNextButton)
		.End();
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(panel);

	_FillAdministrators();
	// A USB drive plugged in or taken out (BVolumeRoster's watch, without
	// a roster that would stop it again when it goes).
	watch_node(NULL, B_WATCH_MOUNT, BMessenger(this));
	_Show(kPageSignIn);

	if (install_full_screen()) {
		BAppearanceKit::set_window_glass(this, true);
		BAppearanceKit::set_window_shadow(this,
			BAppearanceKit::B_WINDOW_SHADOW_FULL);
	}
	install_place_panel(this);
	Show();
}


RecoveryWindow::~RecoveryWindow()
{
	stop_watching(BMessenger(this));
	// The working page's glue is the layout's only while it is in it.
	for (int32 i = 0; i < 2; i++) {
		if (fWorkingLayout->IndexOfItem(fWorkingGlue[i]) < 0)
			delete fWorkingGlue[i];
	}
	if (fWorker != NULL && fWorker->Lock())
		fWorker->Quit();
	if (fCancelSemaphore >= 0)
		delete_sem(fCancelSemaphore);
}


// #pragma mark - building the pages


BView*
RecoveryWindow::_BuildSignIn()
{
	// r1, r1a, r6.
	fStartedNote = new BNote(B_TRANSLATE("R5 Operating System didn't start "
		"twice in a row, so recovery started instead. Nothing has been "
		"changed yet."));
	if (!recovery_started_by_itself())
		fStartedNote->Hide();

	fVolumeNote = new BNote(B_TRANSLATE("R5 Operating System was not found "
		"on this computer's disk. You can still erase the disk and install "
		"R5 again."));
	fVolumeNote->SetKind(BAppearanceKit::B_NOTE_ERROR);
	fVolumeNote->Hide();

	BIconView* lock = new BIconView("lock");
	BBitmap* lockIcon = r5_icon_bitmap(R5_ICON_LOCKED, install_px(96));
	lock->SetIcon(lockIcon);
	delete lockIcon;

	// The form of the mockup (r1): a label column of 110 pixels, regular
	// text, and fields of 300 by 30 (".form", grid 110px 300px, gap 14),
	// beside the lock (gap 26, 20 in from the left), centred on it.
	fAdminField = new BMenuField("administrator", NULL,
		new BPopUpMenu(B_TRANSLATE("Administrator")));
	fPassword = new BPasswordControl("password", NULL);
	fPassword->SetShowsRevealButton(false);
	fPassword->SetModificationMessage(new BMessage(kMsgPasswordChanged));
	fSignInHint = small_text("signInHint", "");
	fSignInHint->SetFixedColor(make_color(0xdc, 0x26, 0x26));

	BTextField compact("compact", NULL);
	compact.SetCompact(true);
	BSize field(install_px(300), compact.MinSize().height);
	fAdminField->SetExplicitSize(field);
	fPassword->SetExplicitSize(field);
	// The view's height alone leaves the menu's box at the menu's own
	// height; libr5ui makes the box as tall as the password field's (#5321).
	float frameTop, frameBottom;
	fPassword->GetFrameInsets(NULL, &frameTop, NULL, &frameBottom);
	r5_menu_field_set_frame_height(fAdminField,
		field.height - frameTop - frameBottom);

	InstallLabel* adminLabel = new InstallLabel(NULL,
		B_TRANSLATE("Administrator"), 13, false, 219);
	InstallLabel* passwordLabel = new InstallLabel(NULL,
		B_TRANSLATE("Password"), 13, false, 219);
	BSize label(install_px(110), B_SIZE_UNSET);
	InstallLabel* labels[] = { adminLabel, passwordLabel };
	for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); i++) {
		labels[i]->SetAlignment(B_ALIGN_RIGHT);
		labels[i]->SetExplicitMinSize(label);
		labels[i]->SetExplicitMaxSize(label);
	}

	fForgotLink = new InstallLink("forgot",
		B_TRANSLATE("Forgot your password? Erase everything and install R5 "
			"again\xe2\x80\xa6"), new BMessage(kMsgForgot), 12.5f);

	BGridView* form = new BGridView(install_px(14), install_px(12));
	BGridLayout* grid = form->GridLayout();
	grid->AddView(adminLabel, 0, 0);
	grid->AddView(fAdminField, 1, 0);
	grid->AddView(passwordLabel, 0, 1);
	grid->AddView(fPassword, 1, 1);
	grid->AddView(fSignInHint, 1, 2);
	grid->SetColumnWeight(0, 0.0f);
	grid->SetColumnWeight(1, 0.0f);

	BView* view = new BView("signIn", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(6))
		.Add(fStartedNote, 0.0f)
		.Add(fVolumeNote, 0.0f)
		.AddGroup(B_HORIZONTAL, install_px(26), 0.0f)
			.SetInsets(install_px(20), install_px(10), 0, 0)
			.Add(lock, 0.0f)
			.Add(form, 0.0f)
			.AddGlue()
		.End()
		.AddGlue()
		.Add(small_paragraph("why", B_TRANSLATE("Recovery can change the "
			"system and read everyone's files, so only an administrator can "
			"use it.")), 0.0f)
		.AddGroup(B_HORIZONTAL, 0, 0.0f)
			.Add(fForgotLink)
			.AddGlue()
		.End();
	return view;
}


BView*
RecoveryWindow::_BuildHome()
{
	// r2: three cards in a row with real Haiku icons (owner, 8 Dec 2026).
	float side = install_px(80);
	fRollBackCard = home_card("rollBack", B_TRANSLATE("Roll back updates"),
		B_TRANSLATE("Undo the last system updates"),
		// The Clock is one of Haiku's demos (SYSTEM_DEMOS), not an app.
		r5_file_icon_bitmap("/boot/system/demos/Clock", side),
		kActionRollBack);
	fRestoreCard = home_card("restore",
		B_TRANSLATE("Restore\nR5 Operating System"),
		B_TRANSLATE("Go back to the last version of R5 that worked"),
		r5_file_icon_bitmap("/boot/system/apps/SoftwareUpdater", side),
		kActionRestore);
	fCopyCard = home_card("copy", B_TRANSLATE("Copy files"),
		B_TRANSLATE("Back up your files to an external drive"),
		app_vector_icon("Home", side), kActionCopy);

	fSignedInLabel = small_text("signedIn", "");

	BView* view = new BView("home", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(14))
		.AddGroup(B_HORIZONTAL, install_px(14), 0.0f)
			.SetInsets(0, install_px(6), 0, 0)
			.Add(fRollBackCard, 1.0f)
			.Add(fRestoreCard, 1.0f)
			.Add(fCopyCard, 1.0f)
		.End()
		.AddGlue()
		.Add(fSignedInLabel, 0.0f);
	return view;
}


BView*
RecoveryWindow::_BuildRollBack()
{
	// r3: one card per earlier state of the R5 volume.
	fStateCards = new BView("states", 0);
	BLayoutBuilder::Group<>(fStateCards, B_VERTICAL, install_px(10));
	// A new install has no earlier state yet (audit A15).
	fNoStatesLabel = new InstallText("noStates",
		B_TRANSLATE("There is nothing to roll back yet. R5 keeps the earlier "
			"state each time it updates."), 12.5f, false, 219);
	fNoStatesLabel->Hide();

	BView* view = new BView("rollBackPage", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(14))
		.Add(fStateCards, 0.0f)
		.Add(fNoStatesLabel, 0.0f)
		.AddGlue()
		.Add(small_paragraph("rollBackNote", B_TRANSLATE("R5 starts in the "
			"chosen state. Your files, and the programs you installed "
			"yourself, stay as they are.")), 0.0f);
	return view;
}


BView*
RecoveryWindow::_BuildRestore()
{
	// r4: the build recovery holds; with internet and a newer signed
	// build, a second card offers that one.
	fOwnBuildCard = new BChoiceCard("ownBuild",
		B_TRANSLATE("Last known good configuration"),
		recovery_own_version().String(), new BMessage(kMsgStateChosen));
	fOwnBuildCard->SetShowsMarker(true);
	fOwnBuildCard->SetValue(B_CONTROL_ON);

	fNewestCard = new BChoiceCard("newest",
		B_TRANSLATE("Recover with the latest version"), "",
		new BMessage(kMsgStateChosen));
	fNewestCard->SetShowsMarker(true);
	fNewestCard->Hide();

	BAppearanceKit::BCard* what = install_card("what", 16, 12);
	BGridView* list = new BGridView(install_px(16), install_px(6));
	list->GridLayout()->AddView(small_text(NULL, B_TRANSLATE("Replaced")),
		0, 0);
	list->GridLayout()->AddView(new InstallLabel(NULL,
		B_TRANSLATE("System files"), 12.5f, false, 219), 1, 0);
	list->GridLayout()->AddView(small_text(NULL, B_TRANSLATE("Kept")), 0, 1);
	list->GridLayout()->AddView(new InstallLabel(NULL,
		B_TRANSLATE("Your files and settings"), 12.5f, false, 219), 1, 1);
	what->GetLayout()->AddView(list);
	list->AdoptParentColors();

	BView* view = new BView("restorePage", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(10))
		.Add(fOwnBuildCard, 0.0f)
		.Add(fNewestCard, 0.0f)
		.Add(what, 0.0f)
		.AddGlue();
	return view;
}


BView*
RecoveryWindow::_BuildCopy()
{
	// r5: only to a USB drive or an external disk.
	fTargetGrid = new BGridView(install_px(12), install_px(12));
	fNoTargetLabel = new InstallText("noTarget",
		B_TRANSLATE("Connect a USB drive or an external disk."), 12.5f,
		false, 219);
	fHomeList = new BView("homes", 0);
	BLayoutBuilder::Group<>(fHomeList, B_VERTICAL, install_px(6));

	BAppearanceKit::BCard* homes = install_card("homesCard", 16, 12);
	homes->GetLayout()->AddView(fHomeList);
	fHomeList->AdoptParentColors();

	BString folder;
	folder.SetToFormat(B_TRANSLATE("The files are copied into a folder "
		"\"R5 files %s\" on the USB disk. Nothing on "
		"this computer changes."), day_text(time(NULL)).String());
	fCopyNote = small_paragraph("copyNote", folder.String());

	BView* view = new BView("copyPage", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(8))
		.Add(small_text(NULL, B_TRANSLATE("Copy to")), 0.0f)
		.Add(fTargetGrid, 0.0f)
		.Add(fNoTargetLabel, 0.0f)
		.AddStrut(install_px(6))
		.Add(small_text(NULL, B_TRANSLATE("Whose files")), 0.0f)
		.Add(homes, 0.0f)
		.AddGlue()
		.Add(fCopyNote, 0.0f);
	return view;
}


BView*
RecoveryWindow::_BuildWorking()
{
	// Erase follows the installer's screen (n5r, InstallWindow::
	// _BuildInstalling()): the pulsing pebble in the middle, the step and
	// the time left above the bar, the bar at the bottom, no title (lead's
	// review, 8 Dec 2026). The other actions keep their title with the
	// bar in the middle; _Show() picks the parts.
	fWorkingTitle = new InstallLabel("workingTitle", "", 15, true, 219);
	fPulse = new InstallPulse();
	fProgress = new InstallProgress("progress");
	fProgress->SetBarHeight(install_px(10));
	fProgress->SetMaxValue(1000);
	fWorkingGlue[0] = BSpaceLayoutItem::CreateGlue();
	fWorkingGlue[1] = BSpaceLayoutItem::CreateGlue();

	BView* view = new BView("working", 0);
	fWorkingLayout = new BGroupLayout(B_VERTICAL, install_px(12));
	view->SetLayout(fWorkingLayout);
	fWorkingLayout->AddItem(fWorkingGlue[0]);
	fWorkingLayout->AddView(fPulse, 1.0f);
	fWorkingLayout->AddView(fWorkingTitle, 0.0f);
	fWorkingLayout->AddView(fProgress, 0.0f);
	fWorkingLayout->AddItem(fWorkingGlue[1]);
	return view;
}


BView*
RecoveryWindow::_BuildDone()
{
	// As the installer's done screen (n6, InstallWindow::_BuildDone()): a
	// card with Haiku's information icon (owner, 7 Dec 2026), a title and
	// one line; a failure shows Haiku's error icon (INSTALLER.md, section
	// 13). The header above says what happened.
	fDoneIcon = new BIconView("doneIcon");
	// Wrapped (InstallText): a long sentence, such as where the copied
	// files are, stays inside the card, with the same margin on both sides.
	fDoneTitle = new InstallText("doneTitle", "", 15, true, 255);
	fDoneText = new InstallText("doneText", "", 12.5f, false, 196);

	BAppearanceKit::BCard* card = install_card("doneCard", 18, 18);
	BGroupLayout* cardLayout = dynamic_cast<BGroupLayout*>(card->GetLayout());
	if (cardLayout != NULL) {
		cardLayout->SetOrientation(B_HORIZONTAL);
		cardLayout->SetSpacing(install_px(16));
	}
	BLayoutBuilder::Group<>(cardLayout)
		.Add(fDoneIcon)
		.AddGroup(B_VERTICAL, install_px(3))
			.Add(fDoneTitle)
			.Add(fDoneText)
		.End();

	BView* view = new BView("done", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		.Add(card)
		.AddGlue();
	return view;
}


// #pragma mark - filling the pages


void
RecoveryWindow::_FillAdministrators()
{
	BMenu* menu = fAdminField->Menu();
	while (BMenuItem* item = menu->RemoveItem((int32)0))
		delete item;

	if (fVolume.InitCheck() != B_OK) {
		// Erase is offered only when it has R5's partition to format;
		// otherwise the note says where R5 is installed again from
		// (audit A10).
		if (fVolume.EraseTarget() < 0) {
			fVolumeNote->SetText(B_TRANSLATE("R5 Operating System was not "
				"found on this computer's disk. To install it again, start "
				"the computer from the R5 installation USB disk."));
			fForgotLink->SetEnabled(false);
		}
		fVolumeNote->Show();
		fAdminField->SetEnabled(false);
		fPassword->SetEnabled(false);
		return;
	}

	BStringList logins;
	BStringList realNames;
	r5_admin_volume_administrators(fVolume.Path(), logins, realNames);
	for (int32 i = 0; i < logins.CountStrings(); i++) {
		BString label;
		BString realName = realNames.StringAt(i);
		if (realName.IsEmpty() || realName == logins.StringAt(i))
			label = logins.StringAt(i);
		else {
			label.SetToFormat("%s (%s)", realName.String(),
				logins.StringAt(i).String());
		}
		BMessage* message = new BMessage('rvAm');
		message->AddString("login", logins.StringAt(i));
		message->AddString("name",
			realName.IsEmpty() ? logins.StringAt(i) : realName);
		BMenuItem* item = new BMenuItem(label.String(), message);
		menu->AddItem(item);
		if (i == 0)
			item->SetMarked(true);
	}
	if (logins.IsEmpty()) {
		fAdminField->SetEnabled(false);
		fPassword->SetEnabled(false);
	}
}


void
RecoveryWindow::_FillStates()
{
	remove_children(fStateCards);
	fStates.MakeEmpty();
	recovery_package_states(fVolume.Path(), fStates);
	for (int32 i = 0; i < fStates.CountItems(); i++) {
		PackageState* state = fStates.ItemAt(i);
		BMessage* message = new BMessage(kMsgStateChosen);
		message->AddInt32("index", i);
		BChoiceCard* card = new BChoiceCard(NULL, state->title.String(),
			state->summary.String(), message);
		card->SetShowsMarker(true);
		fStateCards->GetLayout()->AddView(card);
		if (i == 0)
			card->SetValue(B_CONTROL_ON);
	}
	bool empty = fStates.IsEmpty();
	if (empty && fNoStatesLabel->IsHidden(fNoStatesLabel))
		fNoStatesLabel->Show();
	else if (!empty && !fNoStatesLabel->IsHidden(fNoStatesLabel))
		fNoStatesLabel->Hide();
}


void
RecoveryWindow::_FillTargets()
{
	BString chosen;
	if (BChoiceCard* card = _ChosenCard(fTargetGrid))
		chosen = card->Message()->GetString("path", "");

	remove_children(fTargetGrid);
	fTargets.MakeEmpty();
	external_copy_targets(fTargets);

	// One drive: its card uses the full width; two or more: two per row
	// (owner, 8 Dec 2026).
	int32 count = fTargets.CountItems();
	for (int32 i = 0; i < count; i++) {
		CopyTarget* target = fTargets.ItemAt(i);
		BString title;
		title.SetToFormat(B_TRANSLATE("USB disk \xe2\x80\x9c%s\xe2\x80\x9d"),
			target->name.String());
		BString summary;
		summary.SetToFormat(B_TRANSLATE("%s \xc2\xb7 %s free"),
			size_text(target->capacity).String(),
			size_text(target->free).String());
		BMessage* message = new BMessage(kMsgTargetChosen);
		message->AddString("path", target->path);
		BChoiceCard* card = new BChoiceCard(NULL, title.String(),
			summary.String(), message);
		// As high as the other card of its row.
		card->SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH,
			B_ALIGN_USE_FULL_HEIGHT));
		// The volume's own icon, as Tracker draws it (BVolume::GetIcon()):
		// the driver names it, the USB disk icon for usb_disk. The folder
		// icon of the mount point was Haiku's generic disk.
		int32 side = (int32)install_px(40);
		BBitmap* icon = new(std::nothrow) BBitmap(
			BRect(0, 0, side - 1, side - 1), B_RGBA32);
		BVolume volume(dev_for_path(target->path.String()));
		if (icon != NULL && icon->InitCheck() == B_OK
			&& volume.InitCheck() == B_OK
			&& volume.GetIcon(icon, (icon_size)side) == B_OK) {
			card->SetIcon(icon);
		} else {
			delete icon;
			icon = r5_file_icon_bitmap(target->path.String(), side);
			if (icon != NULL)
				card->SetIcon(icon);
		}
		delete icon;
		if (target->capacity > 0) {
			card->SetUsage(0,
				1.0f - (float)target->free / target->capacity);
		}
		if (count == 1)
			fTargetGrid->GridLayout()->AddView(card, 0, 0, 2);
		else
			fTargetGrid->GridLayout()->AddView(card, i % 2, i / 2);
		if (count == 1 || target->path == chosen)
			card->SetValue(B_CONTROL_ON);
	}
	fTargetGrid->GridLayout()->SetColumnWeight(0, 1.0f);
	fTargetGrid->GridLayout()->SetColumnWeight(1, 1.0f);

	if (count == 0 && fNoTargetLabel->IsHidden(fNoTargetLabel))
		fNoTargetLabel->Show();
	else if (count > 0 && !fNoTargetLabel->IsHidden(fNoTargetLabel))
		fNoTargetLabel->Hide();
	_UpdateCopyButton();
}


void
RecoveryWindow::_FillHomes()
{
	remove_children(fHomeList);
	fHomes.MakeEmpty();
	recovery_home_owners(fVolume.Path(), fHomes);

	SizeJob* job = new(std::nothrow) SizeJob;
	for (int32 i = 0; i < fHomes.CountItems(); i++) {
		HomeOwner* owner = fHomes.ItemAt(i);
		BMessage* message = new BMessage(kMsgHomeTicked);
		message->AddInt32("index", i);
		BCheckBox* box = new BCheckBox(NULL, owner->realName.String(),
			message);
		box->SetValue(B_CONTROL_ON);
		fHomeList->GetLayout()->AddView(box);
		box->AdoptParentColors();
		if (job != NULL) {
			job->homes.Add(owner->home);
			job->skipUsers.AddItem(_IsAdministratorHome(owner) ? (void*)1
				: NULL);
		}
	}
	if (job != NULL) {
		job->target = BMessenger(this);
		thread_id thread = spawn_thread(size_thread, "home sizes",
			B_LOW_PRIORITY, job);
		if (thread < 0)
			delete job;
		else if (resume_thread(thread) != B_OK) {
			// Never ran: the job is still ours (audit A16).
			kill_thread(thread);
			delete job;
		}
	}
	_UpdateCopyButton();
}


void
RecoveryWindow::_HomeSize(const BMessage* message)
{
	int32 index = message->GetInt32("index", -1);
	HomeOwner* owner = fHomes.ItemAt(index);
	BCheckBox* box = dynamic_cast<BCheckBox*>(fHomeList->ChildAt(index));
	if (owner == NULL || box == NULL)
		return;
	owner->size = message->GetInt64("size", -1);
	BString label;
	label.SetToFormat("%s \xc2\xb7 %s", owner->realName.String(),
		size_text(owner->size).String());
	box->SetLabel(label.String());
}


/*!	The administrator's home, /boot/home, holds the other people's homes
	in "users" (docs/MULTIUSER.md): its copy always leaves "users" out, also
	when nobody else is in passwd any more (audit A14). Each person is
	copied from their own home.
*/
bool
RecoveryWindow::_IsAdministratorHome(const HomeOwner* owner) const
{
	BString adminHome(fVolume.Path());
	adminHome << "/home";
	return owner != NULL && owner->home == adminHome;
}


void
RecoveryWindow::_UpdateCopyButton()
{
	if (fPage != kPageCopy)
		return;
	bool ticked = false;
	for (int32 i = 0; BView* child = fHomeList->ChildAt(i); i++) {
		BCheckBox* box = dynamic_cast<BCheckBox*>(child);
		if (box != NULL && box->Value() == B_CONTROL_ON)
			ticked = true;
	}
	fNextButton->SetEnabled(ticked && _ChosenCard(fTargetGrid) != NULL);
}


BChoiceCard*
RecoveryWindow::_ChosenCard(BView* parent) const
{
	for (int32 i = 0; BView* child = parent->ChildAt(i); i++) {
		BChoiceCard* card = dynamic_cast<BChoiceCard*>(child);
		if (card != NULL && card->Value() == B_CONTROL_ON
			&& !card->IsHidden(parent)) {
			return card;
		}
	}
	return NULL;
}


// #pragma mark - pages


void
RecoveryWindow::_Show(int32 page)
{
	fPage = page;
	fPages->SetVisibleItem(page);

	bool back = page == kPageRollBack || page == kPageRestore
		|| page == kPageCopy;
	bool next = page != kPageWorking;
	if (fBackButton->IsHidden(fBackButton) == back)
		back ? fBackButton->Show() : fBackButton->Hide();
	if (fNextButton->IsHidden(fNextButton) == next)
		next ? fNextButton->Show() : fNextButton->Hide();
	fNextButton->SetEnabled(true);
	// Sign in, Next, Roll back and the others are the default button, as
	// in the installer, so Enter in the password field signs in (lead's
	// review, 8 Dec 2026). None while working.
	if (next)
		fNextButton->MakeDefault(true);
	else if (fNextButton->IsDefault())
		fNextButton->MakeDefault(false);

	// The working page: erase as the installer's n5r, the others with
	// their title (_BuildWorking()). fAction is set before _Show().
	bool pulse = page == kPageWorking && fAction == kActionErase;
	if (fPulse->IsHidden(fPulse) == pulse)
		pulse ? fPulse->Show() : fPulse->Hide();
	if (fWorkingTitle->IsHidden(fWorkingTitle) != pulse)
		pulse ? fWorkingTitle->Hide() : fWorkingTitle->Show();
	// The glue is taken out of the layout, not hidden: SetVisible() on a
	// BSpaceLayoutItem does not invalidate the layout, so in build w29 the
	// glue kept its share and the pebble and the bar sat together in the
	// middle (lead's review, 8 Dec 2026). Without it the pebble takes the
	// free height and the bar is at the bottom.
	if (pulse) {
		for (int32 i = 0; i < 2; i++) {
			if (fWorkingLayout->IndexOfItem(fWorkingGlue[i]) >= 0)
				fWorkingLayout->RemoveItem(fWorkingGlue[i]);
		}
	} else {
		if (fWorkingLayout->IndexOfItem(fWorkingGlue[0]) < 0)
			fWorkingLayout->AddItem(0, fWorkingGlue[0]);
		if (fWorkingLayout->IndexOfItem(fWorkingGlue[1]) < 0) {
			fWorkingLayout->AddItem(fWorkingLayout->CountItems(),
				fWorkingGlue[1]);
		}
	}
	// Erase has no buttons: the bar ends where the bottom of the button
	// row is on the other pages (n5r, with Stop under the bar; Recovery
	// has no Stop).
	if (pulse) {
		fButtonRow->SetInsets(install_px(28), 0, install_px(28), 0);
		fWorkingLayout->SetInsets(0, 0, 0, install_px(22));
	} else {
		fButtonRow->SetInsets(install_px(28), install_px(14), install_px(28),
			install_px(22));
		fWorkingLayout->SetInsets(0, 0, 0, 0);
	}
	fPulse->SetRunning(pulse);

	switch (page) {
		case kPageSignIn:
			fHeader->SetTitle(B_TRANSLATE("Sign in as an administrator"));
			fNextButton->SetLabel(B_TRANSLATE("Sign in"));
			fNextButton->SetEnabled(fVolume.InitCheck() == B_OK
				&& fAdminField->Menu()->FindMarked() != NULL);
			fPassword->MakeFocus(true);
			break;
		case kPageHome:
			fHeader->SetTitle(B_TRANSLATE("What do you want to do?"));
			fNextButton->SetLabel(B_TRANSLATE("Next"));
			fNextButton->SetEnabled(_ChosenCard(fRollBackCard->Parent())
				!= NULL);
			break;
		case kPageRollBack:
			fHeader->SetTitle(B_TRANSLATE("Roll back updates"));
			fNextButton->SetLabel(B_TRANSLATE("Roll back"));
			fNextButton->SetEnabled(_ChosenCard(fStateCards) != NULL);
			break;
		case kPageRestore:
		{
			fHeader->SetTitle(B_TRANSLATE("Restore R5 Operating System"));
			fNextButton->SetLabel(B_TRANSLATE("Restore"));
			BString newest;
			if (recovery_newest_build(newest) == B_OK) {
				fNewestCard->SetSummary(newest.String());
				if (fNewestCard->IsHidden(fNewestCard))
					fNewestCard->Show();
			}
			break;
		}
		case kPageCopy:
			fHeader->SetTitle(B_TRANSLATE("Copy files"));
			fNextButton->SetLabel(B_TRANSLATE("Copy"));
			_UpdateCopyButton();
			break;
		case kPageDone:
			// As the installer's done screen (n6): only "Restart now" when
			// the change works after a restart.
			fNextButton->SetLabel(fDoneRestarts ? B_TRANSLATE("Restart now")
				: B_TRANSLATE("Back to recovery"));
			break;
	}
	InvalidateLayout(true);
}


void
RecoveryWindow::_Next()
{
	switch (fPage) {
		case kPageSignIn:
			_SignIn();
			break;
		case kPageHome:
		{
			BChoiceCard* card = _ChosenCard(fRollBackCard->Parent());
			if (card == fRollBackCard) {
				_FillStates();
				_Show(kPageRollBack);
			} else if (card == fRestoreCard)
				_Show(kPageRestore);
			else if (card == fCopyCard) {
				_FillTargets();
				_FillHomes();
				_Show(kPageCopy);
			}
			break;
		}
		case kPageRollBack:
			_RollBack();
			break;
		case kPageRestore:
			_Restore();
			break;
		case kPageCopy:
			_Copy();
			break;
		case kPageDone:
			if (fDoneRestarts)
				_Restart();
			else {
				// Only an administrator who signed in gets the actions;
				// an Erase that failed from the sign in goes back there.
				_Show(fSignedIn ? kPageHome : kPageSignIn);
			}
			break;
	}
}


void
RecoveryWindow::_Back()
{
	if (fPage == kPageRollBack || fPage == kPageRestore
		|| fPage == kPageCopy) {
		_Show(kPageHome);
	}
}


// #pragma mark - sign in


void
RecoveryWindow::_SignIn()
{
	BMenuItem* item = fAdminField->Menu()->FindMarked();
	if (item == NULL || fVolume.InitCheck() != B_OK || fBusy)
		return;

	SignInJob* job = new(std::nothrow) SignInJob;
	if (job == NULL)
		return;
	job->root = fVolume.Path();
	job->login = item->Message()->GetString("login", "");
	job->password = fPassword->Text();
	job->target = BMessenger(this);
	fSignedInName = item->Message()->GetString("name", "");

	thread_id thread = spawn_thread(sign_in_thread, "recovery sign in",
		B_NORMAL_PRIORITY, job);
	if (thread < 0) {
		delete job;
		return;
	}
	if (resume_thread(thread) != B_OK) {
		// The thread never ran: the job and its password are still ours,
		// and Sign in stays usable (audit A8).
		kill_thread(thread);
		delete job;
		return;
	}
	fBusy = true;
	fNextButton->SetEnabled(false);
	fSignInHint->SetText("");
}


void
RecoveryWindow::_SignedIn(const BMessage* message)
{
	fBusy = false;
	fPassword->SetText("");
	if (!message->GetBool("ok", false)) {
		fPassword->SetInvalid(true);
		fSignInHint->SetText(B_TRANSLATE("The password is not right. Try "
			"again."));
		fNextButton->SetEnabled(true);
		fPassword->MakeFocus(true);
		return;
	}

	fSignedIn = true;
	syslog(LOG_NOTICE, "Recovery: %s signed in\n",
		message->GetString("login", ""));

	// Terminal and DriveSetup in the pill work from now on.
	BMessage signedIn(R5_RECOVERY_SIGNED_IN);
	signedIn.AddBool("signed in", true);
	BMessenger(kDeskbarSignature).SendMessage(&signedIn);

	BString text;
	text.SetToFormat(B_TRANSLATE("Signed in as %s, administrator."),
		fSignedInName.String());
	fSignedInLabel->SetText(text.String());

	fRollBackCard->SetValue(B_CONTROL_ON);
	_Show(kPageHome);
}


void
RecoveryWindow::_AskToErase()
{
	// r6: erasing works without a password, as erasing a Mac does; the
	// red button works only when the line is ticked, Cancel is the
	// default. Only R5's own partition is formatted, so with another
	// system on the disk the question says that it stays.
	BString text(B_TRANSLATE("All accounts and all files on this computer, "
		"such as documents and photos, will be deleted. R5 starts "
		"afterwards as on the first day. This cannot be undone."));
	BString consent(B_TRANSLATE("I understand that all files on this "
		"computer will be erased."));
	if (fVolume.HasOtherSystems()) {
		text = B_TRANSLATE("All accounts and all files in R5, such as "
			"documents and photos, will be deleted. Windows and other "
			"systems on this computer stay as they are. This cannot be "
			"undone.");
		consent = B_TRANSLATE("I understand that all files in R5 will be "
			"erased.");
	}
	EraseAlert* alert = new EraseAlert(this,
		B_TRANSLATE("Erase everything and install R5 again?"),
		text.String(), consent.String(),
		B_TRANSLATE("Erase and install"), BMessenger(this),
		new BMessage(kMsgEraseConfirmed));
	alert->Show();
}


// #pragma mark - the actions


void
RecoveryWindow::_RollBack()
{
	BChoiceCard* card = _ChosenCard(fStateCards);
	if (card == NULL)
		return;
	PackageState* state = fStates.ItemAt(
		card->Message()->GetInt32("index", -1));
	if (state == NULL)
		return;

	ActionJob* job = new(std::nothrow) ActionJob;
	if (job == NULL)
		return;
	job->action = kActionRollBack;
	job->partition = fVolume.PartitionID();
	job->state = state->folder;
	job->target = BMessenger(this);
	fAction = kActionRollBack;

	thread_id thread = spawn_thread(action_thread, "recovery roll back",
		B_NORMAL_PRIORITY, job);
	if (thread < 0) {
		delete job;
		_Failed(thread);
		return;
	}
	fWorkingTitle->SetText(B_TRANSLATE("Rolling back updates\xe2\x80\xa6"));
	fProgress->Hide();
	_Show(kPageWorking);
	resume_thread(thread);
}


void
RecoveryWindow::_Restore()
{
	ActionJob* job = new(std::nothrow) ActionJob;
	if (job == NULL)
		return;
	job->action = kActionRestore;
	job->partition = fVolume.PartitionID();
	// An empty state is recovery's own build; "newest" the newest one.
	if (fNewestCard->Value() == B_CONTROL_ON
		&& !fNewestCard->IsHidden(fNewestCard)) {
		job->state = "newest";
	}
	job->target = BMessenger(this);
	fAction = kActionRestore;

	thread_id thread = spawn_thread(action_thread, "recovery restore",
		B_NORMAL_PRIORITY, job);
	if (thread < 0) {
		delete job;
		_Failed(thread);
		return;
	}
	fWorkingTitle->SetText(B_TRANSLATE("Restoring R5 Operating "
		"System\xe2\x80\xa6"));
	if (fProgress->IsHidden(fProgress))
		fProgress->Show();
	fProgress->SetTo(0, "", "");
	_Show(kPageWorking);
	resume_thread(thread);
}


void
RecoveryWindow::_Copy()
{
	BChoiceCard* target = _ChosenCard(fTargetGrid);
	if (target == NULL)
		return;

	HomeToCopyList* homes = new(std::nothrow) HomeToCopyList(4);
	if (homes == NULL)
		return;
	for (int32 i = 0; i < fHomes.CountItems(); i++) {
		BCheckBox* box = dynamic_cast<BCheckBox*>(fHomeList->ChildAt(i));
		if (box == NULL || box->Value() != B_CONTROL_ON)
			continue;
		HomeOwner* owner = fHomes.ItemAt(i);
		HomeToCopy* home = new(std::nothrow) HomeToCopy;
		if (home == NULL)
			continue;
		home->name = owner->realName.IsEmpty() ? owner->login
			: owner->realName;
		home->home = owner->home;
		home->skipUsers = _IsAdministratorHome(owner);
		homes->AddItem(home);
	}

	fAction = kActionCopy;
	status_t status = recovery_copy_homes(homes,
		target->Message()->GetString("path", ""), BMessenger(this));
	if (status != B_OK) {
		_Failed(status);
		return;
	}
	fWorkingTitle->SetText(B_TRANSLATE("Copying files\xe2\x80\xa6"));
	if (fProgress->IsHidden(fProgress))
		fProgress->Show();
	fProgress->SetTo(0, "", "");
	_Show(kPageWorking);
}


void
RecoveryWindow::_Erase()
{
	if (fWorker != NULL)
		return;
	// The installer's own worker formats R5's partition and copies the
	// recovery system onto it (WorkerThread::StartR5Erase()). There is no
	// Stop: the semaphore only lets its copy go on.
	fCancelSemaphore = create_sem(1, "recovery erase");
	if (fCancelSemaphore < 0) {
		_Failed(fCancelSemaphore);
		return;
	}
	fWorker = new(std::nothrow) WorkerThread(BMessenger(this));
	if (fWorker == NULL) {
		// The semaphore goes too, so a next try starts clean (audit A16).
		delete_sem(fCancelSemaphore);
		fCancelSemaphore = -1;
		_Failed(B_NO_MEMORY);
		return;
	}
	fWorker->SetLock(fCancelSemaphore);
	fAction = kActionErase;
	fWorker->StartR5Erase(fVolume.EraseTarget());

	fHeader->SetTitle(B_TRANSLATE("Erase everything and install R5 again"));
	if (fProgress->IsHidden(fProgress))
		fProgress->Show();
	fProgress->SetTo(0, "", "");
	_Show(kPageWorking);
}


void
RecoveryWindow::_Progress(const BMessage* message)
{
	off_t total;
	if (message->FindInt64("bytes total", &total) != B_OK) {
		// The worker names a step ("Preparing disk", "Installing
		// bootloader"); the bar stays where it is.
		const char* status;
		if (message->FindString("status", &status) == B_OK)
			fProgress->SetTo(fProgress->CurrentValue(), status, "");
		return;
	}
	off_t done = message->GetInt64("bytes done", 0);
	if (total <= 0)
		return;
	if (done > total)
		done = total;
	BString left;
	BString right;
	if (fAction == kActionErase) {
		// The step's name and the time left, as the installer shows them
		// (n5r).
		left = B_TRANSLATE("Installing operating system");
		right = install_time_left(done, total,
			message->GetInt64("elapsed", 0), message->GetInt32("part", 0),
			message->GetInt32("parts", 1));
	} else {
		left.SetToFormat(B_TRANSLATE("%s of %s copied"),
			size_text(done).String(), size_text(total).String());
	}
	fProgress->SetTo((float)(1000.0 * done / total), left.String(),
		right.String());
}


void
RecoveryWindow::_Finished(const char* title, const char* cardTitle,
	const char* text, bool restart, bool failed)
{
	fHeader->SetTitle(title);
	BBitmap* icon = install_system_icon(
		failed ? "dialog-error" : "dialog-information", install_px(44));
	fDoneIcon->SetIcon(icon);
	delete icon;
	fDoneTitle->SetLabelText(cardTitle);
	fDoneText->SetLabelText(text);
	fDoneRestarts = restart;
	_Show(kPageDone);
	fNextButton->MakeDefault(true);
}


/*!	True when _Failed() says "Nothing has been changed." for \a status:
	any error without a text of its own.
*/
bool
RecoveryWindow::_FailureChangedNothing(status_t status) const
{
	switch (status) {
		case B_DEVICE_FULL:
		case B_READ_ONLY_DEVICE:
		case B_DEV_NO_MEDIA:
		case B_DEV_NOT_READY:
			return false;
		default:
			return true;
	}
}


void
RecoveryWindow::_Failed(status_t status)
{
	// "Cannot do this yet" only for the actions that wait for the R5
	// updater (RecoveryActions.h); a copy that a drive does not support is
	// an ordinary failure.
	if (status == B_NOT_SUPPORTED && (fAction == kActionRollBack
			|| fAction == kActionRestore)) {
		_Finished(B_TRANSLATE("That did not work"),
			B_TRANSLATE("This version of recovery cannot do this yet"),
			B_TRANSLATE("Nothing has been changed."), false, true);
		return;
	}
	// The error only when it says something a person understands (lead,
	// 8 Dec 2026); a strerror() text otherwise goes to the syslog only.
	const char* text;
	switch (status) {
		case B_DEVICE_FULL:
			text = B_TRANSLATE("The disk is full.");
			break;
		case B_READ_ONLY_DEVICE:
			text = B_TRANSLATE("The disk cannot be written to.");
			break;
		case B_DEV_NO_MEDIA:
		case B_DEV_NOT_READY:
			text = B_TRANSLATE("The USB disk was taken out.");
			break;
		default:
			text = B_TRANSLATE("Nothing has been changed.");
			break;
	}
	syslog(LOG_ERR, "Recovery: the action failed: %s\n", strerror(status));
	_Finished(B_TRANSLATE("That did not work"),
		B_TRANSLATE("Something went wrong"), text, false, true);
}


void
RecoveryWindow::_Restart(bool reboot)
{
	// As root straight to the kernel, as the installer's Restart: what
	// recovery wrote is synced first, and the R5 volume it mounted is
	// read-only.
	sync();
	if (geteuid() == 0)
		_kern_shutdown(reboot);
	BRoster::Private().ShutDown(reboot, false, false);
}


// #pragma mark - messages


void
RecoveryWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgNext:
			_Next();
			break;
		case B_WINDOW_EFFECTS_CHANGED:
			// Glass on or off: the pebble draws itself again, as in the
			// installer.
			PostMessage(message, fPulse);
			BWindow::MessageReceived(message);
			break;
		case kMsgBack:
			_Back();
			break;
		case R5_RECOVERY_RESTART:
			// Restart or Shut down in the pill (R5InstallerDeskbar.h); not
			// while the disk is erased, as the window's own Restart.
			if (fPage != kPageWorking)
				_Restart(message->GetBool("reboot", true));
			break;
		case kMsgForgot:
			if (fVolume.EraseTarget() >= 0)
				_AskToErase();
			break;
		case kMsgEraseConfirmed:
			_Erase();
			break;
		case kMsgPasswordChanged:
			fPassword->SetInvalid(false);
			break;
		case kMsgSignInResult:
			_SignedIn(message);
			break;
		case kMsgActionChosen:
			if (fPage == kPageHome)
				fNextButton->SetEnabled(true);
			break;
		case kMsgStateChosen:
			break;
		case kMsgTargetChosen:
		case kMsgHomeTicked:
			_UpdateCopyButton();
			break;
		case kMsgHomeSize:
			_HomeSize(message);
			break;

		case B_NODE_MONITOR:
			// A USB drive was plugged in or taken out.
			if (fPage == kPageCopy)
				_FillTargets();
			break;

		case kMsgRecoveryProgress:
		case MSG_STATUS_MESSAGE:
			_Progress(message);
			break;

		// The end of Erase, from the installer's worker.
		case MSG_INSTALL_FINISHED:
			sync();
			_Finished(B_TRANSLATE("R5 Operating System is installed"),
				B_TRANSLATE("Restart the computer"),
				B_TRANSLATE("R5 starts as on the first day."), true);
			break;
		case MSG_RESET:
		{
			status_t status = message->GetInt32("error", B_ERROR);
			if (message->GetBool("canceled", false))
				status = B_CANCELED;
			// A new worker for a next try.
			if (fWorker != NULL && fWorker->Lock())
				fWorker->Quit();
			fWorker = NULL;
			if (fCancelSemaphore >= 0)
				delete_sem(fCancelSemaphore);
			fCancelSemaphore = -1;
			_Failed(status);
			if (message->GetBool("disk changed", false)) {
				// R5's partition is already formatted: only Erase again
				// gives a working R5 (r6), so say that.
				fDoneTitle->SetLabelText(B_TRANSLATE("R5's partition was "
					"already erased"));
				fDoneText->SetLabelText(B_TRANSLATE("R5 does not start now. "
					"Restart the computer and choose \xe2\x80\x9cR5 Operating "
					"System, recovery\xe2\x80\xa6\xe2\x80\x9d to try again."));
			}
			break;
		}

		case kMsgRecoveryCopyDone:
		{
			status_t status = message->GetInt32("status", B_ERROR);
			const char* folder = BPath(message->GetString("folder", ""))
				.Leaf();
			if (status != B_OK) {
				_Failed(status);
				off_t needed;
				const char* tooLarge = message->GetString("too large", NULL);
				if (message->FindInt64("bytes needed", &needed) == B_OK) {
					BString text;
					text.SetToFormat(B_TRANSLATE("The files need %s, and "
						"this USB disk has %s free. Nothing has been "
						"copied."), size_text(needed).String(),
						size_text(message->GetInt64("bytes free", 0))
							.String());
					fDoneText->SetLabelText(text.String());
				} else if (tooLarge != NULL) {
					BString text;
					text.SetToFormat(B_TRANSLATE("\"%s\" is larger than "
						"4 GB, and this USB disk cannot hold such a file. "
						"Nothing has been copied. A disk with exFAT or the "
						"Be File System can hold it."), tooLarge);
					fDoneText->SetLabelText(text.String());
				} else if (message->GetBool("changed", false)
					&& _FailureChangedNothing(status)) {
					// Folders and part of the files are on the drive
					// already: never "Nothing has been changed" (audit A5).
					BString text;
					text.SetToFormat(B_TRANSLATE("Part of the files may "
						"already be in the folder \"%s\" on the USB disk."),
						folder != NULL ? folder : "");
					fDoneText->SetLabelText(text.String());
				}
				break;
			}
			BString text;
			text.SetToFormat(B_TRANSLATE("The files are in the folder "
				"\"%s\"."), folder != NULL ? folder : "");
			if (message->GetInt32("links skipped", 0) > 0) {
				text << ' ' << B_TRANSLATE("Links to other files were left "
					"out, because this USB disk cannot hold them.");
			}
			if (message->GetBool("zip", false)) {
				text << ' ' << B_TRANSLATE("They are packed as zip files. "
					"In R5, unpack them with Expander, so that contacts and "
					"mail come back complete.");
			}
			if (message->GetInt32("attributes left out", 0) > 0) {
				text << ' ' << B_TRANSLATE("Some extra file information was "
					"too large for a zip file and was left out.");
			}
			// Only an unmounted drive can be taken out (audit A14).
			bool unmounted = message->GetBool("unmounted", false);
			_Finished(B_TRANSLATE("Your files are copied"),
				unmounted ? B_TRANSLATE("You can take out the USB disk")
					: B_TRANSLATE("Restart before you take out the USB "
						"disk"), text.String(), false);
			break;
		}

		case kMsgActionDone:
		{
			status_t status = message->GetInt32("status", B_ERROR);
			// The action unmounted the R5 volume: read-only again, for
			// what the person does next.
			if (fVolume.FindAndMount() != B_OK) {
				syslog(LOG_WARNING, "Recovery: the R5 volume is not mounted "
					"again\n");
			}
			if (status != B_OK) {
				_Failed(status);
				break;
			}
			if (message->GetInt32("replaced", 0) == 0) {
				_Finished(B_TRANSLATE("Nothing had to be replaced"),
					B_TRANSLATE("The system files are the same already"),
					B_TRANSLATE("Nothing has been changed."), false);
				break;
			}
			switch (fAction) {
				case kActionRollBack:
					_Finished(B_TRANSLATE("Updates rolled back"),
						B_TRANSLATE("Restart the computer"),
						B_TRANSLATE("R5 starts in the chosen state."), true);
					break;
				case kActionRestore:
					_Finished(B_TRANSLATE("R5 Operating System is "
						"restored"), B_TRANSLATE("Restart the computer"),
						B_TRANSLATE("Your files, and the programs you "
						"installed yourself, are kept."), true);
					break;
			}
			break;
		}

		default:
			if (message->what == 'rvAm') {
				fPassword->MakeFocus(true);
				break;
			}
			BWindow::MessageReceived(message);
	}
}


bool
RecoveryWindow::QuitRequested()
{
	// Recovery stays until the computer restarts (Restart in the pill or
	// here), and then lets the restart go on; while it copies or installs
	// it is not left halfway.
	return fPage != kPageWorking;
}
