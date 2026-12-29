/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Printers page, built from what R5 and Haiku already have
 * (generated/PRINTERS-INVENTORY.md): BCardStrip for the printer cards,
 * FilledBox for the boxes, BStatusBar for the ink, Haiku's JobListView (with
 * a libprintutils Folder) for the print jobs, Haiku's ActivePrinterName()
 * for the printer a job goes to, and the window's lock for what needs an
 * administrator.
 */


#include "PrintersPage.h"

#include <AdminLock.h>
#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardStrip.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <LayoutItem.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <NodeInfo.h>
#include <NodeMonitor.h>
#include <OverlayScrollView.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <R5Admin.h>
#include <R5Icons.h>
#include <R5IconView.h>
#include <R5UI.h>
#include <RadioButton.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StatusBar.h>
#include <Url.h>
#include <StringList.h>
#include <StringView.h>
#include <fs_attr.h>

#include <algorithm>
#include <string.h>

#include <pr_server.h>
#include <Jobs.h>
#include <PrintAddOnServerProtocol.h>
#include <R5PrintServer.h>

#include "Globals.h"
#include "JobListView.h"
#include "Messages.h"
#include "NetworkPage.h"
#include "PrintersWindows.h"
#include "RenameWindow.h"
#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include "default_star.inc"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Printers"


static const uint32 kMsgCardSelected = 'prCS';
static const uint32 kMsgAddCard = 'prAC';
static const uint32 kMsgDetails = 'prDt';
static const uint32 kMsgRename = 'prRn';
static const uint32 kMsgDoRename = 'prRd';
static const uint32 kMsgDriver = 'prDv';
static const uint32 kMsgRemove = 'prRm';
static const uint32 kMsgRemoveConfirmed = 'prRc';
static const uint32 kMsgTestPage = 'prTp';
static const uint32 kMsgAlwaysUse = 'prAU';
static const uint32 kMsgLastUsed = 'prLU';
static const uint32 kMsgFixedPrinter = 'prFP';
static const uint32 kMsgWatchTick = 'prWT';
static const uint32 kMsgWebPage = 'prWP';
static const uint32 kMsgCancelAll = 'prCA';
static const uint32 kMsgPause = 'prPs';
static const uint32 kMsgReload = 'prRL';
static const uint32 kMsgTrust = 'prTC';
static const uint32 kMsgTrustConfirmed = 'prTD';

static const char* kPdfDriver = "PDF Writer";


static BString
printers_folder()
{
	BPath path;
	if (find_directory(B_USER_PRINTERS_DIRECTORY, &path) != B_OK)
		return BString();
	return BString(path.Path());
}


static bool
has_reason(const BString& reasons, const char* reason)
{
	BString padded(",");
	padded << reasons << ",";
	BString wanted(",");
	wanted << reason << ",";
	return padded.FindFirst(wanted) >= 0;
}


