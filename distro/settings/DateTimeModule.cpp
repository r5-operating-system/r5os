/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Date and time page (issue #5666, docs/design/mockup-date-time.html): the
 * Time preferences as a Settings page, under System. Three tabs, as the
 * Tracker page has them (a BSegmentedControl over a card layout, "--tab"
 * names date-time, time-zone and clock):
 *
 * - Date and time, for the whole computer: the clock, "Set the time
 *   automatically" with the time server, when it was last set and Set now,
 *   the date and time fields, and the hardware clock for Windows.
 * - Time zone, for the whole computer: a search field over the zones.
 * - Clock, per person: the Deskbar clock.
 *
 * The first two are gray until the lock is open (the Power page's way: the
 * page grays its own controls on kMsgRefreshPage, so the Clock tab and the
 * tabs themselves stay usable). Everything goes through the calls R5's copy
 * of Time used (distro/rest/src/preferences/time): the clock, the time zone
 * and the hardware clock through Login (r5_admin_set_clock(),
 * r5_admin_set_timezone(), r5_admin_set_clock_gmt()), the network time
 * settings of the computer through Time's own Settings class and NTP client
 * (NetworkTimeView.cpp and ntp.cpp, built into this add-on), the zone list
 * from TimeZoneList.cpp (shared with the installer), and the Deskbar clock
 * with the messages Haiku's Time sends Deskbar (ClockView.cpp).
 */


#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <DateFormat.h>
#include <DateTime.h>
#include <DateTimeEdit.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <List.h>
#include <LocaleRoster.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <MutableLocaleRoster.h>
#include <OverlayScrollView.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <SeparatorItem.h>
#include <SegmentedControl.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <TextControl.h>
#include <TimeFormat.h>
#include <TimeZone.h>
#include <Window.h>

#include <ctype.h>
#include <string.h>
#include <time.h>

#include <syscalls.h>

#include "AdminLock.h"
#include "NetworkTimeView.h"
#include "TimeZoneList.h"
#include "TimeZoneListItem.h"
#include "TimeZoneListView.h"


using BAppearanceKit::BSegmentedControl;
using BPrivate::DateEdit;
using BPrivate::MutableLocaleRoster;
using BPrivate::TimeEdit;


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Date and time"


static const uint32 kMsgTab = 'dtTb';
static const uint32 kMsgTick = 'dtTk';
static const uint32 kMsgAutomatic = 'dtAu';
static const uint32 kMsgServer = 'dtSv';
static const uint32 kMsgOtherServer = 'dtOs';
static const uint32 kMsgOtherEntered = 'dtOe';
static const uint32 kMsgSetNow = 'dtSn';
static const uint32 kMsgDateTimeEdited = 'dtDe';
static const uint32 kMsgWindows = 'dtWn';
static const uint32 kMsgZoneSearch = 'dtZf';
static const uint32 kMsgZoneSelected = 'dtZs';
static const uint32 kMsgClockOption = 'dtCk';

// Deskbar's clock messages, the values of Haiku's Time (TimeMessages.h,
// which also has a kMsgRevert of its own): a question, and a toggle each.
static const uint32 kDeskbarGetClock = 'GCkS';
static const uint32 kDeskbarShowClock = 'ShTm';
static const uint32 kDeskbarShowSeconds = 'SwSc';
static const uint32 kDeskbarShowDayOfWeek = 'SwDw';
static const uint32 kDeskbarShowTimeZone = 'SwTz';
static const char* kDeskbarSignature = "application/x-vnd.Be-TSKB";

// The time server Defaults chooses: the first of Time's own defaults
// (Settings::ResetServersToDefaults()).
static const char* kDefaultServer = "pool.ntp.org";


// The tabs, and the names "--tab" takes (Deskbar's clock menu opens the page
// on Clock).
enum {
	kTabDateTime = 0,
	kTabTimeZone,
	kTabClock
};


static const char* kTabNames[] = {
	"date-time",
	"time-zone",
	"clock"
};


enum {
	kClockShow = 0,
	kClockSeconds,
	kClockDayOfWeek,
	kClockTimeZone,
	kClockOptionCount
};


static const uint32 kDeskbarToggles[kClockOptionCount] = {
	kDeskbarShowClock,
	kDeskbarShowSeconds,
	kDeskbarShowDayOfWeek,
	kDeskbarShowTimeZone
};


static const char* kDeskbarFields[kClockOptionCount] = {
	"showClock",
	"showSeconds",
	"showDayOfWeek",
	"showTimeZone"
};


/*!	The Deskbar clock as Deskbar has it. "known" is false while Deskbar
	does not answer (it is not running, or its clock view is gone).
*/
struct ClockOptions {
	bool	known;
	bool	values[kClockOptionCount];

	ClockOptions()
		:
		known(false)
	{
		// Haiku's (and Deskbar's) defaults: the clock, nothing else.
		values[kClockShow] = true;
		for (int32 i = kClockSeconds; i < kClockOptionCount; i++)
			values[i] = false;
	}

	bool SameValues(const ClockOptions& other) const
	{
		for (int32 i = 0; i < kClockOptionCount; i++) {
			if (values[i] != other.values[i])
				return false;
		}
		return true;
	}
};


static ClockOptions
ask_deskbar_clock()
{
	ClockOptions options;
	BMessenger deskbar(kDeskbarSignature);
	BMessage request(kDeskbarGetClock);
	BMessage reply;
	if (!deskbar.IsValid()
		|| deskbar.SendMessage(&request, &reply, 500000, 500000) != B_OK
		|| reply.what != kDeskbarGetClock)
		return options;
	for (int32 i = 0; i < kClockOptionCount; i++) {
		bool value;
		if (reply.FindBool(kDeskbarFields[i], &value) != B_OK)
			return ClockOptions();
		options.values[i] = value;
	}
	options.known = true;
	return options;
}


static BString
current_zone_id()
{
	BTimeZone zone;
	BLocaleRoster::Default()->GetDefaultTimeZone(&zone);
	return zone.ID();
}


static bool
hardware_clock_is_gmt()
{
	bool gmt = true;
	_kern_get_real_time_clock_is_gmt(&gmt);
	return gmt;
}


/*!	The check of Time's NetworkTimeView::_IsValidServerName(): a host name,
	no scheme.
*/
static bool
is_valid_server_name(const char* name)
{
	if (name == NULL || name[0] == '\0')
		return false;
	for (int32 i = 0; name[i] != '\0'; i++) {
		char c = name[i];
		if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_'))
			return false;
	}
	return true;
}


static BStringView*
hint_view(const char* name, const char* text)
{
	BStringView* view = new BStringView(name, text);
	view->SetHighColor(r5_settings_quiet_text());
	return view;
}


class DateTimeModule;


// #pragma mark - BigClock


/*!	The large clock over the Date and time tab: the time, and under it the
	date and the time zone. It draws its own fonts, so the plain font that
	Settings gives every page does not shrink it.
*/
class BigClock : public BView {
public:
								BigClock();

	virtual	void				Draw(BRect updateRect);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();

			void				SetTexts(const BString& time,
									const BString& line);

private:
			void				_Fonts(BFont& big, BFont& small) const;

			BString				fTime;
			BString				fLine;
};


BigClock::BigClock()
	:
	BView("big clock", B_WILL_DRAW)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
BigClock::_Fonts(BFont& big, BFont& small) const
{
	big = *r5_settings_bold_font();
	big.SetSize(roundf(big.Size() * 3.0f));
	small = *r5_settings_plain_font();
}


BSize
BigClock::MinSize()
{
	BFont big;
	BFont small;
	_Fonts(big, small);
	font_height bigHeight;
	font_height smallHeight;
	big.GetHeight(&bigHeight);
	small.GetHeight(&smallHeight);
	float height = ceilf(bigHeight.ascent + bigHeight.descent)
		+ ceilf(smallHeight.ascent + smallHeight.descent
			+ smallHeight.leading) + be_control_look->DefaultItemSpacing() / 2;
	return BSize(big.StringWidth("00:00:00"), height);
}


BSize
BigClock::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


void
BigClock::SetTexts(const BString& time, const BString& line)
{
	if (time == fTime && line == fLine)
		return;
	fTime = time;
	fLine = line;
	Invalidate();
}


void
BigClock::Draw(BRect updateRect)
{
	(void)updateRect;
	BFont big;
	BFont small;
	_Fonts(big, small);
	font_height bigHeight;
	font_height smallHeight;
	big.GetHeight(&bigHeight);
	small.GetHeight(&smallHeight);
	BRect bounds = Bounds();

	SetHighUIColor(B_PANEL_TEXT_COLOR);
	SetFont(&big);
	float y = ceilf(bigHeight.ascent);
	DrawString(fTime.String(),
		BPoint(roundf((bounds.Width() - StringWidth(fTime.String())) / 2), y));

	SetFont(&small);
	SetHighColor(r5_settings_quiet_text());
	y = ceilf(bigHeight.ascent + bigHeight.descent)
		+ be_control_look->DefaultItemSpacing() / 2 + ceilf(smallHeight.ascent);
	DrawString(fLine.String(),
		BPoint(roundf((bounds.Width() - StringWidth(fLine.String())) / 2), y));
}


// #pragma mark - ZoneList


/*!	Time's zone list with the time in each zone at the right of its row
	(the mockup), and no clicks or keys while the lock is closed.
*/
class ZoneList : public TimeZoneListView {
public:
								ZoneList();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

			void				SetLocked(bool locked);

private:
			BTimeFormat			fFormat;
			bool				fLocked;
};


ZoneList::ZoneList()
	:
	TimeZoneListView(),
	fLocked(false)
{
}


void
ZoneList::SetLocked(bool locked)
{
	if (fLocked == locked)
		return;
	fLocked = locked;
	Invalidate();
}


void
ZoneList::MouseDown(BPoint where)
{
	if (fLocked) {
		// Folding a region open or closed changes nothing.
		int32 index = IndexOf(where);
		TimeZoneListItem* item = dynamic_cast<TimeZoneListItem*>(
			ItemAt(index));
		if (item == NULL)
			return;
		if (item->HasTimeZone()) {
			r5_admin_press_locked(this);
			return;
		}
	}
	TimeZoneListView::MouseDown(where);
}


void
ZoneList::KeyDown(const char* bytes, int32 numBytes)
{
	if (fLocked && numBytes == 1 && bytes[0] != B_PAGE_UP
		&& bytes[0] != B_PAGE_DOWN && bytes[0] != B_HOME
		&& bytes[0] != B_END)
		return;
	TimeZoneListView::KeyDown(bytes, numBytes);
}


void
ZoneList::Draw(BRect updateRect)
{
	TimeZoneListView::Draw(updateRect);

	time_t now = time(NULL);
	float inset = be_control_look->DefaultLabelSpacing();
	for (int32 i = 0; i < CountItems(); i++) {
		BRect frame = ItemFrame(i);
		if (!frame.Intersects(updateRect))
			continue;
		TimeZoneListItem* item = dynamic_cast<TimeZoneListItem*>(ItemAt(i));
		if (item == NULL || !item->HasTimeZone())
			continue;
		BString text;
		if (fFormat.Format(text, now, B_SHORT_TIME_FORMAT,
				&item->TimeZone()) != B_OK)
			continue;
		font_height height;
		GetFontHeight(&height);
		SetHighUIColor(item->IsSelected()
			? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);
		if (fLocked) {
			SetHighColor(disable_color(HighColor(),
				ui_color(item->IsSelected()
					? B_LIST_SELECTED_BACKGROUND_COLOR
					: B_LIST_BACKGROUND_COLOR)));
		}
		SetDrawingMode(B_OP_OVER);
		DrawString(text.String(), BPoint(
			frame.right - inset - StringWidth(text.String()),
			frame.top + roundf((frame.Height() - height.ascent
				- height.descent) / 2 + height.ascent)));
		SetDrawingMode(B_OP_COPY);
	}
}


// #pragma mark - DateTimeView


class DateTimeView : public BGroupView {
public:
								DateTimeView(DateTimeModule* module,
									SettingsContext* context);
	virtual						~DateTimeView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				WindowActivated(bool active);
	virtual	void				MessageReceived(BMessage* message);

			void				ShowState();
			// a date or time is being typed
			bool				IsEditing() const;
			void				ShowClockOptions();
			void				ShowSynchronizing(bool running);
			void				ShowSyncResult(status_t status,
									const char* error, int32 errorCode);

private:
			BView*				_DateTimeTab();
			BView*				_TimeZoneTab();
			BView*				_ClockTab();
			void				_ShowTab(int32 index);
			void				_SelectTab(const char* name);
			void				_Tick();
			void				_ShowServers();
			void				_ShowLastSet();
			void				_FillZones(const char* filter);
			void				_SyncEnabled();
			bool				_Allowed() const;

			DateTimeModule*		fModule;
			SettingsContext*	fContext;
			BMessageRunner*		fTicker;
			bool				fUpdating;

			BSegmentedControl*	fTabs;
			BCardLayout*		fCards;

			BigClock*			fClock;
			BCheckBox*			fAutomatic;
			BMenuField*			fServerField;
			BPopUpMenu*			fServerMenu;
			BStringView*		fLastSet;
			BButton*			fSetNow;
			BTextControl*		fOtherServer;
			BStringView*		fDateLabel;
			DateEdit*			fDateEdit;
			BStringView*		fTimeLabel;
			TimeEdit*			fTimeEdit;
			BStringView*		fEditHint;
			BCheckBox*			fWindows;

			BTextControl*		fZoneSearch;
			ZoneList*			fZoneList;
			int32				fZoneMinute;

			BCheckBox*			fClockBoxes[kClockOptionCount];

			bool				fSynchronizing;
			BString				fSyncError;
};


// #pragma mark - DateTimeModule


class DateTimeModule : public SettingsModule,
	public SettingsRemadePage {
public:
								DateTimeModule();
	virtual						~DateTimeModule();

	virtual	const char*			Identifier() const { return "datetime"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Date and time"); }
	virtual	const char*			Category() const { return "system"; }
	virtual	const char*			Description() const
									{ return B_TRANSLATE("Date, time and "
										"time zone"); }
	virtual	const char*			Keywords() const
									{ return B_TRANSLATE_COMMENT("date time "
										"clock zone timezone calendar ntp "
										"server synchronize automatic "
										"hardware rtc gmt utc deskbar",
										"Search words, separated by spaces. "
										"Keep the English words and add "
										"words in your language."); }
	virtual	bool				RequiresAdmin() const { return false; }
	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const;
	virtual	status_t			ApplyDefaults(SettingsContext* context);

	virtual	bool				CanRemakePage(BView* page) const;

			bool				Allowed() const;
			Settings*			Network() const { return fNetwork; }
			const ClockOptions&	Clock() const { return fClock; }
			bool				Synchronizing() const
									{ return fSyncThread >= 0; }
			const BString&		ZoneID() const { return fZoneID; }
			bool				HardwareClockGMT() const { return fGMT; }

			void				SetAutomatic(bool automatic);
			status_t			SetServer(const char* server);
			void				SynchronizeNow();
			void				SynchronizeDone(BMessage* result);
			void				SetDateTime(const BDateTime& dateTime);
			void				SetHardwareClockGMT(bool gmt);
			void				SetZone(const BTimeZone& zone);
			void				SetClockOption(int32 option, bool value);
			void				RefreshClock();
			void				RefreshMachine();
			void				ClearView(DateTimeView* view);

private:
			status_t			_SaveNetwork();
			void				_Changed();
			bool				_MachineModified() const;
			int32				_ServerIndex(const char* server) const;
			BString				_Server() const;
			status_t			_ApplyClock(const ClockOptions& options);
			bool				_SetZoneByID(const char* id);

			DateTimeView*		fView;
			SettingsContext*	fContext;
			Settings*			fNetwork;
			thread_id			fSyncThread;
			ClockOptions		fClock;
			BString				fZoneID;
			bool				fGMT;

			// What the page found when it was opened
			bool				fOpenedAutomatic;
			BString				fOpenedServer;
			BString				fOpenedZoneID;
			bool				fOpenedGMT;
			ClockOptions		fOpenedClock;
			time_t				fTimeAtStart;
			bigtime_t			fSystemTimeAtStart;
			bool				fTimeSetByHand;
};


// #pragma mark - DateTimeView


DateTimeView::DateTimeView(DateTimeModule* module, SettingsContext* context)
	:
	BGroupView("date and time page", B_VERTICAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fContext(context),
	fTicker(NULL),
	fUpdating(false),
	fZoneMinute(-1),
	fSynchronizing(false)
{
	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->SetFont(r5_settings_plain_font());
	fTabs->SetChosenFont(r5_settings_bold_font());
	fTabs->AddSegment(B_TRANSLATE("Date and time"));
	fTabs->AddSegment(B_TRANSLATE("Time zone"));
	fTabs->AddSegment(B_TRANSLATE("Clock"));
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(kTabDateTime);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	cards->SetViewColor(B_TRANSPARENT_COLOR);
	fCards->AddView(_DateTimeTab());
	fCards->AddView(_TimeZoneTab());
	fCards->AddView(_ClockTab());
	fCards->SetVisibleItem(kTabDateTime);

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
			.End()
		.Add(cards);

	ShowState();
	ShowClockOptions();
}


DateTimeView::~DateTimeView()
{
	delete fTicker;
	// As _FillZones(): the list does not delete its items (and their time
	// zones): take them all out, then delete them.
	BList items;
	for (int32 i = 0; i < fZoneList->FullListCountItems(); i++)
		items.AddItem(fZoneList->FullListItemAt(i));
	fZoneList->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
	if (fModule != NULL)
		fModule->ClearView(this);
}


BView*
DateTimeView::_DateTimeTab()
{
	fClock = new BigClock();

	fAutomatic = new BCheckBox("automatic",
		B_TRANSLATE("Set the time automatically"),
		new BMessage(kMsgAutomatic));

	fServerMenu = new BPopUpMenu("server");
	fServerField = new BMenuField("server", B_TRANSLATE("Time server:"),
		fServerMenu);
	fLastSet = hint_view("last set", "");
	fSetNow = new BButton("set now", B_TRANSLATE("Set now"),
		new BMessage(kMsgSetNow));
	fOtherServer = new BTextControl("other server",
		B_TRANSLATE("Other server:"), "", new BMessage(kMsgOtherEntered));
	fOtherServer->TextView()->SetExplicitMinSize(
		BSize(be_plain_font->StringWidth("de.pool.ntp.org") * 1.5f,
			B_SIZE_UNSET));
	fOtherServer->Hide();

	fDateLabel = new BStringView("date label", B_TRANSLATE("Date:"));
	fDateEdit = new DateEdit("date", 3, new BMessage(kMsgDateTimeEdited));
	fTimeLabel = new BStringView("time label", B_TRANSLATE("Time:"));
	fTimeEdit = new TimeEdit("time", 5, new BMessage(kMsgDateTimeEdited));
	fEditHint = hint_view("edit hint",
		B_TRANSLATE("Turn off automatic time to change this"));

	fWindows = new BCheckBox("windows",
		B_TRANSLATE("Keep the clock in local time (for Windows on this "
			"computer)"),
		new BMessage(kMsgWindows));

	BBox* box = new BBox("date and time box");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("Date and time")));
	BGroupView* inside = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(inside)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fAutomatic)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_DEFAULT_SPACING, 0, 0, 0)
			.Add(fServerField)
			.Add(fLastSet)
			.AddGlue()
			.Add(fSetNow)
			.End()
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_DEFAULT_SPACING, 0, 0, 0)
			.Add(fOtherServer)
			.AddGlue()
			.End()
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(fDateLabel)
			.Add(fDateEdit)
			.AddStrut(B_USE_DEFAULT_SPACING)
			.Add(fTimeLabel)
			.Add(fTimeEdit)
			.Add(fEditHint)
			.AddGlue()
			.End()
		.Add(fWindows);
	box->AddChild(inside);

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.Add(fClock)
		.Add(box)
		.AddGlue();
	return tab;
}


