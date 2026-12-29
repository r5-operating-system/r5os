/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Device Manager. Distributed under the terms of the MIT License.
 */


#include "PropertiesWindow.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <DateTimeFormat.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <GridLayoutBuilder.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <OS.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <R5IconView.h>
#include <R5Icons.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <StringForSize.h>
#include <StringList.h>
#include <StringView.h>
#include <TabView.h>
#include <TextView.h>

#include <package/PackageInfo.h>

#include <math.h>
#include <stdio.h>
#include <time.h>

#include <algorithm>
#include <vector>

#include "DeviceModel.h"
#include "Messages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PropertiesWindow"


using BAppearanceKit::BIconView;


static const int32 kEventLines = 50;
static const off_t kSyslogTail = 2 * 1024 * 1024;


static BStringView*
value_view(const char* name)
{
	BStringView* view = new BStringView(name, "");
	view->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	view->SetTruncation(B_TRUNCATE_MIDDLE);
	return view;
}


static BStringView*
label_view(const char* text)
{
	BStringView* view = new BStringView(NULL, text);
	view->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));
	return view;
}


// A line above a list. It may be wider than its text, or it would keep the
// whole window from growing.
static BStringView*
heading_view(const char* text)
{
	BStringView* view = new BStringView(NULL, text);
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}


static BTextView*
read_only_text(const char* name)
{
	BTextView* text = new BTextView(name, B_WILL_DRAW | B_NAVIGABLE);
	text->MakeEditable(false);
	text->SetWordWrap(true);
	text->SetStylable(false);
	return text;
}


static BString
size_text(off_t size)
{
	char buffer[64];
	return BString(string_for_size((double)size, buffer, sizeof(buffer)));
}


// What the reader thread needs. It owns this.
struct ReadJob {
	BMessenger			window;
	int32				request;
	BString				driver;
	std::vector<BString> needles;
};


// The driver file and the package it comes from.
static void
read_driver(const BString& path, BMessage& out)
{
	if (path.IsEmpty())
		return;
	BEntry entry(path.String(), true);
	off_t bytes = 0;
	if (entry.GetSize(&bytes) == B_OK)
		out.AddInt64("size", bytes);
	time_t modified = 0;
	if (entry.GetModificationTime(&modified) == B_OK)
		out.AddInt64("modified", modified);

	char packagePath[B_PATH_NAME_LENGTH];
	if (find_path_for_path(path.String(), B_FIND_PATH_PACKAGE_PATH, NULL,
			packagePath, sizeof(packagePath)) != B_OK) {
		return;
	}
	BPackageKit::BPackageInfo info;
	if (info.ReadFromPackageFile(packagePath) != B_OK)
		return;
	out.AddString("package", info.Name());
	out.AddString("vendor", info.Vendor());
	out.AddString("version", info.Version().ToString());
	const BStringList& licenses = info.LicenseList();
	if (!licenses.IsEmpty())
		out.AddString("license", licenses.Join(", "));
}


// The last lines of the system log that name one of the needles, newest
// first. No "events" in the answer: the log could not be read.
static void
read_events(const std::vector<BString>& needles, BMessage& out)
{
	BPath log;
	if (find_directory(B_SYSTEM_LOG_DIRECTORY, &log) != B_OK)
		return;
	log.Append("syslog");
	BFile file(log.Path(), B_READ_ONLY);
	off_t size = 0;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK)
		return;

	BString events;
	if (!needles.empty()) {
		off_t offset = size > kSyslogTail ? size - kSyslogTail : 0;
		BString text;
		char* buffer = text.LockBuffer(size - offset + 1);
		if (buffer == NULL)
			return;
		ssize_t read = file.ReadAt(offset, buffer, size - offset);
		text.UnlockBuffer(read > 0 ? read : 0);

		int32 found = 0;
		int32 end = text.Length();
		while (end > 0 && found < kEventLines) {
			int32 lineStart = text.FindLast('\n', end - 1);
			lineStart = lineStart < 0 ? 0 : lineStart + 1;
			BString line;
			text.CopyInto(line, lineStart, end - lineStart);
			for (size_t i = 0; i < needles.size(); i++) {
				if (line.FindFirst(needles[i]) >= 0) {
					events << line << "\n";
					found++;
					break;
				}
			}
			end = lineStart - 1;
		}
	}
	out.AddString("events", events);
}


