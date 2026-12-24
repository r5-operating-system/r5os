/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "InstallWindow.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>

#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <DiskDeviceRoster.h>
#include <DiskDevice.h>
#include <DurationFormat.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupLayout.h>
#include <Language.h>
#include <LayoutBuilder.h>
#include <List.h>
#include <LocaleRoster.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <NetworkDevice.h>
#include <NetworkInterface.h>
#include <NetworkRoster.h>
#include <Partition.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <SeparatorView.h>
#include <SpaceLayoutItem.h>
#include <StatusBar.h>
#include <StringFormat.h>
#include <StringList.h>
#include <StringView.h>

#include <AccentButton.h>
#include <ChoiceCard.h>
#include <Note.h>
#include <R5Admin.h>
#include <R5IconView.h>
#include <R5InstallerDeskbar.h>
#include <R5Security.h>
#include <R5Storage.h>
#include <WindowEffects.h>

#include <RosterPrivate.h>
#include <syscalls.h>

#include "AccountPage.h"
#include "CopyTargets.h"
#include "InstallerDefs.h"
#include "InstallLog.h"
#include "InstallViews.h"
#include "EraseAlert.h"
#include "LocationPage.h"
#include "WorkerThread.h"
#include "tracker_private.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerWindow"


using namespace BAppearanceKit;


static const char* kDriveSetupSignature = "application/x-vnd.Haiku-DriveSetup";

enum {
	kMsgHowChosen		= 'r5hc',
	kMsgDiskChosen		= 'r5dc',
	kMsgPartitionChosen	= 'r5pc',
	kMsgNext			= 'r5nx',
	kMsgBack			= 'r5bk',
	kMsgCancel			= 'r5cn',
	kMsgBackupTicked	= 'r5bt',
	kMsgChange			= 'r5ch',
	kMsgEraseConfirmed	= 'r5ec',
	kMsgStop			= 'r5st',
	kMsgSaveLog			= 'r5sl',
	kMsgRestart			= 'r5rs',
	kMsgTryAgain		= 'r5ta',
	kMsgDriveSetup		= 'r5ds',
	kMsgTryR5			= 'r5tr',
	kMsgCountdown		= 'r5cd',
	kMsgTestInstall		= 'r5ti'
};

// #pragma mark - Small helpers


static void
remove_children(BView* parent)
{
	while (BView* child = parent->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
}


// #pragma mark - InstallWindow


InstallWindow::InstallWindow(const BMessage* state)
	:
	// The panel has the yellow tab of the R5 decorator, "R5 Operating
	// System", as the welcome screen (owner, 7 Dec 2026); full screen
	// without buttons and fixed in place (install_window_flags()).
	BWindow(BRect(0, 0, install_px(800) - 1, install_px(580) - 1),
		kInstallPanelTitle, B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
		install_window_flags(B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_ASYNCHRONOUS_CONTROLS)),
	fScreen(-1),
	fDoneText(NULL),
	fDoneStartMenu(NULL),
	fDoneCommand(NULL),
	fCountdownRunner(NULL),
	fCountdown(0),
	fChosenDisk(-1),
	fChosenPartition(-1),
	fChosenOffset(-1),
	fMode(R5_INSTALL_ERASE_DISK),
	fNextToWindows(false),
	fWorker(NULL),
	fCancelSemaphore(-1),
	fInstalling(false),
	fDriveSetupRunning(false),
	fChoseOther(false),
	fDone(false),
	fDiskChanged(false)
{
	fHeader = new InstallHeader();
	fSteps = new InstallStepLine();

	BView* body = new BView("body", 0);
	fScreens = new BCardLayout();
	body->SetLayout(fScreens);
	fScreens->AddView(_BuildHow());
	fScreens->AddView(_BuildDisk());
	fScreens->AddView(_BuildPartition());
	fLocationPage = new LocationPage(this);
	fScreens->AddView(fLocationPage);
	fAccountPage = new AccountPage();
	fScreens->AddView(fAccountPage);
	fScreens->AddView(_BuildOverview());
	fScreens->AddView(_BuildInstalling());
	fScreens->AddView(_BuildFailed());
	fScreens->AddView(_BuildDone());
	fScreens->AddView(_BuildBefore());

	fBackButton = new BButton("back", B_TRANSLATE("Back"),
		new BMessage(kMsgBack));
	fSaveLogButton = new BButton("saveLog", B_TRANSLATE("Save log"),
		new BMessage(kMsgSaveLog));
	fCancelButton = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(kMsgCancel));
	fRestartButton = new BButton("restart", B_TRANSLATE("Restart"),
		new BMessage(kMsgRestart));
	fStopButton = new BButton("stop", B_TRANSLATE("Stop"),
		new BMessage(kMsgStop));
	fNextButton = new BAccentButton("next", B_TRANSLATE("Next"),
		new BMessage(kMsgNext));
	install_footer_button(fBackButton);
	install_footer_button(fSaveLogButton);
	install_footer_button(fCancelButton);
	install_footer_button(fRestartButton);
	install_footer_button(fStopButton);
	install_footer_button(fNextButton);

	// The panel: its edge and, full screen in the GPU mode, the glass.
	// It gets its views before it goes into the window, so its
	// AllAttached() sees them all.
	InstallPanelView* panel = new InstallPanelView();
	BLayoutBuilder::Group<>(panel)
		.Add(fHeader)
		.Add(fSteps)
		.AddGroup(B_VERTICAL, 0, 1.0f)
			// BCardLayout has no insets of its own.
			.SetInsets(install_px(28), install_px(4), install_px(28), 0)
			.Add(body)
		.End()
		.AddGroup(B_HORIZONTAL, install_px(10))
			.SetInsets(install_px(28), install_px(14), install_px(28),
				install_px(22))
			.Add(fBackButton)
			.Add(fSaveLogButton)
			.AddGlue()
			.Add(fCancelButton)
			.Add(fRestartButton)
			.Add(fStopButton)
			.Add(fNextButton)
		.End();
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(panel);

	fWorker = new WorkerThread(BMessenger(this));

	BDiskDeviceRoster().StartWatching(BMessenger(this),
		B_DEVICE_REQUEST_DEVICE_LIST);
	be_roster->StartWatching(BMessenger(this),
		B_REQUEST_LAUNCHED | B_REQUEST_QUIT);
	fDriveSetupRunning = be_roster->IsRunning(kDriveSetupSignature);

	fLanguage = _PreferredLanguage();
	if (state != NULL)
		_RestoreState(*state);
	else
		_Show(kScreenBefore);
	_SetDriveSetupRunning(fDriveSetupRunning);

	if (install_full_screen()) {
		BAppearanceKit::set_window_glass(this, true);
		BAppearanceKit::set_window_shadow(this,
			BAppearanceKit::B_WINDOW_SHADOW_FULL);
	}
	install_place_panel(this);
	Show();

	// Test only: see _TestInstall().
	if (state == NULL && getenv("R5_INSTALLER_TEST") != NULL)
		PostMessage(kMsgTestInstall);
}


InstallWindow::~InstallWindow()
{
	// A check that is still running finishes its disk first: what it
	// mounted is unmounted before the window goes.
	fSystemChecks.Stop();
	_SetCancelSemaphore(-1);
	delete fCountdownRunner;
	BDiskDeviceRoster().StopWatching(BMessenger(this));
	be_roster->StopWatching(BMessenger(this));
	if (fWorker != NULL && fWorker->Lock())
		fWorker->Quit();
}


// #pragma mark - Building the screens


BView*
InstallWindow::_BuildHow()
{
	// T2-T4, P1-P4. "Next to Windows" shows when another system is found;
	// it works next to Windows, in free space (_UpdateNextToCard()).
	fNextToCard = new BChoiceCard("nextTo",
		B_TRANSLATE("Install next to Windows"),
		B_TRANSLATE("Keeps Windows and its files, and makes room for R5. "
			"Choose which one to start each time the computer starts."),
		new BMessage(kMsgHowChosen));
	fNextToCard->SetTag(B_TRANSLATE("Not available yet"));
	fNextToCard->SetShowsMarker(true);
	fNextToCard->SetEnabled(false);
	fNextToCard->Hide();

	fEraseCard = new BChoiceCard("erase",
		B_TRANSLATE("Erase disk and install R5"),
		B_TRANSLATE("Deletes all files on the selected disk, such as "
			"documents, photos and other operating systems."),
		new BMessage(kMsgHowChosen));
	fEraseCard->SetShowsMarker(true);

	fMyselfCard = new BChoiceCard("myself",
		B_TRANSLATE("Choose a partition myself (advanced)"),
		B_TRANSLATE("Choose an existing partition, or create or resize "
			"partitions yourself in DriveSetup."),
		new BMessage(kMsgHowChosen));
	fMyselfCard->SetShowsMarker(true);

	BView* view = new BView("how", 0);
	// Weight 0: the cards keep their own height, one under the other, and
	// the glue takes the rest. A group layout hands out all of its height
	// by weight (SimpleLayouter), and a choice card may grow.
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		.Add(fNextToCard, 0.0f)
		.Add(fEraseCard, 0.0f)
		.Add(fMyselfCard, 0.0f)
		.AddGlue();
	fEraseCard->SetValue(B_CONTROL_ON);
	return view;
}


