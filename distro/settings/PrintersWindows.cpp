/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PrintersWindows.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <AccentButton.h>
#include <Alert.h>
#include <Box.h>
#include <Button.h>
#include <Control.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <PrintJob.h>
#include <SpaceLayoutItem.h>
#include <R5Admin.h>
#include <R5IconView.h>
#include <R5Icons.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <TextControl.h>
#include <View.h>

#include <pr_server.h>
#include <R5PrintServer.h>
#include <r5_mdns.h>

#include "NetworkPage.h"
#include "PrintersPage.h"
#include "SettingsFont.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Printers"


static const uint32 kMsgFound = 'prFd';
static const uint32 kMsgAddFound = 'prAF';
static const uint32 kMsgChooseDriver = 'prCD';
static const uint32 kMsgFold = 'prFo';
static const uint32 kMsgAddByHand = 'prAH';
static const uint32 kMsgClose = 'prCl';
static const uint32 kMsgDoRename = 'prDR';
static const uint32 kMsgDoDriver = 'prDD';
static const uint32 kMsgPickDriver = 'prPD';

static const char* kAirPrint = "AirPrint";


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
	(new BAlert("Printers", text.String(), B_TRANSLATE("OK"), NULL, NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
}


void
printer_drivers(BStringList& drivers)
{
	directory_which which[] = { B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY };
	for (size_t i = 0; i < sizeof(which) / sizeof(which[0]); i++) {
		BPath path;
		if (find_directory(which[i], &path) != B_OK
			|| path.Append("Print") != B_OK) {
			continue;
		}
		BDirectory folder(path.Path());
		BEntry entry;
		while (folder.GetNextEntry(&entry) == B_OK) {
			if (entry.IsDirectory())
				continue;
				// "transport"
			char name[B_FILE_NAME_LENGTH];
			entry.GetName(name);
			if (!drivers.HasString(name))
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


//	#pragma mark - small views


/*!	The busy circle before "Looking on this network and on USB…". */
class SearchSpinner : public BView {
public:
	SearchSpinner()
		:
		BView("spinner", B_WILL_DRAW | B_PULSE_NEEDED),
		fAngle(0)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual BSize MinSize()
	{
		float side = ceilf(be_plain_font->Size() * 0.95f);
		return BSize(side, side);
	}

	virtual BSize MaxSize() { return MinSize(); }

	virtual void Pulse()
	{
		fAngle = (fAngle + 30) % 360;
		Invalidate();
	}

	virtual void Draw(BRect)
	{
		if (Parent() != NULL) {
			SetLowColor(Parent()->ViewColor());
			FillRect(Bounds(), B_SOLID_LOW);
		}
		BRect circle = Bounds().InsetByCopy(1.5f, 1.5f);
		SetPenSize(2);
		SetHighUIColor(B_CONTROL_HIGHLIGHT_COLOR);
		StrokeArc(circle, fAngle, 270);
		SetPenSize(1);
	}

private:
	int32	fAngle;
};


/*!	"▸ Add by address or choose a driver…": a drawn triangle (the fonts
	have no U+25B8) and the bold label; a click folds the part open.
*/
class FoldButton : public BControl {
public:
	FoldButton(const char* label, BMessage* message)
		:
		BControl("fold", label, message, B_WILL_DRAW | B_NAVIGABLE)
	{
		SetFont(r5_settings_bold_font());
	}

	virtual BSize MinSize()
	{
		font_height height;
		GetFontHeight(&height);
		return BSize(StringWidth(Label()) + be_plain_font->Size() * 1.6f,
			ceilf((height.ascent + height.descent) * 1.4f));
	}

	virtual BSize MaxSize() { return MinSize(); }
	virtual BSize PreferredSize() { return MinSize(); }

	virtual void Draw(BRect)
	{
		if (Parent() != NULL) {
			SetLowColor(Parent()->ViewColor());
			FillRect(Bounds(), B_SOLID_LOW);
		}
		font_height height;
		GetFontHeight(&height);
		float unit = be_plain_font->Size();
		float y = (Bounds().Height() + height.ascent - height.descent) / 2;
		float middle = y - height.ascent * 0.35f;
		float size = unit * 0.35f;
		SetHighUIColor(B_PANEL_TEXT_COLOR);
		if (Value() == B_CONTROL_ON) {
			BPoint points[3] = { BPoint(0, middle - size * 0.6f),
				BPoint(size * 1.6f, middle - size * 0.6f),
				BPoint(size * 0.8f, middle + size * 0.8f) };
			FillPolygon(points, 3);
		} else {
			BPoint points[3] = { BPoint(size * 0.3f, middle - size),
				BPoint(size * 0.3f, middle + size),
				BPoint(size * 1.5f, middle) };
			FillPolygon(points, 3);
		}
		DrawString(Label(), BPoint(unit * 1.2f, y));
		if (IsFocus()) {
			SetHighUIColor(B_KEYBOARD_NAVIGATION_COLOR);
			StrokeLine(BPoint(unit * 1.2f, y + 2),
				BPoint(unit * 1.2f + StringWidth(Label()), y + 2));
		}
	}

	virtual void MouseDown(BPoint)
	{
		SetValue(Value() == B_CONTROL_ON ? B_CONTROL_OFF : B_CONTROL_ON);
		Invoke();
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && (bytes[0] == B_SPACE || bytes[0] == B_ENTER)) {
			MouseDown(B_ORIGIN);
			return;
		}
		BControl::KeyDown(bytes, numBytes);
	}
};


//	#pragma mark - AddPrinterWindow


AddPrinterWindow::AddPrinterWindow(BWindow* parent, BMessenger page,
	BObjectList<PrinterInfo, true>* printers, bool admin,
	const char* transport, const char* port)
	:
	BWindow(BRect(0, 0, 600, 380), B_TRANSLATE("Add a printer"),
		B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS | B_CLOSE_ON_ESCAPE),
	fPage(page),
	fAdmin(admin),
	fThread(-1),
	fQuit(false)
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

	float unit = be_plain_font->Size() / 12.0f;
	BStringView* heading = new BStringView("heading",
		B_TRANSLATE("Printers found"));
	BFont headingFont(r5_settings_bold_font());
	headingFont.SetSize(headingFont.Size() * 1.25f);
	heading->SetFont(&headingFont);
	fSearching = new BStringView("searching",
		B_TRANSLATE("Looking on this network and on USB…"));
	fSearching->SetHighColor(tint_color(ui_color(B_PANEL_TEXT_COLOR),
		B_LIGHTEN_1_TINT));
	SetPulseRate(100000);
	fList = new BGroupView("found", B_VERTICAL, 0);
	fList->GroupLayout()->SetExplicitAlignment(
		BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));
	fList->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	BScrollView* scroll = new BScrollView("found scroll", fList, 0, false,
		true, B_FANCY_BORDER);
	scroll->SetExplicitMinSize(BSize(unit * 560, unit * 170));
	scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
	fLockLine = new BStringView("lock line", B_TRANSLATE("An administrator "
		"adds printers for everyone. Open the lock to add one."));

	fFold = new FoldButton(B_TRANSLATE("Add by address or choose a driver…"),
		new BMessage(kMsgFold));
	fAddress = new BTextControl("address", B_TRANSLATE("Address"), "",
		NULL);
	fAddress->TextView()->SetText("");
	fDriverMenu = new BPopUpMenu(B_TRANSLATE("Driver"));
	BStringList drivers;
	printer_drivers(drivers);
	for (int32 i = 0; i < drivers.CountStrings(); i++) {
		BMenuItem* item = new BMenuItem(drivers.StringAt(i).String(), NULL);
		if (drivers.StringAt(i) == kAirPrint)
			item->SetMarked(true);
		fDriverMenu->AddItem(item);
	}
	BMenuField* driverField = new BMenuField("driver", B_TRANSLATE("Driver"),
		fDriverMenu);
	fName = new BTextControl("name", B_TRANSLATE("Name"), "", NULL);
	fHandAdd = new BButton("add by hand", B_TRANSLATE("Add"),
		new BMessage(kMsgAddByHand));
	BGroupView* byHandGroup = new BGroupView("by hand group", B_VERTICAL,
		unit * 6);
	byHandGroup->SetViewColor(network_box_fill());
	FilledBox* byHandBox = new FilledBox("by hand");
	byHandBox->AddChild(byHandGroup);
	fByHand = byHandBox;
	BLayoutBuilder::Group<>(byHandGroup)
		.SetInsets(unit * 12, unit * 8, unit * 12, unit * 10)
		.AddGrid(unit * 8, unit * 6)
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
	fByHand->Hide();

	BButton* close = new BButton("close", B_TRANSLATE("Close"),
		new BMessage(kMsgClose));

	BLayoutBuilder::Group<>(this, B_VERTICAL, unit * 8)
		.SetInsets(unit * 14)
		.Add(heading)
		.AddGroup(B_HORIZONTAL, unit * 6)
			.Add(new SearchSpinner())
			.Add(fSearching)
			.AddGlue()
			.End()
		.Add(scroll)
		.Add(fLockLine)
		.AddGroup(B_HORIZONTAL)
			.Add(fFold)
			.AddGlue()
			.End()
		.Add(fByHand)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(close)
			.End();

	if (fAdmin)
		fLockLine->Hide();
	fHandAdd->SetEnabled(fAdmin);

	if (parent != NULL)
		CenterIn(parent->Frame());
	else
		CenterOnScreen();

	// A port from "Printer found": show it first, chosen.
	(void)transport;
	(void)port;

	_Rebuild();
	fThread = spawn_thread(&_SearchThread, "printer search", B_LOW_PRIORITY,
		this);
	if (fThread >= 0)
		resume_thread(fThread);
}


AddPrinterWindow::~AddPrinterWindow()
{
	fQuit = true;
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
	}
}