//! "#rrggbb" from IPP marker-colors.
static rgb_color
parse_color(const BString& text, rgb_color fallback)
{
	if (text.Length() != 7 || text[0] != '#')
		return fallback;
	BString hex(text.String() + 1);
	uint32 value = 0;
	for (int32 i = 0; i < hex.Length(); i++) {
		char c = hex[i];
		int digit;
		if (c >= '0' && c <= '9')
			digit = c - '0';
		else if (c >= 'a' && c <= 'f')
			digit = c - 'a' + 10;
		else if (c >= 'A' && c <= 'F')
			digit = c - 'A' + 10;
		else
			return fallback;
		value = value * 16 + digit;
	}
	return make_color((value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff);
}


//! A printer name is a folder name: not empty, no "/".
static bool
printer_name_ok(const char* name)
{
	BString text(name);
	text.Trim();
	return text.Length() > 0 && text.Length() < B_FILE_NAME_LENGTH
		&& text.FindFirst('/') < 0 && text != "." && text != "..";
}


static void
set_hidden(BView* view, bool hidden)
{
	// IsHidden(view): the view's own state, also while the page is hidden.
	if (hidden && !view->IsHidden(view))
		view->Hide();
	else if (!hidden && view->IsHidden(view))
		view->Show();
}


//	#pragma mark - PageSpoolFolder


/*!	The job folder of the chosen printer, watched by libprintutils' Folder
	as Haiku's Printers program does (SpoolFolder), for the page's
	JobListView.
*/
class PageSpoolFolder : public Folder {
public:
	PageSpoolFolder(BLooper* looper, const BDirectory& spoolDir,
		JobListView* list, PrintersPage* page)
		:
		Folder(NULL, looper, spoolDir),
		fList(list),
		fPage(page)
	{
	}

protected:
	virtual void Notify(Job* job, int kind)
	{
		switch (kind) {
			case kJobAdded:
				fList->AddJob(job);
				break;
			case kJobRemoved:
				fList->RemoveJob(job);
				break;
			case kJobAttrChanged:
				fList->UpdateJob(job);
				break;
		}
		fPage->JobsChanged();
	}

private:
	JobListView*	fList;
	PrintersPage*	fPage;
};


//	#pragma mark - PrinterInfo


PrinterInfo::PrinterInfo()
	:
	checked(false),
	paused(false),
	isDefault(false),
	jobs(0)
{
}


bool
PrinterInfo::IsPdf() const
{
	return driver == kPdfDriver;
}


bool
PrinterInfo::IsToFile() const
{
	return transport == R5_PRINT_TO_FILE_TRANSPORT;
}


int32
PrinterInfo::StatusLevel() const
{
	if (IsPdf())
		return 0;
	if (newCertificate.Length() > 0)
		return 2;
	if (paused)
		return 1;
	if (IsToFile())
		return 0;
	if (transport != "IPP" || !checked)
		return 3;
	if (has_reason(reasons, "media-empty") || has_reason(reasons, "media-needed")
		|| has_reason(reasons, "media-jam") || has_reason(reasons, "offline")
		|| state == "stopped" || state == "offline") {
		return 2;
	}
	if (has_reason(reasons, "marker-supply-low")
		|| has_reason(reasons, "toner-low")) {
		return 1;
	}
	return 0;
}


BString
PrinterInfo::StatusText() const
{
	if (newCertificate.Length() > 0)
		return B_TRANSLATE("Certificate changed");
	if (paused)
		return B_TRANSLATE("Paused");
	if (IsPdf() || IsToFile())
		return B_TRANSLATE("Ready");
	if (transport != "IPP" || !checked)
		return B_TRANSLATE("Status unknown");
	if (has_reason(reasons, "offline") || state == "offline")
		return B_TRANSLATE("Offline");
	if (has_reason(reasons, "media-jam"))
		return B_TRANSLATE("Paper jam");
	if (has_reason(reasons, "media-empty") || has_reason(reasons, "media-needed"))
		return B_TRANSLATE("Out of paper");
	if (state == "stopped")
		return B_TRANSLATE("Stopped");
	if (state == "printing")
		return B_TRANSLATE("Printing");
	if (has_reason(reasons, "marker-supply-low")
		|| has_reason(reasons, "toner-low")) {
		return B_TRANSLATE("Low on ink");
	}
	return B_TRANSLATE("Ready");
}


BString
PrinterInfo::Connection() const
{
	if (transport == "USB Port")
		return B_TRANSLATE("USB");
	if (IsToFile())
		return B_TRANSLATE("File");
	if (transport == "IPP" || transport == "LPR"
		|| transport == "HP JetDirect") {
		return B_TRANSLATE("Network");
	}
	return BString();
}


BString
PrinterInfo::WebPage() const
{
	BString page = ipp.GetString("printer-more-info", "");
	if (page.StartsWith("http://") || page.StartsWith("https://"))
		return page;
	// A network printer without one: its own address, as Windows does.
	if (transport != "IPP")
		return BString();
	BUrl url(address.String(), true);
	if (!url.IsValid() || !url.HasHost())
		return BString();
	page = "http://";
	page << url.Host() << "/";
	return page;
}


BString
PrinterInfo::Model() const
{
	BString model = ipp.GetString("printer-make-and-model", "");
	if (model.Length() == 0)
		model = driver;
	return model;
}


//	#pragma mark - PrintersPage


static BBitmap*
default_star()
{
	// as high as the capitals of the printer's name, beside it
	font_height nameHeight;
	r5_settings_bold_font()->GetHeight(&nameHeight);
	return r5_vector_icon_bitmap(kDefaultStarIcon, sizeof(kDefaultStarIcon),
		roundf(nameHeight.ascent * 1.1f));
}


PrintersPage::PrintersPage(SettingsContext* context)
	:
	BGroupView("printers page", B_VERTICAL, 0),
	fContext(context),
	fHaveRevert(false),
	fSpool(NULL),
	fWatchRunner(NULL)
{
	float unit = network_unit();
	rgb_color fill = network_box_fill();

	// The printers: a card each, and "Add a printer" at the end.
	fCards = new BAppearanceKit::BCardStrip("printers",
		new BMessage(kMsgCardSelected));
	fCards->SetEndAction(B_TRANSLATE("Add a printer"),
		new BMessage(kMsgAddCard));

	// The chosen printer.
	fName = new BStringView("printer name", "");
	fName->SetFont(r5_settings_bold_font());
	// "Default" beside the name, after HaikuDepot's blue star: the same
	// star as on the card's picture.
	BBitmap* star = default_star();
	BAppearanceKit::BIconView* starIcon
		= new BAppearanceKit::BIconView("default star", star);
	delete star;
	BStringView* starText = new BStringView("default text",
		B_TRANSLATE("Default"));
	starText->SetHighUIColor(B_CONTROL_HIGHLIGHT_COLOR);
	starText->SetFont(r5_settings_bold_font());
	BGroupView* starGroup = new BGroupView(B_HORIZONTAL, unit * 3);
	starIcon->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_CENTER));
	starGroup->GroupLayout()->AddView(starIcon);
	starGroup->GroupLayout()->AddView(starText);
	fStar = starGroup;
	fModel = new BStringView("printer model", "");
	fModel->SetHighColor(network_quiet_color(130));
	fDetailsButton = new BButton("details", B_TRANSLATE("Details…"),
		new BMessage(kMsgDetails));
	// As Windows: the printer's own web page, the queue's Cancel all and
	// Pause printing.
	fWebPage = new BButton("web page", B_TRANSLATE("Printer web page"),
		new BMessage(kMsgWebPage));
	fCancelAll = new BButton("cancel all", B_TRANSLATE("Cancel all"),
		new BMessage(kMsgCancelAll));
	fPause = new BButton("pause", B_TRANSLATE("Pause printing"),
		new BMessage(kMsgPause));
	fInk = new BGroupView("ink", B_HORIZONTAL, unit * 14);
	// An ipps:// printer that shows another certificate than the first
	// time gets nothing until an administrator trusts the new one.
	BStringView* certificateText = new BStringView("certificate text",
		B_TRANSLATE("The printer's security certificate has changed. Nothing "
			"is sent to it until you trust the new one."));
	certificateText->SetHighUIColor(B_FAILURE_COLOR);
	fTrust = new BButton("trust", B_TRANSLATE("Trust new certificate…"),
		new BMessage(kMsgTrust));
	fCertificateRow = new BGroupView("certificate", B_HORIZONTAL, unit * 6);
	fCertificateRow->SetViewColor(fill);
	BLayoutBuilder::Group<>(fCertificateRow)
		.Add(certificateText)
		.AddGlue()
		.Add(fTrust);
	fJobs = new JobListView("jobs");
	fJobs->SetRowButtons(true);
	fJobsScroll = new BAppearanceKit::BOverlayScrollView("jobs scroll", fJobs);
	fTestPage = new BButton("test page", B_TRANSLATE("Print test page"),
		new BMessage(kMsgTestPage));
	fRename = new BButton("rename", B_TRANSLATE("Rename…"),
		new BMessage(kMsgRename));
	fDriver = new BButton("driver", B_TRANSLATE("Change driver…"),
		new BMessage(kMsgDriver));
	fRemove = new BButton("remove", B_TRANSLATE("Remove…"),
		new BMessage(kMsgRemove));

	BStringView* jobsTitle = new BStringView("jobs title",
		B_TRANSLATE("Print jobs"));
	jobsTitle->SetFont(r5_settings_bold_font());

	FilledBox* details = new FilledBox("printer box");
	BGroupView* detailsGroup = new BGroupView(B_VERTICAL, unit * 8);
	detailsGroup->SetViewColor(fill);
	BLayoutBuilder::Group<>(detailsGroup)
		.SetInsets(unit * 14, unit * 10, unit * 14, unit * 10)
		.AddGroup(B_HORIZONTAL, unit * 10)
			.Add(fName)
			.Add(fStar)
			.Add(fModel)
			.AddGlue()
			.Add(fWebPage)
			.Add(fDetailsButton)
			.End()
		.Add(fCertificateRow)
		.Add(fInk)
		.AddGroup(B_VERTICAL, unit * 4)
			.AddGroup(B_HORIZONTAL)
				.Add(jobsTitle)
				.AddGlue()
				.Add(fCancelAll)
				.End()
			.Add(fJobsScroll)
			.End()
		.AddGroup(B_HORIZONTAL, unit * 6)
			.Add(fTestPage)
			.Add(fPause)
			.Add(fRename)
			.Add(fDriver)
			.Add(fRemove)
			.AddGlue()
			.End();
	details->AddChild(detailsGroup);

	// The account's own default printer.
	BStringView* defaultTitle = new BStringView("default title",
		B_TRANSLATE("Default printer"));
	defaultTitle->SetFont(r5_settings_bold_font());
	fAlwaysUse = new BRadioButton("always use", B_TRANSLATE("Always use"),
		new BMessage(kMsgAlwaysUse));
	fLastUsed = new BRadioButton("last used",
		B_TRANSLATE("The printer I used last"), new BMessage(kMsgLastUsed));
	fDefaultMenu = new BPopUpMenu("printer");
	fDefaultField = new BMenuField("fixed printer", NULL, fDefaultMenu);

	// One line: every part centred on it, so the texts share a baseline
	// (owner, 30 Nov 2026).
	BAlignment centred(B_ALIGN_LEFT, B_ALIGN_VERTICAL_CENTER);
	defaultTitle->SetExplicitAlignment(centred);
	fAlwaysUse->SetExplicitAlignment(centred);
	fDefaultField->SetExplicitAlignment(centred);
	fLastUsed->SetExplicitAlignment(centred);

	FilledBox* defaultBox = new FilledBox("default box");
	BGroupView* defaultGroup = new BGroupView(B_HORIZONTAL, unit * 14);
	defaultGroup->SetViewColor(fill);
	BLayoutBuilder::Group<>(defaultGroup)
		.SetInsets(unit * 14, unit * 8, unit * 14, unit * 8)
		.Add(defaultTitle)
		.AddGroup(B_HORIZONTAL, unit * 4)
			.Add(fAlwaysUse)
			.Add(fDefaultField)
			.End()
		.Add(fLastUsed)
		.AddGlue();
	defaultBox->AddChild(defaultGroup);

	BLayoutBuilder::Group<>(this, B_VERTICAL, unit * 10)
		.Add(fCards)
		.Add(details)
		.Add(defaultBox)
		.AddGlue();

	_Reload();
}