BView*
InstallWindow::_BuildDisk()
{
	BGridView* grid = new BGridView(install_px(12), install_px(12));
	fDiskGrid = grid;
	// InstallText wraps: what to do with Windows is longer than one line.
	fDiskNote = new InstallText("diskNote",
		B_TRANSLATE("The installation media is not shown."), 11.5f, false,
		160);

	BView* view = new BView("disk", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		// Weight 0, as on "Choose how to install".
		.Add(fDiskGrid, 0.0f)
		.Add(fDiskNote, 0.0f)
		.AddGlue();
	return view;
}


BView*
InstallWindow::_BuildPartition()
{
	fPartitionDisk = new InstallLabel("partitionDisk", "", 11.5f, true, 219);

	BGridView* grid = new BGridView(install_px(12), install_px(12));
	fPartitionGrid = grid;

	fDriveSetupButton = new BButton("driveSetup",
		B_TRANSLATE("Change partitions\xe2\x80\xa6"),
		new BMessage(kMsgDriveSetup));
	install_footer_button(fDriveSetupButton);

	BView* view = new BView("partition", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		// Weight 0, as on "Choose how to install": the glue keeps the
		// DriveSetup row at the bottom.
		.Add(fPartitionDisk, 0.0f)
		.Add(fPartitionGrid, 0.0f)
		.AddGlue()
		.AddGroup(B_HORIZONTAL, install_px(10), 0.0f)
			.Add(fDriveSetupButton)
			.Add(install_small_text("driveSetupNote",
				B_TRANSLATE("Opens DriveSetup.")))
			.AddGlue()
		.End();
	return view;
}


BView*
InstallWindow::_BuildOverview()
{
	// T10, T13, P14, P21. Install is gray until the backup is ticked.
	// BStringViews in a BGridLayout with a link per row (mockup .chg, the
	// installer's InstallLink; docs/design/INSTALLER.md, section 3): Tab
	// reaches every Change. 9 mockup pixels above and below the text, and
	// a 1 pixel line between the rows (mockup .list li).
	BCard* listCard = install_card("overviewCard", 16, 11);
	BGridLayout* grid = new BGridLayout(install_px(12), install_px(9));
	BGroupLayout* cardLayout = dynamic_cast<BGroupLayout*>(listCard->GetLayout());
	if (cardLayout != NULL)
		cardLayout->AddItem(grid);
	const char* keys[] = {
		B_TRANSLATE("How"),
		B_TRANSLATE("Disk"),
		B_TRANSLATE("Location"),
		B_TRANSLATE("Keyboard"),
		B_TRANSLATE("Account"),
		B_TRANSLATE("Settings")
	};
	const int32 screens[] = { kScreenHow, kScreenDisk, kScreenLocation,
		kScreenLocation, kScreenAccount };
	for (int32 row = 0; row < 6; row++) {
		BStringView* key = new InstallLabel(NULL, keys[row], 12, true, 160);
		key->SetExplicitMinSize(BSize(install_px(110), B_SIZE_UNSET));
		fOverviewValue[row] = new InstallLabel(NULL, "", 13, false, 255);
		fOverviewValue[row]->SetTruncation(B_TRUNCATE_END);
		fOverviewValue[row]->SetExplicitMaxSize(
			BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		// Even rows hold the text, odd rows the lines.
		int32 gridRow = row * 2;
		grid->AddView(key, 0, gridRow);
		grid->AddView(fOverviewValue[row], 1, gridRow);
		if (row < 5) {
			BMessage* change = new BMessage(kMsgChange);
			change->AddInt32("screen", screens[row]);
			fOverviewChange[row] = new InstallLink(NULL,
				B_TRANSLATE("Change"), change, 12);
			grid->AddView(fOverviewChange[row], 2, gridRow);
			grid->AddView(new BSeparatorView(B_HORIZONTAL, B_PLAIN_BORDER),
				0, gridRow + 1, 3, 1);
		}
	}
	grid->SetColumnWeight(1, 1.0f);
	// The Settings row has no Change link; every row is as high as the
	// rows that have one.
	float rowHeight = fOverviewChange[0]->MinSize().height;
	for (int32 row = 0; row < 6; row++)
		grid->SetMinRowHeight(row * 2, rowHeight);

	fBackupTick = new BCheckBox("backup",
		B_TRANSLATE("I have a backup of my files"),
		new BMessage(kMsgBackupTicked));
	BFont tickFont = install_font(13, true);
	fBackupTick->SetFont(&tickFont);
	BCard* tickCard = install_card("backupCard", 16, 12);
	tickCard->AddChild(fBackupTick);

	// Owner, 7 Dec 2026: started from Try R5, the overview says when
	// other programs are open.
	fOpenPrograms = install_small_text("openPrograms",
		B_TRANSLATE("Other programs are open. Save your work first: the "
			"computer restarts after the installation."));

	// Next to Windows (owner, 14 Dec 2026). R5 never writes to a BitLocker
	// volume, but Windows may ask for its key when it is started from R5's
	// menu or after Secure Boot was turned off.
	fBitLockerNote = new BNote(B_TRANSLATE("If Windows uses BitLocker, have "
		"your recovery key ready. R5 doesn't change Windows, but Windows may "
		"ask for the key the first time it starts from R5's menu."));
	fBitLockerNote->Hide();

	BView* view = new BView("overview", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		// Weight 0, as on "Choose how to install".
		.Add(listCard, 0.0f)
		.Add(fBitLockerNote, 0.0f)
		.Add(tickCard, 0.0f)
		.Add(fOpenPrograms, 0.0f)
		.AddGlue();
	return view;
}


BView*
InstallWindow::_BuildInstalling()
{
	// T15, P15, section 11: only the pulsing pebble and the bar.
	fPulse = new InstallPulse();
	// Haiku's BStatusBar (owner, 7 Dec 2026): "2.1 GB of 3.6 GB copied"
	// at the left and the time left at the right, above the bar.
	fProgress = new InstallProgress("progress");
	fProgress->SetBarHeight(install_px(10));
	fProgress->SetMaxValue(1000);

	BView* view = new BView("installing", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		.Add(fPulse, 1.0f)
		.Add(fProgress);
	return view;
}


BView*
InstallWindow::_BuildFailed()
{
	// T12, P17, P19.
	fFailureNote = new BNote("");
	fFailureNote->SetKind(B_NOTE_ERROR);
	fFailureDetail = install_small_text("detail", "");

	BView* view = new BView("failed", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		.Add(fFailureNote)
		.Add(fFailureDetail)
		.AddGlue();
	return view;
}


BView*
InstallWindow::_BuildDone()
{
	// T11, P18. Haiku's information icon (owner, 7 Dec 2026).
	BBitmap* icon = install_system_icon("dialog-information",
		install_px(44));
	BIconView* iconView = new BIconView("doneIcon", icon);
	delete icon;

	// Owner, 8 Dec 2026: the new disk starts also with the stick still in
	// (BootNext, and the loader that boots its own disk), so Done counts
	// down and restarts by itself; nothing waits for the stick to go.
	BStringView* title = new InstallLabel("doneTitle",
		B_TRANSLATE("R5 is installed"), 15, true, 255);
	fDoneText = new InstallLabel("doneText", "", 12.5f, false, 196);
	// Only when the firmware's start menu got no entry or BootNext failed
	// (_InstallFinished()).
	fDoneStartMenu = new InstallLabel("doneStartMenu",
		B_TRANSLATE("If R5 doesn't start, choose the disk in your "
			"computer's start menu."), 12.5f, false, 196);
	fDoneStartMenu->Hide();
	fDoneCommand = new BNote("");
	fDoneCommand->Hide();

	BCard* card = install_card("doneCard", 18, 18);
	BGroupLayout* cardLayout = dynamic_cast<BGroupLayout*>(card->GetLayout());
	if (cardLayout != NULL) {
		cardLayout->SetOrientation(B_HORIZONTAL);
		cardLayout->SetSpacing(install_px(16));
	}
	BLayoutBuilder::Group<>(cardLayout)
		.Add(iconView)
		.AddGroup(B_VERTICAL, install_px(3))
			.Add(title)
			.Add(fDoneText)
			.Add(fDoneStartMenu)
		.End()
		.AddGlue();

	BView* view = new BView("done", 0);
	BLayoutBuilder::Group<>(view, B_VERTICAL, install_px(12))
		.Add(card)
		.Add(fDoneCommand)
		.AddGlue();
	return view;
}


BView*
InstallWindow::_BuildBefore()
{
	// Screen n0 of the mockup (owner, 7 Dec 2026): replaces Haiku's README
	// window before screen 1.
	// Haiku's BTextView, so the text wraps and grows at any font size.
	BString paragraphs;
	paragraphs << B_TRANSLATE("R5 Operating System is still in "
		"development. Installing it can delete files, so keep a backup of "
		"anything important.");
	paragraphs << "\n\n" << B_TRANSLATE("R5 is free software. It is made "
		"of many open-source parts, each under its own license, such as MIT "
		"and the GPL. You can read them later in Settings, under About R5, "
		"License info.");
	paragraphs << "\n\n" << B_TRANSLATE("After the installation, What's "
		"new in Settings tells you what changed in this version.");
	InstallText* text = new InstallText("beforeText", paragraphs.String(),
		13, false, 219);

	BCard* card = install_card("beforeCard", 18, 16);
	card->AddChild(text);

	BView* view = new BView("before", 0);
	BGroupLayout* layout = BLayoutBuilder::Group<>(view, B_VERTICAL,
		install_px(12))
		.Add(card, 1.0f);

	// Owner, 7 Dec 2026: for now R5 is installed only from the welcome
	// screen, where the installer runs as root. Started from the Try R5
	// desktop it cannot mount the new disk (only root may), so it says
	// where to start and Continue stays gray.
	if (geteuid() != 0) {
		BNote* note = new BNote(B_TRANSLATE("For now, R5 can only be "
			"installed from the welcome screen. Restart the computer from "
			"the installation media and choose Install R5 there."));
		note->SetKind(B_NOTE_ERROR);
		layout->AddView(note);
	}
	return view;
}


// #pragma mark - Moving between the screens


void
InstallWindow::_Show(int32 screen)
{
	fScreen = screen;
	fScreens->SetVisibleItem(screen);

	switch (screen) {
		case kScreenBefore:
			fHeader->SetTitle(B_TRANSLATE("Before you install"));
			fSteps->SetCurrent(-1);
			break;
		case kScreenHow:
			fHeader->SetTitle(B_TRANSLATE("Choose how to install"));
			fSteps->SetCurrent(0);
			break;
		case kScreenDisk:
			fHeader->SetTitle(B_TRANSLATE("Choose a disk"));
			fSteps->SetCurrent(1);
			_FillDiskCards();
			break;
		case kScreenPartition:
			fHeader->SetTitle(B_TRANSLATE("Choose a partition"));
			fSteps->SetCurrent(1);
			_FillPartitionCards();
			break;
		case kScreenAccount:
			fHeader->SetTitle(B_TRANSLATE("Create your account"));
			fSteps->SetCurrent(3);
			fAccountPage->Focus();
			break;
		case kScreenLocation:
			fHeader->SetTitle(
				B_TRANSLATE("Choose your location and keyboard"));
			fSteps->SetCurrent(2);
			fLocationPage->Shown();
			break;
		case kScreenOverview:
			fHeader->SetTitle(B_TRANSLATE("Check and install"));
			fSteps->SetCurrent(4);
			_FillOverview();
			break;
		case kScreenInstalling:
			fHeader->SetTitle(B_TRANSLATE("Installing R5 Operating System"));
			fSteps->SetCurrent(5);
			break;
		case kScreenFailed:
			fHeader->SetTitle(B_TRANSLATE("R5 couldn't be installed"));
			fSteps->SetCurrent(5);
			break;
		case kScreenDone:
			fHeader->SetTitle(
				B_TRANSLATE("R5 Operating System is installed"));
			fSteps->SetCurrent(6);
			break;
	}
	fPulse->SetRunning(screen == kScreenInstalling);
	_UpdateFooter();
	_TellDeskbar();
	// After installing, the erase alert or the pill may hold the focus: the
	// window becomes the active one again, so Enter works on Restart now
	// and Try again without a click first (lead's QEMU test, 8 Dec 2026).
	// Only full screen: in a window on a desktop the installer does not
	// take the focus from other programs (independent review of #5027).
	if ((screen == kScreenDone || screen == kScreenFailed)
		&& install_full_screen()) {
		Activate();
	}
}


void
InstallWindow::_UpdateFooter()
{
	// The footer of each screen, as the mockup's "f" lists.
	bool before = fScreen == kScreenBefore;
	bool choosing = fScreen <= kScreenOverview || before;
	bool back = choosing && fScreen != kScreenHow && !before;
	bool failed = fScreen == kScreenFailed;
	bool installing = fScreen == kScreenInstalling;
	// Trying again does not help on a disk R5 cannot start from.
	bool noRetry = failed && fFailure.GetInt32("refusal", R5_REFUSAL_OTHER)
		== R5_REFUSAL_SECTOR_SIZE;

	#define SHOW_IF(view, condition) \
		if ((condition) && view->IsHidden(view)) view->Show(); \
		else if (!(condition) && !view->IsHidden(view)) view->Hide();

	SHOW_IF(fBackButton, back);
	SHOW_IF(fSaveLogButton, failed);
	SHOW_IF(fCancelButton, choosing);
	SHOW_IF(fRestartButton, failed);
	SHOW_IF(fStopButton, installing);
	SHOW_IF(fNextButton, !installing && !noRetry);
	#undef SHOW_IF

	switch (fScreen) {
		case kScreenOverview:
			fNextButton->SetLabel(B_TRANSLATE("Install"));
			break;
		case kScreenFailed:
			fNextButton->SetLabel(B_TRANSLATE("Try again"));
			break;
		case kScreenDone:
			fNextButton->SetLabel(B_TRANSLATE("Restart now"));
			break;
		case kScreenBefore:
			fNextButton->SetLabel(B_TRANSLATE("Continue"));
			break;
		default:
			fNextButton->SetLabel(B_TRANSLATE("Next"));
	}

	fCancelButton->SetLabel(before ? B_TRANSLATE("Quit") : B_TRANSLATE("Cancel"));

	// Cancel is the default button on "Check and install" (T9); on the
	// other screens with Next, Continue, Try again or Restart now that
	// button is, so Enter works. None while installing.
	// Started from Try R5, Continue is gray and Quit is the default.
	if (fScreen == kScreenOverview
		|| (fScreen == kScreenBefore && geteuid() != 0))
		fCancelButton->MakeDefault(true);
	else if (noRetry)
		fRestartButton->MakeDefault(true);
	else if (!installing)
		fNextButton->MakeDefault(true);
	else {
		if (fCancelButton->IsDefault())
			fCancelButton->MakeDefault(false);
		if (fNextButton->IsDefault())
			fNextButton->MakeDefault(false);
	}

	_UpdateNextButton();
}


void
InstallWindow::_UpdateNextButton()
{
	bool enabled = !fDriveSetupRunning;
	switch (fScreen) {
		case kScreenHow:
			enabled = enabled && (fEraseCard->Value() == B_CONTROL_ON
				|| fMyselfCard->Value() == B_CONTROL_ON
				|| (fNextToCard->IsEnabled()
					&& fNextToCard->Value() == B_CONTROL_ON));
			break;
		case kScreenDisk:
		{
			InstallDisk* disk = _ChosenDisk();
			enabled = enabled && disk != NULL;
			break;
		}
		case kScreenPartition:
			enabled = enabled && _ChosenPartition() != NULL;
			break;
		case kScreenAccount:
			enabled = enabled && fAccountPage->IsValid();
			break;
		case kScreenLocation:
			enabled = enabled && fLocationPage->HasZone();
			break;
		case kScreenBefore:
			enabled = geteuid() == 0;
			break;
		case kScreenOverview:
			// The password is not kept when the window is rebuilt in another
			// language (audit 9 Dec, A11).
			enabled = enabled && fAccountPage->IsValid()
				&& fBackupTick->Value() == B_CONTROL_ON
				&& _ChosenDisk() != NULL
				&& (fMode == R5_INSTALL_ERASE_DISK
					|| _ChosenPartition() != NULL);
			break;
		default:
			enabled = true;
	}
	fNextButton->SetEnabled(enabled);
}


void
InstallWindow::_Next()
{
	switch (fScreen) {
		case kScreenBefore:
			if (geteuid() != 0)
				break;
			_ScanDisks();
			_Show(kScreenHow);
			break;
		case kScreenHow:
		{
			bool nextTo = fNextToCard->IsEnabled()
				&& fNextToCard->Value() == B_CONTROL_ON;
			int32 mode = fMyselfCard->Value() == B_CONTROL_ON || nextTo
				? R5_INSTALL_PARTITION : R5_INSTALL_ERASE_DISK;
			if (mode != fMode || nextTo != fNextToWindows)
				_ClearBackupTick();
			fMode = mode;
			fNextToWindows = nextTo;
			_Show(kScreenDisk);
			break;
		}
		case kScreenDisk:
			if (fMode == R5_INSTALL_ERASE_DISK)
				_Show(kScreenLocation);
			else
				_Show(kScreenPartition);
			break;
		case kScreenPartition:
			_Show(kScreenLocation);
			break;
		case kScreenLocation:
			// The keyboard before the password, so that the password is
			// typed on the keyboard Sign in uses (owner, 23 Dec 2026).
			_Show(kScreenAccount);
			break;
		case kScreenAccount:
			_Show(kScreenOverview);
			break;
		case kScreenOverview:
			_AskToErase();
			break;
		case kScreenFailed:
			// Try again: read the disks again, then check the choices.
			// The backup is confirmed again for this new attempt.
			_ClearBackupTick();
			_ScanDisks();
			if (_ChosenDisk() == NULL)
				_Show(kScreenDisk);
			else if (fMode != R5_INSTALL_ERASE_DISK
				&& _ChosenPartition() == NULL)
				_Show(kScreenPartition);
			else
				_Show(kScreenOverview);
			break;
		case kScreenDone:
			_Restart();
			break;
	}
}


void
InstallWindow::_Back()
{
	switch (fScreen) {
		case kScreenDisk:
			_Show(kScreenHow);
			break;
		case kScreenPartition:
			_Show(kScreenDisk);
			break;
		case kScreenLocation:
			_Show(fMode == R5_INSTALL_ERASE_DISK
				? kScreenDisk : kScreenPartition);
			break;
		case kScreenAccount:
			_Show(kScreenLocation);
			break;
		case kScreenOverview:
			_Show(kScreenAccount);
			break;
	}
}


/*!	"I have a backup" is for the disk, partition and way of installing
	that were shown when it was ticked: another choice, Change and Try
	again clear it.
*/
void
InstallWindow::_ClearBackupTick()
{
	fBackupTick->SetValue(B_CONTROL_OFF);
	_UpdateNextButton();
}


// #pragma mark - Disks and partitions


void
InstallWindow::_ScanDisks()
{
	status_t status = fDisks.Scan(install_px(40));
	if (status != B_OK)
		install_log("Disks: scan failed: %s", strerror(status));

	fSystemChecks.Apply(fDisks);
	_DisksChanged();
	_CheckSystems();
}


void
InstallWindow::_CheckSystems()
{
	fSystemChecks.Start(fDisks, BMessenger(this),
		!fInstalling && !fDriveSetupRunning && !fDone);
}


/*!	After a scan, and after SystemCheck named the systems of a disk: a
	choice that is gone is cleared, and the screen is filled again.
*/
void
InstallWindow::_DisksChanged()
{
	// A choice whose disk or partition is gone is cleared, and with it the
	// backup tick.
	if (fChosenDisk >= 0 && fDisks.DiskWithID(fChosenDisk) == NULL) {
		fChosenDisk = -1;
		fBackupTick->SetValue(B_CONTROL_OFF);
	}
	if (_ChosenPartition() == NULL) {
		if (fChosenPartition >= 0 || fChosenOffset >= 0)
			fBackupTick->SetValue(B_CONTROL_OFF);
		fChosenPartition = -1;
		fChosenOffset = -1;
	}

	_UpdateNextToCard();

	if (fScreen == kScreenDisk)
		_FillDiskCards();
	else if (fScreen == kScreenPartition)
		_FillPartitionCards();
	else if (fScreen == kScreenOverview)
		_FillOverview();
	_UpdateNextButton();
}


/*!	"Install next to ..." (T4, P3, P22): shown only when another system was
	found on a disk. Next to Windows it can be chosen: R5 goes into free
	space on that disk, with its own start menu (owner, 14 Dec 2026).
	Otherwise it is gray, "Not available yet", and names every system.
*/
void
InstallWindow::_UpdateNextToCard()
{
	BStringList names;
	bool windows = false;
	bool nextToWindows = false;
	for (int32 i = 0; i < fDisks.CountDisks(); i++) {
		InstallDisk* disk = fDisks.DiskAt(i);
		if (disk->hasWindows)
			windows = true;
		if (disk->nextToWindows)
			nextToWindows = true;
		for (int32 j = 0; j < disk->systems.CountStrings(); j++) {
			if (!names.HasString(disk->systems.StringAt(j)))
				names.Add(disk->systems.StringAt(j));
		}
	}
	// Windows first, as SystemCheck puts it on one disk.
	if (windows) {
		names.Remove("Windows");
		names.Add("Windows", 0);
	}

	if (names.IsEmpty() && !nextToWindows) {
		if (fNextToCard->Value() == B_CONTROL_ON)
			fEraseCard->SetValue(B_CONTROL_ON);
		fNextToCard->SetEnabled(false);
		if (!fNextToCard->IsHidden(fNextToCard))
			fNextToCard->Hide();
		return;
	}
	if (nextToWindows) {
		// No shrinking yet: the free space the person made in Windows.
		fNextToCard->SetLabel(B_TRANSLATE("Install next to Windows"));
		fNextToCard->SetSummary(B_TRANSLATE("Uses free space on the disk "
			"and keeps Windows and its files. Choose which one to start "
			"each time the computer starts."));
		fNextToCard->SetTag(NULL);
		// Chosen in advance when it becomes possible, as screen 1 of the
		// design has it ("selected when Windows is found"), unless the
		// person chose something other than the default already.
		if (!fNextToCard->IsEnabled() && !fChoseOther
			&& fEraseCard->Value() == B_CONTROL_ON
			&& (fScreen < 0 || fScreen == kScreenBefore
				|| fScreen == kScreenHow)) {
			fNextToCard->SetValue(B_CONTROL_ON);
		}
		fNextToCard->SetEnabled(true);
		if (fNextToCard->IsHidden(fNextToCard))
			fNextToCard->Show();
		return;
	}
	if (fNextToCard->Value() == B_CONTROL_ON)
		fEraseCard->SetValue(B_CONTROL_ON);
	fNextToCard->SetTag(B_TRANSLATE("Not available yet"));
	fNextToCard->SetEnabled(false);
	BString list = install_system_list(names);
	BString label;
	BString summary;
	if (names.CountStrings() == 1) {
		label = B_TRANSLATE("Install next to %1");
		label.ReplaceFirst("%1", list.String());
		summary = B_TRANSLATE("Keeps %1 and its files, and makes room for "
			"R5. Choose which one to start each time the computer starts.");
		summary.ReplaceFirst("%1", list.String());
	} else {
		if (names.CountStrings() == 2) {
			label = B_TRANSLATE("Install next to %1");
			label.ReplaceFirst("%1", list.String());
		} else
			label = B_TRANSLATE("Install next to the other operating systems");
		summary = B_TRANSLATE("Keeps %1 and their files, and makes room for "
			"R5.");
		summary.ReplaceFirst("%1", list.String());
	}
	fNextToCard->SetLabel(label.String());
	fNextToCard->SetSummary(summary.String());
	if (fNextToCard->IsHidden(fNextToCard))
		fNextToCard->Show();
}


static bool
disk_has_choice(const InstallDisk* disk)
{
	for (int32 i = 0; i < disk->partitions.CountItems(); i++) {
		if (disk->partitions.ItemAt(i)->selectable)
			return true;
	}
	return false;
}


/*!	"Too small: R5 needs at least 9.73 GB" behind the line of a gray card,
	with the number of the same fit check (#5199; owner, 10 Dec 2026).
*/
static void
append_too_small(BString& summary, off_t needed)
{
	BString reason;
	reason.SetToFormat(B_TRANSLATE("Too small: R5 needs at least %s"),
		install_size_string(needed).String());
	summary << " \xc2\xb7 " << reason;
}


void
InstallWindow::_FillDiskCards()
{
	remove_children(fDiskGrid);
	BGridLayout* grid = dynamic_cast<BGridView*>(fDiskGrid)->GridLayout();
	// The space that keeps a single card half wide (below) is a layout item,
	// not a view: remove_children() does not take it away.
	for (int32 i = grid->CountItems() - 1; i >= 0; i--) {
		BLayoutItem* item = grid->BLayout::ItemAt(i);
		if (item->View() == NULL) {
			grid->RemoveItem(item);
			delete item;
		}
	}
	bool erase = fMode == R5_INSTALL_ERASE_DISK;

	InstallDisk* chosen = _ChosenDisk();
	bool chosenUsable = chosen != NULL
		&& (erase ? chosen->selectable : disk_has_choice(chosen))
		&& (!fNextToWindows || chosen->nextToWindows);
	if (!chosenUsable)
		fChosenDisk = -1;

	for (int32 i = 0; i < fDisks.CountDisks(); i++) {
		InstallDisk* disk = fDisks.DiskAt(i);
		bool usable = erase ? disk->selectable : disk_has_choice(disk);
		// "Install next to Windows": only a disk with Windows on it.
		if (fNextToWindows && !disk->nextToWindows)
			usable = false;

		// P7: "512 GB · Windows"; "Empty" when nothing is on it. The
		// device's model name first when it gives one (owner, 7 Dec 2026).
		BString summary;
		summary.SetToFormat("%s \xc2\xb7 %s",
			install_size_string(disk->size).String(),
			disk->contents.String());
		summary = install_with_model(disk, summary);
		// A gray disk says why (#5199). Erasing: only its size. "Choose a
		// partition myself": no partition or free space is large enough;
		// another system or no EFI partition is in the note below.
		if (!disk->supported) {
			summary << " \xc2\xb7 "
				<< B_TRANSLATE("R5 can't start from this kind of disk");
		} else if (!usable && erase)
			append_too_small(summary, disk->neededSize);
		else if (!usable && disk->windowsAsleep) {
			summary << " \xc2\xb7 "
				<< B_TRANSLATE("Windows is not fully shut down");
		} else if (!usable && ((!disk->otherSystem && disk->hasESP)
				|| disk->nextToWindows)) {
			BString reason;
			reason.SetToFormat(B_TRANSLATE("No room: R5 needs a partition or "
				"free space of at least %s"),
				install_size_string(disk->partitionNeeded).String());
			summary << " \xc2\xb7 " << reason;
		}
		BMessage* message = new BMessage(kMsgDiskChosen);
		message->AddInt32("id", disk->id);
		BChoiceCard* card = new BChoiceCard(NULL, disk->name.String(),
			summary.String(), message);
		// As high as the other card of its row.
		card->SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH,
			B_ALIGN_USE_FULL_HEIGHT));
		card->SetIcon(disk->icon);
		card->SetUsage(disk->systemFraction, disk->usedFraction);
		card->SetEnabled(usable);
		grid->AddView(card, i % 2, i / 2);

		if (disk->id == fChosenDisk)
			card->SetValue(B_CONTROL_ON);

		// With one disk the second column stays empty, with the sizes of a
		// card, so the card is half wide as in the mockup (n2: two
		// columns, equal cards; lead's review, 8 Dec 2026).
		if (fDisks.CountDisks() == 1) {
			BSize min = card->MinSize();
			BSize preferred = card->PreferredSize();
			grid->AddItem(new BSpaceLayoutItem(BSize(min.width, 0),
				BSize(B_SIZE_UNLIMITED, 0), BSize(preferred.width, 0),
				BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP)), 1, 0);
		}
	}

	// A disk is chosen in advance only when it is the only one that can be
	// used (section 7; owner, 7 Dec 2026). With two or more, the person
	// clicks one before Next works.
	if (fChosenDisk < 0) {
		int32 usableCount = 0;
		BChoiceCard* only = NULL;
		for (int32 i = 0; BView* child = fDiskGrid->ChildAt(i); i++) {
			BChoiceCard* card = dynamic_cast<BChoiceCard*>(child);
			if (card != NULL && card->IsEnabled()) {
				usableCount++;
				only = card;
			}
		}
		if (usableCount == 1) {
			only->SetValue(B_CONTROL_ON);
			fChosenDisk = only->Message()->GetInt32("id", -1);
		}
	}
	grid->SetColumnWeight(0, 1.0f);
	grid->SetColumnWeight(1, 1.0f);

	// In partition mode a disk with another system on it, or without an EFI
	// partition, is gray (owner, 7 Dec 2026); the note says why.
	bool grayForSystem = false;
	bool windowsWithoutRoom = false;
	bool windowsAsleep = false;
	if (!erase) {
		for (int32 i = 0; i < fDisks.CountDisks(); i++) {
			InstallDisk* disk = fDisks.DiskAt(i);
			if (disk->windowsAsleep)
				windowsAsleep = true;
			else if (disk->nextToWindows && !disk_has_choice(disk))
				windowsWithoutRoom = true;
			if (disk->selectable && !disk->nextToWindows
				&& (disk->otherSystem || !disk->hasESP)) {
				grayForSystem = true;
			}
		}
	}
	if (fDisks.CountDisks() == 0) {
		fDiskNote->SetLabelText(B_TRANSLATE("No disk was found to install R5 "
			"on. The installation media is not shown."));
	} else if (windowsAsleep) {
		fDiskNote->SetLabelText(B_TRANSLATE("Windows is not fully shut down, so "
			"R5 can't be installed next to it yet. Start Windows, hold down "
			"Shift while you choose Shut down, and start the installer "
			"again."));
	} else if (windowsWithoutRoom) {
		// R5 does not shrink Windows yet (owner, 14 Dec 2026).
		fDiskNote->SetLabelText(B_TRANSLATE("To make room for R5, start Windows, "
			"open Disk Management, and shrink the Windows volume. Then start "
			"the installer again."));
	} else if (grayForSystem) {
		fDiskNote->SetLabelText(B_TRANSLATE("A disk with another system on it, "
			"or without an EFI partition, can only be erased for now. The "
			"installation media is not shown."));
	} else
		fDiskNote->SetLabelText(B_TRANSLATE("The installation media is not "
			"shown."));
	_UpdateNextButton();
}


void
InstallWindow::_FillPartitionCards()
{
	remove_children(fPartitionGrid);
	BGridLayout* grid
		= dynamic_cast<BGridView*>(fPartitionGrid)->GridLayout();
	InstallDisk* disk = _ChosenDisk();
	if (disk == NULL) {
		fPartitionDisk->SetText("");
		_UpdateNextButton();
		return;
	}

	BString header;
	header.SetToFormat("%s \xc2\xb7 %s", disk->name.String(),
		install_with_model(disk, install_size_string(disk->size)).String());
	fPartitionDisk->SetText(header.String());

	if (_ChosenPartition() == NULL || !_ChosenPartition()->selectable) {
		fChosenPartition = -1;
		fChosenOffset = -1;
	}

	for (int32 i = 0; i < disk->partitions.CountItems(); i++) {
		InstallPartition* partition = disk->partitions.ItemAt(i);
		BMessage* message = new BMessage(kMsgPartitionChosen);
		message->AddInt32("index", i);
		// P9: the plain name as title, the size under it; a card that is
		// gray for its size says so (#5199).
		BString summary = install_size_string(partition->size);
		if (!partition->selectable && partition->tooSmall)
			append_too_small(summary, partition->neededSize);
		BChoiceCard* card = new BChoiceCard(NULL, partition->title.String(),
			summary.String(), message);
		card->SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH,
			B_ALIGN_USE_FULL_HEIGHT));
		card->SetEnabled(partition->selectable);
		grid->AddView(card, i % 2, i / 2);

		// Free space is chosen in advance (P23), else nothing.
		if (fChosenPartition < 0 && fChosenOffset < 0
			&& partition->selectable && partition->freeSpace) {
			fChosenOffset = partition->offset;
		}
		bool chosen = partition->freeSpace
			? (fChosenPartition < 0 && partition->offset == fChosenOffset)
			: (partition->id == fChosenPartition);
		if (chosen && partition->selectable)
			card->SetValue(B_CONTROL_ON);
	}
	grid->SetColumnWeight(0, 1.0f);
	grid->SetColumnWeight(1, 1.0f);
	_UpdateNextButton();
}


InstallDisk*
InstallWindow::_ChosenDisk() const
{
	if (fChosenDisk < 0)
		return NULL;
	return fDisks.DiskWithID(fChosenDisk);
}


InstallPartition*
InstallWindow::_ChosenPartition() const
{
	InstallDisk* disk = _ChosenDisk();
	if (disk == NULL)
		return NULL;
	for (int32 i = 0; i < disk->partitions.CountItems(); i++) {
		InstallPartition* partition = disk->partitions.ItemAt(i);
		if (!partition->selectable)
			continue;
		if (partition->freeSpace) {
			if (fChosenPartition < 0 && fChosenOffset >= 0
				&& partition->offset == fChosenOffset) {
				return partition;
			}
		} else if (fChosenPartition >= 0
			&& partition->id == fChosenPartition) {
			return partition;
		}
	}
	return NULL;
}


// #pragma mark - Check and install


void
InstallWindow::_FillOverview()
{
	fOverviewValue[0]->SetText(fMode == R5_INSTALL_ERASE_DISK
		? fEraseCard->Label()
		: fNextToWindows ? fNextToCard->Label() : fMyselfCard->Label());

	// P21: the same as the disk card.
	InstallDisk* disk = _ChosenDisk();
	BString diskLine;
	if (disk != NULL) {
		BString rest;
		rest.SetToFormat("%s \xc2\xb7 %s",
			install_size_string(disk->size).String(),
			disk->contents.String());
		InstallPartition* partition = _ChosenPartition();
		if (fMode != R5_INSTALL_ERASE_DISK && partition != NULL) {
			rest.SetToFormat("%s \xc2\xb7 %s", partition->title.String(),
				install_size_string(partition->size).String());
		}
		diskLine.SetToFormat("%s \xc2\xb7 %s", disk->name.String(),
			install_with_model(disk, rest).String());
	}
	fOverviewValue[1]->SetText(diskLine.String());
	BMessage* change = new BMessage(kMsgChange);
	change->AddInt32("screen", fMode == R5_INSTALL_ERASE_DISK
		? kScreenDisk : kScreenPartition);
	fOverviewChange[1]->SetMessage(change);

	BString account;
	account.SetToFormat(B_TRANSLATE("%s (%s), administrator"),
		fAccountPage->RealName().String(), fAccountPage->LoginName());
	fOverviewValue[2]->SetText(fLocationPage->LocationLine().String());
	fOverviewValue[3]->SetText(fLocationPage->KeymapLine().String());
	fOverviewValue[4]->SetText(account.String());
	fOverviewValue[5]->SetText(_SettingsLine().String());

	// Next to Windows, also through "Choose a partition myself".
	bool windows = disk != NULL && disk->hasWindows
		&& fMode != R5_INSTALL_ERASE_DISK;
	if (windows && fBitLockerNote->IsHidden(fBitLockerNote))
		fBitLockerNote->Show();
	else if (!windows && !fBitLockerNote->IsHidden(fBitLockerNote))
		fBitLockerNote->Hide();

	bool others = _OtherProgramsOpen();
	if (others && fOpenPrograms->IsHidden(fOpenPrograms))
		fOpenPrograms->Show();
	else if (!others && !fOpenPrograms->IsHidden(fOpenPrograms))
		fOpenPrograms->Hide();
	_UpdateNextButton();
}


void
InstallWindow::_ShowProgress(off_t done, off_t total, bigtime_t elapsed,
	int32 part, int32 parts)
{
	if (total <= 0) {
		fProgress->SetTo(0, "", "");
		return;
	}
	if (done > total)
		done = total;
	if (parts < 1)
		parts = 1;
	if (part < 0 || part >= parts)
		part = 0;
	// The bar shows how far the copy is; the text names the step, like the
	// steps after it (owner, 8 Dec 2026), not the bytes copied. One bar
	// covers both copies: R5, then the recovery partition (docs/design/
	// INSTALLER.md, section 16, screen n5r).
	BString left(part == 0 ? B_TRANSLATE("Installing operating system")
		: B_TRANSLATE("Setting up recovery"));

	// The time left (install_time_left(), shared with Recovery's erase).
	BString right = install_time_left(done, total, elapsed, part, parts);
	fProgress->SetTo((float)(1000.0 * (part + (double)done / total) / parts),
		left.String(), right.String());
}


BString
InstallWindow::_SettingsLine() const
{
	// P14: "English · Wi-Fi “Home”"; the keyboard has a row of its own
	// since the location step (issue #5222). A part that cannot be read is
	// left out.
	BString line;
	const char* separator = " \xc2\xb7 ";

	BMessage languages;
	const char* code;
	if (BLocaleRoster::Default()->GetPreferredLanguages(&languages) == B_OK
		&& languages.FindString("language", &code) == B_OK) {
		BLanguage language(code);
		BString name;
		if (language.GetName(name) == B_OK && name.Length() > 0)
			line << name;
	}

	BNetworkRoster& roster = BNetworkRoster::Default();
	BNetworkInterface interface;
	uint32 cookie = 0;
	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
		BNetworkDevice device(interface.Name());
		if (!device.IsWireless())
			continue;
		wireless_network network;
		uint32 networkCookie = 0;
		if (device.GetNextAssociatedNetwork(networkCookie, network) == B_OK
			&& network.name[0] != '\0') {
			BString part;
			part.SetToFormat(B_TRANSLATE("Wi-Fi \xe2\x80\x9c%s\xe2\x80\x9d"),
				network.name);
			if (line.Length() > 0)
				line << separator;
			line << part;
			break;
		}
	}
	return line;
}