BView*
DateTimeView::_TimeZoneTab()
{
	fZoneSearch = new BTextControl("zone search", NULL, "",
		new BMessage(kMsgZoneSearch));
	fZoneSearch->SetModificationMessage(new BMessage(kMsgZoneSearch));
	fZoneSearch->TextView()->SetExplicitMinSize(
		BSize(be_plain_font->StringWidth("M") * 24, B_SIZE_UNSET));
	BStringView* searchLabel = new BStringView("zone search label",
		B_TRANSLATE("Search for a city, country or region:"));

	fZoneList = new ZoneList();
	fZoneList->SetSelectionMessage(new BMessage(kMsgZoneSelected));
	BScrollView* scroll = new BAppearanceKit::BOverlayScrollView("zone scroll",
		fZoneList);
	scroll->SetExplicitMinSize(BSize(B_SIZE_UNSET,
		be_plain_font->Size() * 18));

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(searchLabel)
			.Add(fZoneSearch)
			.AddGlue()
			.End()
		.Add(scroll);

	_FillZones(NULL);
	return tab;
}


BView*
DateTimeView::_ClockTab()
{
	const char* labels[kClockOptionCount] = {
		B_TRANSLATE("Show the clock in the Deskbar"),
		B_TRANSLATE("Show seconds"),
		B_TRANSLATE("Show the day of the week"),
		B_TRANSLATE("Show the time zone")
	};
	for (int32 i = 0; i < kClockOptionCount; i++) {
		BMessage* message = new BMessage(kMsgClockOption);
		message->AddInt32("option", i);
		fClockBoxes[i] = new BCheckBox(kDeskbarFields[i], labels[i], message);
	}

	BBox* box = new BBox("clock box");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("Deskbar clock")));
	BGroupView* inside = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(inside)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fClockBoxes[kClockShow])
		.AddGroup(B_VERTICAL, 0)
			.SetInsets(B_USE_DEFAULT_SPACING, 0, 0, 0)
			.Add(fClockBoxes[kClockSeconds])
			.Add(fClockBoxes[kClockDayOfWeek])
			.Add(fClockBoxes[kClockTimeZone])
			.End();
	box->AddChild(inside);

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.Add(box)
		.Add(hint_view("clock hint",
			B_TRANSLATE("To choose a 12- or 24-hour clock, go to Language and "
				"region.")))
		.AddGlue();
	return tab;
}


