/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * "Add a printer" (generated/PRINTERS-DESIGN.md, screen 2;
 * generated/PRINTERS-INVENTORY.md rows 23 to 32), "Change driver" and the
 * test page. Built from BListView, BarberPole, BCheckBox, one BAccentButton,
 * BTextControl and BMenuField; the test page is Haiku's TestPageView.
 */


#include "PrintersWindows.h"

#include <AccentButton.h>
#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <Directory.h>
#include <Entry.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Path.h>
#include <PathFinder.h>
#include <PopUpMenu.h>
#include <PrintJob.h>
#include <R5Admin.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>

#include <BarberPole.h>
#include <pr_server.h>
#include <R5PrintServer.h>
#include <r5_mdns.h>

#include "NetworkPage.h"
#include "PrintersPage.h"
#include "SettingsFont.h"
#include "TestPageView.h"

#include <algorithm>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Printers"


static const uint32 kMsgSearch = 'prSe';
static const uint32 kMsgFound = 'prFd';
static const uint32 kMsgFoundSelected = 'prFs';
static const uint32 kMsgAddFound = 'prAF';
static const uint32 kMsgByHand = 'prBH';
static const uint32 kMsgAddByHand = 'prAH';
static const uint32 kMsgDoDriver = 'prDD';
static const uint32 kMsgPrintTestPage = 'prPT';

static const char* kAirPrint = "AirPrint";

// Shown at most without a scrollbar; the list grows to this many rows.
static const int32 kVisibleRows = 5;


static status_t
send_admin(BMessage& request, BMessage* reply = NULL)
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


static void
show_error(const char* what, status_t status)
{
	BString text(what);
	text << "\n" << strerror(status);
	(new BAlert(B_TRANSLATE("Printers"), text.String(), B_TRANSLATE("OK"),
		NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
}


void
printer_drivers(BStringList& drivers)
{
	BStringList folders;
	BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY, "Print",
		B_FIND_PATH_EXISTING_ONLY, folders);
	for (int32 i = 0; i < folders.CountStrings(); i++) {
		BDirectory folder(folders.StringAt(i).String());
		BEntry entry;
		while (folder.GetNextEntry(&entry) == B_OK) {
			if (entry.IsDirectory())
				continue;
				// "transport"
			char name[B_FILE_NAME_LENGTH];
			if (entry.GetName(name) == B_OK && !drivers.HasString(name))
				drivers.Add(name);
		}
	}
	drivers.Sort();
}


/*!	A USB printer's own languages (IEEE 1284 "CMD") -> the driver for them,
	or empty when R5 cannot choose one.
*/
static BString
driver_for_languages(const BString& languages, const BStringList& drivers)
{
	BString upper(languages);
	upper.ToUpper();
	struct { const char* language; const char* driver; } map[] = {
		{ "PCLXL", "PCL6 Compatible" },
		{ "PCL6", "PCL6 Compatible" },
		{ "PCL", "PCL5 Compatible" },
		{ "POSTSCRIPT", "PS Compatible" },
		{ "PS", "PS Compatible" }
	};
	for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
		if (upper.FindFirst(map[i].language) >= 0
			&& drivers.HasString(map[i].driver)) {
			return map[i].driver;
		}
	}
	return BString();
}


//! The drivers a person may choose for a printer: not the special ones.
static void
fill_driver_menu(BPopUpMenu* menu, const char* marked, uint32 what)
{
	BStringList drivers;
	printer_drivers(drivers);
	for (int32 i = 0; i < drivers.CountStrings(); i++) {
		const BString& driver = drivers.StringAt(i);
		if (driver == "PDF Writer" || driver == "Preview")
			continue;
		BMessage* message = what != 0 ? new BMessage(what) : NULL;
		BMenuItem* item = new BMenuItem(driver.String(), message);
		item->SetMarked(marked != NULL && driver == marked);
		menu->AddItem(item);
	}
}


//	#pragma mark - FoundPrinterItem


FoundPrinterItem::FoundPrinterItem(const BMessage& found,
	const BBitmap* picture)
	:
	BListItem(),
	added(false),
	fPicture(picture != NULL ? new BBitmap(picture) : NULL)
{
	name = found.GetString("name", "");
	detail = found.GetString("detail", "");
	transport = found.GetString("transport", "");
	port = found.GetString("port", "");
	languages = found.GetString("languages", "");
}


FoundPrinterItem::~FoundPrinterItem()
{
	delete fPicture;
}