PrintersPage::~PrintersPage()
{
	delete fWatchRunner;
}


void
PrintersPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	// Every view in a box on the box fill, the text included.
	rgb_color fill = network_box_fill();
	BView* onFill[] = { fName, fStar, FindView("default star"),
		FindView("default text"), fModel, fInk, fAlwaysUse, fLastUsed,
		fDefaultField, FindView("jobs title"), FindView("default title"),
		FindView("certificate text") };
	for (size_t i = 0; i < sizeof(onFill) / sizeof(onFill[0]); i++) {
		if (onFill[i] == NULL)
			continue;
		onFill[i]->SetViewColor(fill);
		onFill[i]->SetLowColor(fill);
	}
	fJobs->SetViewUIColor(B_LIST_BACKGROUND_COLOR);
}


void
PrintersPage::AllAttached()
{
	BGroupView::AllAttached();
	BMessenger self(this);
	fCards->SetTarget(this);
	fDetailsButton->SetTarget(this);
	fWebPage->SetTarget(this);
	fCancelAll->SetTarget(this);
	fPause->SetTarget(this);
	fTestPage->SetTarget(this);
	fRename->SetTarget(this);
	fDriver->SetTarget(this);
	fRemove->SetTarget(this);
	fTrust->SetTarget(this);
	fAlwaysUse->SetTarget(this);
	fLastUsed->SetTarget(this);
	fDefaultMenu->SetTargetForItems(this);
	// JobListView aims at the window when it is attached; the page takes
	// its Cancel clicks.
	fJobs->SetTarget(this);

	_Watch();
	_ShowJobs();
	// While the page is open, print_server asks network printers how they
	// are (docs/PRINTERS.md, "Status"): once now and every 30 seconds.
	BMessage tick(kMsgWatchTick);
	fWatchRunner = new BMessageRunner(self, &tick, 30000000);
	MessageReceived(&tick);
	_SyncLock();
}