bool
InstallWindow::_OtherProgramsOpen() const
{
	// The programs a person could have work in, sorted the way the
	// registrar sorts them before a shutdown (TRoster::GetShutdownApps()):
	// background applications and the servers in the system servers folder
	// are left out. Of the rest only a program with a window on screen
	// counts, so the desktop and the start screen do not.
	static const char* kIgnored[] = {
		"application/x-vnd.Be-TRAK",
		"application/x-vnd.Be-TSKB",
		"application/x-vnd.Haiku-FirstBootPrompt",
		"application/x-vnd.Haiku-Login"
	};
	BPath servers;
	find_directory(B_SYSTEM_SERVERS_DIRECTORY, &servers);

	BList teams;
	be_roster->GetAppList(&teams);
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id team = (team_id)(addr_t)teams.ItemAt(i);
		if (team == be_app->Team())
			continue;
		app_info info;
		if (be_roster->GetRunningAppInfo(team, &info) != B_OK)
			continue;
		if ((info.flags & (B_BACKGROUND_APP | B_ARGV_ONLY)) != 0)
			continue;
		bool ignored = false;
		for (size_t j = 0; j < sizeof(kIgnored) / sizeof(kIgnored[0]); j++) {
			if (strcasecmp(info.signature, kIgnored[j]) == 0) {
				ignored = true;
				break;
			}
		}
		if (ignored)
			continue;
		BPath folder;
		if (servers.InitCheck() == B_OK && folder.SetTo(&info.ref) == B_OK
			&& folder.GetParent(&folder) == B_OK
			&& strcmp(folder.Path(), servers.Path()) == 0) {
			continue;
		}
		if (_HasShownWindow(team))
			return true;
	}
	return false;
}