/*static*/ status_t
AddPrinterWindow::_SearchThread(void* data)
{
	AddPrinterWindow* window = (AddPrinterWindow*)data;
	while (!window->fQuit) {
		window->_Search();
		// Look again every 15 seconds while the window is open.
		for (int i = 0; i < 150 && !window->fQuit; i++)
			snooze(100000);
	}
	return B_OK;
}


/*!	Network printers through mDNS (IPP, and IPPS when that is all a printer
	offers), USB printers from print_server. Posts kMsgFound.
*/
void
AddPrinterWindow::_Search()
{
	BMessage found(kMsgFound);
	BStringList seen;

	const char* types[] = { "_ipp._tcp.local", "_ipps._tcp.local" };
	r5_mdns_service services[R5_MDNS_MAX_SERVICES];
	for (size_t t = 0; t < sizeof(types) / sizeof(types[0]); t++) {
		int count = r5_mdns_browse(types[t], services, R5_MDNS_MAX_SERVICES,
			800);
		for (int i = 0; i < count && !fQuit; i++) {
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

	if (!fQuit)
		PostMessage(&found);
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
AddPrinterWindow::_Rebuild()
{
	while (BView* child = fList->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}

	BStringList drivers;
	printer_drivers(drivers);
	float unit = be_plain_font->Size() / 12.0f;

	for (int32 i = 0; i < fFound.CountItems(); i++) {
		FoundPrinter* printer = fFound.ItemAt(i);
		BStringView* name = new BStringView(NULL, printer->name.String());
		name->SetFont(r5_settings_bold_font());
		BString detailText(printer->detail);
		if (printer->added)
			detailText << " · " << B_TRANSLATE("already added");
		else if (printer->driver.Length() == 0)
			detailText << " · " << B_TRANSLATE("this printer needs a driver");
		BStringView* detail = new BStringView(NULL, detailText.String());
		detail->SetHighColor(tint_color(ui_color(B_DOCUMENT_TEXT_COLOR),
			B_LIGHTEN_1_TINT));

		BMessage* addMessage = new BMessage(kMsgAddFound);
		addMessage->AddInt32("index", i);
		BButton* add;
		if (printer->added)
			add = new BButton(NULL, B_TRANSLATE("Added"), addMessage);
		else
			add = new BAppearanceKit::BAccentButton(NULL, B_TRANSLATE("Add"),
				addMessage);
		add->SetEnabled(fAdmin && !printer->added
			&& printer->driver.Length() > 0);

		BGroupView* text = new BGroupView(B_VERTICAL, 0);
		text->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		BLayoutBuilder::Group<>(text)
			.Add(name)
			.Add(detail);
		// The driver question, only when this printer needs one.
		if (!printer->added && printer->driver.Length() == 0) {
			BPopUpMenu* menu = new BPopUpMenu(B_TRANSLATE("Choose a driver"));
			for (int32 d = 0; d < drivers.CountStrings(); d++) {
				const BString& driver = drivers.StringAt(d);
				if (driver == kAirPrint || driver == "PDF Writer"
					|| driver == "Preview") {
					continue;
				}
				BMessage* choose = new BMessage(kMsgChooseDriver);
				choose->AddInt32("index", i);
				choose->AddString("driver", driver);
				menu->AddItem(new BMenuItem(driver.String(), choose));
			}
			menu->SetTargetForItems(this);
			BMenuField* field = new BMenuField(NULL, B_TRANSLATE("Driver"),
				menu);
			field->SetEnabled(fAdmin);
			text->GetLayout()->AddView(field);
		}

		BGroupView* row = new BGroupView(B_HORIZONTAL, unit * 10);
		row->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		name->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		detail->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		BBitmap* icon = r5_mime_icon_bitmap(PSRV_PRINTER_FILETYPE,
			ceilf(be_plain_font->Size() * 2.5f));
		BAppearanceKit::BIconView* picture
			= new BAppearanceKit::BIconView("picture", icon);
		delete icon;
		BLayoutBuilder::Group<>(row)
			.SetInsets(unit * 10, unit * 6, unit * 10, unit * 6)
			.Add(picture)
			.Add(text)
			.AddGlue()
			.Add(add);
		fList->GetLayout()->AddView(row);
		if (i + 1 < fFound.CountItems())
			fList->GetLayout()->AddView(new BSeparatorView(B_HORIZONTAL));
	}
	if (fFound.CountItems() == 0) {
		BStringView* none = new BStringView(NULL,
			B_TRANSLATE("No printer found yet."));
		none->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		none->SetHighColor(tint_color(ui_color(B_DOCUMENT_TEXT_COLOR),
			B_LIGHTEN_1_TINT));
		BGroupView* row = new BGroupView(B_HORIZONTAL);
		row->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		BLayoutBuilder::Group<>(row)
			.SetInsets(unit * 10)
			.Add(none);
		fList->GetLayout()->AddView(row);
	}
	fList->GetLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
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
AddPrinterWindow::_Add(int32 index, const char* driver)
{
	FoundPrinter* printer = fFound.ItemAt(index);
	if (printer == NULL || !fAdmin)
		return;
	BString name = _FreeName(printer->name);
	status_t status = _SendAdd(name.String(), driver,
		printer->transport.String(), printer->port.String());
	if (status != B_OK) {
		show_error(B_TRANSLATE("The printer could not be added."), status);
		return;
	}
	Quit();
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
	Quit();
}


void
AddPrinterWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFound:
		{
			BStringList drivers;
			printer_drivers(drivers);
			fFound.MakeEmpty();
			BMessage entry;
			for (int32 i = 0; message->FindMessage("printer", i, &entry)
					== B_OK; i++) {
				FoundPrinter* printer = new FoundPrinter;
				printer->name = entry.GetString("name", "");
				printer->detail = entry.GetString("detail", "");
				printer->transport = entry.GetString("transport", "");
				printer->port = entry.GetString("port", "");
				printer->languages = entry.GetString("languages", "");
				printer->added = _Known(printer->transport, printer->port);
				printer->unsupported = false;
				// Network: printing without a driver (AirPrint). USB: the
				// driver for the printer's own language, else a question.
				if (printer->transport == "IPP")
					printer->driver = kAirPrint;
				else
					printer->driver = driver_for_languages(printer->languages,
						drivers);
				fFound.AddItem(printer);
			}
			_Rebuild();
			return;
		}

		case kMsgChooseDriver:
		{
			int32 index = message->GetInt32("index", -1);
			const char* driver = message->GetString("driver", "");
			_Add(index, driver);
			return;
		}

		case kMsgAddFound:
		{
			int32 index = message->GetInt32("index", -1);
			FoundPrinter* printer = fFound.ItemAt(index);
			if (printer != NULL)
				_Add(index, printer->driver.String());
			return;
		}

		case kMsgFold:
			if (fFold->Value() == B_CONTROL_ON) {
				if (fByHand->IsHidden())
					fByHand->Show();
			} else if (!fByHand->IsHidden())
				fByHand->Hide();
			return;

		case kMsgAddByHand:
			_AddByHand();
			return;

		case kMsgClose:
			Quit();
			return;
	}
	BWindow::MessageReceived(message);
}


//	#pragma mark - RenamePrinterWindow


RenamePrinterWindow::RenamePrinterWindow(BWindow* parent, BMessenger page,
	const char* name)
	:
	BWindow(BRect(0, 0, 360, 120), B_TRANSLATE("Rename printer"),
		B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_NOT_RESIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fPage(page),
	fOldName(name)
{
	if (parent != NULL) {
		SetFeel(B_MODAL_SUBSET_WINDOW_FEEL);
		AddToSubset(parent);
	}
	float unit = be_plain_font->Size() / 12.0f;
	fName = new BTextControl("name", B_TRANSLATE("Name"), name, NULL);
	BButton* rename = new BButton("rename", B_TRANSLATE("Rename"),
		new BMessage(kMsgDoRename));
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<>(this, B_VERTICAL, unit * 10)
		.SetInsets(unit * 14)
		.Add(fName)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(rename)
			.End();
	rename->MakeDefault(true);
	fName->MakeFocus(true);
	if (parent != NULL)
		CenterIn(parent->Frame());
}


void
RenamePrinterWindow::MessageReceived(BMessage* message)
{
	if (message->what != kMsgDoRename) {
		BWindow::MessageReceived(message);
		return;
	}
	BString name(fName->Text());
	name.Trim();
	if (name.Length() == 0 || name == fOldName) {
		Quit();
		return;
	}
	BMessage request(R5_PSRV_RENAME_PRINTER);
	request.AddString("name", fOldName);
	request.AddString("new name", name);
	status_t status = send_admin(request);
	if (status != B_OK) {
		show_error(B_TRANSLATE("The printer could not be renamed."), status);
		return;
	}
	BMessage renamed(kMsgPrinterRenamed);
	renamed.AddString("name", name);
	fPage.SendMessage(&renamed);
	Quit();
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
	float unit = be_plain_font->Size() / 12.0f;
	fMenu = new BPopUpMenu(B_TRANSLATE("Driver"));
	BStringList drivers;
	printer_drivers(drivers);
	for (int32 i = 0; i < drivers.CountStrings(); i++) {
		const BString& name = drivers.StringAt(i);
		if (name == "PDF Writer")
			continue;
		BMenuItem* item = new BMenuItem(name.String(), NULL);
		item->SetMarked(name == driver);
		fMenu->AddItem(item);
	}
	BMenuField* field = new BMenuField("driver", B_TRANSLATE("Driver"),
		fMenu);
	BButton* change = new BButton("change", B_TRANSLATE("Change"),
		new BMessage(kMsgDoDriver));
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<>(this, B_VERTICAL, unit * 10)
		.SetInsets(unit * 14)
		.Add(field)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(change)
			.End();
	change->MakeDefault(true);
	if (parent != NULL)
		CenterIn(parent->Frame());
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
	BMessage renamed(kMsgPrinterRenamed);
	renamed.AddString("name", fPrinter);
	fPage.SendMessage(&renamed);
	Quit();
}


//	#pragma mark - Test page


class TestPageView : public BView {
public:
	TestPageView(BRect frame, const char* printer)
		:
		BView(frame, "test page", B_FOLLOW_NONE, B_WILL_DRAW),
		fPrinter(printer)
	{
	}

	virtual void Draw(BRect)
	{
		BRect bounds = Bounds();
		BFont font(be_bold_font);
		font.SetSize(28);
		SetFont(&font);
		SetHighColor(0, 0, 0);
		DrawString(B_TRANSLATE("R5 test page"), BPoint(36, 60));

		font = *be_plain_font;
		font.SetSize(12);
		SetFont(&font);
		char date[64];
		time_t now = time(NULL);
		strftime(date, sizeof(date), "%Y-%m-%d %H:%M", localtime(&now));
		BString line(B_TRANSLATE("Printer: %printer%"));
		line.ReplaceAll("%printer%", fPrinter);
		DrawString(line.String(), BPoint(36, 90));
		DrawString(date, BPoint(36, 108));
		DrawString("The quick brown fox jumps over the lazy dog. "
			"Ünïcødé ŝtüff · 日本語 · Ελληνικά", BPoint(36, 132));

		// Colours: red, green, blue, cyan, magenta, yellow, black.
		rgb_color colors[] = { {255, 0, 0, 255}, {0, 160, 0, 255},
			{0, 0, 255, 255}, {0, 200, 220, 255}, {220, 0, 200, 255},
			{250, 220, 0, 255}, {0, 0, 0, 255} };
		float x = 36;
		for (size_t i = 0; i < sizeof(colors) / sizeof(colors[0]); i++) {
			SetHighColor(colors[i]);
			FillRect(BRect(x, 150, x + 50, 200));
			x += 60;
		}
		// A grey ramp and the edge of the printable area.
		for (int i = 0; i < 16; i++) {
			uint8 v = (uint8)(i * 17);
			SetHighColor(v, v, v);
			FillRect(BRect(36 + i * 26, 220, 36 + i * 26 + 25, 250));
		}
		SetHighColor(0, 0, 0);
		StrokeRect(bounds.InsetByCopy(2, 2));
		StrokeLine(BPoint(36, 270), BPoint(bounds.right - 36, bounds.bottom
			- 36));
		StrokeEllipse(BRect(bounds.right - 160, 150, bounds.right - 36, 274));
	}

private:
	BString	fPrinter;
};


static status_t
test_page_thread(void* data)
{
	BString printer((const char*)data);
	free(data);

	// The settings of that printer, not of the account's default.
	BMessenger server(PSRV_SIGNATURE_TYPE);
	BMessage request(PSRV_GET_DEFAULT_SETTINGS);
	request.AddString("printer", printer);
	BMessage reply;
	if (server.SendMessage(&request, &reply, 5000000, 60000000) != B_OK
		|| !reply.HasRect(PSRV_FIELD_PRINTABLE_RECT)) {
		show_error(B_TRANSLATE("The test page could not be printed."),
			B_ERROR);
		return B_ERROR;
	}

	BMessage* settings = new BMessage(reply);
	settings->RemoveName(PSRV_FIELD_CURRENT_PRINTER);
	settings->AddString(PSRV_FIELD_CURRENT_PRINTER, printer);
	settings->RemoveName("copies");
	settings->AddInt32("copies", 1);
	settings->RemoveName("first_page");
	settings->AddInt32("first_page", 1);
	settings->RemoveName("last_page");
	settings->AddInt32("last_page", -1);

	BPrintJob job(B_TRANSLATE("Test page"));
	job.SetSettings(settings);
	BRect printable = job.PrintableRect().OffsetToCopy(B_ORIGIN);

	BWindow* window = new BWindow(printable.OffsetByCopy(-20000, -20000),
		"test page", B_NO_BORDER_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, 0);
	TestPageView* view = new TestPageView(printable, printer.String());
	window->AddChild(view);
	window->Lock();
	job.BeginJob();
	if (job.CanContinue()) {
		job.DrawView(view, view->Bounds(), B_ORIGIN);
		job.SpoolPage();
		job.CommitJob();
	}
	window->Quit();
	return B_OK;
}


void
print_test_page(const char* printer)
{
	thread_id thread = spawn_thread(&test_page_thread, "test page",
		B_NORMAL_PRIORITY, strdup(printer));
	if (thread >= 0)
		resume_thread(thread);
}