void
PrintersPage::SaveOpened(BMessage* state) const
{
	state->AddString("selected", fSelectedName);
	if (fHaveRevert)
		state->AddMessage("opened", &fRevertChoice);
}


void
PrintersPage::RestoreOpened(const BMessage& state)
{
	BMessage opened;
	if (state.FindMessage("opened", &opened) == B_OK) {
		fRevertChoice = opened;
		fHaveRevert = true;
	}
	fSelectedName = state.GetString("selected", "");
	_Reload();
}


void
PrintersPage::DetachedFromWindow()
{
	stop_watching(BMessenger(this));
	delete fWatchRunner;
	fWatchRunner = NULL;
	fJobs->SetSpoolFolder(NULL);
	delete fSpool;
	fSpool = NULL;
	BGroupView::DetachedFromWindow();
}


bool
PrintersPage::_Admin() const
{
	return fContext != NULL && fContext->AdminChangeAllowed();
}


PrinterInfo*
PrintersPage::_Selected() const
{
	return fPrinters.ItemAt(fCards->CurrentSelection());
}


status_t
PrintersPage::_Send(BMessage& request, BMessage* reply)
{
	BMessage answer;
	if (reply == NULL)
		reply = &answer;
	status_t status = r5_admin_send(BMessenger(PSRV_SIGNATURE_TYPE), &request,
		reply);
	if (status == B_OK)
		status = reply->GetInt32("status", B_ERROR);
	return status;
}


void
PrintersPage::_Error(const char* what, status_t status)
{
	BString text(what);
	text << "\n" << strerror(status);
	BAlert* alert = new BAlert(B_TRANSLATE("Printers"), text.String(),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->Go(NULL);
}


/*!	The account's own choice, from its own settings. Without one: always
	the printer print_server gives a job now (the administrator's default).
*/
void
PrintersPage::_ReadMyDefault()
{
	fChoice.MakeEmpty();
	if (fContext != NULL)
		fContext->ReadSettings(R5_PRINTERS_SETTINGS_ID, fChoice);
	fMode = fChoice.GetString("mode", R5_PSRV_DEFAULT_FIXED);
	fFixed = fChoice.GetString("printer", "");
	// The printer a print job of this account goes to now, by the same
	// rule as BPrintJob (which names it in its requests): the one used last
	// or the fixed one when that printer is there, else print_server's
	// default for everyone, as Haiku's Printers program asks for it.
	fEffective = "";
	BString mode = fChoice.GetString("mode", "");
	BString wanted = mode == R5_PSRV_DEFAULT_LAST_USED
		? BString(fChoice.GetString("last used", "")) : fFixed;
	if (mode == R5_PSRV_DEFAULT_LAST_USED && wanted.Length() == 0)
		wanted = fFixed;
	if (mode.Length() > 0 && wanted.Length() > 0
		&& BEntry(BPath(printers_folder().String(), wanted.String()).Path())
			.Exists()) {
		fEffective = wanted;
	}
	if (fEffective.Length() == 0)
		fEffective = ActivePrinterName();
	if (!fHaveRevert) {
		fRevertChoice = fChoice;
		fHaveRevert = true;
	}
}


static int
compare_printers(const PrinterInfo* a, const PrinterInfo* b)
{
	// The account's default first, Save as PDF last, the others by name.
	if (a->isDefault != b->isDefault)
		return a->isDefault ? -1 : 1;
	if (a->IsPdf() != b->IsPdf())
		return a->IsPdf() ? 1 : -1;
	return a->name.ICompare(b->name);
}


void
PrintersPage::_ReadPrinters()
{
	fPrinters.MakeEmpty();
	BDirectory folder(printers_folder().String());
	BEntry entry;
	while (folder.GetNextEntry(&entry) == B_OK) {
		BNode node(&entry);
		char type[B_MIME_TYPE_LENGTH];
		if (BNodeInfo(&node).GetType(type) != B_OK
			|| strcmp(type, PSRV_PRINTER_FILETYPE) != 0) {
			continue;
		}
		PrinterInfo* info = new PrinterInfo;
		char name[B_FILE_NAME_LENGTH];
		entry.GetName(name);
		info->name = name;
		node.ReadAttrString(PSRV_PRINTER_ATTR_DRV_NAME, &info->driver);
		node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT, &info->transport);
		node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT_ADDR, &info->address);
		info->checked = node.ReadAttrString(R5_PSRV_PRINTER_ATTR_STATE,
			&info->state) == B_OK;
		int32 paused = 0;
		info->paused = node.ReadAttr(R5_PSRV_PRINTER_ATTR_PAUSED, B_INT32_TYPE,
			0, &paused, sizeof(paused)) == sizeof(paused) && paused != 0;
		node.ReadAttrString(R5_PSRV_PRINTER_ATTR_REASONS, &info->reasons);
		node.ReadAttrString(R5_PSRV_PRINTER_ATTR_CERT, &info->certificate);
		node.ReadAttrString(R5_PSRV_PRINTER_ATTR_CERT_NEW,
			&info->newCertificate);
		attr_info attrInfo;
		if (node.GetAttrInfo(R5_PSRV_PRINTER_ATTR_IPP, &attrInfo) == B_OK
			&& attrInfo.size > 0 && attrInfo.size < 1024 * 1024) {
			char* buffer = new char[attrInfo.size];
			if (node.ReadAttr(R5_PSRV_PRINTER_ATTR_IPP, B_MESSAGE_TYPE, 0,
					buffer, attrInfo.size) == attrInfo.size) {
				info->ipp.Unflatten(buffer, attrInfo.size);
			}
			delete[] buffer;
		}
		node.GetNodeRef(&info->node);
		info->jobs = BDirectory(&entry).CountEntries();
		info->isDefault = info->name == fEffective;
		fPrinters.AddItem(info);
	}
	fPrinters.SortItems(&compare_printers);
}