void
FoundPrinterItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);
	font_height height;
	be_bold_font->GetHeight(&height);
	float text = ceilf(height.ascent + height.descent) * 2 + 2;
	float picture = fPicture != NULL ? fPicture->Bounds().Height() + 1 : 0;
	float spacing = be_control_look->DefaultLabelSpacing();
	SetHeight(ceilf(std::max(text, picture) + 2 * spacing + 2));
}


void
FoundPrinterItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	rgb_color background = IsSelected()
		? ui_color(B_LIST_SELECTED_BACKGROUND_COLOR)
		: ui_color(B_LIST_BACKGROUND_COLOR);
	rgb_color text = IsSelected()
		? ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR)
		: ui_color(B_LIST_ITEM_TEXT_COLOR);
	owner->SetLowColor(background);
	owner->FillRect(frame, B_SOLID_LOW);

	float spacing = be_control_look->DefaultLabelSpacing();
	float left = frame.left + 2 * spacing;
	if (fPicture != NULL) {
		BRect place(left, frame.top, left + fPicture->Bounds().Width(),
			frame.bottom);
		r5_draw_bitmap_1to1(owner, fPicture, place);
		left = place.right + 1 + 2 * spacing;
	}

	font_height bold;
	be_bold_font->GetHeight(&bold);
	font_height plain;
	be_plain_font->GetHeight(&plain);
	float lines = ceilf(bold.ascent + bold.descent) + 2
		+ ceilf(plain.ascent + plain.descent);
	float y = floorf((frame.top + frame.bottom - lines) / 2) + ceilf(bold.ascent);
	float width = frame.right - spacing - left;

	owner->SetFont(be_bold_font);
	owner->SetHighColor(text);
	BString title(name);
	be_bold_font->TruncateString(&title, B_TRUNCATE_END, width);
	owner->DrawString(title.String(), BPoint(left, y));

	BString line(detail);
	if (added)
		line << " · " << B_TRANSLATE("already added");
	else if (driver.Length() == 0)
		line << " · " << B_TRANSLATE("needs a driver");
	y += ceilf(bold.descent) + 2 + ceilf(plain.ascent);
	owner->SetFont(be_plain_font);
	owner->SetHighColor(mix_color(text, background, 150));
	be_plain_font->TruncateString(&line, B_TRUNCATE_END, width);
	owner->DrawString(line.String(), BPoint(left, y));
}


//	#pragma mark - PrinterSearcher


PrinterSearcher::PrinterSearcher(BMessenger window)
	:
	BLooper("printer search", B_LOW_PRIORITY),
	fWindow(window)
{
}


/*!	Network printers through mDNS (IPP, and IPPS when that is all a printer
	offers), USB printers from print_server. Answers kMsgFound.
*/
void
PrinterSearcher::MessageReceived(BMessage* message)
{
	if (message->what != kMsgSearch) {
		BLooper::MessageReceived(message);
		return;
	}

	BMessage found(kMsgFound);
	BStringList seen;
	const char* types[] = { "_ipp._tcp.local", "_ipps._tcp.local" };
	r5_mdns_service services[R5_MDNS_MAX_SERVICES];
	for (size_t t = 0; t < sizeof(types) / sizeof(types[0]); t++) {
		int count = r5_mdns_browse(types[t], services, R5_MDNS_MAX_SERVICES,
			800);
		for (int i = 0; i < count; i++) {
			if (services[i].uri[0] == '\0' || seen.HasString(services[i].name))
				continue;
			seen.Add(services[i].name);
			BMessage printer;
			printer.AddString("name", services[i].name);
			BString detail(B_TRANSLATE("Network"));
			if (services[i].host[0] != '\0')
				detail << " · " << services[i].host;
			printer.AddString("detail", detail);
			printer.AddString("transport", "IPP");
			printer.AddString("port", services[i].uri);
			found.AddMessage("printer", &printer);
		}
	}

	BMessage request(R5_PSRV_LIST_USB);
	BMessage reply;
	if (send_admin(request, &reply) == B_OK) {
		BMessage usb;
		for (int32 i = 0; reply.FindMessage("printer", i, &usb) == B_OK; i++) {
			BMessage printer;
			printer.AddString("name", usb.GetString("name", ""));
			printer.AddString("detail", B_TRANSLATE("USB"));
			printer.AddString("transport", usb.GetString("transport", ""));
			printer.AddString("port", usb.GetString("port", ""));
			printer.AddString("languages", usb.GetString("languages", ""));
			found.AddMessage("printer", &printer);
		}
	}
	fWindow.SendMessage(&found);
}