/*static*/ bool
InstallWindow::_HasShownWindow(team_id team)
{
	// Asked through the window scripting properties, as Haiku's hey does.
	// A program that does not answer within the time counts as open.
	const bigtime_t kTimeout = 250000;
	BMessenger app(NULL, team);
	if (!app.IsValid())
		return false;

	BMessage count(B_COUNT_PROPERTIES);
	count.AddSpecifier("Window");
	BMessage reply;
	int32 windows = 0;
	if (app.SendMessage(&count, &reply, kTimeout, kTimeout) != B_OK
		|| reply.FindInt32("result", &windows) != B_OK) {
		return true;
	}
	for (int32 index = 0; index < windows; index++) {
		BMessage hidden(B_GET_PROPERTY);
		hidden.AddSpecifier("Hidden");
		hidden.AddSpecifier("Window", index);
		BMessage answer;
		bool isHidden = true;
		if (app.SendMessage(&hidden, &answer, kTimeout, kTimeout) != B_OK
			|| answer.FindBool("result", &isHidden) != B_OK) {
			return true;
		}
		if (!isHidden)
			return true;
	}
	return false;
}


void
InstallWindow::_AskToErase()
{
	InstallDisk* disk = _ChosenDisk();
	if (disk == NULL)
		return;

	BString title;
	BString text;
	BString consent;
	if (fMode == R5_INSTALL_ERASE_DISK) {
		// T9, P16.
		title.SetToFormat(B_TRANSLATE("Erase %s?"), disk->name.String());
		if (disk->hasWindows) {
			text.SetToFormat(B_TRANSLATE("All files on %s (%s), such as "
				"documents, photos and Windows, will be deleted. This cannot "
				"be undone."), disk->name.String(),
				install_disk_detail(disk).String());
		} else {
			text.SetToFormat(B_TRANSLATE("All files on %s (%s), such as "
				"documents and photos, will be deleted. This cannot be "
				"undone."), disk->name.String(),
				install_disk_detail(disk).String());
		}
		consent.SetToFormat(B_TRANSLATE("I understand that everything on %s "
			"will be erased."), disk->name.String());
	} else {
		InstallPartition* partition = _ChosenPartition();
		if (partition == NULL)
			return;
		if (partition->freeSpace || !partition->hasFiles) {
			// Nothing is deleted: free space or an empty partition.
			_StartInstall(NULL);
			return;
		}
		// The partition is named once, by its own name, or "the partition"
		// when it has none (owner, 7 Dec 2026): the card titles such as
		// "Files" would read "All files on Files on ...".
		if (partition->name.Length() > 0) {
			title = B_TRANSLATE("Erase \xe2\x80\x9c%partition%\xe2\x80\x9d on "
				"%disk%?");
			text = B_TRANSLATE("All files on \xe2\x80\x9c%partition%\xe2\x80\x9d "
				"on %disk% (%size%) will be deleted. This cannot be undone.");
			consent = B_TRANSLATE("I understand that everything on "
				"\xe2\x80\x9c%partition%\xe2\x80\x9d will be erased.");
		} else {
			title = B_TRANSLATE("Erase the partition on %disk%?");
			text = B_TRANSLATE("All files on the partition on %disk% (%size%) "
				"will be deleted. This cannot be undone.");
			consent = B_TRANSLATE("I understand that everything on the "
				"partition will be erased.");
		}
		// The volume name last, so a "%" in it is never replaced.
		BString size = install_size_string(partition->size);
		title.ReplaceAll("%disk%", disk->name.String());
		title.ReplaceAll("%partition%", partition->name.String());
		text.ReplaceAll("%disk%", disk->name.String());
		text.ReplaceAll("%size%", size.String());
		text.ReplaceAll("%partition%", partition->name.String());
		consent.ReplaceAll("%partition%", partition->name.String());
	}

	// The yes names the disk or partition the alert named, so a disk that
	// changes while the alert is open is never the one written.
	BMessage* confirmed = new BMessage(kMsgEraseConfirmed);
	if (!_AddTarget(*confirmed)) {
		delete confirmed;
		return;
	}
	EraseAlert* alert = new EraseAlert(this, title.String(), text.String(),
		consent.String(), B_TRANSLATE("Erase and install"),
		BMessenger(this), confirmed);
	alert->Show();
}