static status_t
read_thread(void* data)
{
	ReadJob* job = static_cast<ReadJob*>(data);
	BMessage read(kMsgDriverRead);
	read.AddInt32("request", job->request);
	read_driver(job->driver, read);
	read_events(job->needles, read);
	job->window.SendMessage(&read);
	delete job;
	return B_OK;
}


PropertiesWindow::PropertiesWindow(BMessenger mainWindow, const BMessage& device)
	:
	BWindow(BRect(0, 0, 439, 499), "", B_TITLED_WINDOW,
		B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fMainWindow(mainWindow),
	fCookie(0),
	fGone(false),
	fReadRequest(0),
	fIcon(NULL),
	fSharpScale(0),
	fShownProperty(0)
{
	fTabs = new BTabView("tabs", B_WIDTH_FROM_LABEL);
	fTabs->SetBorder(B_NO_BORDER);

	BView* general = _GeneralTab();
	general->SetName(B_TRANSLATE("General"));
	fTabs->AddTab(general);
	BView* driver = _DriverTab();
	driver->SetName(B_TRANSLATE("Driver"));
	fTabs->AddTab(driver);
	BView* details = _DetailsTab();
	details->SetName(B_TRANSLATE("Details"));
	fTabs->AddTab(details);
	BView* events = _EventsTab();
	events->SetName(B_TRANSLATE("Events"));
	fTabs->AddTab(events);

	BButton* close = new BButton("close", B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fTabs)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(close)
		.End();
	SetDefaultButton(close);

	_SetDevice(device);
}


PropertiesWindow::~PropertiesWindow()
{
	delete fIcon;
}


bool
PropertiesWindow::QuitRequested()
{
	BMessage closed(kMsgPropertiesClosed);
	closed.AddUInt32("cookie", fCookie);
	fMainWindow.SendMessage(&closed);
	return true;
}


void
PropertiesWindow::ScreenChanged(BRect frame, color_space mode)
{
	// The icon holds a sharp picture for the scale it was made at.
	if (r5_sharp_scale() != fSharpScale)
		_SetIcon();
	BWindow::ScreenChanged(frame, mode);
}


void
PropertiesWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgDeviceUpdate:
		{
			BMessage device;
			if (message->FindMessage("device", &device) == B_OK)
				_SetDevice(device);
			break;
		}
		case kMsgDeviceGone:
			_SetGone();
			break;

		case kMsgDriverRead:
			if (message->GetInt32("request", 0) == fReadRequest)
				_ShowRead(*message);
			break;

		case kMsgPropertyChosen:
			_ShowProperty(message->GetInt32("index", 0));
			break;

		case kMsgDriverDetails:
		{
			BString text;
			text << B_TRANSLATE("Driver file") << ":\n"
				<< fDevice.GetString("driver path", "") << "\n\n"
				<< B_TRANSLATE("Device paths") << ":\n";
			BString paths = fDevice.GetString("device paths", "");
			if (paths.IsEmpty())
				text << B_TRANSLATE("None");
			else {
				paths.ReplaceAll(", ", "\n");
				text << paths;
			}
			(new BAlert(B_TRANSLATE("Driver details"), text, B_TRANSLATE("OK"),
				NULL, NULL, B_WIDTH_AS_USUAL, B_INFO_ALERT))->Go(NULL);
			break;
		}

		case kMsgToggleDriver:
		{
			BMessage toggle(kMsgToggleDriver);
			toggle.AddUInt32("cookie", fCookie);
			fMainWindow.SendMessage(&toggle);
			break;
		}

		case B_COPY:
			// A text view copies its own selection. A list hands it on.
			if (fValues->IsFocus())
				_CopySelection();
			break;

		case B_FONTS_UPDATED:
			_SetIcon();
			_FitTabs();
			BWindow::MessageReceived(message);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


BView*
PropertiesWindow::_Header(BIconView*& icon, BStringView*& name)
{
	icon = new BIconView("icon");
	name = new BStringView("name", "");
	BFont bold(be_bold_font);
	name->SetFont(&bold);
	name->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	name->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	name->SetTruncation(B_TRUNCATE_END);

	BGroupView* header = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(header)
		.Add(icon)
		.Add(name);
	return header;
}


BView*
PropertiesWindow::_GeneralTab()
{
	BView* header = _Header(fGeneralIcon, fGeneralName);
	fType = value_view("type");
	fManufacturer = value_view("manufacturer");
	fLocation = value_view("location");

	fStatus = read_only_text("status");
	fStatusScroll = new BScrollView("status-scroll", fStatus, 0,
		false, false);
	BBox* box = new BBox("status-box");
	box->SetLabel(B_TRANSLATE("Device status"));
	BLayoutBuilder::Group<>(box, B_VERTICAL)
		.SetInsets(B_USE_DEFAULT_SPACING, B_USE_BIG_SPACING,
			B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING)
		.Add(fStatusScroll);

	BGroupView* view = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(view)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(header)
		.Add(new BSeparatorView(B_HORIZONTAL))
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(label_view(B_TRANSLATE("Device type:")), 0, 0)
			.Add(fType, 1, 0)
			.Add(label_view(B_TRANSLATE("Manufacturer:")), 0, 1)
			.Add(fManufacturer, 1, 1)
			.Add(label_view(B_TRANSLATE("Location:")), 0, 2)
			.Add(fLocation, 1, 2)
		.End()
		.Add(box)
		.AddGlue();
	return view;
}


BView*
PropertiesWindow::_DriverTab()
{
	BView* header = _Header(fDriverIcon, fDriverDeviceName);
	fDriverName = value_view("driver");
	fDriverProvider = value_view("provider");
	fDriverFile = value_view("file");
	fDriverSize = value_view("size");
	fDriverDate = value_view("date");
	fDriverPackage = value_view("package");
	fDriverVersion = value_view("version");
	fDriverLicense = value_view("license");
	fDriverNote = new BStringView("note", "");
	fDriverNote->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fDetailsButton = new BButton("details",
		B_TRANSLATE("Driver details" B_UTF8_ELLIPSIS),
		new BMessage(kMsgDriverDetails));
	fToggleButton = new BButton("toggle", B_TRANSLATE("Turn off driver"),
		new BMessage(kMsgToggleDriver));

	BGroupView* view = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(view)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(header)
		.Add(new BSeparatorView(B_HORIZONTAL))
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(label_view(B_TRANSLATE("Driver:")), 0, 0)
			.Add(fDriverName, 1, 0)
			.Add(label_view(B_TRANSLATE("Provider:")), 0, 1)
			.Add(fDriverProvider, 1, 1)
			.Add(label_view(B_TRANSLATE("Driver file:")), 0, 2)
			.Add(fDriverFile, 1, 2)
			.Add(label_view(B_TRANSLATE("File size:")), 0, 3)
			.Add(fDriverSize, 1, 3)
			.Add(label_view(B_TRANSLATE("Date modified:")), 0, 4)
			.Add(fDriverDate, 1, 4)
			.Add(label_view(B_TRANSLATE("Package:")), 0, 5)
			.Add(fDriverPackage, 1, 5)
			.Add(label_view(B_TRANSLATE("Version:")), 0, 6)
			.Add(fDriverVersion, 1, 6)
			.Add(label_view(B_TRANSLATE("License:")), 0, 7)
			.Add(fDriverLicense, 1, 7)
		.End()
		.AddGlue()
		.Add(fDriverNote)
		.AddGroup(B_HORIZONTAL)
			.Add(fDetailsButton)
			.AddGlue()
			.Add(fToggleButton)
		.End();
	return view;
}


BView*
PropertiesWindow::_DetailsTab()
{
	fPropertyMenu = new BPopUpMenu(B_TRANSLATE("Property"));
	fPropertyField = new BMenuField("property", B_TRANSLATE("Property:"),
		fPropertyMenu);
	fValues = new BListView("values", B_SINGLE_SELECTION_LIST);
	BScrollView* scroll = new BScrollView("values-scroll", fValues, 0, false,
		true);

	BGroupView* view = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(view)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fPropertyField)
		.Add(heading_view(B_TRANSLATE("Value:")))
		.Add(scroll, 1.0f);
	return view;
}