void
PrintersPage::_FillCards()
{
	fCards->MakeEmpty();
	BSize pictureSize = fCards->PictureSize();
	float side = std::min(pictureSize.width, pictureSize.height);
	for (int32 i = 0; i < fPrinters.CountItems(); i++) {
		PrinterInfo* info = fPrinters.ItemAt(i);
		BString subtitle(info->StatusText());
		BString connection(info->Connection());
		if (connection.Length() > 0)
			subtitle << " · " << connection;
		BBitmap* picture = r5_mime_icon_bitmap(info->IsPdf()
			? "application/pdf" : PSRV_PRINTER_FILETYPE, side);
		// The default: HaikuDepot's blue star over the lower right of the
		// picture, as the wrench over a preferences icon (owner).
		if (info->isDefault && picture != NULL) {
			r5_icon_apply_overlay(picture, kDefaultStarIcon,
				sizeof(kDefaultStarIcon), 0.5f);
		}
		BAppearanceKit::BCardStripItem* item
			= new BAppearanceKit::BCardStripItem(info->name.String(),
				subtitle.String(), picture);
		delete picture;
		static const rgb_color kDots[] = { { 22, 163, 74, 255 },
			{ 217, 119, 6, 255 }, { 220, 38, 38, 255 },
			{ 148, 163, 184, 255 } };
		item->SetStatusColor(kDots[info->StatusLevel()]);
		float levels[16];
		rgb_color colors[16];
		int32 count = 0;
		int32 level;
		while (count < 16 && info->ipp.FindInt32("marker-levels", count,
				&level) == B_OK) {
			levels[count] = std::max(0, std::min(100, (int)level)) / 100.0f;
			colors[count] = parse_color(info->ipp.GetString("marker-colors",
				count, ""), make_color(60, 60, 60));
			count++;
		}
		item->SetLevels(levels, colors, count);
		fCards->AddItem(item);
	}
}


void
PrintersPage::_Reload()
{
	_ReadMyDefault();
	_ReadPrinters();
	_FillCards();
	int32 select = fPrinters.CountItems() > 0 ? 0 : -1;
	for (int32 i = 0; i < fPrinters.CountItems(); i++) {
		if (fPrinters.ItemAt(i)->name == fSelectedName)
			select = i;
	}
	fCards->Select(select);
	if (_Selected() != NULL)
		fSelectedName = _Selected()->name;
	_ShowSelected();
	_UpdateDefaultRow();
	if (Window() != NULL)
		_Watch();
}


void
PrintersPage::_Watch()
{
	stop_watching(BMessenger(this));
	BEntry folder(printers_folder().String());
	node_ref ref;
	if (folder.GetNodeRef(&ref) == B_OK)
		watch_node(&ref, B_WATCH_DIRECTORY, BMessenger(this));
	for (int32 i = 0; i < fPrinters.CountItems(); i++) {
		// The attributes: the state print_server writes.
		watch_node(&fPrinters.ItemAt(i)->node, B_WATCH_ATTR,
			BMessenger(this));
	}
}


void
PrintersPage::_ShowInk(const PrinterInfo* info)
{
	// The views and the glue after them: a glue left behind would push
	// the next printer's ink to the right.
	BGroupLayout* inkLayout = fInk->GroupLayout();
	while (inkLayout->CountItems() > 0) {
		BLayoutItem* item = inkLayout->RemoveItem((int32)0);
		BView* view = item->View();
		delete item;
		delete view;
	}
	int32 count = 0;
	if (info != NULL) {
		rgb_color fill = network_box_fill();
		float unit = network_unit();
		const char* name;
		for (int32 i = 0; info->ipp.FindString("marker-names", i, &name)
				== B_OK; i++) {
			int32 level = info->ipp.GetInt32("marker-levels", i, -1);
			int32 low = info->ipp.GetInt32("marker-low-levels", i, -1);
			if (level < 0)
				continue;
			level = std::min((int32)100, level);
			BString trailing;
			if (low >= 0 && level <= low)
				trailing.SetToFormat(B_TRANSLATE("%d %% · low"), (int)level);
			else
				trailing.SetToFormat("%d %%", (int)level);
			BStatusBar* bar = new BStatusBar(name, name, trailing.String());
			bar->SetMaxValue(100);
			bar->Update(level);
			bar->SetBarColor(parse_color(info->ipp.GetString("marker-colors",
				i, ""), make_color(60, 60, 60)));
			bar->SetBarHeight(ceilf(unit * 6));
			bar->SetViewColor(fill);
			bar->SetLowColor(fill);
			bar->SetExplicitMinSize(BSize(unit * 110, B_SIZE_UNSET));
			bar->SetExplicitMaxSize(BSize(unit * 150, B_SIZE_UNSET));
			fInk->GroupLayout()->AddView(bar);
			count++;
		}
		if (count > 0)
			fInk->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	}
	set_hidden(fInk, count == 0);
}