/*!	Adds what will be written: the mode, the disk, and the partition or
	the place of the free space. False when nothing is chosen.
*/
bool
InstallWindow::_AddTarget(BMessage& message)
{
	InstallDisk* disk = _ChosenDisk();
	if (disk == NULL)
		return false;
	message.AddInt32("disk", disk->id);
	message.AddString("layout", disk->layout);
	if (fMode == R5_INSTALL_ERASE_DISK) {
		message.AddInt32("mode", R5_INSTALL_ERASE_DISK);
		return true;
	}
	InstallPartition* partition = _ChosenPartition();
	if (partition == NULL)
		return false;
	if (partition->freeSpace) {
		message.AddInt32("mode", R5_INSTALL_FREE_SPACE);
		message.AddInt64("offset", partition->offset);
		message.AddInt64("size", partition->size);
	} else {
		message.AddInt32("mode", R5_INSTALL_PARTITION);
		message.AddInt32("partition", partition->id);
	}
	return true;
}


/*!	Starts the installation. \a confirmed is the yes of the erase alert,
	with the target the alert named; NULL when nothing is erased. When the
	disks changed while the alert was open and the choice is gone or no
	longer that target, nothing starts and an alert says so.
*/
void
InstallWindow::_StartInstall(const BMessage* confirmed)
{
	if (fInstalling)
		return;
	if (fDriveSetupRunning) {
		install_log("Install: not started, DriveSetup is open");
		return;
	}

	// The keyboard can change while the erase question is open.
	if (!fAccountPage->IsValid()) {
		_Show(kScreenAccount);
		return;
	}

	BMessage choices;
	bool chosen = _AddTarget(choices);
	if (!chosen && confirmed == NULL)
		return;
	if (confirmed != NULL
		&& (!chosen
			|| confirmed->GetInt32("mode", -1) != choices.GetInt32("mode", -2)
			|| confirmed->GetInt32("disk", -1)
				!= choices.GetInt32("disk", -2)
			|| strcmp(confirmed->GetString("layout", ""),
				choices.GetString("layout", "")) != 0
			|| confirmed->GetInt32("partition", -1)
				!= choices.GetInt32("partition", -1)
			|| confirmed->GetInt64("offset", -1)
				!= choices.GetInt64("offset", -1)
			|| confirmed->GetInt64("size", -1)
				!= choices.GetInt64("size", -1))) {
		install_log("Install: the disks changed while the erase question "
			"was open; nothing was started");
		_FillOverview();
		BAlert* alert = new BAlert(B_TRANSLATE("Install"),
			B_TRANSLATE("The disks changed while the question was open. "
				"Nothing was erased. Check your choice and try again."),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
			B_WARNING_ALERT);
		alert->Go(NULL);
		return;
	}
	choices.AddInt32("source", fDisks.SourcePartition());
	choices.AddInt64("minimum", fDisks.MinimumSize());
	choices.AddString("login", fAccountPage->LoginName());
	choices.AddString("name", fAccountPage->RealName());
	// The password goes only into this message; WorkerThread removes it
	// after use and it is never logged.
	choices.AddString("password", fAccountPage->Password());
	// The location step (issue #5222). The hardware clock keeps local time
	// only next to Windows (owner, 10 Dec 2026).
	fLocationPage->AddChoices(choices);
	InstallDisk* clockDisk = _ChosenDisk();
	choices.AddBool("hardware clock local", fMode != R5_INSTALL_ERASE_DISK
		&& clockDisk != NULL && clockDisk->hasWindows);

	// SystemCheck mounts read-only; the worker mounts and writes. They
	// never run at the same time.
	fSystemChecks.Stop();
	_SetCancelSemaphore(create_sem(1, "r5 installer cancel"));
	fWorker->SetLock(fCancelSemaphore);
	fInstalling = true;
	_TellDeskbar();
	fProgress->SetTo(0, "", "");
	fStopButton->SetEnabled(true);
	_Show(kScreenInstalling);
	fWorker->StartR5Install(choices);

	// Wipe the local copy of the password where the message keeps it
	// (libr5security).
	BSecurityKit::BSecureBuffer::WipeMessageField(choices, "password");
}


