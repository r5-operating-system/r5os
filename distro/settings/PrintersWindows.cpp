/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * "Add a printer" (generated/PRINTERS-DESIGN.md, screen 2;
 * generated/PRINTERS-INVENTORY.md rows 23 to 32), "Change driver" and the
 * test page. Built from BGroupView rows (BIconView, BStringView, BButton,
 * BMenuField), BarberPole, Tracker's PaneSwitch, BTextControl and
 * BMenuField; the test page is Haiku's TestPageView.
 */


#include "PrintersWindows.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Directory.h>
#include <Entry.h>
#include <LayoutBuilder.h>
#include <GroupView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Path.h>
#include <PathFinder.h>
#include <PopUpMenu.h>
#include <PrintJob.h>
#include <R5Admin.h>
#include <R5Icons.h>
#include <R5IconView.h>
#include <R5UI.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <TextControl.h>

#include <BarberPole.h>
#include "DialogPane.h"
#include <pr_server.h>
#include <PrintAddOnServerProtocol.h>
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
static const uint32 kMsgChooseDriver = 'prCD';
static const uint32 kMsgAddFound = 'prAF';
static const uint32 kMsgByHand = 'prBH';
static const uint32 kMsgAddByHand = 'prAH';
static const uint32 kMsgConnection = 'prCn';
static const uint32 kMsgDoDriver = 'prDD';
static const uint32 kMsgPrintTestPage = 'prPT';