void
PrintersPage::_ShowSelected()
{
	PrinterInfo* info = _Selected();
	bool have = info != NULL;
	fName->SetText(have ? info->name.String() : B_TRANSLATE("No printer"));
	fModel->SetText(have ? info->Model().String() : "");
	set_hidden(fStar, !have || !info->isDefault);
	set_hidden(fCertificateRow, !have || info->newCertificate.Length() == 0);
	_ShowInk(info);
	fDetailsButton->SetEnabled(have);
	fTestPage->SetEnabled(have);
	set_hidden(fWebPage, !have || info->WebPage().Length() == 0);
	fPause->SetLabel(have && info->paused ? B_TRANSLATE("Resume printing")
		: B_TRANSLATE("Pause printing"));
	_ShowJobs();
	_SyncLock();
}


//! The chosen printer's job folder in Haiku's JobListView.
void
PrintersPage::_ShowJobs()
{
	if (Window() == NULL)
		return;
	fJobs->SetSpoolFolder(NULL);
	delete fSpool;
	fSpool = NULL;
	PrinterInfo* info = _Selected();
	if (info != NULL) {
		BPath path(printers_folder().String(), info->name.String());
		BDirectory spoolDir(path.Path());
		if (spoolDir.InitCheck() == B_OK) {
			fSpool = new PageSpoolFolder(Window(), spoolDir, fJobs, this);
			fJobs->SetSpoolFolder(fSpool);
		}
	}
	JobsChanged();
}


/*!	Two jobs at once; with more, only the list scrolls. Without one the
	list stays, empty, as Haiku's Printers shows it.
*/
void
PrintersPage::JobsChanged()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	float rowHeight = (height.ascent + height.descent + height.leading) * 2
		+ 8;
		// JobItem::Update()
	// Two jobs show at once, so the page fits without a scrollbar of its
	// own; more jobs scroll (a third job was hidden when the list could
	// shrink below its rows).
	float listHeight = ceilf(rowHeight * 2) + 4;
	fJobsScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, listHeight));
	fJobsScroll->SetExplicitPreferredSize(BSize(B_SIZE_UNSET, listHeight));
	fJobsScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, listHeight));
	fCancelAll->SetEnabled(fJobs->CountItems() > 0);
}


void
PrintersPage::_UpdateDefaultRow()
{
	while (BMenuItem* item = fDefaultMenu->RemoveItem((int32)0))
		delete item;
	BString shown = fFixed.Length() > 0 && fMode == R5_PSRV_DEFAULT_FIXED
		? fFixed : fEffective;
	for (int32 i = 0; i < fPrinters.CountItems(); i++) {
		PrinterInfo* info = fPrinters.ItemAt(i);
		BMessage* message = new BMessage(kMsgFixedPrinter);
		message->AddString("printer", info->name);
		BMenuItem* item = new BMenuItem(info->name.String(), message);
		item->SetTarget(this);
		item->SetMarked(info->name == shown);
		fDefaultMenu->AddItem(item);
	}
	bool lastUsed = fMode == R5_PSRV_DEFAULT_LAST_USED;
	fLastUsed->SetValue(lastUsed ? B_CONTROL_ON : B_CONTROL_OFF);
	fAlwaysUse->SetValue(lastUsed ? B_CONTROL_OFF : B_CONTROL_ON);
	fDefaultField->SetEnabled(!lastUsed && fPrinters.CountItems() > 0);
}


//! Gray what needs an administrator, as Display does; no line about it.
void
PrintersPage::_SyncLock()
{
	bool admin = _Admin();
	PrinterInfo* info = _Selected();
	fCards->SetEndActionEnabled(admin);
	// Only "Add printer" in the strip: a printer can still be chosen.
	r5_admin_mark_locked(fCards, !admin, false);
	r5_admin_enable_locked(fRename, info != NULL, admin);
	bool device = info != NULL && !info->IsPdf();
	r5_admin_enable_locked(fDriver, device, admin);
	r5_admin_enable_locked(fRemove, device, admin);
	r5_admin_enable_locked(fPause, device, admin);
	r5_admin_enable_locked(fTrust, info != NULL
		&& info->newCertificate.Length() > 0, admin);
}


/*!	Written in the account's own settings, never by print_server
	(R5Book guidelines, "Settings pages").
*/
void
PrintersPage::_SetMyDefault(const char* mode, const char* printer)
{
	// Read again first: the account's BPrintJob may have written "last
	// used" since the page was opened.
	BMessage current;
	if (fContext != NULL
		&& fContext->ReadSettings(R5_PRINTERS_SETTINGS_ID, current) == B_OK) {
		fChoice = current;
	}
	fChoice.RemoveName("mode");
	fChoice.AddString("mode", mode);
	fChoice.RemoveName("printer");
	if (printer != NULL && printer[0] != '\0')
		fChoice.AddString("printer", printer);
	status_t status = fContext != NULL
		? fContext->WriteSettings(R5_PRINTERS_SETTINGS_ID, fChoice)
		: B_NO_INIT;
	if (status != B_OK)
		_Error(B_TRANSLATE("Couldn't set the default printer."), status);
	_Reload();
}