bool
DateTimeView::_Allowed() const
{
	return fModule != NULL && fModule->Allowed();
}


void
DateTimeView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fTabs->SetTarget(this);
	fAutomatic->SetTarget(this);
	fServerMenu->SetTargetForItems(this);
	fSetNow->SetTarget(this);
	fOtherServer->SetTarget(this);
	fDateEdit->SetTarget(this);
	fTimeEdit->SetTarget(this);
	// Give both fields one fixed width, so they do not grow when the hint
	// next to them hides: Haiku's SectionEdit only knows its tightest size.
	// Two digits of room per section keep the numbers off the arrows.
	float digits = StringWidth("00");
	fDateEdit->SetExplicitMinSize(BSize(B_SIZE_UNSET, B_SIZE_UNSET));
	BSize dateSize = fDateEdit->MinSize();
	dateSize.width += 3 * digits;
	fDateEdit->SetExplicitMinSize(dateSize);
	fDateEdit->SetExplicitMaxSize(dateSize);
	fTimeEdit->SetExplicitMinSize(BSize(B_SIZE_UNSET, B_SIZE_UNSET));
	BSize timeSize = fTimeEdit->MinSize();
	timeSize.width += 4 * digits;
	fTimeEdit->SetExplicitMinSize(timeSize);
	fTimeEdit->SetExplicitMaxSize(timeSize);
	fWindows->SetTarget(this);
	fZoneSearch->SetTarget(this);
	fZoneList->SetTarget(this);
	for (int32 i = 0; i < kClockOptionCount; i++)
		fClockBoxes[i]->SetTarget(this);

	if (fTicker == NULL) {
		BMessage tick(kMsgTick);
		fTicker = new BMessageRunner(BMessenger(this), &tick, 1000000);
	}
	_Tick();
	_SyncEnabled();
}