BView*
PropertiesWindow::_EventsTab()
{
	fEvents = read_only_text("events");
	BFont fixed(be_fixed_font);
	fEvents->SetFontAndColor(&fixed);
	fEvents->SetWordWrap(false);
	fEvents->SetText(B_TRANSLATE("Loading" B_UTF8_ELLIPSIS));
	BScrollView* scroll = new BScrollView("events-scroll", fEvents, 0, true,
		true);
	// Without word wrap the longest line is the smallest width of the text,
	// and so of every tab.
	scroll->SetExplicitMinSize(BSize(100, 100));

	BGroupView* view = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(view)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(heading_view(
			B_TRANSLATE("Recent system log lines about this device:")))
		.Add(scroll, 1.0f);
	return view;
}


void
PropertiesWindow::_SetDevice(const BMessage& device)
{
	if (!fGone && !fDevice.IsEmpty() && fDevice.HasSameData(device)) {
		// Nothing changed here, but the log may have new lines.
		_StartReading();
		return;
	}
	fDevice = device;
	fGone = false;
	fCookie = device.GetUInt32("cookie", 0);
	BString name = device.GetString("name", "");
	SetTitle(name);

	_SetIcon();

	fGeneralName->SetText(name);
	fDriverDeviceName->SetText(name);
	fType->SetText(device.GetString("group name", ""));
	BString manufacturer = device.GetString("manufacturer", "");
	fManufacturer->SetText(manufacturer.IsEmpty() ? B_TRANSLATE("Unknown")
		: manufacturer.String());
	BString location = device.GetString("location", "");
	fLocation->SetText(location.IsEmpty() ? B_TRANSLATE("Unknown")
		: location.String());
	fStatus->SetText(device.GetString("status text", ""));

	_FillDriver();
	_FillProperties();
	_FitTabs();
	_StartReading();
}