status_t
PrintersPage::Revert()
{
	if (!fHaveRevert)
		return B_OK;
	BString mode = fRevertChoice.GetString("mode", R5_PSRV_DEFAULT_FIXED);
	BString printer = fRevertChoice.GetString("printer", "");
	_SetMyDefault(mode.String(), printer.String());
	return B_OK;
}


status_t
PrintersPage::ApplyDefaults()
{
	_SetMyDefault(R5_PSRV_DEFAULT_LAST_USED, NULL);
	return B_OK;
}


void
PrintersPage::_Details()
{
	PrinterInfo* info = _Selected();
	if (info == NULL)
		return;
	BString text;
	text << info->name << "\n\n"
		<< B_TRANSLATE("Model:") << " " << info->Model() << "\n"
		<< B_TRANSLATE("Driver:") << " " << info->driver << "\n";
	if (info->transport.Length() > 0) {
		text << B_TRANSLATE("Connection:") << " " << (info->IsToFile()
			? info->Connection() : info->transport) << "\n";
	}
	if (info->address.Length() > 0)
		text << B_TRANSLATE("Address:") << " " << info->address << "\n";
	BString location = info->ipp.GetString("printer-location", "");
	if (location.Length() > 0)
		text << B_TRANSLATE("Location:") << " " << location << "\n";
	if (info->certificate.Length() > 0) {
		text << B_TRANSLATE("Certificate:") << " " << info->certificate
			<< "\n";
	}
	if (info->newCertificate.Length() > 0) {
		text << B_TRANSLATE("New certificate, not trusted:") << " "
			<< info->newCertificate << "\n";
	}
	BAlert* alert = new BAlert(B_TRANSLATE("Details"), text.String(),
		B_TRANSLATE("OK"));
	alert->Go(NULL);
}