void
DateTimeView::DetachedFromWindow()
{
	delete fTicker;
	fTicker = NULL;
	BGroupView::DetachedFromWindow();
}


void
DateTimeView::WindowActivated(bool active)
{
	BGroupView::WindowActivated(active);
	if (!active) {
		// A date or time field waiting for digits stops waiting: the clock
		// it shows would stand still while the person is elsewhere.
		if (fDateEdit->IsFocus())
			fDateEdit->MakeFocus(false);
		if (fTimeEdit->IsFocus())
			fTimeEdit->MakeFocus(false);
		return;
	}
	// The Deskbar clock may have been changed from its own menu.
	if (fModule != NULL)
		fModule->RefreshClock();
}


void
DateTimeView::_ShowTab(int32 index)
{
	if (index < 0 || index >= fCards->CountItems())
		return;
	fCards->SetVisibleItem(index);
	// A card shown at the frame it already had is not laid out again (the
	// Tracker page's note): lay the shown card out again.
	BLayoutItem* item = fCards->ItemAt(index);
	if (item != NULL && item->View() != NULL)
		item->View()->InvalidateLayout(true);
	if (index == kTabClock && fModule != NULL)
		fModule->RefreshClock();
	if (index == kTabTimeZone)
		fZoneList->ScrollToSelection();
	// The window's line about the lock: Clock does not wait for it.
	if (Window() != NULL)
		Window()->PostMessage(kMsgAdminLockedParts);
}


