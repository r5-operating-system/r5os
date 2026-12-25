/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <interface/CheckBox.h>
#include <interface/LayoutBuilder.h>
#include <interface/MenuField.h>
#include <interface/MenuItem.h>
#include <interface/PopUpMenu.h>
#include <interface/StringView.h>

#include "util/String.h"

#include "BeShareSettingsWindow.h"
#include "ShareStrings.h"
#include "ShareWindow.h"

namespace beshare {


enum {
	MSG_NUMBER_CHOSEN = 'SNum',
	MSG_SWITCH_CHANGED,
	MSG_FILTER_CHANGED
};


/* A setting with a number: its name in the settings file, the command that
 * changes it and the field that the command reads.
 */
static const struct {
	const char* key;
	uint32 command;
	const char* field;
	int32 factory;
} kNumbers[] = {
	{"language", ShareWindow::SHAREWINDOW_COMMAND_SELECT_LANGUAGE,
		"language", -1},
	{"pagesize", ShareWindow::SHAREWINDOW_COMMAND_SET_PAGE_SIZE,
		"pagesize", 1000},
	{"autoaway", ShareWindow::SHAREWINDOW_COMMAND_SET_AUTO_AWAY,
		"autoaway", 0},
	{"complevel", ShareWindow::SHAREWINDOW_COMMAND_SET_COMPRESSION_LEVEL,
		"complevel", 0},
	{"bandwidth", ShareWindow::SHAREWINDOW_COMMAND_SET_ADVERTISED_BANDWIDTH,
		"bps", 0},
	{"uploads", ShareWindow::SHAREWINDOW_COMMAND_SET_UPLOAD_LIMIT,
		"num", 5},
	{"uploadsperuser", ShareWindow::SHAREWINDOW_COMMAND_SET_UPLOAD_PER_USER_LIMIT,
		"num", 2},
	{"downloads", ShareWindow::SHAREWINDOW_COMMAND_SET_DOWNLOAD_LIMIT,
		"num", 5},
	{"downloadsperuser", ShareWindow::SHAREWINDOW_COMMAND_SET_DOWNLOAD_PER_USER_LIMIT,
		"num", 2},
};


/* A setting that is on or off */
static const struct {
	const char* key;
	uint32 command;
	bool factory;
} kSwitches[] = {
	{"loginonstartup", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_LOGIN_ON_STARTUP,
		false},
	{"autoupdateservers", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_AUTOUPDATE_SERVER_LIST,
		true},
	{"fulluserqueries", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_FULL_USER_QUERIES,
		true},
	{"filesharingenabled", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_FILE_SHARING_ENABLED,
		true},
	{"firewalled", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_FIREWALLED,
		false},
	{"shortestfirst", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_SHORTEST_UPLOADS_FIRST,
		true},
	{"autoclear", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_AUTOCLEAR_COMPLETED_DOWNLOADS,
		false},
	{"retainfilepaths", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_RETAIN_FILE_PATHS,
		false},
	{"filelogging", ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_FILE_LOGGING,
		false},
};


static const int kFilterLabels[NUM_FILTERS] = {
	STR_TIMESTAMPS, STR_USER_EVENTS, STR_UPLOADS, STR_CHAT_NOUN, STR_PRIVATE_MESSAGES,
	STR_INFO_MESSAGES, STR_WARNING_MESSAGES, STR_ERROR_MESSAGES, STR_USER_NUMBER
};


static const struct {
	const char* label;
	int32 bps;
} kBandwidths[] = {
	{"?", 0},
	{"300 baud", 75},
	{"14.4 kbps", 14400},
	{"28.8 kbps", 28800},
	{"33.6 kbps", 33600},
	{"57.6 kbps", 57600},
	{"ISDN-64k", 64000},
	{"ISDN-128k", 128000},
	{"DSL", 384000},
	{"Cable", 768000},
	{"T1", 1500000},
	{"T3", 4500000},
	{"OC-3", 3 * 51840000},
	{"OC-12", 12 * 51840000},
};


#define COUNT_OF(array) ((int32) (sizeof(array) / sizeof((array)[0])))

static void GetFilterKey(int destination, char* buf, size_t bufSize)
{
	snprintf(buf, bufSize, "chatfilter%i", destination);
}


/* Changes the value at (index), or adds it when it is not there */
static void SetBoolAt(BMessage& msg, const char* key, int32 index, bool value)
{
	if (msg.ReplaceBool(key, index, value) != B_NO_ERROR)
		(void) msg.AddBool(key, value);
}


/* A label from the table, as the beginning of a field: without a "#" or ":" at the end */
static String GetFieldLabel(int label)
{
	String ret = String(str(label)).Trim();
	while ((ret.Length() > 0) && ((ret.EndsWith(":")) || (ret.EndsWith("#"))))
		ret = ret.Substring(0, ret.Length() - 1).Trim();
	return ret;
}


/* A bold line over a group of settings */
static BStringView* GroupHeading(int label)
{
	BStringView* ret = new BStringView(NULL, GetFieldLabel(label)());
	ret->SetFont(be_bold_font);
	return ret;
}


BeShareSettingsWindow::BeShareSettingsWindow(const BMessenger& mainWindow, const BMessage& values)
	:
	BSettingsWindow(str(STR_BESHARE_SETTINGS), "BeShare"),
	fMainWindow(mainWindow),
	fValues(values)
{
	// Every value is there from here on
	for (int32 i = 0; i < NUM_NUMBERS; i++)
		if (fValues.HasInt32(kNumbers[i].key) == false)
			fValues.AddInt32(kNumbers[i].key, kNumbers[i].factory);
	for (int32 i = 0; i < NUM_SWITCHES; i++)
		if (fValues.HasBool(kSwitches[i].key) == false)
			fValues.AddBool(kSwitches[i].key, kSwitches[i].factory);
	fOriginal = fValues;

	AddPage("general", str(STR_GENERAL), str(STR_GENERAL_ABOUT), GeneralPage());
	AddPage("transfers", str(STR_TRANSFERS), str(STR_TRANSFERS_ABOUT), TransfersPage());
	AddPage("messages", str(STR_MESSAGES), str(STR_MESSAGES_ABOUT), MessagesPage());

	for (int32 i = 0; i < NUM_NUMBERS; i++)
		fNumberFields[i]->Menu()->SetTargetForItems(this);
	ShowValues();
	SetRevertEnabled(false);
}


const char*
BeShareSettingsWindow::GetBandwidthLabel(int32 bps)
{
	for (int32 i = 0; i < COUNT_OF(kBandwidths); i++)
		if (kBandwidths[i].bps == bps)
			return kBandwidths[i].label;
	return kBandwidths[0].label;
}


bool
BeShareSettingsWindow::GetDefaultFilter(int destination, int filter)
{
	return (destination != DESTINATION_DISPLAY) || (filter != FILTER_TIMESTAMPS);
}


BMenuField*
BeShareSettingsWindow::MakeNumberField(const char* key, int label)
{
	String s = GetFieldLabel(label);
	s += ':';
	BMenuField* field = new BMenuField(key, s(), new BPopUpMenu(key));
	const float maxWidth = roundf(240.0f * be_plain_font->Size() / 12.0f);
	field->CreateMenuBarLayoutItem()->SetExplicitMaxSize(BSize(maxWidth, B_SIZE_UNSET));
	for (int32 i = 0; i < NUM_NUMBERS; i++)
		if (strcmp(key, kNumbers[i].key) == 0)
			fNumberFields[i] = field;
	return field;
}


BCheckBox*
BeShareSettingsWindow::MakeSwitch(const char* key, int label)
{
	BMessage* msg = new BMessage(MSG_SWITCH_CHANGED);
	msg->AddString("key", key);
	BCheckBox* box = new BCheckBox(key, str(label), msg);
	for (int32 i = 0; i < NUM_SWITCHES; i++)
		if (strcmp(key, kSwitches[i].key) == 0)
			fSwitches[i] = box;
	return box;
}


void
BeShareSettingsWindow::AddChoice(const char* key, const char* label, int32 value)
{
	for (int32 i = 0; i < NUM_NUMBERS; i++) {
		if (strcmp(key, kNumbers[i].key) == 0) {
			BMessage* msg = new BMessage(MSG_NUMBER_CHOSEN);
			msg->AddString("key", key);
			msg->AddInt32("value", value);
			fNumberFields[i]->Menu()->AddItem(new BMenuItem(label, msg));
		}
	}
}


void
BeShareSettingsWindow::AddLimits(const char* key)
{
	const int32 limits[] = {1, 2, 3, 4, 5, 10, 20};
	for (int32 i = 0; i < COUNT_OF(limits); i++) {
		char temp[32];
		snprintf(temp, sizeof(temp), "%li", (long int) limits[i]);
		AddChoice(key, temp, limits[i]);
	}
	AddChoice(key, str(STR_NO_LIMIT), NO_FILE_LIMIT);
}


BView*
BeShareSettingsWindow::GeneralPage()
{
	BMenuField* language = MakeNumberField("language", STR_LANGUAGE);
	AddChoice("language", str(STR_SAME_AS_THE_SYSTEM), -1);
	language->Menu()->AddSeparatorItem();
	for (int l = 0; l < NUM_LANGUAGES; l++)
		AddChoice("language", GetLanguageName(l, true), l);

	BMenuField* pageSize = MakeNumberField("pagesize", STR_RESULTS_PER_PAGE);
	const int32 pageSizes[] = {500, 1000, 2000, 3000, 5000, 8000, 10000, 100000};
	for (int32 i = 0; i < COUNT_OF(pageSizes); i++) {
		char temp[32];
		snprintf(temp, sizeof(temp), "%li", (long int) pageSizes[i]);
		AddChoice("pagesize", temp, pageSizes[i]);
	}

	BMenuField* away = MakeNumberField("autoaway", STR_AUTO_AWAY);
	const int32 minutes[] = {0, 2, 5, 10, 15, 20, 30, 60, 120};
	for (int32 i = 0; i < COUNT_OF(minutes); i++) {
		char temp[128];
		snprintf(temp, sizeof(temp), "%li %s", (long int) minutes[i], str(STR_MINUTES));
		AddChoice("autoaway", (minutes[i] == 0) ? str(STR_DISABLED) : temp, minutes[i]);
	}

	BMenuField* compression = MakeNumberField("complevel", STR_DATA_COMPRESSION);
	AddChoice("complevel", str(STR_DISABLED), 0);
	AddChoice("complevel", str(STR_LOW), 3);
	AddChoice("complevel", str(STR_MEDIUM), 6);
	AddChoice("complevel", str(STR_HIGH), 9);

	BView* page = new BView("general", 0);
	BLayoutBuilder::Grid<>(page, B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.AddMenuField(language, 0, 0, B_ALIGN_RIGHT)
		.AddMenuField(away, 0, 1, B_ALIGN_RIGHT)
		.Add(GroupHeading(STR_SERVER), 0, 2, 3)
		.Add(MakeSwitch("loginonstartup", STR_LOGIN_ON_STARTUP), 1, 3, 2)
		.Add(MakeSwitch("autoupdateservers", STR_AUTOUPDATE_SERVER_LIST), 1, 4, 2)
		.AddMenuField(compression, 0, 5, B_ALIGN_RIGHT)
		.Add(GroupHeading(STR_SEARCH), 0, 6, 3)
		.AddMenuField(pageSize, 0, 7, B_ALIGN_RIGHT)
		.Add(MakeSwitch("fulluserqueries", STR_FULL_USER_QUERIES), 1, 8, 2)
		.AddGlue(2, 0, 1, 9)
		.AddGlue(0, 9, 3);
	return page;
}


BView*
BeShareSettingsWindow::TransfersPage()
{
	BMenuField* bandwidth = MakeNumberField("bandwidth", STR_UPLOAD_BANDWIDTH);
	for (int32 i = 0; i < COUNT_OF(kBandwidths); i++)
		AddChoice("bandwidth", kBandwidths[i].label, kBandwidths[i].bps);

	BMenuField* uploads = MakeNumberField("uploads", STR_UPLOADS_IN_TOTAL);
	BMenuField* uploadsPerUser = MakeNumberField("uploadsperuser", STR_UPLOADS_PER_PERSON);
	BMenuField* downloads = MakeNumberField("downloads", STR_DOWNLOADS_IN_TOTAL);
	BMenuField* downloadsPerUser = MakeNumberField("downloadsperuser", STR_DOWNLOADS_PER_PERSON);
	AddLimits("uploads");
	AddLimits("uploadsperuser");
	AddLimits("downloads");
	AddLimits("downloadsperuser");

	BView* page = new BView("transfers", 0);
	BLayoutBuilder::Grid<>(page, B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.Add(MakeSwitch("filesharingenabled", STR_FILE_SHARING_ENABLED), 1, 0, 2)
		.Add(MakeSwitch("firewalled", STR_IM_FIREWALLED), 1, 1, 2)
		.AddMenuField(bandwidth, 0, 2, B_ALIGN_RIGHT)
		.Add(GroupHeading(STR_AT_ONCE), 0, 3, 3)
		.AddMenuField(uploads, 0, 4, B_ALIGN_RIGHT)
		.AddMenuField(uploadsPerUser, 0, 5, B_ALIGN_RIGHT)
		.AddMenuField(downloads, 0, 6, B_ALIGN_RIGHT)
		.AddMenuField(downloadsPerUser, 0, 7, B_ALIGN_RIGHT)
		.Add(GroupHeading(STR_TRANSFERS), 0, 8, 3)
		.Add(MakeSwitch("shortestfirst", STR_SHORTEST_UPLOADS_FIRST), 1, 9, 2)
		.Add(MakeSwitch("autoclear", STR_AUTOCLEAR_COMPLETED_DOWNLOADS), 1, 10, 2)
		.Add(MakeSwitch("retainfilepaths", STR_RETAIN_FILE_PATHS), 1, 11, 2)
		.AddGlue(2, 0, 1, 12)
		.AddGlue(0, 12, 3);
	return page;
}


BView*
BeShareSettingsWindow::MessagesPage()
{
	BView* page = new BView("messages", 0);
	BLayoutBuilder::Grid<> grid(page, B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING);
	grid.Add(MakeSwitch("filelogging", STR_LOGGING_ENABLED), 0, 0, 4);

	// A row for each kind of message, with a box for the chat and one for the log
	const int destinationLabels[NUM_DESTINATIONS] = {STR_DISPLAY, STR_LOG};
	for (int d = 0; d < NUM_DESTINATIONS; d++)
		grid.Add(GroupHeading(destinationLabels[d]), d + 1, 1);
	for (int f = 0; f < NUM_FILTERS; f++) {
		String label = GetFieldLabel(kFilterLabels[f]);
		grid.Add(new BStringView(NULL, label()), 0, f + 2);
		for (int d = 0; d < NUM_DESTINATIONS; d++) {
			BMessage* msg = new BMessage(MSG_FILTER_CHANGED);
			msg->AddInt32("dest", d);
			msg->AddInt32("filter", f);
			fFilters[d][f] = new BCheckBox(label(), "", msg);
			grid.Add(fFilters[d][f], d + 1, f + 2);
		}
	}
	grid.AddGlue(3, 1, 1, NUM_FILTERS + 1).AddGlue(0, NUM_FILTERS + 2, 4);
	return page;
}


void
BeShareSettingsWindow::ShowValues()
{
	bool isFactory = true;

	for (int32 i = 0; i < NUM_NUMBERS; i++) {
		const int32 value = fValues.GetInt32(kNumbers[i].key, kNumbers[i].factory);
		if (value != kNumbers[i].factory)
			isFactory = false;

		BMenu* menu = fNumberFields[i]->Menu();
		BMenuItem* marked = menu->FindMarked();
		if (marked)
			marked->SetMarked(false);

		bool found = false;
		for (int32 j = 0; j < menu->CountItems(); j++) {
			BMenuItem* mi = menu->ItemAt(j);
			if ((mi->Message()) && (mi->Message()->GetInt32("value", 0) == value)) {
				mi->SetMarked(true);
				found = true;
				break;
			}
		}
		if (found == false) {
			// Not in the menu, so it was set by hand in the settings file
			char temp[32];
			snprintf(temp, sizeof(temp), "%li", (long int) value);
			fNumberFields[i]->MenuItem()->SetLabel(temp);
		}
	}

	for (int32 i = 0; i < NUM_SWITCHES; i++) {
		const bool on = fValues.GetBool(kSwitches[i].key, kSwitches[i].factory);
		if (on != kSwitches[i].factory)
			isFactory = false;
		fSwitches[i]->SetValue(on ? B_CONTROL_ON : B_CONTROL_OFF);
	}

	for (int d = 0; d < NUM_DESTINATIONS; d++) {
		char key[32];
		GetFilterKey(d, key, sizeof(key));
		for (int f = 0; f < NUM_FILTERS; f++) {
			const bool on = fValues.GetBool(key, f, GetDefaultFilter(d, f));
			if (on != GetDefaultFilter(d, f))
				isFactory = false;
			fFilters[d][f]->SetValue(on ? B_CONTROL_ON : B_CONTROL_OFF);
		}
	}

	SetDefaultsEnabled(isFactory == false);
}


void
BeShareSettingsWindow::Apply(const BMessage& newValues)
{
	for (int32 i = 0; i < NUM_NUMBERS; i++) {
		const int32 value = newValues.GetInt32(kNumbers[i].key, kNumbers[i].factory);
		if (value != fValues.GetInt32(kNumbers[i].key, kNumbers[i].factory)) {
			BMessage msg(kNumbers[i].command);
			msg.AddBool("from settings window", true);
			msg.AddInt32(kNumbers[i].field, value);
			if (strcmp(kNumbers[i].key, "bandwidth") == 0)
				msg.AddString("label", GetBandwidthLabel(value));
			(void) fMainWindow.SendMessage(&msg);
		}
	}

	for (int32 i = 0; i < NUM_SWITCHES; i++) {
		const bool on = newValues.GetBool(kSwitches[i].key, kSwitches[i].factory);
		if (on != fValues.GetBool(kSwitches[i].key, kSwitches[i].factory)) {
			BMessage msg(kSwitches[i].command);
			msg.AddBool("from settings window", true);
			msg.AddBool("on", on);
			(void) fMainWindow.SendMessage(&msg);
		}
	}

	for (int d = 0; d < NUM_DESTINATIONS; d++) {
		char key[32];
		GetFilterKey(d, key, sizeof(key));
		for (int f = 0; f < NUM_FILTERS; f++) {
			const bool on = newValues.GetBool(key, f, GetDefaultFilter(d, f));
			if (on != fValues.GetBool(key, f, GetDefaultFilter(d, f))) {
				BMessage msg(ShareWindow::SHAREWINDOW_COMMAND_TOGGLE_CHAT_FILTER);
				msg.AddBool("from settings window", true);
				msg.AddInt32("dest", d);
				msg.AddInt32("filter", f);
				msg.AddBool("on", on);
				(void) fMainWindow.SendMessage(&msg);
			}
		}
	}

	fValues = newValues;
	ShowValues();
}


void
BeShareSettingsWindow::MessageReceived(BMessage* msg)
{
	switch (msg->what) {
		case MSG_NUMBER_CHOSEN: {
			BMessage values(fValues);
			values.SetInt32(msg->GetString("key", ""), msg->GetInt32("value", 0));
			Apply(values);
			SetRevertEnabled(true);
		}
		break;

		case MSG_SWITCH_CHANGED: {
			BMessage values(fValues);
			values.SetBool(msg->GetString("key", ""),
				msg->GetInt32("be:value", B_CONTROL_OFF) == B_CONTROL_ON);
			Apply(values);
			SetRevertEnabled(true);
		}
		break;

		case MSG_FILTER_CHANGED: {
			BMessage values(fValues);
			char key[32];
			GetFilterKey(msg->GetInt32("dest", 0), key, sizeof(key));
			SetBoolAt(values, key, msg->GetInt32("filter", 0),
				msg->GetInt32("be:value", B_CONTROL_OFF) == B_CONTROL_ON);
			Apply(values);
			SetRevertEnabled(true);
		}
		break;

		case SETTINGSWINDOW_COMMAND_SHOW_VALUES:
			fValues = *msg;
			if (fValues.HasInt32("language") == false)
				fValues.AddInt32("language", -1);
			ShowValues();
		break;

		case SETTINGSWINDOW_COMMAND_ACTIVATE:
			Activate(true);
		break;

		default:
			BSettingsWindow::MessageReceived(msg);
		break;
	}
}


void
BeShareSettingsWindow::Revert()
{
	Apply(fOriginal);
	SetRevertEnabled(false);
}


void
BeShareSettingsWindow::Defaults()
{
	BMessage values;
	for (int32 i = 0; i < NUM_NUMBERS; i++)
		values.AddInt32(kNumbers[i].key, kNumbers[i].factory);
	for (int32 i = 0; i < NUM_SWITCHES; i++)
		values.AddBool(kSwitches[i].key, kSwitches[i].factory);
	for (int d = 0; d < NUM_DESTINATIONS; d++) {
		char key[32];
		GetFilterKey(d, key, sizeof(key));
		for (int f = 0; f < NUM_FILTERS; f++)
			values.AddBool(key, GetDefaultFilter(d, f));
	}
	Apply(values);
	SetRevertEnabled(true);
}


} // namespace beshare