void
PrintersPage::_Remove(bool confirmed)
{
	PrinterInfo* info = _Selected();
	if (info == NULL || !_Admin())
		return;
	if (!confirmed) {
		BString text;
		if (info->jobs > 0) {
			text.SetToFormat(B_TRANSLATE("Remove %s? %d print jobs will be "
				"cancelled."), info->name.String(), (int)info->jobs);
		} else
			text.SetToFormat(B_TRANSLATE("Remove %s?"), info->name.String());
		BAlert* alert = new BAlert(B_TRANSLATE("Remove printer"),
			text.String(), B_TRANSLATE("Cancel"), B_TRANSLATE("Remove"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		BMessage* message = new BMessage(kMsgRemoveConfirmed);
		message->AddString("name", info->name);
		alert->Go(new BInvoker(message, this));
	}
}


/*!	Asks before an administrator trusts a changed certificate: the old and
	the new fingerprint, so it can be compared with the printer's own page.
*/
void
PrintersPage::_TrustCertificate()
{
	PrinterInfo* info = _Selected();
	if (info == NULL || !_Admin() || info->newCertificate.Length() == 0)
		return;
	BString text;
	text.SetToFormat(B_TRANSLATE("%s shows another security certificate "
		"than before. This happens after a firmware update or a reset, but "
		"it can also mean that someone on the network is in between. Only "
		"trust it if you expect the change."), info->name.String());
	text << "\n\n" << B_TRANSLATE("Before:") << " " << info->certificate
		<< "\n" << B_TRANSLATE("Now:") << " " << info->newCertificate;
	BAlert* alert = new BAlert(B_TRANSLATE("Trust new certificate"),
		text.String(), B_TRANSLATE("Cancel"), B_TRANSLATE("Trust"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	BMessage* message = new BMessage(kMsgTrustConfirmed);
	message->AddString("name", info->name);
	alert->Go(new BInvoker(message, this));
}


void
PrintersPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRefreshPage:
			_SyncLock();
			return;

		case kMsgCardSelected:
		{
			PrinterInfo* info = _Selected();
			if (info != NULL)
				fSelectedName = info->name;
			_ShowSelected();
			return;
		}

		case kMsgAddCard:
		case kMsgPrintersOpenAdd:
		{
			BWindow* window = new AddPrinterWindow(Window(), BMessenger(this),
				&fPrinters, _Admin(), message->GetString("transport", ""),
				message->GetString("port", ""));
			window->Show();
			return;
		}

		case kMsgPageArguments:
		{
			// "--printer <name>", "--add <transport> <port>" (a
			// notification's click, docs/PRINTERS.md).
			BStringList args;
			message->FindStrings("args", &args);
			for (int32 i = 0; i < args.CountStrings(); i++) {
				if (args.StringAt(i) == "--printer"
					&& i + 1 < args.CountStrings()) {
					fSelectedName = args.StringAt(i + 1);
					_Reload();
				} else if (args.StringAt(i) == "--add") {
					BMessage open(kMsgPrintersOpenAdd);
					if (i + 2 < args.CountStrings()) {
						open.AddString("transport", args.StringAt(i + 1));
						open.AddString("port", args.StringAt(i + 2));
					}
					MessageReceived(&open);
				}
			}
			return;
		}

		case kMsgPrintersSelect:
		case kMsgPrinterAdded:
			fSelectedName = message->GetString("printer",
				message->GetString("name", ""));
			_Reload();
			return;

		case kMsgDetails:
			_Details();
			return;

		case kMsgTestPage:
			if (PrinterInfo* info = _Selected()) {
				print_test_page(info->name.String(), info->driver.String(),
					info->transport.String(), info->address.String());
			}
			return;

		case kMsgRename:
			if (PrinterInfo* info = _Selected()) {
				(new RenameWindow(info->name.String(), BMessenger(this),
					kMsgDoRename, &printer_name_ok,
					B_TRANSLATE("A name cannot be empty or hold a /.")))
					->Show();
			}
			return;

		case kMsgDoRename:
		{
			BString name(message->GetString("name", ""));
			name.Trim();
			BMessage request(R5_PSRV_RENAME_PRINTER);
			request.AddString("name", message->GetString("old name", ""));
			request.AddString("new name", name);
			status_t status = _Send(request);
			if (status == B_FILE_EXISTS) {
				_Error(B_TRANSLATE("There is already a printer with that "
					"name."), status);
			} else if (status != B_OK)
				_Error(B_TRANSLATE("Couldn't rename the printer."), status);
			else
				fSelectedName = name;
			_Reload();
			return;
		}

		case kMsgDriver:
			if (PrinterInfo* info = _Selected()) {
				(new DriverWindow(Window(), BMessenger(this),
					info->name.String(), info->driver.String()))->Show();
			}
			return;

		case kMsgRemove:
			_Remove(false);
			return;

		case kMsgTrust:
			_TrustCertificate();
			return;

		case kMsgTrustConfirmed:
		{
			if (message->GetInt32("which", 0) != 1)
				return;
			BMessage request(R5_PSRV_TRUST_CERTIFICATE);
			request.AddString("name", message->GetString("name", ""));
			status_t status = _Send(request);
			if (status != B_OK) {
				_Error(B_TRANSLATE("Couldn't trust the new certificate."),
					status);
			}
			_Reload();
			return;
		}

		case kMsgRemoveConfirmed:
		{
			if (message->GetInt32("which", 0) != 1)
				return;
			BMessage request(R5_PSRV_REMOVE_PRINTER);
			request.AddString("name", message->GetString("name", ""));
			status_t status = _Send(request);
			if (status != B_OK)
				_Error(B_TRANSLATE("Couldn't remove the printer."), status);
			_Reload();
			return;
		}

		case kMsgCancelJob:
		{
			// The Cancel button of a row in JobListView.
			JobItem* item = dynamic_cast<JobItem*>(
				fJobs->ItemAt(message->GetInt32("index", -1)));
			status_t status = fJobs->CancelJob(item);
			if (status == B_BUSY) {
				_Error(B_TRANSLATE("This job is already at the printer and "
					"cannot be cancelled here."), status);
			} else if (status == B_PERMISSION_DENIED) {
				_Error(B_TRANSLATE("Only the person who printed it, or an "
					"administrator, can cancel this job."), status);
			} else if (status != B_OK) {
				_Error(B_TRANSLATE("Couldn't cancel the print job."),
					status);
			}
			return;
		}

		case kMsgRestartJob:
		{
			// The Restart button of a failed job's row.
			JobItem* item = dynamic_cast<JobItem*>(
				fJobs->ItemAt(message->GetInt32("index", -1)));
			status_t status = fJobs->RestartJob(item);
			if (status != B_OK) {
				_Error(B_TRANSLATE("Couldn't restart the print job."),
					status);
			}
			return;
		}

		case kMsgCancelAll:
		{
			PrinterInfo* info = _Selected();
			if (info == NULL)
				return;
			BMessage request(R5_PSRV_CANCEL_ALL);
			request.AddString("printer", info->name);
			status_t status = _Send(request);
			if (status != B_OK)
				_Error(B_TRANSLATE("Couldn't cancel the print jobs."),
					status);
			return;
		}

		case kMsgPause:
		{
			PrinterInfo* info = _Selected();
			if (info == NULL || !_Admin())
				return;
			BMessage request(R5_PSRV_PAUSE_PRINTER);
			request.AddString("name", info->name);
			request.AddBool("paused", !info->paused);
			status_t status = _Send(request);
			if (status != B_OK)
				_Error(B_TRANSLATE("Couldn't pause or resume the "
					"printer."), status);
			_Reload();
			return;
		}

		case kMsgWebPage:
			if (PrinterInfo* info = _Selected()) {
				BUrl url(info->WebPage().String(), true);
				if (url.IsValid())
					url.OpenWithPreferredApplication(false);
			}
			return;

		case kMsgJobSelected:
			return;

		case kMsgAlwaysUse:
		{
			BString printer = fFixed;
			if (printer.Length() == 0)
				printer = fEffective;
			if (printer.Length() == 0 && fPrinters.CountItems() > 0)
				printer = fPrinters.ItemAt(0)->name;
			_SetMyDefault(R5_PSRV_DEFAULT_FIXED, printer.String());
			return;
		}

		case kMsgLastUsed:
			_SetMyDefault(R5_PSRV_DEFAULT_LAST_USED, fFixed.String());
			return;

		case kMsgFixedPrinter:
			_SetMyDefault(R5_PSRV_DEFAULT_FIXED,
				message->GetString("printer", ""));
			return;

		case kMsgWatchTick:
		{
			BMessenger server(PSRV_SIGNATURE_TYPE);
			server.SendMessage(R5_PSRV_WATCH_STATUS);
			return;
		}

		case B_NODE_MONITOR:
		case kMsgReload:
			_Reload();
			return;

		case B_SCREEN_CHANGED:
		{
			// the pictures, sharp for the scale the desktop has now
			int32 selected = fCards->CurrentSelection();
			_FillCards();
			fCards->Select(selected);
			BAppearanceKit::BIconView* star
				= dynamic_cast<BAppearanceKit::BIconView*>(
					FindView("default star"));
			if (star != NULL) {
				BBitmap* icon = default_star();
				star->SetIcon(icon);
				delete icon;
			}
			break;
		}
	}
	BGroupView::MessageReceived(message);
}