void
DateTimeView::_SelectTab(const char* name)
{
	for (int32 i = 0; i < (int32)B_COUNT_OF(kTabNames); i++) {
		if (strcmp(name, kTabNames[i]) == 0) {
			fTabs->SetValue(i);
			_ShowTab(i);
			return;
		}
	}
}


/*!	Once a second: the big clock, the fields (unless one is being typed
	in), "Last set today" and, once a minute, the times in the zone list.
*/
void
DateTimeView::_Tick()
{
	time_t now = time(NULL);

	BTimeZone zone;
	BLocaleRoster::Default()->GetDefaultTimeZone(&zone);

	BString timeText;
	BTimeFormat().Format(timeText, now, B_MEDIUM_TIME_FORMAT);
	BString dateText;
	BDateFormat().Format(dateText, now, B_FULL_DATE_FORMAT);
	BString line(dateText);
	line << " · " << zone.ID();
	if (zone.ShortName().Length() > 0)
		line << " (" << zone.ShortName() << ")";
	fClock->SetTexts(timeText, line);

	BDateTime dateTime = BDateTime::CurrentDateTime(B_LOCAL_TIME);
	if (!fDateEdit->IsFocus()) {
		BDate date = dateTime.Date();
		fDateEdit->SetDate(date.Year(), date.Month(), date.Day());
	}
	if (!fTimeEdit->IsFocus()) {
		BTime clock = dateTime.Time();
		fTimeEdit->SetTime(clock.Hour(), clock.Minute(), clock.Second());
	}

	_ShowLastSet();

	int32 minute = (int32)(now / 60);
	if (minute != fZoneMinute) {
		fZoneMinute = minute;
		fZoneList->Invalidate();
	}
}


void
DateTimeView::_ShowServers()
{
	Settings* network = fModule != NULL ? fModule->Network() : NULL;
	while (BMenuItem* item = fServerMenu->RemoveItem((int32)0))
		delete item;
	if (network == NULL)
		return;
	int32 chosen = network->GetDefaultServer();
	const char* server;
	for (int32 i = 0; (server = network->GetServer(i)) != NULL; i++) {
		BMessage* message = new BMessage(kMsgServer);
		message->AddString("server", server);
		BMenuItem* item = new BMenuItem(server, message);
		item->SetMarked(i == chosen);
		fServerMenu->AddItem(item);
	}
	fServerMenu->AddItem(new BSeparatorItem());
	fServerMenu->AddItem(new BMenuItem(B_TRANSLATE("Other" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOtherServer)));
	if (Window() != NULL)
		fServerMenu->SetTargetForItems(this);
}


void
DateTimeView::_ShowLastSet()
{
	BString text;
	if (fSynchronizing) {
		text = B_TRANSLATE("Setting the time" B_UTF8_ELLIPSIS);
	} else if (fSyncError.Length() > 0) {
		text = fSyncError;
	} else {
		time_t when;
		Settings* network = fModule != NULL ? fModule->Network() : NULL;
		if (network != NULL && network->GetLastSynchronized(when)) {
			// An older file has no such field: then the line stays empty.
			BString timeText;
			BTimeFormat().Format(timeText, when, B_SHORT_TIME_FORMAT);
			struct tm thenTm;
			struct tm nowTm;
			time_t now = time(NULL);
			localtime_r(&when, &thenTm);
			localtime_r(&now, &nowTm);
			if (thenTm.tm_year == nowTm.tm_year
				&& thenTm.tm_yday == nowTm.tm_yday) {
				text = B_TRANSLATE("Last set today at %time%");
			} else {
				text = B_TRANSLATE("Last set on %date% at %time%");
				BString dateText;
				BDateFormat().Format(dateText, when, B_SHORT_DATE_FORMAT);
				text.ReplaceFirst("%date%", dateText);
			}
			text.ReplaceFirst("%time%", timeText);
		}
	}
	if (text != fLastSet->Text())
		fLastSet->SetText(text.String());
}


void
DateTimeView::_FillZones(const char* filter)
{
	fUpdating = true;
	// The list does not own its items: take them all out, then delete them.
	BList items;
	for (int32 i = 0; i < fZoneList->FullListCountItems(); i++)
		items.AddItem(fZoneList->FullListItemAt(i));
	fZoneList->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
	BString current = fModule != NULL ? fModule->ZoneID() : current_zone_id();
	TimeZoneListItem* item = BPrivate::FillTimeZoneList(fZoneList,
		current.String(), filter);
	if (item != NULL) {
		fZoneList->Select(fZoneList->IndexOf(item));
		fZoneList->ScrollToSelection();
	} else
		fZoneList->DeselectAll();
	fUpdating = false;
}


/*!	What the lock allows (the Power page's way): Date and time and Time
	zone need it, Clock does not. The fields also wait while the time is
	set automatically, and Set now while it runs.
*/
void
DateTimeView::_SyncEnabled()
{
	bool allowed = _Allowed();
	bool automatic = fAutomatic->Value() == B_CONTROL_ON;

	r5_admin_enable_locked(fAutomatic, true, allowed);
	r5_admin_enable_locked(fServerField, !fSynchronizing, allowed);
	r5_admin_enable_locked(fSetNow, !fSynchronizing, allowed);
	r5_admin_enable_locked(fOtherServer, !fSynchronizing, allowed);
	r5_admin_enable_locked(fDateEdit, !automatic, allowed);
	r5_admin_enable_locked(fTimeEdit, !automatic, allowed);
	BStringView* labels[] = { fDateLabel, fTimeLabel };
	for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); i++) {
		if (allowed && !automatic)
			labels[i]->SetHighUIColor(B_PANEL_TEXT_COLOR);
		else
			labels[i]->SetHighColor(r5_settings_disabled_text());
		labels[i]->Invalidate();
	}
	if (automatic && fEditHint->IsHidden(fEditHint))
		fEditHint->Show();
	else if (!automatic && !fEditHint->IsHidden(fEditHint))
		fEditHint->Hide();
	r5_admin_enable_locked(fWindows, true, allowed);

	r5_admin_enable_locked(fZoneSearch, true, allowed);
	fZoneList->SetLocked(!allowed);
	// The list keeps its clicks: a region still folds.
	r5_admin_mark_locked(fZoneList, !allowed, false);

	if (!allowed && !fOtherServer->IsHidden(fOtherServer))
		fOtherServer->Hide();
}