//	#pragma mark - AddPrinterWindow


AddPrinterWindow::AddPrinterWindow(BWindow* parent, BMessenger page,
	BObjectList<PrinterInfo, true>* printers, bool admin,
	const char* transport, const char* port)
	:
	BWindow(BRect(0, 0, 560, 360), B_TRANSLATE("Add a printer"),
		B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS | B_CLOSE_ON_ESCAPE),
	fPage(page),
	fAdmin(admin),
	fWantTransport(transport),
	fWantPort(port),
	fSearcher(NULL),
	fRunner(NULL)
{
	if (parent != NULL) {
		SetFeel(B_MODAL_SUBSET_WINDOW_FEEL);
		AddToSubset(parent);
	}
	for (int32 i = 0; i < printers->CountItems(); i++) {
		PrinterInfo* info = printers->ItemAt(i);
		fNames.Add(info->name);
		BString key(info->transport);
		key << "\t" << info->address;
		fAddresses.Add(key);
	}

	BStringView* heading = new BStringView("heading",
		B_TRANSLATE("Printers found"));
	heading->SetFont(r5_settings_bold_font());
	fSearching = new BarberPole("searching");

	fList = new BListView("found");
	fList->SetSelectionMessage(new BMessage(kMsgFoundSelected));
	fList->SetInvocationMessage(new BMessage(kMsgAddFound));
	fScroll = new BScrollView("found scroll", fList, 0, false, true,
		B_FANCY_BORDER);

	// The driver question, only for a printer that needs one.
	fFoundDriverMenu = new BPopUpMenu(B_TRANSLATE("Choose a driver"));
	fill_driver_menu(fFoundDriverMenu, NULL, kMsgFoundSelected);
	fFoundDriver = new BMenuField("found driver", B_TRANSLATE("Driver:"),
		fFoundDriverMenu);
	fAdd = new BAppearanceKit::BAccentButton("add", B_TRANSLATE("Add"),
		new BMessage(kMsgAddFound));

	// By address, or with a driver of one's own choice.
	fByHandBox = new BCheckBox("by hand",
		B_TRANSLATE("Add by address or choose a driver"),
		new BMessage(kMsgByHand));
	fAddress = new BTextControl("address", B_TRANSLATE("Address:"), "", NULL);
	fDriverMenu = new BPopUpMenu(B_TRANSLATE("Driver"));
	fill_driver_menu(fDriverMenu, kAirPrint, 0);
	if (fDriverMenu->FindMarked() == NULL && fDriverMenu->ItemAt(0) != NULL)
		fDriverMenu->ItemAt(0)->SetMarked(true);
	BMenuField* driverField = new BMenuField("driver", B_TRANSLATE("Driver:"),
		fDriverMenu);
	fName = new BTextControl("name", B_TRANSLATE("Name:"), "", NULL);
	fHandAdd = new BButton("add by hand", B_TRANSLATE("Add this printer"),
		new BMessage(kMsgAddByHand));

	FilledBox* byHand = new FilledBox("by hand box");
	BGroupView* byHandGroup = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	byHandGroup->SetViewColor(network_box_fill());
	BLayoutBuilder::Group<>(byHandGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		// R5Book guidelines, Forms: the labels right-aligned in one column.
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(fAddress->CreateLabelLayoutItem(), 0, 0)
			.Add(fAddress->CreateTextViewLayoutItem(), 1, 0)
			.Add(driverField->CreateLabelLayoutItem(), 0, 1)
			.Add(driverField->CreateMenuBarLayoutItem(), 1, 1)
			.Add(fName->CreateLabelLayoutItem(), 0, 2)
			.Add(fName->CreateTextViewLayoutItem(), 1, 2)
			.End()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fHandAdd)
			.End();
	byHand->AddChild(byHandGroup);
	fByHand = byHand;
	fAddress->SetAlignment(B_ALIGN_RIGHT, B_ALIGN_LEFT);
	driverField->SetAlignment(B_ALIGN_RIGHT);
	fName->SetAlignment(B_ALIGN_RIGHT, B_ALIGN_LEFT);

	BButton* close = new BButton("close", B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(heading)
			.Add(fSearching)
			.End()
		.Add(fScroll)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(fFoundDriver)
			.AddGlue()
			.Add(fAdd)
			.End()
		.AddStrut(B_USE_SMALL_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fByHandBox)
			.AddGlue()
			.End()
		.Add(fByHand)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(close)
			.End();

	fByHand->Hide();
	fFoundDriver->Hide();
	fAdd->SetEnabled(false);
	fHandAdd->SetEnabled(fAdmin);
	fByHandBox->SetEnabled(fAdmin);
	_SizeList();

	if (parent != NULL)
		CenterIn(parent->Frame());
	else
		CenterOnScreen();

	// Look now and every 15 seconds while the window is open.
	fSearching->Start();
	fSearcher = new PrinterSearcher(BMessenger(this));
	fSearcher->Run();
	BMessage search(kMsgSearch);
	BMessenger searcher(fSearcher);
	searcher.SendMessage(&search);
	fRunner = new BMessageRunner(searcher, &search, 15000000);
}


AddPrinterWindow::~AddPrinterWindow()
{
	delete fRunner;
	if (fSearcher != NULL && fSearcher->Lock())
		fSearcher->Quit();
	for (int32 i = fList->CountItems() - 1; i >= 0; i--)
		delete fList->RemoveItem(i);
}


bool
AddPrinterWindow::_Known(const BString& transport, const BString& port) const
{
	BString key(transport);
	key << "\t" << port;
	return fAddresses.HasString(key);
}


BString
AddPrinterWindow::_FreeName(const BString& wanted) const
{
	BString name(wanted);
	name.ReplaceAll('/', '-');
	name.Trim();
	if (name.Length() == 0)
		name = B_TRANSLATE("Printer");
	BString candidate(name);
	for (int32 i = 2; fNames.HasString(candidate) && i < 100; i++) {
		candidate = name;
		candidate << " " << i;
	}
	return candidate;
}


/*!	The list grows with what was found, up to kVisibleRows; only past that
	does it scroll (owner: as few scrollbars as possible).
*/
void
AddPrinterWindow::_SizeList()
{
	float row = 0;
	if (fList->CountItems() > 0)
		row = fList->ItemAt(0)->Height();
	if (row <= 0) {
		font_height height;
		be_bold_font->GetHeight(&height);
		row = ceilf(height.ascent + height.descent) * 2 + 2
			+ 2 * be_control_look->DefaultLabelSpacing() + 2;
	}
	int32 rows = std::max((int32)3,
		std::min(kVisibleRows, fList->CountItems()));
	float height = ceilf(row * rows) + 4;
	fScroll->SetExplicitMinSize(BSize(be_plain_font->Size() * 32, height));
	fScroll->SetExplicitPreferredSize(BSize(B_SIZE_UNSET, height));
	BScrollBar* bar = fScroll->ScrollBar(B_VERTICAL);
	if (bar != NULL) {
		bool needed = fList->CountItems() > kVisibleRows;
		if (needed && bar->IsHidden())
			bar->Show();
		else if (!needed && !bar->IsHidden())
			bar->Hide();
	}
}


void
AddPrinterWindow::_Found(BMessage* message)
{
	BStringList drivers;
	printer_drivers(drivers);
	BString chosenPort;
	FoundPrinterItem* chosen = dynamic_cast<FoundPrinterItem*>(
		fList->ItemAt(fList->CurrentSelection()));
	if (chosen != NULL)
		chosenPort = chosen->port;
	else if (fWantPort.Length() > 0)
		chosenPort = fWantPort;
			// a printer named by "Printer found": chosen first

	for (int32 i = fList->CountItems() - 1; i >= 0; i--)
		delete fList->RemoveItem(i);

	float side = ceilf(be_plain_font->Size() * 2.5f);
	BBitmap* printerPicture = r5_mime_icon_bitmap(PSRV_PRINTER_FILETYPE,
		side);
	BMessage entry;
	int32 select = -1;
	for (int32 i = 0; message->FindMessage("printer", i, &entry) == B_OK;
			i++) {
		FoundPrinterItem* item = new FoundPrinterItem(entry, printerPicture);
		item->added = _Known(item->transport, item->port);
		// Network: printing without a driver (AirPrint). USB: the driver
		// for the printer's own language, else a question.
		if (item->transport == "IPP")
			item->driver = kAirPrint;
		else
			item->driver = driver_for_languages(item->languages, drivers);
		fList->AddItem(item);
		if (item->port == chosenPort)
			select = fList->CountItems() - 1;
	}
	delete printerPicture;
	if (select >= 0)
		fList->Select(select);
	_SizeList();
	_Selected();
}


void
AddPrinterWindow::_Selected()
{
	FoundPrinterItem* item = dynamic_cast<FoundPrinterItem*>(
		fList->ItemAt(fList->CurrentSelection()));
	bool needsDriver = item != NULL && !item->added
		&& item->driver.Length() == 0;
	if (needsDriver && fFoundDriver->IsHidden())
		fFoundDriver->Show();
	else if (!needsDriver && !fFoundDriver->IsHidden())
		fFoundDriver->Hide();
	bool ready = item != NULL && !item->added
		&& (!needsDriver || fFoundDriverMenu->FindMarked() != NULL);
	fAdd->SetEnabled(fAdmin && ready);
}


status_t
AddPrinterWindow::_SendAdd(const char* name, const char* driver,
	const char* transport, const char* port)
{
	BMessage request(R5_PSRV_ADD_PRINTER);
	request.AddString("name", name);
	request.AddString("driver", driver);
	request.AddString("transport", transport);
	request.AddString("transport path", port);
	request.AddString("connection", strcmp(transport, "USB Port") == 0
		? "Local" : "Network");
	status_t status = send_admin(request);
	if (status == B_OK) {
		BMessage added(kMsgPrinterAdded);
		added.AddString("name", name);
		fPage.SendMessage(&added);
	}
	return status;
}


void
AddPrinterWindow::_Add()
{
	FoundPrinterItem* item = dynamic_cast<FoundPrinterItem*>(
		fList->ItemAt(fList->CurrentSelection()));
	if (item == NULL || item->added || !fAdmin)
		return;
	BString driver(item->driver);
	if (driver.Length() == 0) {
		BMenuItem* marked = fFoundDriverMenu->FindMarked();
		if (marked == NULL)
			return;
		driver = marked->Label();
	}
	BString name = _FreeName(item->name);
	status_t status = _SendAdd(name.String(), driver.String(),
		item->transport.String(), item->port.String());
	if (status != B_OK) {
		show_error(B_TRANSLATE("The printer could not be added."), status);
		return;
	}
	PostMessage(B_QUIT_REQUESTED);
}


/*!	"ipp://", "ipps://" -> IPP; "lpr://host/queue" -> LPR;
	"socket://host:port" -> HP JetDirect.
*/
void
AddPrinterWindow::_AddByHand()
{
	BString address(fAddress->Text());
	address.Trim();
	BMenuItem* marked = fDriverMenu->FindMarked();
	if (address.Length() == 0 || marked == NULL)
		return;

	BString transport;
	BString port(address);
	if (address.StartsWith("ipp://") || address.StartsWith("ipps://")
		|| address.StartsWith("http://") || address.StartsWith("https://")) {
		transport = "IPP";
	} else if (address.StartsWith("lpr://")) {
		transport = "LPR";
		port.Remove(0, 6);
	} else if (address.StartsWith("socket://")) {
		transport = "HP JetDirect";
		port.Remove(0, 9);
	} else {
		show_error(B_TRANSLATE("Write the address as ipp://, ipps://, "
			"lpr:// or socket://."), B_BAD_VALUE);
		return;
	}

	BString wanted(fName->Text());
	if (wanted.Trim().Length() == 0)
		wanted = B_TRANSLATE("Printer");
	BString name = _FreeName(wanted);
	status_t status = _SendAdd(name.String(), marked->Label(),
		transport.String(), port.String());
	if (status != B_OK) {
		show_error(B_TRANSLATE("The printer could not be added."), status);
		return;
	}
	PostMessage(B_QUIT_REQUESTED);
}


void
AddPrinterWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFound:
			if (fSearching != NULL) {
				fSearching->Stop();
				fSearching->Hide();
			}
			_Found(message);
			return;

		case kMsgFoundSelected:
			_Selected();
			return;

		case kMsgAddFound:
			_Add();
			return;

		case kMsgByHand:
			if (fByHandBox->Value() == B_CONTROL_ON) {
				if (fByHand->IsHidden())
					fByHand->Show();
			} else if (!fByHand->IsHidden())
				fByHand->Hide();
			return;

		case kMsgAddByHand:
			_AddByHand();
			return;
	}
	BWindow::MessageReceived(message);
}