void
InstallWindow::_SetCancelSemaphore(sem_id id, bool alreadyLocked)
{
	if (fCancelSemaphore >= 0) {
		if (!alreadyLocked)
			acquire_sem(fCancelSemaphore);
		delete_sem(fCancelSemaphore);
	}
	fCancelSemaphore = id;
}


void
InstallWindow::_AskToStop()
{
	if (fCancelSemaphore < 0)
		return;
	// Hold the copy while the question shows, as Haiku's Installer does.
	acquire_sem(fCancelSemaphore);
	BAlert* alert = new BAlert(B_TRANSLATE("Stop"),
		B_TRANSLATE("Are you sure you want to stop the installation?"),
		B_TRANSLATE_COMMENT("Continue", "In alert after pressing Stop"),
		B_TRANSLATE_COMMENT("Stop", "In alert after pressing Stop"), NULL,
		B_WIDTH_AS_USUAL, B_STOP_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The installer runs as uid 0: only the person at the screen answers
	// (issue #5155).
	if (r5_admin_guard_alert(alert) != B_OK) {
		alert->Lock();
		alert->Quit();
		release_sem(fCancelSemaphore);
		return;
	}
	// SPDX-SnippetEnd
	if (alert->Go() == 1) {
		// The copy engine and the worker between its stages stop when
		// the lock fails. Stop cannot be pressed twice.
		_SetCancelSemaphore(-1, true);
		fStopButton->SetEnabled(false);
	} else
		release_sem(fCancelSemaphore);
}


void
InstallWindow::_InstallStopped(BMessage* message)
{
	fInstalling = false;
	_SetCancelSemaphore(-1);

	bool canceled = message->GetBool("canceled", false);
	bool changed = message->GetBool("disk changed", false);
	int32 stage = message->GetInt32("stage", R5_STAGE_PREPARE);
	// "Nothing has been written to your disks" stays true only while no
	// installation began writing (Try R5, step 2). A failure after the
	// disk was prepared has written to it.
	if (changed || (!canceled && stage != R5_STAGE_PREPARE))
		fDiskChanged = true;

	if (canceled && !changed) {
		// Stopped before anything was written: back to "Check and
		// install".
		_Show(kScreenOverview);
		return;
	}

	fFailure = *message;
	_FillFailure();
	_Show(kScreenFailed);
}


/*!	The texts of "R5 couldn't be installed", from fFailure, in the
	language the window is built in.
*/
void
InstallWindow::_FillFailure()
{
	bool canceled = fFailure.GetBool("canceled", false);
	bool changed = fFailure.GetBool("disk changed", false);
	int32 stage = fFailure.GetInt32("stage", R5_STAGE_PREPARE);
	status_t error = fFailure.GetInt32("error", B_ERROR);
	int32 refusal = fFailure.GetInt32("refusal", R5_REFUSAL_OTHER);

	InstallDisk* disk = _ChosenDisk();
	BString diskName = disk != NULL ? disk->name
		: BString(B_TRANSLATE("the disk"));
	BString text;
	BString doing;
	if (canceled) {
		text.SetToFormat(B_TRANSLATE("The installation was stopped. R5 is "
			"not complete on %s, so it has to be installed again. You can "
			"try again, or save the log for a bug report."),
			diskName.String());
	} else {
		switch (stage) {
			case R5_STAGE_PREPARE:
				doing = B_TRANSLATE("preparing the disk");
				if (!changed && refusal == R5_REFUSAL_WINDOWS_ASLEEP) {
					text = B_TRANSLATE("Windows is not fully shut down, so R5 "
						"can't be installed next to it yet. Nothing was "
						"changed. Start Windows, hold down Shift while you "
						"choose Shut down, and start the installer again.");
				} else if (!changed && refusal == R5_REFUSAL_START_FULL) {
					text.SetToFormat(B_TRANSLATE("There is no room for R5's "
						"start file on the start partition (EFI) of %s. "
						"Nothing was changed. Make room on that partition, "
						"then try again."), diskName.String());
				} else if (!changed && refusal == R5_REFUSAL_SECTOR_SIZE) {
					text.SetToFormat(B_TRANSLATE("R5 can't start from this "
						"kind of disk, so it can't be installed on %s. "
						"Nothing on it was changed. Restart and choose "
						"another disk."), diskName.String());
				} else if (!changed) {
					text.SetToFormat(B_TRANSLATE("R5 couldn't prepare %s. "
						"Nothing on it was changed. You can try again, or "
						"save the log for a bug report."), diskName.String());
				} else {
					text.SetToFormat(B_TRANSLATE("An error occurred while "
						"preparing %s. You can try again, or save the log "
						"for a bug report."), diskName.String());
				}
				break;
			case R5_STAGE_COPY:
				// P17.
				doing = B_TRANSLATE("copying files");
				text.SetToFormat(B_TRANSLATE("An error occurred while "
					"copying files to %s. You can try again, or save the "
					"log for a bug report."), diskName.String());
				break;
			case R5_STAGE_ACCOUNT:
				doing = B_TRANSLATE("creating the account");
				text.SetToFormat(B_TRANSLATE("An error occurred while "
					"creating your account on %s. You can try again, or "
					"save the log for a bug report."), diskName.String());
				break;
			case R5_STAGE_SETTINGS:
				doing = B_TRANSLATE("bringing along the settings");
				text.SetToFormat(B_TRANSLATE("An error occurred while "
					"bringing along your settings to %s. You can try "
					"again, or save the log for a bug report."),
					diskName.String());
				break;
			default:
				doing = B_TRANSLATE("adding R5 to the start list");
				text.SetToFormat(B_TRANSLATE("An error occurred while "
					"making %s start R5. You can try again, or save the "
					"log for a bug report."), diskName.String());
				break;
		}
	}
	// What was there before the erase does not come back, also when the
	// erase itself stopped halfway. Free space had nothing on it.
	InstallPartition* partition = _ChosenPartition();
	bool erasesDisk = fMode == R5_INSTALL_ERASE_DISK;
	if (changed && (erasesDisk
			|| (partition != NULL && !partition->freeSpace))) {
		BString place = erasesDisk ? diskName
			: BString(B_TRANSLATE("the chosen partition"));
		BString gone;
		gone.SetToFormat(stage == R5_STAGE_PREPARE
			? B_TRANSLATE("Anything that was on %s before is probably gone.")
			: B_TRANSLATE("Anything that was on %s before is gone."),
			place.String());
		text << " " << gone;
	}
	fFailureNote->SetText(text.String());

	BString detail;
	if (!canceled) {
		detail.SetToFormat(B_TRANSLATE("Error: %s while %s"),
			strerror(error), doing.String());
	}
	fFailureDetail->SetText(detail.String());
}


void
InstallWindow::_InstallFinished(const BMessage* message)
{
	fInstalling = false;
	fDone = true;
	fDiskChanged = true;
	_SetCancelSemaphore(-1);
	// The password is on the new disk now; it does not stay in the window.
	fAccountPage->ClearPassword();
	// Without an entry in the firmware's start menu, or when BootNext
	// failed, the next start may go to the stick again: Done says where to
	// choose the disk (r5_add_boot_entry(), section 7).
	bool ownFolder = message->GetBool("own folder", false);
	status_t bootEntry = message->GetInt32("boot entry", B_NOT_SUPPORTED);
	bool noEntry = message->GetInt32("boot entry number", -1) < 0;
	if (ownFolder && noEntry) {
		// Next to Windows nothing else starts R5: Windows' start files
		// are not touched (owner, 14 Dec 2026). One command in Windows
		// adds the entry; the time to write it down is the person's, so
		// nothing restarts by itself.
		BString command;
		command.SetToFormat("$id = [regex]::Match((bcdedit /copy "
			"'{bootmgr}' /d 'R5 Operating System'), '(?i)\\{[0-9a-f-]{36}"
			"\\}').Value; bcdedit /set $id path %s; bcdedit /set "
			"'{fwbootmgr}' displayorder $id /addfirst",
			message->GetString("loader", "\\EFI\\R5\\R5X64.EFI"));
		BString text(B_TRANSLATE("R5 couldn't add itself to your computer's "
			"start menu, so Windows still starts by itself. To start R5, "
			"write down this command, start Windows, open PowerShell as "
			"administrator, and type it once:"));
		text << "\n\n" << command;
		fDoneCommand->SetText(text.String());
		fDoneCommand->Show();
		fDoneText->SetText(B_TRANSLATE("Then restart: R5's menu shows "
			"Windows and R5."));
		install_log("Done: no firmware entry next to Windows, the command "
			"for Windows is shown");
		_Show(kScreenDone);
		return;
	}
	if (bootEntry != B_OK) {
		if (ownFolder) {
			fDoneStartMenu->SetText(B_TRANSLATE("If R5 doesn't start, choose "
				"\"R5 Operating System\" in your computer's start menu."));
		}
		fDoneStartMenu->Show();
	}
	// Ten seconds, then the restart (owner, 8 Dec 2026); Restart now does
	// not wait.
	fCountdown = 10;
	_UpdateCountdown();
	BMessage tick(kMsgCountdown);
	fCountdownRunner = new BMessageRunner(BMessenger(this), &tick, 1000000,
		fCountdown);
	if (fCountdownRunner->InitCheck() != B_OK) {
		install_log("Done: no countdown: %s",
			strerror(fCountdownRunner->InitCheck()));
	}
	_Show(kScreenDone);
}


void
InstallWindow::_UpdateCountdown()
{
	// ICU's plural rule, so "1 second" reads right in every language.
	BStringFormat format(B_TRANSLATE("{0, plural, "
		"one{Your computer restarts in # second.} "
		"other{Your computer restarts in # seconds.}}"));
	BString text;
	if (format.InitCheck() != B_OK
		|| format.Format(text, fCountdown) != B_OK) {
		text.SetToFormat("Your computer restarts in %" B_PRId32 " seconds.",
			fCountdown);
	}
	fDoneText->SetText(text.String());
}


// #pragma mark - DriveSetup, the stick and restarting


void
InstallWindow::_LaunchDriveSetup()
{
	status_t status = be_roster->Launch(kDriveSetupSignature);
	if (status != B_OK && status != B_ALREADY_RUNNING) {
		BPath path;
		if (find_directory(B_SYSTEM_APPS_DIRECTORY, &path) == B_OK
			&& path.Append("DriveSetup") == B_OK) {
			entry_ref ref;
			if (get_ref_for_path(path.Path(), &ref) == B_OK)
				status = be_roster->Launch(&ref);
		}
	}
	if (status != B_OK && status != B_ALREADY_RUNNING)
		install_log("DriveSetup: could not start: %s", strerror(status));
}


void
InstallWindow::_SetDriveSetupRunning(bool running)
{
	// While DriveSetup runs the choices are gray; the cards are read
	// again when it quits (answer 24).
	fDriveSetupRunning = running;
	// SystemCheck mounts while DriveSetup changes the disks: it stops, and
	// the scan when DriveSetup quits starts it again.
	if (running) {
		fSystemChecks.Stop();
		_CloseEraseAlert();
	}
	fDriveSetupButton->SetEnabled(!running);
	fBackButton->SetEnabled(!running);
	for (int32 i = 0; BView* child = fPartitionGrid->ChildAt(i); i++) {
		BControl* control = dynamic_cast<BControl*>(child);
		if (control != NULL && running)
			control->SetEnabled(false);
	}
	if (!running && fScreen >= 0 && fScreen <= kScreenOverview)
		_ScanDisks();
	_UpdateNextButton();
}


/*!	The erase question names a disk that DriveSetup may change now: it is
	asked again after that.
*/
void
InstallWindow::_CloseEraseAlert()
{
	for (int32 i = 0; BWindow* window = be_app->WindowAt(i); i++) {
		if (dynamic_cast<EraseAlert*>(window) != NULL)
			window->PostMessage(B_QUIT_REQUESTED);
	}
}


/*!	"Save log": on the USB drive that is connected, or on the one chosen
	from a menu. The installation medium is not offered. Without a USB drive
	the log goes to the medium's Desktop, which other systems cannot read.
*/
void
InstallWindow::_ChooseLogFolder()
{
	CopyTargetList targets;
	external_copy_targets(targets);
	BDiskDevice medium;
	BPartition* partition = NULL;
	if (BDiskDeviceRoster().FindPartitionByMountPoint("/boot", &medium,
			&partition) == B_OK) {
		for (int32 i = targets.CountItems() - 1; i >= 0; i--) {
			if (targets.ItemAt(i)->disk == medium.ID())
				delete targets.RemoveItemAt(i);
		}
	}
	if (targets.CountItems() < 2) {
		_SaveLog(targets.IsEmpty()
			? NULL : targets.ItemAt(0)->path.String());
		return;
	}

	BPopUpMenu* menu = new BPopUpMenu("drives", false, false);
	for (int32 i = 0; i < targets.CountItems(); i++) {
		CopyTarget* target = targets.ItemAt(i);
		BString label;
		label.SetToFormat("%s \xc2\xb7 %s", target->name.String(),
			install_size_string(target->capacity).String());
		BMessage* message = new BMessage(kMsgSaveLog);
		message->AddString("folder", target->path);
		menu->AddItem(new BMenuItem(label.String(), message));
	}
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(fSaveLogButton->ConvertToScreen(
		fSaveLogButton->Bounds().LeftTop()), true, true, true);
}


void
InstallWindow::_SaveLog(const char* folder)
{
	BString savedPath;
	status_t status = install_log_save_copy(folder, savedPath);
	BString text;
	if (status == B_OK && folder != NULL) {
		// The names last, so a "%" in the drive's name is never replaced.
		text = B_TRANSLATE("The log was saved as \"%file%\" on the USB drive "
			"\"%drive%\".");
		text.ReplaceFirst("%file%", BPath(savedPath.String()).Leaf());
		text.ReplaceFirst("%drive%", BPath(folder).Leaf());
	} else if (status == B_OK) {
		text.SetToFormat(B_TRANSLATE("The log was saved as \"%s\"."),
			savedPath.String());
		text << "\n\n" << B_TRANSLATE("It is on the installation media, "
			"which Windows and other systems can't read. To read the log on "
			"another computer, connect a USB drive and choose Save log "
			"again.");
	} else {
		text.SetToFormat(B_TRANSLATE("The log could not be saved: %s"),
			strerror(status));
	}
	BAlert* alert = new BAlert(B_TRANSLATE("Save log"), text.String(),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
		status == B_OK ? B_INFO_ALERT : B_WARNING_ALERT);
	alert->Go(NULL);
}


void
InstallWindow::_Restart()
{
	sync();
	if (geteuid() == 0) {
		// Without touching the disk the stick was on, as Haiku's Installer.
		_kern_shutdown(true);
	}
	status_t status = BRoster::Private().ShutDown(true, false, false);
	if (status != B_OK)
		install_log("Restart: failed: %s", strerror(status));
}


// #pragma mark - Full screen and the pill (step 2)


/*!	Another keymap, from the Location screen or from the pill. A password
	that was typed already is asked again: on the other keyboard the same
	keys give other characters, and Sign in would refuse it (owner, 23 Dec
	2026).
*/
void
InstallWindow::_KeymapChanged()
{
	fLocationPage->FillKeymapMenu();
	bool cleared = fAccountPage->KeymapChanged();
	if (cleared)
		_UpdateNextButton();
	if (cleared && fScreen == kScreenOverview)
		_Show(kScreenAccount);
	else if (cleared && fScreen == kScreenAccount)
		fAccountPage->Focus();
	else if (fScreen == kScreenOverview)
		_FillOverview();
}


/*!	What the person chose so far, for the window that replaces this one in
	a new language. The password is not kept: it is typed again (owner,
	7 Dec 2026).
*/
void
InstallWindow::_SaveState(BMessage& state) const
{
	state.AddInt32("screen", fScreen);
	state.AddInt32("mode", fMode);
	state.AddBool("myself", fMyselfCard->Value() == B_CONTROL_ON);
	state.AddBool("nextTo", fNextToWindows);
	state.AddBool("choseOther", fChoseOther);
	state.AddInt32("disk", fChosenDisk);
	state.AddInt32("partition", fChosenPartition);
	state.AddInt64("offset", fChosenOffset);
	fAccountPage->SaveState(state);
	state.AddBool("backup", fBackupTick->Value() == B_CONTROL_ON);
	fLocationPage->SaveState(state);
	state.AddBool("diskChanged", fDiskChanged);
	if (fScreen == kScreenFailed)
		state.AddMessage("failure", &fFailure);
}


void
InstallWindow::_RestoreState(const BMessage& state)
{
	fMode = state.GetInt32("mode", R5_INSTALL_ERASE_DISK);
	if (state.GetBool("myself", false))
		fMyselfCard->SetValue(B_CONTROL_ON);
	fNextToWindows = state.GetBool("nextTo", false);
	fChoseOther = state.GetBool("choseOther", false);
	if (fNextToWindows)
		fNextToCard->SetValue(B_CONTROL_ON);
	fChosenDisk = state.GetInt32("disk", -1);
	fChosenPartition = state.GetInt32("partition", -1);
	fChosenOffset = state.GetInt64("offset", -1);
	fAccountPage->RestoreState(state);
	fBackupTick->SetValue(state.GetBool("backup", false)
		? B_CONTROL_ON : B_CONTROL_OFF);
	fDiskChanged = state.GetBool("diskChanged", false);
	fLocationPage->RestoreState(state);

	int32 screen = state.GetInt32("screen", kScreenBefore);
	if (screen == kScreenFailed
		&& state.FindMessage("failure", &fFailure) != B_OK) {
		screen = kScreenOverview;
	}
	// The password is not saved across a language change: back to the
	// account screen to type it again (audit 9 Dec, A11).
	if (screen == kScreenOverview)
		screen = kScreenAccount;
	if ((screen < kScreenHow || screen > kScreenOverview)
		&& screen != kScreenFailed) {
		screen = kScreenBefore;
	}
	if (screen != kScreenBefore)
		_ScanDisks();
	if (screen == kScreenFailed)
		_FillFailure();
	fAccountPage->UsernameChanged();
	_Show(screen);
}


/*!	A new language from the pill: this window gives way to one built in
	that language, on the same screen. Whenever no disk is written: while
	the disk is written and after it, the pill grays the language out.
*/
void
InstallWindow::_Rebuild()
{
	if (fInstalling || fDone)
		return;
	// Locale Kit says B_LOCALE_CHANGED for the formats as well.
	if (_PreferredLanguage() == fLanguage)
		return;

	// An open question belongs to this window: it goes with it.
	_CloseEraseAlert();

	// The new window starts its own check: this one's stops first, so two
	// never work on the same disk.
	fSystemChecks.Stop();
	BMessage state;
	_SaveState(state);
	new InstallWindow(&state);
	Quit();
}


BString
InstallWindow::_PreferredLanguage()
{
	BMessage languages;
	BLocaleRoster::Default()->GetPreferredLanguages(&languages);
	return BString(languages.GetString("language", ""));
}


/*!	Tells Deskbar's installer pill what may change now: "busy" while the
	disk is written and after it (the pebble menu's items gray out), and
	"language" while the window can be built again in another language.
*/
void
InstallWindow::_TellDeskbar()
{
	if (!install_full_screen())
		return;
	BMessage message(R5_INSTALLER_BUSY);
	message.AddBool("busy", fInstalling || fDone);
	message.AddBool("language", !fInstalling && !fDone);
	BMessenger(kDeskbarSignature).SendMessage(&message);
}


/*!	"Try R5 without installing" from the pill's menu (owner, 7 Dec 2026).
	Cancel is the default. The second sentence is said only while it is
	true.
*/
void
InstallWindow::_AskToTryR5()
{
	if (fInstalling || fDone)
		return;
	for (int32 i = 0; BWindow* window = be_app->WindowAt(i); i++) {
		if (dynamic_cast<EraseAlert*>(window) != NULL)
			return;
	}

	BString text(B_TRANSLATE("The installer closes."));
	if (!fDiskChanged) {
		text << " ";
		text << B_TRANSLATE("Nothing has been written to your disks.");
	}
	EraseAlert* alert = new EraseAlert(this,
		B_TRANSLATE("Try R5 without installing?"), text.String(), NULL,
		B_TRANSLATE("Try R5"), BMessenger(this), new BMessage(kMsgTryR5),
		"dialog-information");
	alert->Show();
}


/*!	Test only (scripts/qemu-installer-account.py): an install that erases
	one disk without the screens and without the erase question. Nothing
	happens unless the environment has R5_INSTALLER_TEST, which no R5
	program sets: it names a file of root's, a regular file of mode 0600
	with one link, with the lines "disk-bytes=<exact size of the disk>",
	"login=", "name=" and "password=". The file is read once and removed
	at once, so the password never reaches the new disk; it goes only into
	the window's fields, as when a person types it, and never into the log.
*/
void
InstallWindow::_TestInstall()
{
	const char* path = getenv("R5_INSTALLER_TEST");
	if (path == NULL || fInstalling || fDone || geteuid() != 0)
		return;
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0) {
		install_log("Install: test file not readable: %s", strerror(errno));
		return;
	}
	struct stat st;
	char buffer[1024];
	ssize_t length = -1;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0
		&& (st.st_mode & 07777) == 0600 && st.st_nlink == 1
		&& st.st_size < (off_t)sizeof(buffer)) {
		length = read(fd, buffer, sizeof(buffer) - 1);
	}
	close(fd);
	unlink(path);
	if (length <= 0) {
		install_log("Install: test file refused (owner, mode, links or "
			"size)");
		return;
	}
	buffer[length] = '\0';

	// Parsed in place; the buffer is wiped after.
	off_t diskBytes = -1;
	// "mode=next-to-windows" (14 Dec 2026): the largest free space on the
	// disk with Windows, as "Install next to Windows" would choose it.
	bool nextToWindows = false;
	BString login;
	BString name;
	BString password;
	char* next = NULL;
	for (char* line = strtok_r(buffer, "\n", &next); line != NULL;
			line = strtok_r(NULL, "\n", &next)) {
		if (strncmp(line, "disk-bytes=", 11) == 0)
			diskBytes = strtoll(line + 11, NULL, 10);
		else if (strcmp(line, "mode=next-to-windows") == 0)
			nextToWindows = true;
		else if (strncmp(line, "login=", 6) == 0)
			login.SetTo(line + 6);
		else if (strncmp(line, "name=", 5) == 0)
			name.SetTo(line + 5);
		else if (strncmp(line, "password=", 9) == 0)
			password.SetTo(line + 9);
	}
	BSecurityKit::BSecureBuffer::WipeMemory(buffer, sizeof(buffer));

	_ScanDisks();
	InstallDisk* disk = NULL;
	for (int32 i = 0; i < fDisks.CountDisks(); i++) {
		InstallDisk* candidate = fDisks.DiskAt(i);
		bool usable = nextToWindows
			? candidate->nextToWindows : candidate->selectable;
		if (candidate->size == diskBytes && usable) {
			if (disk != NULL) {
				disk = NULL;
				break;
			}
			disk = candidate;
		}
	}
	install_log("Install: test switch, disk of %" B_PRIdOFF " bytes: %s",
		diskBytes, disk != NULL ? disk->path.String() : "not exactly one");
	if (disk == NULL || login.IsEmpty() || password.IsEmpty()) {
		BSecurityKit::BSecureBuffer::WipeMemory(password.LockBuffer(0),
			password.Length());
		password.UnlockBuffer();
		return;
	}

	InstallPartition* space = NULL;
	for (int32 i = 0; nextToWindows && i < disk->partitions.CountItems();
			i++) {
		InstallPartition* card = disk->partitions.ItemAt(i);
		if (card->freeSpace && card->selectable
			&& (space == NULL || card->size > space->size)) {
			space = card;
		}
	}
	if (nextToWindows && space == NULL) {
		install_log("Install: test switch, no free space next to Windows");
		BSecurityKit::BSecureBuffer::WipeMemory(password.LockBuffer(0),
			password.Length());
		password.UnlockBuffer();
		return;
	}

	fMode = nextToWindows ? R5_INSTALL_PARTITION : R5_INSTALL_ERASE_DISK;
	fNextToWindows = nextToWindows;
	fChosenDisk = disk->id;
	fChosenPartition = -1;
	fChosenOffset = space != NULL ? space->offset : -1;
	fAccountPage->SetAccount(name.String(), login.String(),
		password.String());
	BSecurityKit::BSecureBuffer::WipeMemory(password.LockBuffer(0),
		password.Length());
	password.UnlockBuffer();
	_StartInstall(NULL);
}