void
DateTimeView::ShowState()
{
	if (fModule == NULL)
		return;
	fUpdating = true;
	Settings* network = fModule->Network();
	fAutomatic->SetValue(network != NULL && network->GetSynchronizeAtBoot()
		? B_CONTROL_ON : B_CONTROL_OFF);
	_ShowServers();
	fWindows->SetValue(fModule->HardwareClockGMT()
		? B_CONTROL_OFF : B_CONTROL_ON);

	TimeZoneListItem* selected = dynamic_cast<TimeZoneListItem*>(
		fZoneList->ItemAt(fZoneList->CurrentSelection()));
	if (selected == NULL || !selected->HasTimeZone()
		|| selected->TimeZone().ID() != fModule->ZoneID())
		_FillZones(fZoneSearch->Text());
	fUpdating = false;
	if (Window() != NULL) {
		_SyncEnabled();
		_Tick();
	}
}


void
DateTimeView::ShowClockOptions()
{
	if (fModule == NULL)
		return;
	const ClockOptions& options = fModule->Clock();
	fUpdating = true;
	for (int32 i = 0; i < kClockOptionCount; i++) {
		fClockBoxes[i]->SetValue(options.values[i]
			? B_CONTROL_ON : B_CONTROL_OFF);
		// As Haiku's Time: gray until Deskbar answers, and the three
		// details only with the clock shown.
		fClockBoxes[i]->SetEnabled(options.known
			&& (i == kClockShow || options.values[kClockShow]));
	}
	fUpdating = false;
}


bool
DateTimeView::IsEditing() const
{
	return fDateEdit->IsFocus() || fTimeEdit->IsFocus();
}


void
DateTimeView::ShowSynchronizing(bool running)
{
	fSynchronizing = running;
	if (running)
		fSyncError = "";
	_ShowLastSet();
	if (Window() != NULL)
		_SyncEnabled();
}


void
DateTimeView::ShowSyncResult(status_t status, const char* error,
	int32 errorCode)
{
	fSynchronizing = false;
	fSyncError = "";
	if (status != B_OK) {
		BString reason(error != NULL ? error : "");
		if (errorCode != 0)
			reason << ": " << strerror(errorCode);
		if (reason.Length() == 0)
			reason = strerror(status);
		fSyncError = B_TRANSLATE("Couldn't set the time: %reason%");
		fSyncError.ReplaceFirst("%reason%", reason);
	}
	_ShowLastSet();
	if (Window() != NULL) {
		_SyncEnabled();
		_Tick();
	}
}


void
DateTimeView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTab:
			_ShowTab(fTabs->Value());
			break;

		case kMsgTick:
			_Tick();
			break;

		case kMsgAutomatic:
			if (fUpdating || fModule == NULL)
				break;
			fModule->SetAutomatic(fAutomatic->Value() == B_CONTROL_ON);
			break;

		case kMsgServer:
		{
			const char* server;
			if (fUpdating || fModule == NULL
				|| message->FindString("server", &server) != B_OK)
				break;
			if (!fOtherServer->IsHidden(fOtherServer))
				fOtherServer->Hide();
			fModule->SetServer(server);
			break;
		}

		case kMsgOtherServer:
			// Haiku's Time had a list with Add and Remove; the page has a
			// menu, and Other… adds one (lead, 17 Dec 2026).
			_ShowServers();
			if (fOtherServer->IsHidden(fOtherServer))
				fOtherServer->Show();
			fOtherServer->SetText("");
			fOtherServer->MakeFocus(true);
			break;

		case kMsgOtherEntered:
		{
			if (fModule == NULL || fOtherServer->IsHidden(fOtherServer))
				break;
			BString name(fOtherServer->Text());
			name.Trim();
			if (name.Length() == 0) {
				fOtherServer->Hide();
				break;
			}
			if (!is_valid_server_name(name.String())) {
				fOtherServer->MarkAsInvalid(true);
				break;
			}
			fOtherServer->MarkAsInvalid(false);
			if (fModule->SetServer(name.String()) == B_OK)
				fOtherServer->Hide();
			break;
		}

		case kMsgSetNow:
			if (fModule != NULL)
				fModule->SynchronizeNow();
			break;

		case kMsgSynchronizationResult:
			if (fModule != NULL)
				fModule->SynchronizeDone(message);
			break;

		case kMsgDateTimeEdited:
		{
			if (fUpdating || fModule == NULL)
				break;
			// The fields send one part: the date or the time (Haiku's
			// TTimeBaseView::ChangeTime()).
			bool isTime;
			if (message->FindBool("time", &isTime) != B_OK)
				break;
			BDateTime dateTime = BDateTime::CurrentDateTime(B_LOCAL_TIME);
			if (isTime) {
				BTime clock = dateTime.Time();
				clock.SetTime(message->GetInt32("hour", clock.Hour()),
					message->GetInt32("minute", clock.Minute()),
					message->GetInt32("second", clock.Second()));
				dateTime.SetTime(clock);
			} else {
				BDate date = dateTime.Date();
				date.SetDate(message->GetInt32("year", date.Year()),
					message->GetInt32("month", date.Month()),
					message->GetInt32("day", date.Day()));
				dateTime.SetDate(date);
			}
			fModule->SetDateTime(dateTime);
			break;
		}

		case kMsgWindows:
			if (fUpdating || fModule == NULL)
				break;
			fModule->SetHardwareClockGMT(fWindows->Value() != B_CONTROL_ON);
			break;

		case kMsgZoneSearch:
			_FillZones(fZoneSearch->Text());
			break;

		case kMsgZoneSelected:
		{
			if (fUpdating || fModule == NULL)
				break;
			TimeZoneListItem* item = dynamic_cast<TimeZoneListItem*>(
				fZoneList->ItemAt(fZoneList->CurrentSelection()));
			if (item == NULL || !item->HasTimeZone()
				|| item->TimeZone().ID() == fModule->ZoneID())
				break;
			fModule->SetZone(item->TimeZone());
			break;
		}

		case kMsgClockOption:
		{
			int32 option;
			if (fUpdating || fModule == NULL
				|| message->FindInt32("option", &option) != B_OK
				|| option < 0 || option >= kClockOptionCount)
				break;
			fModule->SetClockOption(option,
				fClockBoxes[option]->Value() == B_CONTROL_ON);
			break;
		}

		case kMsgRefreshPage:
			// The lock opened or closed, or the page was shown again.
			if (fModule != NULL) {
				fModule->RefreshMachine();
				fModule->RefreshClock();
				ShowState();
			}
			_SyncEnabled();
			break;

		case kMsgPageArguments:
		{
			// "--tab <name>", from Deskbar's clock menu
			BStringList arguments;
			message->FindStrings("args", &arguments);
			for (int32 i = 0; i + 1 < arguments.CountStrings(); i++) {
				if (arguments.StringAt(i) == "--tab")
					_SelectTab(arguments.StringAt(i + 1).String());
			}
			break;
		}

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - DateTimeModule