void
PropertiesWindow::_SetIcon()
{
	BString signature = DeviceModel::GroupIconSignature(fDevice.GetInt32("group",
		DM_GROUP_OTHER));
	float side = roundf(be_plain_font->Size() * 32.0f / 12.0f);
	BBitmap* icon = r5_mime_icon_bitmap(signature, side);
	if (icon == NULL)
		icon = r5_mime_icon_bitmap(kAppSignature, side);
	fGeneralIcon->SetIcon(icon);
	fDriverIcon->SetIcon(icon);
	delete fIcon;
	fIcon = icon;
	fSharpScale = r5_sharp_scale();
}


// The window is 440 by 500 at a 12 point font, as Windows' Properties
// window, and larger when a tab needs it. An explicit minimum replaces what
// the tabs ask for, so ask them first.
void
PropertiesWindow::_FitTabs()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	fStatusScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, line * 4));
	fStatusScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, line * 4));

	float unit = be_plain_font->Size() / 12.0f;
	fTabs->SetExplicitMinSize(BSize(B_SIZE_UNSET, B_SIZE_UNSET));
	BSize needed = fTabs->MinSize();
	fTabs->SetExplicitMinSize(BSize(std::max(needed.width, floorf(410 * unit)),
		std::max(needed.height, floorf(420 * unit))));
}


void
PropertiesWindow::_SetGone()
{
	fGone = true;
	fStatus->SetText(B_TRANSLATE("This device is no longer connected."));
	fToggleButton->SetEnabled(false);
	fDetailsButton->SetEnabled(false);
}


void
PropertiesWindow::_FillDriver()
{
	const char* unknown = B_TRANSLATE("Not available");
	BString path = fDevice.GetString("driver path", "");
	BString driverName = fDevice.GetString("driver label", "");
	int32 kind = fDevice.GetInt32("driver kind", DM_DRIVER_NONE);

	if (driverName.IsEmpty()) {
		driverName = kind == DM_DRIVER_NONE ? B_TRANSLATE("None reported")
			: unknown;
	}
	fDriverName->SetText(driverName);
	fDriverFile->SetText(path.IsEmpty() ? unknown : path.String());

	bool off = fDevice.GetInt32("status", DM_STATUS_WORKING)
		== DM_STATUS_OFF_AFTER_RESTART;
	fToggleButton->SetLabel(off ? B_TRANSLATE("Turn on driver")
		: B_TRANSLATE("Turn off driver"));
	fToggleButton->SetEnabled(!fGone && fDevice.GetBool("can toggle", false));
	fDetailsButton->SetEnabled(!fGone && !path.IsEmpty());

	if (fDevice.GetBool("critical", false) && !path.IsEmpty()) {
		fDriverNote->SetText(B_TRANSLATE(
			"This driver is needed to start the system."));
	} else if (kind == DM_DRIVER_SYSTEM) {
		fDriverNote->SetText(B_TRANSLATE("A part of the system serves this device."));
	} else
		fDriverNote->SetText("");
}


void
PropertiesWindow::_FillProperties()
{
	BString shown;
	if (BMenuItem* item = fPropertyMenu->FindMarked())
		shown = item->Label();

	while (BMenuItem* item = fPropertyMenu->RemoveItem((int32)0))
		delete item;

	int32 select = 0;
	const char* name = NULL;
	for (int32 i = 0; fDevice.FindString("attr name", i, &name) == B_OK; i++) {
		BMessage* message = new BMessage(kMsgPropertyChosen);
		message->AddInt32("index", i);
		fPropertyMenu->AddItem(new BMenuItem(name, message));
		if (shown == name)
			select = i;
	}
	if (BMenuItem* item = fPropertyMenu->ItemAt(select))
		item->SetMarked(true);
	_ShowProperty(select);
}