// #pragma mark - Messages


void
InstallWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgHowChosen:
			fChoseOther = fNextToCard->Value() != B_CONTROL_ON;
			_UpdateNextButton();
			break;
		case kMsgBackupTicked:
			_UpdateNextButton();
			break;
		case kMsgDiskChosen:
		{
			partition_id id = message->GetInt32("id", -1);
			if (id != fChosenDisk) {
				fChosenDisk = id;
				fChosenPartition = -1;
				fChosenOffset = -1;
				_ClearBackupTick();
			}
			_UpdateNextButton();
			break;
		}
		case kMsgPartitionChosen:
		{
			InstallDisk* disk = _ChosenDisk();
			InstallPartition* partition = disk != NULL
				? disk->partitions.ItemAt(message->GetInt32("index", -1))
				: NULL;
			if (partition != NULL && partition->selectable) {
				partition_id chosen = partition->freeSpace ? -1 : partition->id;
				off_t offset = partition->freeSpace ? partition->offset : -1;
				if (chosen != fChosenPartition || offset != fChosenOffset)
					_ClearBackupTick();
				fChosenPartition = chosen;
				fChosenOffset = offset;
			}
			_UpdateNextButton();
			break;
		}
		case kMsgNext:
			_Next();
			break;
		case kMsgBack:
			_Back();
			break;
		case kMsgCancel:
			PostMessage(B_QUIT_REQUESTED);
			break;
		case kMsgChange:
			// "Change" leads to another choice: the tick was for this one.
			_ClearBackupTick();
			_Show(message->GetInt32("screen", kScreenHow));
			break;
		case kMsgNameChanged:
			fAccountPage->NameChanged();
			_UpdateNextButton();
			break;
		case kMsgUsernameChanged:
			fAccountPage->UsernameChanged();
			_UpdateNextButton();
			break;
		case kMsgPasswordChanged:
			fAccountPage->PasswordChanged();
			_UpdateNextButton();
			break;
		case kMsgZoneSearch:
			fLocationPage->FillZoneList();
			break;
		case kMsgZoneChosen:
			fLocationPage->ZoneChosen();
			_UpdateNextButton();
			break;
		case kMsgKeymapChosen:
			fLocationPage->KeymapChosen(message);
			break;
		case kMsgTestInstall:
			_TestInstall();
			break;
		case B_KEY_MAP_LOADED:
			_KeymapChanged();
			break;
		case kMsgEraseConfirmed:
			_StartInstall(message);
			break;
		case kMsgStop:
			_AskToStop();
			break;
		case kMsgSaveLog:
			if (message->HasString("folder"))
				_SaveLog(message->GetString("folder"));
			else
				_ChooseLogFolder();
			break;
		case kMsgRestart:
			_Restart();
			break;
		case kMsgDriveSetup:
			_LaunchDriveSetup();
			break;

		case R5_INSTALL_REBUILD:
			_Rebuild();
			break;
		case R5_INSTALLER_TRY_R5:
			_AskToTryR5();
			break;
		case kMsgTryR5:
		{
			if (fInstalling || fDone)
				break;
			// The installer quits and the desktop of the installation
			// media starts (InstallerApp::Quit()).
			BMessage quit(B_QUIT_REQUESTED);
			quit.AddBool("try_r5", true);
			be_app->PostMessage(&quit);
			break;
		}

		case MSG_STATUS_MESSAGE:
		{
			int64 total;
			if (message->FindInt64("bytes total", &total) == B_OK) {
				_ShowProgress(message->GetInt64("bytes done", 0), total,
					message->GetInt64("elapsed", 0),
					message->GetInt32("part", 0),
					message->GetInt32("parts", 1));
			} else {
				const char* status;
				if (message->FindString("status", &status) == B_OK)
					fProgress->SetTo(fProgress->CurrentValue(), status, "");
			}
			break;
		}
		case MSG_RESET:
			_InstallStopped(message);
			break;
		case MSG_INSTALL_FINISHED:
			_InstallFinished(message);
			break;
		case kMsgCountdown:
			if (!fDone || fCountdown <= 0)
				break;
			fCountdown--;
			if (fCountdown > 0) {
				_UpdateCountdown();
				break;
			}
			install_log("Done: restarting after the countdown");
			_Restart();
			break;

		case kMsgSystemsChecked:
			fSystemChecks.SetResult(message);
			if (fInstalling || fDone || fScreen > kScreenOverview)
				break;
			fSystemChecks.Apply(fDisks);
			_DisksChanged();
			// The answer came after the disk was chosen: back to the disks,
			// which say why this one cannot be used.
			if (fMode != R5_INSTALL_ERASE_DISK && fScreen > kScreenDisk
				&& _ChosenDisk() != NULL && _ChosenDisk()->windowsAsleep) {
				_Show(kScreenDisk);
			}
			break;
		case kMsgChecksDone:
			fSystemChecks.ThreadDone(message);
			// Disks that were found while it ran.
			if (!fInstalling && !fDone && fScreen <= kScreenOverview)
				_CheckSystems();
			break;

		case B_DEVICE_UPDATE:
			if (!fDone && !fInstalling && !fDriveSetupRunning
				&& fScreen <= kScreenOverview) {
				_ScanDisks();
			}
			break;

		case B_SOME_APP_LAUNCHED:
		case B_SOME_APP_QUIT:
		{
			const char* signature;
			if (message->FindString("be:signature", &signature) == B_OK
				&& strcasecmp(signature, kDriveSetupSignature) == 0) {
				_SetDriveSetupRunning(message->what == B_SOME_APP_LAUNCHED);
			}
			break;
		}

		case B_WINDOW_EFFECTS_CHANGED:
			PostMessage(message, fPulse);
			break;

		default:
			BWindow::MessageReceived(message);
	}
}


bool
InstallWindow::QuitRequested()
{
	if (fInstalling) {
		_AskToStop();
		return false;
	}
	if (fDone && !ShuttingDown()) {
		// The installation is complete: closing the window restarts. When
		// Shut down in the pill closes it, the computer goes off (#5915).
		_Restart();
		return false;
	}
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


/*static*/ bool
InstallWindow::ShuttingDown()
{
	bool inProgress = false;
	return BRoster::Private().IsShutDownInProgress(&inProgress) == B_OK
		&& inProgress;
}