DateTimeModule::DateTimeModule()
	:
	fView(NULL),
	fContext(NULL),
	fNetwork(NULL),
	fSyncThread(-1),
	fGMT(true),
	fOpenedAutomatic(true),
	fOpenedGMT(true),
	fTimeAtStart(0),
	fSystemTimeAtStart(0),
	fTimeSetByHand(false)
{
}


DateTimeModule::~DateTimeModule()
{
	if (fSyncThread >= 0) {
		// The NTP thread reads fNetwork; it ends after its own timeouts.
		status_t result;
		wait_for_thread(fSyncThread, &result);
	}
	// Settings' destructor writes what changed; the page already did.
	delete fNetwork;
}


BView*
DateTimeModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	fView = new DateTimeView(this, context);
	return fView;
}


bool
DateTimeModule::CanRemakePage(BView* page) const
{
	(void)page;
	return !Synchronizing() && (fView == NULL || !fView->IsEditing());
}


void
DateTimeModule::ClearView(DateTimeView* view)
{
	if (fView == view)
		fView = NULL;
}


status_t
DateTimeModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	if (fNetwork == NULL) {
		// Reads /boot/system/settings/networktime settings, or Time's
		// defaults when it is missing (the boot job then syncs too).
		fNetwork = new Settings();
	}
	fZoneID = current_zone_id();
	fGMT = hardware_clock_is_gmt();
	fClock = ask_deskbar_clock();

	fOpenedAutomatic = fNetwork->GetSynchronizeAtBoot();
	fOpenedServer = _Server();
	fOpenedZoneID = fZoneID;
	fOpenedGMT = fGMT;
	fOpenedClock = fClock;
	fTimeAtStart = time(NULL);
	fSystemTimeAtStart = system_time();
	fTimeSetByHand = false;
	return B_OK;
}


status_t
DateTimeModule::SaveSettings(SettingsContext* context)
{
	// Every change is applied when it is made, through Login or Deskbar.
	fContext = context;
	return B_OK;
}


bool
DateTimeModule::Allowed() const
{
	return fContext != NULL && fContext->AdminChangeAllowed();
}