void
PropertiesWindow::_ShowProperty(int32 index)
{
	fShownProperty = index;
	while (BListItem* item = fValues->RemoveItem((int32)0))
		delete item;

	const char* value = NULL;
	if (fDevice.FindString("attr value", index, &value) != B_OK)
		return;
	// Device paths come as one comma-separated line; show one per row.
	BString all(value);
	int32 start = 0;
	while (start <= all.Length()) {
		int32 comma = all.FindFirst(", ", start);
		BString part;
		all.CopyInto(part, start, (comma < 0 ? all.Length() : comma) - start);
		fValues->AddItem(new BStringItem(part));
		if (comma < 0)
			break;
		start = comma + 2;
	}
}


// Reads the driver file, its package and the system log in a thread. The
// window shows the answer to its last request (kMsgDriverRead).
void
PropertiesWindow::_StartReading()
{
	ReadJob* job = new ReadJob;
	job->window = BMessenger(this);
	job->request = ++fReadRequest;
	job->driver = fDevice.GetString("driver path", "");

	BString driverName = fDevice.GetString("driver name", "");
	if (driverName.Length() >= 3)
		job->needles.push_back(driverName);
	BStringList paths;
	BString(fDevice.GetString("device paths", "")).Split(", ", true, paths);
	for (int32 i = 0; i < paths.CountStrings(); i++) {
		if (paths.StringAt(i).Length() >= 3)
			job->needles.push_back(paths.StringAt(i));
	}

	thread_id thread = spawn_thread(&read_thread, "read driver",
		B_LOW_PRIORITY, job);
	if (thread < 0 || resume_thread(thread) != B_OK) {
		if (thread >= 0)
			kill_thread(thread);
		delete job;
		_ShowRead(BMessage());
	}
}


/*!	Who made the driver: the maker of the card for its own driver, R5 for what is
	in the system's package, and otherwise who the package names.
*/
BString
PropertiesWindow::_DriverProvider(const BMessage& read, const char* unknown) const
{
	BString maker = fDevice.GetString("driver maker", "");
	if (!maker.IsEmpty())
		return maker;
	BString package = read.GetString("package", "");
	BString vendor = read.GetString("vendor", "");
	if (package == "haiku" || package.StartsWith("haiku_") || vendor == "R5OS")
		return BString("R5 Operating System");
	return vendor.IsEmpty() ? BString(unknown) : vendor;
}


void
PropertiesWindow::_ShowRead(const BMessage& read)
{
	const char* unknown = B_TRANSLATE("Not available");

	BString size = unknown;
	int64 bytes = 0;
	if (read.FindInt64("size", &bytes) == B_OK)
		size = size_text(bytes);
	fDriverSize->SetText(size);

	BString date = unknown;
	int64 modified = 0;
	if (read.FindInt64("modified", &modified) == B_OK) {
		// As Locale shows a date and a time, 12- or 24-hour (#5221).
		BString text;
		BDateTimeFormat format;
		if (format.Format(text, modified, B_SHORT_DATE_FORMAT,
				B_SHORT_TIME_FORMAT) == B_OK && text.Length() > 0) {
			date = text;
		}
	}
	fDriverDate->SetText(date);

	BString package = read.GetString("package", "");
	fDriverProvider->SetText(_DriverProvider(read, unknown));
	fDriverPackage->SetText(package.IsEmpty() ? unknown : package.String());
	fDriverVersion->SetText(read.GetString("version", unknown));
	fDriverLicense->SetText(read.GetString("license", unknown));

	BString events;
	if (read.FindString("events", &events) != B_OK)
		events = B_TRANSLATE("Events are not available.");
	else if (events.IsEmpty())
		events = B_TRANSLATE("No events for this device.");
	// The same lines again would take the selection and the place away.
	if (events != fEvents->Text())
		fEvents->SetText(events);
}


void
PropertiesWindow::_CopySelection()
{
	BStringItem* item = dynamic_cast<BStringItem*>(
		fValues->ItemAt(fValues->CurrentSelection()));
	if (item == NULL || !be_clipboard->Lock())
		return;
	BString text(item->Text());
	be_clipboard->Clear();
	BMessage* clip = be_clipboard->Data();
	clip->AddData("text/plain", B_MIME_TYPE, text.String(), text.Length());
	be_clipboard->Commit();
	be_clipboard->Unlock();
}