//	#pragma mark - DriverWindow


DriverWindow::DriverWindow(BWindow* parent, BMessenger page, const char* name,
	const char* driver)
	:
	BWindow(BRect(0, 0, 360, 120), B_TRANSLATE("Change driver"),
		B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_NOT_RESIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fPage(page),
	fPrinter(name)
{
	if (parent != NULL) {
		SetFeel(B_MODAL_SUBSET_WINDOW_FEEL);
		AddToSubset(parent);
	}
	fMenu = new BPopUpMenu(B_TRANSLATE("Driver"));
	fill_driver_menu(fMenu, driver, 0);
	BMenuField* field = new BMenuField("driver", B_TRANSLATE("Driver:"),
		fMenu);
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BButton* change = new BButton("change", B_TRANSLATE("Change"),
		new BMessage(kMsgDoDriver));
	// The shape of the Rename window (RenameWindow.cpp).
	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(field)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.AddGlue()
			.Add(cancel)
			.Add(change)
			.End();
	SetDefaultButton(change);
	if (parent != NULL)
		CenterIn(parent->Frame());
	else
		CenterOnScreen();
}


void
DriverWindow::MessageReceived(BMessage* message)
{
	if (message->what != kMsgDoDriver) {
		BWindow::MessageReceived(message);
		return;
	}
	BMenuItem* marked = fMenu->FindMarked();
	if (marked == NULL)
		return;
	BMessage request(R5_PSRV_SET_DRIVER);
	request.AddString("name", fPrinter);
	request.AddString("driver", marked->Label());
	status_t status = send_admin(request);
	if (status != B_OK) {
		show_error(B_TRANSLATE("The driver could not be changed."), status);
		return;
	}
	BMessage changed(kMsgPrinterAdded);
	changed.AddString("name", fPrinter);
	fPage.SendMessage(&changed);
	PostMessage(B_QUIT_REQUESTED);
}


//	#pragma mark - Test page


/*!	Haiku's TestPageWindow (src/preferences/printers/PrintersWindow.cpp),
	with the settings of the chosen printer instead of the default one: an
	off-screen window that prints Haiku's TestPageView when it is asked.
*/
class TestPageWindow : public BWindow {
public:
	TestPageWindow(BPrintJob* job, const char* name, const char* driver,
		const char* transport, const char* transportAddress)
		:
		BWindow(job->PaperRect().OffsetByCopy(-20000, -20000),
			B_TRANSLATE("Test page"), B_TITLED_WINDOW, 0),
		fJob(job)
	{
		fTestPage = new TestPageView(job->PrintableRect(), name, driver,
			transport, transportAddress);
		AddChild(fTestPage);
	}

	virtual ~TestPageWindow()
	{
		delete fJob;
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != kMsgPrintTestPage) {
			BWindow::MessageReceived(message);
			return;
		}
		fJob->BeginJob();
		if (fJob->CanContinue()) {
			fJob->DrawView(fTestPage, fTestPage->Bounds(), B_ORIGIN);
			fJob->SpoolPage();
		}
		if (fJob->CanContinue())
			fJob->CommitJob();
		Quit();
	}

private:
	BPrintJob*		fJob;
	TestPageView*	fTestPage;
};