void
DateTimeModule::_Changed()
{
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


BString
DateTimeModule::_Server() const
{
	if (fNetwork == NULL)
		return BString();
	const char* server = fNetwork->GetServer(fNetwork->GetDefaultServer());
	return BString(server != NULL ? server : "");
}


int32
DateTimeModule::_ServerIndex(const char* server) const
{
	if (fNetwork == NULL || server == NULL)
		return -1;
	const char* name;
	for (int32 i = 0; (name = fNetwork->GetServer(i)) != NULL; i++) {
		if (strcmp(name, server) == 0)
			return i;
	}
	return -1;
}


/*!	Writes the computer's network time settings through Sign in
	(Settings::Save(), r5_admin_write_machine_file()). When that is refused,
	the page goes back to what the file has.
*/
status_t
DateTimeModule::_SaveNetwork()
{
	if (fNetwork == NULL)
		return B_NO_INIT;
	status_t status = Allowed() ? fNetwork->Save() : B_PERMISSION_DENIED;
	if (status != B_OK)
		fNetwork->Revert();
	if (fView != NULL)
		fView->ShowState();
	_Changed();
	return status;
}


void
DateTimeModule::SetAutomatic(bool automatic)
{
	if (fNetwork == NULL || !Allowed()) {
		if (fView != NULL)
			fView->ShowState();
		return;
	}
	if (fSyncThread < 0)
		fNetwork->Load();
			// keep what a sync wrote since the page was opened
	bool wasAutomatic = fNetwork->GetSynchronizeAtBoot();
	fNetwork->SetSynchronizeAtBoot(automatic);
	if (_SaveNetwork() == B_OK && automatic && !wasAutomatic) {
		// Turned on: set the time once at once (lead, 17 Dec 2026), as
		// Set now does. After that the sync of the system does it
		// (data/launch/r5-time, #5668).
		SynchronizeNow();
	}
}


status_t
DateTimeModule::SetServer(const char* server)
{
	if (fNetwork == NULL || !Allowed() || Synchronizing()) {
		if (fView != NULL)
			fView->ShowState();
		return B_NOT_ALLOWED;
	}
	fNetwork->Load();
	int32 index = _ServerIndex(server);
	if (index < 0) {
		fNetwork->AddServer(server);
		index = _ServerIndex(server);
	}
	if (index < 0)
		return B_ERROR;
	fNetwork->SetDefaultServer(index);
	return _SaveNetwork();
}


void
DateTimeModule::SynchronizeNow()
{
	if (fNetwork == NULL || !Allowed() || Synchronizing() || fView == NULL)
		return;
	// Time's NTP client on its own thread; it sets the clock through Login
	// (ntp.cpp) and answers the view with kMsgSynchronizationResult.
	BMessenger* messenger = new BMessenger(fView);
	thread_id thread = -1;
	status_t status = update_time(*fNetwork, messenger, &thread);
	if (thread < 0) {
		// The thread was not made; nothing took the messenger.
		delete messenger;
		fView->ShowSyncResult(thread, NULL, 0);
		return;
	}
	if (status != B_OK) {
		// The thread never ran, so it never took the messenger either.
		kill_thread(thread);
		delete messenger;
		fView->ShowSyncResult(status, NULL, 0);
		return;
	}
	fSyncThread = thread;
	fView->ShowSynchronizing(true);
}


void
DateTimeModule::SynchronizeDone(BMessage* result)
{
	if (fSyncThread >= 0) {
		status_t ignored;
		wait_for_thread(fSyncThread, &ignored);
		fSyncThread = -1;
	}
	status_t status = result->GetInt32("status", B_ERROR);
	if (status == B_OK && fNetwork != NULL) {
		fNetwork->SetLastSynchronized(time(NULL));
		_SaveNetwork();
		// The server's time replaced one typed by hand: nothing to put
		// back.
		fTimeSetByHand = false;
	}
	if (fView != NULL) {
		fView->ShowSyncResult(status, result->GetString("error string", NULL),
			result->GetInt32("error code", 0));
	}
	_Changed();
}


void
DateTimeModule::SetDateTime(const BDateTime& dateTime)
{
	if (!Allowed() || (fNetwork != NULL && fNetwork->GetSynchronizeAtBoot()))
		return;
	if (r5_admin_set_clock(dateTime.Time_t()) == B_OK)
		fTimeSetByHand = true;
	_Changed();
}


void
DateTimeModule::SetHardwareClockGMT(bool gmt)
{
	if (Allowed() && r5_admin_set_clock_gmt(gmt) == B_OK)
		fGMT = gmt;
	// What the kernel has, whether Login took it or not.
	fGMT = hardware_clock_is_gmt();
	if (fView != NULL)
		fView->ShowState();
	_Changed();
}


void
DateTimeModule::SetZone(const BTimeZone& zone)
{
	// As R5's Time (ZoneView.cpp, _SetSystemTimeZone()): the Locale Kit's
	// default for this person, and the computer's through Login.
	if (Allowed()) {
		MutableLocaleRoster::Default()->SetDefaultTimeZone(zone);
		r5_admin_set_timezone(zone.OffsetFromGMT(), zone.ID().String());
	}
	fZoneID = current_zone_id();
	if (fView != NULL)
		fView->ShowState();
	_Changed();
}


bool
DateTimeModule::_SetZoneByID(const char* id)
{
	BTimeZone zone(id);
	if (zone.InitCheck() != B_OK)
		return false;
	SetZone(zone);
	return fZoneID == id;
}


void
DateTimeModule::RefreshClock()
{
	ClockOptions options = ask_deskbar_clock();
	if (options.known == fClock.known && options.SameValues(fClock))
		return;
	fClock = options;
	if (!fOpenedClock.known)
		fOpenedClock = options;
	if (fView != NULL)
		fView->ShowClockOptions();
	_Changed();
}


/*!	The time zone and the hardware clock as the system has them now (a
	Time --update, the installer or another page may have changed them).
*/
void
DateTimeModule::RefreshMachine()
{
	fZoneID = current_zone_id();
	fGMT = hardware_clock_is_gmt();
	// The time sync that runs while R5 runs (#5668) wrote when it last set the
	// clock. Every change of the page itself is already in the file. Not while
	// the page's own NTP thread reads fNetwork.
	if (fNetwork != NULL && fSyncThread < 0)
		fNetwork->Load();
}


/*!	Deskbar's clock messages toggle (StatusView.cpp): send one only where
	Deskbar's value differs, then ask Deskbar again.
*/
status_t
DateTimeModule::_ApplyClock(const ClockOptions& options)
{
	ClockOptions now = ask_deskbar_clock();
	if (!now.known) {
		fClock = now;
		if (fView != NULL)
			fView->ShowClockOptions();
		return B_NAME_NOT_FOUND;
	}
	BMessenger deskbar(kDeskbarSignature);
	// The clock first: Deskbar keeps the other three while it is hidden.
	for (int32 i = 0; i < kClockOptionCount; i++) {
		if (options.values[i] != now.values[i]) {
			BMessage toggle(kDeskbarToggles[i]);
			BMessage reply;
			// A reply waits until Deskbar has handled it.
			deskbar.SendMessage(&toggle, &reply, 500000, 500000);
		}
	}
	fClock = ask_deskbar_clock();
	if (fView != NULL)
		fView->ShowClockOptions();
	_Changed();
	return fClock.known && fClock.SameValues(options) ? B_OK : B_ERROR;
}


void
DateTimeModule::SetClockOption(int32 option, bool value)
{
	if (option < 0 || option >= kClockOptionCount)
		return;
	ClockOptions options = fClock;
	options.values[option] = value;
	_ApplyClock(options);
}


bool
DateTimeModule::_MachineModified() const
{
	return (fNetwork != NULL
			&& fNetwork->GetSynchronizeAtBoot() != fOpenedAutomatic)
		|| _Server() != fOpenedServer
		|| fZoneID != fOpenedZoneID
		|| fGMT != fOpenedGMT
		|| fTimeSetByHand;
}


bool
DateTimeModule::IsModified() const
{
	return _MachineModified()
		|| (fClock.known && fOpenedClock.known
			&& !fClock.SameValues(fOpenedClock));
}


status_t
DateTimeModule::RevertSettings(SettingsContext* context)
{
	fContext = context;
	if (fClock.known && fOpenedClock.known
		&& !fClock.SameValues(fOpenedClock))
		_ApplyClock(fOpenedClock);

	if (!_MachineModified())
		return B_OK;
	if (!Allowed())
		return B_PERMISSION_DENIED;

	if (fTimeSetByHand) {
		// As Haiku's Time: the time from when the page was opened, plus
		// the time since.
		time_t then = fTimeAtStart
			+ (time_t)((system_time() - fSystemTimeAtStart) / 1000000);
		if (r5_admin_set_clock(then) == B_OK)
			fTimeSetByHand = false;
	}
	if (fZoneID != fOpenedZoneID)
		_SetZoneByID(fOpenedZoneID.String());
	if (fGMT != fOpenedGMT)
		SetHardwareClockGMT(fOpenedGMT);
	if (fNetwork != NULL) {
		if (_Server() != fOpenedServer && fOpenedServer.Length() > 0)
			SetServer(fOpenedServer.String());
		if (fNetwork->GetSynchronizeAtBoot() != fOpenedAutomatic)
			SetAutomatic(fOpenedAutomatic);
	}
	if (fView != NULL)
		fView->ShowState();
	_Changed();
	return _MachineModified() ? B_ERROR : B_OK;
}


bool
DateTimeModule::CanApplyDefaults() const
{
	ClockOptions factory;
	if (fClock.known && !fClock.SameValues(factory))
		return true;
	return Allowed() && fNetwork != NULL
		&& (!fNetwork->GetSynchronizeAtBoot() || _Server() != kDefaultServer);
}


status_t
DateTimeModule::ApplyDefaults(SettingsContext* context)
{
	// Automatic time on, the default server, the clock as Haiku has it.
	// The time zone and the hardware clock have no factory value.
	fContext = context;
	ClockOptions factory;
	if (fClock.known && !fClock.SameValues(factory))
		_ApplyClock(factory);
	if (!Allowed() || fNetwork == NULL)
		return B_OK;
	if (_Server() != kDefaultServer)
		SetServer(kDefaultServer);
	if (!fNetwork->GetSynchronizeAtBoot())
		SetAutomatic(true);
	return B_OK;
}


// The add-on settings_datetime (distro/settings/ModuleAPI.md): every
// Settings page is an add-on of its own.
extern "C" {


_EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


_EXPORT SettingsModule*
instantiate_settings_module()
{
	return new DateTimeModule();
}


}