static const char* kAirPrint = "AirPrint";
static const char* kEpsonInkjet = "Epson Inkjet";
	// the ESC/P-R driver (distro/print/escpr)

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
set_list_scroll_bar(BGroupView* holder, BView* target, bool vertical)
{
	BScrollView* scroll = dynamic_cast<BScrollView*>(holder->ChildAt(0));
	if (scroll != NULL && (scroll->ScrollBar(B_VERTICAL) != NULL) == vertical)
		return;
	if (scroll != NULL) {
		scroll->SetTarget(NULL);
		scroll->RemoveSelf();
		delete scroll;
	}
	holder->GroupLayout()->AddView(new BScrollView("scroll", target, 0, false,
		vertical, B_FANCY_BORDER));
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


/*!	A printer's own languages -> the driver for them, or empty when R5
	cannot choose one. \a languages is a USB printer's IEEE 1284 "CMD" list
	("PJL,PCLXL,POSTSCRIPT", "ESCPL2,BDC,ESCPR1") or a network printer's
	"pdl" list ("application/vnd.epson.escpr,application/postscript").
	Each language is compared whole: "EPSON" is not PostScript.
*/
static BString
driver_for_languages(const BString& languages, const BStringList& drivers)
{
	BStringList tokens;
	languages.Split(",", true, tokens);
	for (int32 i = 0; i < tokens.CountStrings(); i++) {
		BString token(tokens.StringAt(i));
		token.Trim().ToUpper();
		// A MIME type: its last part ("vnd.hp-PCLXL" -> "PCLXL").
		const char* prefixes[] = { "APPLICATION/", "VND.", "EPSON.", "HP-",
			"X-" };
		for (size_t p = 0; p < sizeof(prefixes) / sizeof(prefixes[0]); p++) {
			if (token.StartsWith(prefixes[p]))
				token.Remove(0, strlen(prefixes[p]));
		}
		tokens.Replace(i, token);
	}

	struct {
		const char*	language;
		bool		prefix;
		const char*	driver;
	} map[] = {
		// ESC/P-R: "ESCPR1" over USB, "vnd.epson.escpr" in a pdl list
		{ "ESCPR", true, kEpsonInkjet },
		{ "PCLXL", false, "PCL6 Compatible" },
		{ "PCL6", false, "PCL6 Compatible" },
		{ "PCL", false, "PCL5 Compatible" },
		{ "PCL5", false, "PCL5 Compatible" },
		{ "PCL5E", false, "PCL5 Compatible" },
		{ "PCL5C", false, "PCL5 Compatible" },
		{ "POSTSCRIPT", false, "PS Compatible" },
		{ "PS", false, "PS Compatible" }
	};
	for (size_t m = 0; m < sizeof(map) / sizeof(map[0]); m++) {
		if (!drivers.HasString(map[m].driver))
			continue;
		for (int32 i = 0; i < tokens.CountStrings(); i++) {
			const BString& token = tokens.StringAt(i);
			if (map[m].prefix ? token.StartsWith(map[m].language)
					: token == map[m].language) {
				return map[m].driver;
			}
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


//	#pragma mark - PrinterSearcher


PrinterSearcher::PrinterSearcher(BMessenger window)
	:
	BLooper("printer search", B_LOW_PRIORITY),
	fWindow(window)
{
}


/*!	Network printers through mDNS, USB printers from print_server. Answers
	kMsgFound.

	A network printer announces itself once per way in (RFC 6763 section 7;
	the Bonjour Printing Specification): IPP, IPPS, raw port 9100
	("_pdl-datastream") and LPD ("_printer"), all under the same name. The
	first way in this list is taken: IPP prints without a driver of its
	own (AirPrint); a printer without IPP, such as many Epson inkjets, is
	reached on port 9100 with the driver for the language its "pdl" names.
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
	struct {
		const char*	type;
		const char*	transport;
	} types[] = {
		{ "_ipp._tcp.local", "IPP" },
		{ "_ipps._tcp.local", "IPP" },
		{ "_pdl-datastream._tcp.local", "HP JetDirect" },
		{ "_printer._tcp.local", "LPR" }
	};
	r5_mdns_service services[R5_MDNS_MAX_SERVICES];
	for (size_t t = 0; t < sizeof(types) / sizeof(types[0]); t++) {
		int count = r5_mdns_browse(types[t].type, services,
			R5_MDNS_MAX_SERVICES, 800);
		bool ipp = strcmp(types[t].transport, "IPP") == 0;
		for (int i = 0; i < count; i++) {
			const r5_mdns_service& service = services[i];
			if (seen.HasString(service.name))
				continue;
			if (ipp ? service.uri[0] == '\0'
					: service.host[0] == '\0' || service.port == 0)
				continue;

			// The host's .local name, so a new address from the router
			// does not lose the printer (gethostbyname() asks mDNS).
			BString host(service.host);
			if (host.EndsWith("."))
				host.Truncate(host.Length() - 1);

			BString port;
			if (ipp)
				port = service.uri;
			else if (strcmp(types[t].transport, "HP JetDirect") == 0)
				port << host << ":" << (int32)service.port;
			else {
				// "host/queue" as "lpr://host/queue" by hand; "rp" is the
				// queue, "auto" when the printer has none of its own.
				char queue[128];
				r5_mdns_txt_value(&service, "rp", queue, sizeof(queue));
				port << host << "/" << (queue[0] != '\0' ? queue : "auto");
			}

			seen.Add(service.name);
			BMessage printer;
			printer.AddString("name", service.name);
			BString detail(B_TRANSLATE("Network"));
			if (host.Length() > 0)
				detail << " · " << host;
			printer.AddString("detail", detail);
			printer.AddString("transport", types[t].transport);
			printer.AddString("port", port);
			printer.AddString("languages", service.pdl);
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
	BWindow(BRect(0, 0, 600, 360), B_TRANSLATE("Add a printer"),
		B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS | B_CLOSE_ON_ESCAPE),
	fPage(page),
	fAdmin(admin),
	fSearcher(NULL),
	fRunner(NULL)
{
	(void)transport;
	(void)port;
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
	BFont headingFont(*r5_settings_bold_font());
	headingFont.SetSize(headingFont.Size() * 1.25f);
	heading->SetFont(&headingFont);

	// "Searching for available printers…" (Windows' words) with a thin
	// moving bar under it, the whole width, while the window searches,
	// every 15 seconds (owner, 30 Nov 2026).
	BStringView* looking = new BStringView("looking",
		B_TRANSLATE("Searching for available printers…"));
	looking->SetHighColor(tint_color(ui_color(B_PANEL_TEXT_COLOR),
		B_LIGHTEN_1_TINT));
	fSearching = new BarberPole("searching");
	font_height height;
	be_plain_font->GetHeight(&height);
	float line = ceilf(height.ascent + height.descent);
	fSearching->SetExplicitMinSize(BSize(line * 4, ceilf(line * 0.35f)));
	fSearching->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		ceilf(line * 0.35f)));

	// A row per printer, on the document colour, in a border.
	fRows = new BGroupView("found", B_VERTICAL, 0);
	fRows->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	fRows->GroupLayout()->SetExplicitAlignment(
		BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));
	fListHolder = new BGroupView("found holder", B_VERTICAL, 0);
	set_list_scroll_bar(fListHolder, fRows, false);

	// By address, or with a driver of one's own choice: Haiku's disclosure
	// triangle (Tracker's PaneSwitch, as in Find and Installer).
	PaneSwitch* paneSwitch = new PaneSwitch("by hand switch");
	paneSwitch->SetLabels(B_TRANSLATE("Add a printer manually"),
		B_TRANSLATE("Add a printer manually"));
	paneSwitch->SetMessage(new BMessage(kMsgByHand));
	fByHandSwitch = paneSwitch;

	// A printer on the network, or a driver whose output goes to a file that
	// the person chooses at every print (#5245).
	BPopUpMenu* connection = new BPopUpMenu("connection");
	BMenuItem* network = new BMenuItem(B_TRANSLATE("Network address"),
		new BMessage(kMsgConnection));
	network->SetMarked(true);
	connection->AddItem(network);
	fToFile = new BMenuItem(B_TRANSLATE("Save to a file"),
		new BMessage(kMsgConnection));
	connection->AddItem(fToFile);
	connection->SetTargetForItems(this);
	BMenuField* connectionField = new BMenuField("connection",
		B_TRANSLATE("Connection:"), connection);
	fAddress = new BTextControl("address", B_TRANSLATE("Address:"), "", NULL);
	fDriverMenu = new BPopUpMenu(B_TRANSLATE("Driver"));
	fill_driver_menu(fDriverMenu, kAirPrint, 0);
	if (fDriverMenu->FindMarked() == NULL && fDriverMenu->ItemAt(0) != NULL)
		fDriverMenu->ItemAt(0)->SetMarked(true);
	BMenuField* driverField = new BMenuField("driver", B_TRANSLATE("Driver:"),
		fDriverMenu);
	fName = new BTextControl("name", B_TRANSLATE("Name:"), "", NULL);
	fHandAdd = new BButton("add by hand", B_TRANSLATE("Add"),
		new BMessage(kMsgAddByHand));

	FilledBox* byHand = new FilledBox("by hand box");
	BGroupView* byHandGroup = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	byHandGroup->SetViewColor(network_box_fill());
	BLayoutBuilder::Group<>(byHandGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		// R5Book guidelines, Forms: the labels right-aligned in one column.
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(connectionField->CreateLabelLayoutItem(), 0, 0)
			.Add(connectionField->CreateMenuBarLayoutItem(), 1, 0)
			.Add(fAddress->CreateLabelLayoutItem(), 0, 1)
			.Add(fAddress->CreateTextViewLayoutItem(), 1, 1)
			.Add(driverField->CreateLabelLayoutItem(), 0, 2)
			.Add(driverField->CreateMenuBarLayoutItem(), 1, 2)
			.Add(fName->CreateLabelLayoutItem(), 0, 3)
			.Add(fName->CreateTextViewLayoutItem(), 1, 3)
			.End()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fHandAdd)
			.End();
	byHand->AddChild(byHandGroup);
	fByHand = byHand;
	connectionField->SetAlignment(B_ALIGN_RIGHT);
	fAddress->SetAlignment(B_ALIGN_RIGHT, B_ALIGN_LEFT);
	driverField->SetAlignment(B_ALIGN_RIGHT);
	fName->SetAlignment(B_ALIGN_RIGHT, B_ALIGN_LEFT);

	BButton* close = new BButton("close", B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
			.Add(heading)
			.Add(looking)
			.Add(fSearching)
			.End()
		.Add(fListHolder)
		.AddGroup(B_HORIZONTAL)
			.Add(fByHandSwitch)
			.AddGlue()
			.End()
		.Add(fByHand)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(close)
			.End();

	fByHand->Hide();
	fHandAdd->SetEnabled(fAdmin);
	fByHandSwitch->SetEnabled(fAdmin);
	_Rebuild();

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


void
AddPrinterWindow::_Found(BMessage* message)
{
	// The same answer as last time: nothing changes on screen.
	if (fLastFound.HasSameData(*message))
		return;
	fLastFound = *message;

	BStringList drivers;
	printer_drivers(drivers);
	fFound.MakeEmpty();
	BMessage entry;
	for (int32 i = 0; message->FindMessage("printer", i, &entry) == B_OK;
			i++) {
		FoundPrinter* printer = new FoundPrinter;
		printer->name = entry.GetString("name", "");
		printer->detail = entry.GetString("detail", "");
		printer->transport = entry.GetString("transport", "");
		printer->port = entry.GetString("port", "");
		printer->languages = entry.GetString("languages", "");
		printer->added = _Known(printer->transport, printer->port);
		// Network: printing without a driver (AirPrint). USB: the driver
		// for the printer's own language, else a question.
		if (printer->transport == "IPP")
			printer->driver = kAirPrint;
		else
			printer->driver = driver_for_languages(printer->languages,
				drivers);
		fFound.AddItem(printer);
	}
	_Rebuild();
}


/*!	A row per printer (mockup): picture, name in bold, one quiet line, the
	driver question only where one is needed, a plain Add or "Added". Up to
	kVisibleRows rows without a scrollbar.
*/
void
AddPrinterWindow::_Rebuild()
{
	while (BView* child = fRows->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}

	rgb_color quiet = tint_color(ui_color(B_DOCUMENT_TEXT_COLOR),
		B_LIGHTEN_1_TINT);
	float side = ceilf(be_plain_font->Size() * 2.5f);
	BBitmap* picture = r5_mime_icon_bitmap(PSRV_PRINTER_FILETYPE, side);

	for (int32 i = 0; i < fFound.CountItems(); i++) {
		FoundPrinter* printer = fFound.ItemAt(i);
		BStringView* name = new BStringView(NULL, printer->name.String());
		name->SetFont(r5_settings_bold_font());
		BString detailText(printer->detail);
		BString chosen;
		fChosenDrivers.FindString(printer->port.String(), &chosen);
		bool needsDriver = !printer->added && printer->driver.Length() == 0;
		if (printer->added)
			detailText << " · " << B_TRANSLATE("already added");
		else if (needsDriver)
			detailText << " · " << B_TRANSLATE("this printer needs a driver");
		BStringView* detail = new BStringView(NULL, detailText.String());
		detail->SetHighColor(quiet);

		BMessage* addMessage = new BMessage(kMsgAddFound);
		addMessage->AddInt32("index", i);
		BButton* add = new BButton(NULL, printer->added
			? B_TRANSLATE("Added") : B_TRANSLATE("Add"), addMessage);
		add->SetEnabled(fAdmin && !printer->added
			&& (!needsDriver || chosen.Length() > 0));

		BGroupView* text = new BGroupView(B_VERTICAL, 0);
		BLayoutBuilder::Group<>(text)
			.Add(name)
			.Add(detail);
		if (needsDriver) {
			BPopUpMenu* menu = new BPopUpMenu(B_TRANSLATE("Choose a driver"));
			BStringList driverNames;
			printer_drivers(driverNames);
			for (int32 d = 0; d < driverNames.CountStrings(); d++) {
				const BString& driver = driverNames.StringAt(d);
				if (driver == kAirPrint || driver == "PDF Writer"
					|| driver == "Preview") {
					continue;
				}
				BMessage* choose = new BMessage(kMsgChooseDriver);
				choose->AddString("port", printer->port);
				choose->AddString("driver", driver);
				BMenuItem* item = new BMenuItem(driver.String(), choose);
				item->SetMarked(driver == chosen);
				menu->AddItem(item);
			}
			menu->SetTargetForItems(this);
			BMenuField* field = new BMenuField(NULL, B_TRANSLATE("Driver"),
				menu);
			field->SetEnabled(fAdmin);
			text->GroupLayout()->AddItem(
				BSpaceLayoutItem::CreateVerticalStrut(B_USE_SMALL_SPACING));
			BGroupLayout* fieldRow = BLayoutBuilder::Group<>(B_HORIZONTAL)
				.Add(field)
				.AddGlue();
			text->GroupLayout()->AddItem(fieldRow);
			field->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
			field->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		}

		BGroupView* row = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
		BAppearanceKit::BIconView* icon
			= new BAppearanceKit::BIconView("picture", picture);
		BLayoutBuilder::Group<>(row)
			.SetInsets(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(icon)
			.Add(text)
			.AddGlue()
			.Add(add);
		// Every view of a row on the document colour.
		BView* views[] = { row, text, name, detail, icon };
		for (size_t v = 0; v < sizeof(views) / sizeof(views[0]); v++) {
			views[v]->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
			views[v]->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		}
		fRows->GroupLayout()->AddView(row);
		if (i + 1 < fFound.CountItems())
			fRows->GroupLayout()->AddView(new BSeparatorView(B_HORIZONTAL));
	}
	delete picture;

	if (fFound.CountItems() == 0) {
		BStringView* none = new BStringView(NULL,
			B_TRANSLATE("No printer found yet."));
		none->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		none->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		none->SetHighColor(quiet);
		BGroupView* row = new BGroupView(B_HORIZONTAL);
		row->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		BLayoutBuilder::Group<>(row)
			.SetInsets(B_USE_DEFAULT_SPACING)
			.Add(none)
			.AddGlue();
		fRows->GroupLayout()->AddView(row);
	}
	fRows->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());

	// Grow with the rows up to kVisibleRows; a scrollbar only past that.
	font_height bold;
	be_bold_font->GetHeight(&bold);
	float rowHeight = std::max(side, ceilf(bold.ascent + bold.descent) * 2)
		+ 2 * be_control_look->DefaultItemSpacing();
	int32 rows = std::max((int32)3,
		std::min(kVisibleRows, fFound.CountItems()));
	float height = ceilf(rowHeight * rows) + 4;
	fListHolder->SetExplicitMinSize(BSize(be_plain_font->Size() * 36,
		height));
	fListHolder->SetExplicitPreferredSize(BSize(B_SIZE_UNSET,
		fFound.CountItems() <= kVisibleRows ? B_SIZE_UNSET : height));
	set_list_scroll_bar(fListHolder, fRows,
		fFound.CountItems() > kVisibleRows);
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
			|| strcmp(transport, R5_PRINT_TO_FILE_TRANSPORT) == 0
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
AddPrinterWindow::_Add(int32 index)
{
	FoundPrinter* printer = fFound.ItemAt(index);
	if (printer == NULL || printer->added || !fAdmin)
		return;
	BString driver(printer->driver);
	if (driver.Length() == 0)
		fChosenDrivers.FindString(printer->port.String(), &driver);
	if (driver.Length() == 0)
		return;
	BString name = _FreeName(printer->name);
	status_t status = _SendAdd(name.String(), driver.String(),
		printer->transport.String(), printer->port.String());
	if (status != B_OK) {
		show_error(B_TRANSLATE("Couldn't add the printer."), status);
		return;
	}
	PostMessage(B_QUIT_REQUESTED);
}


/*!	A file has no address, and AirPrint is for a printer on the network: with "Save
	to a file" both are off, and the first other driver is chosen. Back to the
	network, AirPrint is the driver again, as when the window opens.
*/
void
AddPrinterWindow::_ChooseConnection()
{
	bool toFile = fToFile->IsMarked();
	fAddress->SetEnabled(!toFile);
	BMenuItem* airPrint = fDriverMenu->FindItem(kAirPrint);
	if (airPrint == NULL)
		return;
	airPrint->SetEnabled(!toFile);
	if (!toFile)
		airPrint->SetMarked(true);
	else if (airPrint->IsMarked()) {
		airPrint->SetMarked(false);
		for (int32 i = 0; i < fDriverMenu->CountItems(); i++) {
			BMenuItem* item = fDriverMenu->ItemAt(i);
			if (item != airPrint) {
				item->SetMarked(true);
				break;
			}
		}
	}
}


/*!	"ipp://", "ipps://" -> IPP; "lpr://host/queue" -> LPR;
	"socket://host:port" -> HP JetDirect. "Save to a file" -> Print To File,
	without an address.
*/
void
AddPrinterWindow::_AddByHand()
{
	BString address(fAddress->Text());
	address.Trim();
	BMenuItem* marked = fDriverMenu->FindMarked();
	bool toFile = fToFile->IsMarked();
	if ((address.Length() == 0 && !toFile) || marked == NULL)
		return;

	BString transport;
	BString port(address);
	if (toFile) {
		transport = R5_PRINT_TO_FILE_TRANSPORT;
		port = "";
	} else if (address.StartsWith("ipp://") || address.StartsWith("ipps://")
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
		show_error(B_TRANSLATE("Couldn't add the printer."), status);
		return;
	}
	PostMessage(B_QUIT_REQUESTED);
}


void
AddPrinterWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFound:
			_Found(message);
			return;

		case kMsgChooseDriver:
		{
			BString port = message->GetString("port", "");
			fChosenDrivers.RemoveName(port.String());
			fChosenDrivers.AddString(port.String(),
				message->GetString("driver", ""));
			_Rebuild();
			return;
		}

		case kMsgAddFound:
			_Add(message->GetInt32("index", -1));
			return;

		case kMsgByHand:
			if (fByHandSwitch->Value() == B_CONTROL_ON) {
				if (fByHand->IsHidden())
					fByHand->Show();
			} else if (!fByHand->IsHidden())
				fByHand->Hide();
			return;

		case kMsgConnection:
			_ChooseConnection();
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
		show_error(B_TRANSLATE("Couldn't change the driver."), status);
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
		show_error(B_TRANSLATE("Couldn't print the test page."),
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