void
print_test_page(const char* name, const char* driver, const char* transport,
	const char* transportAddress)
{
	// The settings of that printer, not of the account's default.
	BMessenger server(PSRV_SIGNATURE_TYPE);
	BMessage request(PSRV_GET_DEFAULT_SETTINGS);
	request.AddString("printer", name);
	BMessage reply;
	if (server.SendMessage(&request, &reply, 5000000, 30000000) != B_OK
		|| !reply.HasRect(PSRV_FIELD_PRINTABLE_RECT)) {
		show_error(B_TRANSLATE("The test page could not be printed."),
			B_ERROR);
		return;
	}

	BMessage* settings = new BMessage(reply);
	settings->RemoveName(PSRV_FIELD_CURRENT_PRINTER);
	settings->AddString(PSRV_FIELD_CURRENT_PRINTER, name);
	settings->RemoveName("copies");
	settings->AddInt32("copies", 1);
	settings->RemoveName("first_page");
	settings->AddInt32("first_page", 1);
	settings->RemoveName("last_page");
	settings->AddInt32("last_page", -1);

	BPrintJob* job = new BPrintJob(B_TRANSLATE("Test page"));
	job->SetSettings(settings);
	BWindow* window = new TestPageWindow(job, name, driver, transport,
		transportAddress);
	window->Show();
	window->PostMessage(kMsgPrintTestPage);
}
