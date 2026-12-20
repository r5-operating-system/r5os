/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The devices come from libr5media (audio, the list the Sound page and the
 * Deskbar speaker show) and BMediaRoster::GetDormantNodes() (video), as the
 * old Media window found them. The sample rate is the sound card node's own
 * frequency parameter; the buffer size and channels are read from the
 * node's connection. The table is Haiku's BColumnListView, as the sound
 * events of the Sound page in Settings; the Sample Rate and Default cells
 * open a menu. The selected row's hardware controls show under the table
 * (ParameterWebView: the media theme's controls in rows, its groups under
 * a segmented control). The administrator lock is the window's
 * (BSettingsWindow::SetLockShown()).
 */


#include "AudioDevicesView.h"

#include <AdminLock.h>
#include <Alert.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <ControlLook.h>
#include <Font.h>
#include <GridLayout.h>
#include <GridView.h>
#include <LayoutItem.h>
#include <LayoutBuilder.h>
#include <MediaRoster.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <ParameterWeb.h>
#include <PopUpMenu.h>
#include <R5Media.h>
#include <SpaceLayoutItem.h>
#include <String.h>
#include <StringView.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "MediaDriverSettings.h"
#include "ParameterWebView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Audio devices"


static const uint32 kMsgSelectDevice = 'adSl';
static const uint32 kMsgSetRate = 'adRt';
static const uint32 kMsgSetDefault = 'adDf';
static const uint32 kMsgCellMenu = 'adCm';
static const uint32 kMsgEngineBuffer = 'adEb';
static const uint32 kMsgSurround = 'adSu';
static const uint32 kMsgLayout = 'adLa';
static const uint32 kMsgRefresh = 'adRf';

// One card sends several B_MEDIA_FLAVORS_CHANGED in a row.
static const bigtime_t kRefreshDelay = 500000;

// The sound card node's frequency parameters (MultiAudioNode).
static const int32 kInputFrequencyID = 1;
static const int32 kOutputFrequencyID = 2;


static bool
same_device(const dormant_node_info& a, const dormant_node_info& b)
{
	return a.addon == b.addon && a.flavor_id == b.flavor_id;
}


static void
mark_item(BMenu* menu, const char* field, int32 value)
{
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		int32 itemValue;
		if (item->Message() != NULL
			&& item->Message()->FindInt32(field, &itemValue) == B_OK
			&& itemValue == value) {
			item->SetMarked(true);
			return;
		}
	}
}


enum {
	kDeviceColumn = 0,
	kIOColumn,
	kRateColumn,
	kBufferColumn,
	kChannelsColumn,
	kDefaultColumn
};


// A table cell. One that opens a menu draws a small arrow at its right
// while its row is selected, so the table stays calm.
class DeviceField : public BStringField {
public:
	DeviceField(const char* text, bool hasMenu = false)
		:
		BStringField(text),
		fHasMenu(hasMenu),
		fShowArrow(false)
	{
	}

	bool HasMenu() const
	{
		return fHasMenu;
	}

	bool ShowsArrow() const
	{
		return fHasMenu && fShowArrow;
	}

	void SetShowArrow(bool show)
	{
		fShowArrow = show;
	}

private:
	bool	fHasMenu;
	bool	fShowArrow;
};


// A row knows its device; -1 is the row that says there are none.
class DeviceRow : public BRow {
public:
	DeviceRow(int32 index)
		:
		BRow(),
		fIndex(index)
	{
	}

	int32 Index() const
	{
		return fIndex;
	}

private:
	int32	fIndex;
};


// The Sample Rate and Default columns: a click on a cell with a menu asks
// the page to open it under the cell.
class MenuColumn : public BStringColumn {
public:
	MenuColumn(const char* title, float width, int32 kind)
		:
		BStringColumn(title, width, width / 2, width * 3, B_TRUNCATE_END),
		fKind(kind)
	{
		SetWantsEvents(true);
	}

	void SetTarget(const BMessenger& target)
	{
		fTarget = target;
	}

	virtual void DrawField(BField* field, BRect rect, BView* parent)
	{
		DeviceField* cell = static_cast<DeviceField*>(field);
		if (!cell->ShowsArrow()) {
			BStringColumn::DrawField(field, rect, parent);
			return;
		}
		// The arrow keeps the cell's text margin at the right (8, as
		// kTEXT_MARGIN in ColumnTypes.cpp).
		float arrow = ceilf(be_plain_font->Size() * 0.6f);
		float margin = 8;
		BRect text(rect);
		text.right -= arrow + margin;
		BStringColumn::DrawField(field, text, parent);
		float x = rect.right - margin - arrow;
		float y = floorf(rect.top + (rect.Height() - arrow / 2) / 2);
		parent->FillTriangle(BPoint(x, y), BPoint(x + arrow, y),
			BPoint(x + arrow / 2, y + arrow / 2));
	}

	virtual void MouseDown(BColumnListView* parent, BRow* row, BField* field,
		BRect fieldRect, BPoint point, uint32 buttons)
	{
		DeviceField* cell = static_cast<DeviceField*>(field);
		DeviceRow* deviceRow = dynamic_cast<DeviceRow*>(row);
		if (cell == NULL || !cell->HasMenu() || deviceRow == NULL
			|| deviceRow->Index() < 0)
			return;
		BMessage message(kMsgCellMenu);
		message.AddInt32("index", deviceRow->Index());
		message.AddInt32("column", fKind);
		message.AddPoint("where",
			parent->ScrollView()->ConvertToScreen(fieldRect.LeftBottom()));
		fTarget.SendMessage(&message);
	}

private:
	int32		fKind;
	BMessenger	fTarget;
};


// The device table: no scroll bar while all rows fit, and the last column
// takes the width that is left, so there is no empty column at the right.
class DeviceTable : public BColumnListView {
public:
	DeviceTable()
		:
		BColumnListView("devices", B_NAVIGABLE, B_PLAIN_BORDER, false)
	{
	}

	virtual void DoLayout()
	{
		BColumnListView::DoLayout();
		BView* outline = ScrollView();
		BView* title = FindView("title_view");
		BView* bar = FindView("vertical_scroll_bar");
		if (outline == NULL || title == NULL || bar == NULL)
			return;

		float rows = 0;
		for (int32 i = 0; i < CountRows(); i++)
			rows += RowAt(i)->Height() + 1;
		if (rows <= outline->Bounds().Height() + 1) {
			// BColumnListView keeps the bar's place; the title and the rows
			// take it, up to the frame line at the right, which stays as
			// wide as the one at the left.
			// IsHidden(bar): the bar's own state, also while the page is
			// hidden.
			if (!bar->IsHidden(bar))
				bar->Hide();
			float border = outline->Frame().left - Bounds().left;
			float right = Bounds().right - border;
			if (outline->Frame().right < right)
				outline->ResizeBy(right - outline->Frame().right, 0);
			if (title->Frame().right < right)
				title->ResizeBy(right - title->Frame().right, 0);
			// The frame is drawn round the whole view now the bar is gone.
			Invalidate();
		} else if (bar->IsHidden(bar)) {
			bar->Show();
			Invalidate();
		}

		// The rows start after the latch margin, as BColumnListView draws
		// them.
		int32 count = CountColumns();
		if (count == 0)
			return;
		float used = LatchWidth();
		for (int32 i = 0; i < count - 1; i++)
			used += ColumnAt(i)->Width();
		BColumn* last = ColumnAt(count - 1);
		float width = std::max(last->MinWidth(),
			floorf(outline->Bounds().Width() + 1 - used));
		if (width != last->Width()) {
			last->SetWidth(width);
			title->Invalidate();
			outline->Invalidate();
		}
	}
};


static BString
rate_text(BDiscreteParameter* rate, int32 value)
{
	for (int32 item = 0; item < rate->CountItems(); item++) {
		if (rate->ItemValueAt(item) == value)
			return BString(rate->ItemNameAt(item));
	}
	return BString("—");
}


// The frequency parameter of a sound card node: discrete, id 1 or 2, its
// items named in Hz. Other nodes have no such parameter.
static BDiscreteParameter*
find_rate_parameter(BParameterWeb* web, int32 id)
{
	if (web == NULL)
		return NULL;
	for (int32 i = 0; i < web->CountParameters(); i++) {
		BParameter* parameter = web->ParameterAt(i);
		if (parameter->ID() != id
			|| parameter->Type() != BParameter::B_DISCRETE_PARAMETER)
			continue;
		BDiscreteParameter* discrete
			= static_cast<BDiscreteParameter*>(parameter);
		if (discrete->CountItems() > 0
			&& BString(discrete->ItemNameAt(0)).EndsWith("Hz"))
			return discrete;
	}
	return NULL;
}


AudioDevicesView::AudioDevicesView()
	:
	MediaPage("devices"),
	fSelected(-1),
	fHasDefaultOut(false),
	fHasDefaultIn(false),
	fHasDefaultVideoOut(false),
	fHasDefaultVideoIn(false),
	fHasControlNode(false),
	fControlWeb(NULL),
	fControlView(NULL),
	fRefreshRunner(NULL)
{
	float unit = be_plain_font->Size() / 13.0f;
	fTable = new DeviceTable();
	fTable->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	fTable->SetSortingEnabled(false);
	fTable->SetSelectionMessage(new BMessage(kMsgSelectDevice));
	fTable->AddColumn(new BStringColumn(B_TRANSLATE("Device"),
		ceilf(unit * 210), ceilf(unit * 80), ceilf(unit * 500),
		B_TRUNCATE_END), kDeviceColumn);
	fTable->AddColumn(new BStringColumn(B_TRANSLATE("I/O"), ceilf(unit * 70),
		ceilf(unit * 40), ceilf(unit * 200), B_TRUNCATE_END), kIOColumn);
	fRateColumn = new MenuColumn(B_TRANSLATE("Sample Rate"),
		ceilf(unit * 110), kRateColumn);
	fTable->AddColumn(fRateColumn, kRateColumn);
	fTable->AddColumn(new BStringColumn(B_TRANSLATE("I/O Buffer Size"),
		ceilf(unit * 120), ceilf(unit * 60), ceilf(unit * 300),
		B_TRUNCATE_END), kBufferColumn);
	fTable->AddColumn(new BStringColumn(B_TRANSLATE("Channels"),
		ceilf(unit * 90), ceilf(unit * 50), ceilf(unit * 300),
		B_TRUNCATE_END), kChannelsColumn);
	fDefaultColumn = new MenuColumn(B_TRANSLATE("Default"),
		ceilf(unit * 100), kDefaultColumn);
	fTable->AddColumn(fDefaultColumn, kDefaultColumn);

	fControlsHolder = new BGroupView("controls", B_VERTICAL, 0);
	fControlsBox = new BBox("hardware");
	fControlsBox->SetLabel(B_TRANSLATE("Hardware Controls"));
	BGroupView* controlsGroup = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(controlsGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fControlsHolder);
	fControlsBox->AddChild(controlsGroup);

	// The media server's settings, under the box with their labels in
	// the same column as the box's.
	fEngineGrid = new BGridView(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING);
	BLayoutBuilder::Grid<>(fEngineGrid)
		.SetInsets(be_control_look->DefaultItemSpacing() + 1, 0, 0, 0)
		.AddMenuField(_MakeBufferMenu(), 0, 0)
		.AddMenuField(_MakeSurroundMenu(), 2, 0)
		.AddMenuField(_MakeLayoutMenu(), 0, 1)
		.Add(BSpaceLayoutItem::CreateGlue(), 4, 0);
	BGridLayout* engine = fEngineGrid->GridLayout();
	for (int32 column = 0; column < 4; column++)
		engine->SetColumnWeight(column, 0);
	engine->SetColumnWeight(4, 1);

	fHint = new BStringView("hint", "");
	fHint->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this)
		.SetInsets(0)
		.Add(fTable)
		.Add(fControlsBox)
		.Add(fEngineGrid)
		.Add(fHint)
		.AddGlue();

	fNeedsLock = !media_driver_settings_writable();
	fUnlocked = !fNeedsLock || r5_admin_change_allowed();

	fOpenBuffer = media_engine_buffer_frames();
	fOpenSurround = r5_media_virtual_surround();
	fOpenLayout = media_usb_channel_layout();

	_FindDevices();
	_ReadDefaults();
	fOpenDefaultOut = fDefaultOut;
	fOpenDefaultIn = fDefaultIn;
	fOpenHasDefaultOut = fHasDefaultOut;
	fOpenHasDefaultIn = fHasDefaultIn;
	// The table is built when the page is in the window, so its menus and
	// buttons can name this view as their target.
	_UpdateLock();
}


AudioDevicesView::~AudioDevicesView()
{
	_ReleaseControlNode();
	// The controls point into the web: they go first.
	while (BView* child = fControlsHolder->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	delete fControlWeb;
	for (int32 i = 0; i < fDevices.CountItems(); i++)
		delete fDevices.ItemAt(i)->web;
}


void
AudioDevicesView::AttachedToWindow()
{
	MediaPage::AttachedToWindow();
	BMessenger messenger(this);
	fTable->SetTarget(this);
	fRateColumn->SetTarget(messenger);
	fDefaultColumn->SetTarget(messenger);
	fBufferMenu->SetTargetForItems(messenger);
	fSurroundMenu->SetTargetForItems(messenger);
	fLayoutMenu->SetTargetForItems(messenger);
	_WatchFlavors();
	_BuildTable();
	if (fSelected < 0 && fDevices.CountItems() > 0)
		_SelectDevice(0);
}


void
AudioDevicesView::DetachedFromWindow()
{
	delete fRefreshRunner;
	fRefreshRunner = NULL;
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster != NULL)
		roster->StopWatching(BMessenger(this), B_MEDIA_FLAVORS_CHANGED);
	MediaPage::DetachedFromWindow();
}


void
AudioDevicesView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSelectDevice:
		{
			// Nothing selected (a rebuild) keeps the device that is shown.
			DeviceRow* row = dynamic_cast<DeviceRow*>(
				fTable->CurrentSelection());
			if (row != NULL && row->Index() >= 0)
				_SelectDevice(row->Index());
			break;
		}
		case kMsgCellMenu:
			_ShowCellMenu(message);
			break;
		case kMsgSetRate:
		{
			int32 index;
			int32 value;
			if (message->FindInt32("index", &index) == B_OK
				&& message->FindInt32("value", &value) == B_OK)
				_SetRate(index, value);
			break;
		}
		case kMsgSetDefault:
		{
			int32 index;
			bool output;
			bool input;
			if (message->FindInt32("index", &index) == B_OK
				&& message->FindBool("output", &output) == B_OK
				&& message->FindBool("input", &input) == B_OK)
				_SetDefaults(index, output, input);
			break;
		}
		case kMsgEngineBuffer:
		{
			int32 frames;
			if (message->FindInt32("frames", &frames) == B_OK)
				_SetEngineBuffer(frames);
			break;
		}
		case kMsgSurround:
		{
			int32 enabled;
			if (message->FindInt32("enabled", &enabled) == B_OK)
				_SetSurround(enabled != 0);
			break;
		}
		case kMsgLayout:
		{
			int32 channels;
			if (message->FindInt32("channels", &channels) == B_OK)
				_SetLayout(channels);
			break;
		}

		case B_MEDIA_FLAVORS_CHANGED:
			_ScheduleRefresh();
			break;
		case B_MEDIA_WEB_CHANGED:
			// The selected card rebuilt its controls.
			_ShowControls();
			break;
		case kMsgRefresh:
		{
			delete fRefreshRunner;
			fRefreshRunner = NULL;
			dormant_node_info selected;
			bool hadSelected = fSelected >= 0
				&& fSelected < fDevices.CountItems();
			if (hadSelected)
				selected = fDevices.ItemAt(fSelected)->info;
			_FindDevices();
			_ReadDefaults();
			int32 index = -1;
			for (int32 i = 0; hadSelected && i < fDevices.CountItems(); i++) {
				if (same_device(fDevices.ItemAt(i)->info, selected))
					index = i;
			}
			fSelected = -1;
			_BuildTable();
			_SelectDevice(index >= 0 ? index : 0);
			break;
		}

		default:
			MediaPage::MessageReceived(message);
			break;
	}
}


void
AudioDevicesView::LockChanged(bool unlocked)
{
	// The window's lock: the same answer as r5_admin_query().
	bool allowed = !fNeedsLock || unlocked;
	if (allowed != fUnlocked) {
		fUnlocked = allowed;
		_UpdateLock();
	}
}


void
AudioDevicesView::MediaServicesChanged(bool running)
{
	_ReleaseControlNode();
	if (running)
		_WatchFlavors();
	_ScheduleRefresh();
}


void
AudioDevicesView::Revert()
{
	if (fOpenHasDefaultOut && (!fHasDefaultOut
			|| !same_device(fDefaultOut, fOpenDefaultOut)))
		r5_media_set_default_audio_device(B_PHYSICAL_OUTPUT, fOpenDefaultOut);
	if (fOpenHasDefaultIn && (!fHasDefaultIn
			|| !same_device(fDefaultIn, fOpenDefaultIn)))
		r5_media_set_default_audio_device(B_PHYSICAL_INPUT, fOpenDefaultIn);
	if (fUnlocked) {
		if (media_engine_buffer_frames() != fOpenBuffer)
			_SetEngineBuffer(fOpenBuffer);
		if (r5_media_virtual_surround() != fOpenSurround)
			_SetSurround(fOpenSurround);
		if (media_usb_channel_layout() != fOpenLayout)
			_SetLayout(fOpenLayout);
	}
	mark_item(fBufferMenu, "frames", media_engine_buffer_frames());
	mark_item(fSurroundMenu, "enabled", r5_media_virtual_surround() ? 1 : 0);
	mark_item(fLayoutMenu, "channels", media_usb_channel_layout());
	_ReadDefaults();
	_BuildTable();
}


void
AudioDevicesView::Defaults()
{
	// The factory setup of what Media keeps: the card's usual buffer,
	// headphone surround off, the USB layout automatic. There is no factory
	// device; the defaults stay as they are.
	if (!fUnlocked) {
		fHint->SetText(B_TRANSLATE("Unlock to put back the engine buffer, "
			"headphone surround and USB layout."));
		return;
	}
	if (media_engine_buffer_frames() != 0)
		_SetEngineBuffer(0);
	if (r5_media_virtual_surround())
		_SetSurround(false);
	if (media_usb_channel_layout() != 0)
		_SetLayout(0);
	mark_item(fBufferMenu, "frames", media_engine_buffer_frames());
	mark_item(fSurroundMenu, "enabled", r5_media_virtual_surround() ? 1 : 0);
	mark_item(fLayoutMenu, "channels", media_usb_channel_layout());
}


// #pragma mark - devices


void
AudioDevicesView::_FindDevices()
{
	for (int32 i = 0; i < fDevices.CountItems(); i++)
		delete fDevices.ItemAt(i)->web;
	fDevices.MakeEmpty();

	// Audio: each card once, with what it does.
	const uint64 kinds[] = { B_PHYSICAL_OUTPUT, B_PHYSICAL_INPUT };
	for (uint32 k = 0; k < B_COUNT_OF(kinds); k++) {
		BMessage devices;
		if (r5_media_get_audio_devices(kinds[k], &devices) != B_OK)
			continue;
		const void* data;
		ssize_t size;
		for (int32 i = 0; devices.FindData("device", B_RAW_TYPE, i, &data,
				&size) == B_OK; i++) {
			if (size != sizeof(dormant_node_info))
				continue;
			const dormant_node_info& info = *(const dormant_node_info*)data;
			Device* device = NULL;
			for (int32 j = 0; j < fDevices.CountItems(); j++) {
				if (same_device(fDevices.ItemAt(j)->info, info))
					device = fDevices.ItemAt(j);
			}
			if (device == NULL) {
				device = new Device();
				device->info = info;
				device->audioOut = device->audioIn = false;
				device->videoOut = device->videoIn = false;
				device->web = NULL;
				device->rateParameter = -1;
				fDevices.AddItem(device);
			}
			if (kinds[k] == B_PHYSICAL_OUTPUT)
				device->audioOut = true;
			else
				device->audioIn = true;
		}
	}

	// Video, as the old Media window found it: raw and encoded.
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return;
	const media_type types[] = { B_MEDIA_RAW_VIDEO, B_MEDIA_ENCODED_VIDEO };
	for (uint32 t = 0; t < B_COUNT_OF(types); t++) {
		for (uint32 k = 0; k < B_COUNT_OF(kinds); k++) {
			media_format format;
			format.type = types[t];
			// Output nodes take buffers (an input format), input nodes make
			// them (an output format).
			bool output = kinds[k] == B_PHYSICAL_OUTPUT;
			dormant_node_info infos[64];
			int32 count = 64;
			if (roster->GetDormantNodes(infos, &count,
					output ? &format : NULL, output ? NULL : &format, NULL,
					kinds[k]) != B_OK)
				continue;
			for (int32 i = 0; i < count; i++) {
				Device* device = NULL;
				for (int32 j = 0; j < fDevices.CountItems(); j++) {
					if (same_device(fDevices.ItemAt(j)->info, infos[i]))
						device = fDevices.ItemAt(j);
				}
				if (device == NULL) {
					device = new Device();
					device->info = infos[i];
					device->audioOut = device->audioIn = false;
					device->videoOut = device->videoIn = false;
					device->web = NULL;
					device->rateParameter = -1;
					fDevices.AddItem(device);
				}
				if (output)
					device->videoOut = true;
				else
					device->videoIn = true;
			}
		}
	}
}


void
AudioDevicesView::_ReadDefaults()
{
	// Shows the server's choice; reading it does not choose it again.
	fHasDefaultOut = r5_media_get_default_audio_device(B_PHYSICAL_OUTPUT,
		&fDefaultOut) == B_OK;
	fHasDefaultIn = r5_media_get_default_audio_device(B_PHYSICAL_INPUT,
		&fDefaultIn) == B_OK;

	fHasDefaultVideoOut = false;
	fHasDefaultVideoIn = false;
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return;
	media_node node;
	if (roster->GetVideoOutput(&node) == B_OK) {
		fHasDefaultVideoOut = roster->GetDormantNodeFor(node,
			&fDefaultVideoOut) == B_OK;
		roster->ReleaseNode(node);
	}
	if (roster->GetVideoInput(&node) == B_OK) {
		fHasDefaultVideoIn = roster->GetDormantNodeFor(node,
			&fDefaultVideoIn) == B_OK;
		roster->ReleaseNode(node);
	}
}


void
AudioDevicesView::_BuildTable()
{
	// The rows are made again: devices come and go with hot-plug.
	fTable->Clear();

	BMediaRoster* roster = BMediaRoster::Roster();
	for (int32 i = 0; i < fDevices.CountItems(); i++) {
		Device* device = fDevices.ItemAt(i);
		DeviceRow* row = new DeviceRow(i);
		row->SetField(new DeviceField(device->info.name), kDeviceColumn);

		BString io;
		if (device->audioIn && device->audioOut)
			io = B_TRANSLATE("In / Out");
		else if (device->audioOut)
			io = B_TRANSLATE("Out");
		else if (device->audioIn)
			io = B_TRANSLATE("In");
		else if (device->videoIn)
			io = B_TRANSLATE("Video In");
		else
			io = B_TRANSLATE("Video Out");
		row->SetField(new DeviceField(io), kIOColumn);

		// Rate, buffer and channels of a card that runs now. A card with no
		// node is not started only to fill the table.
		BString buffer("—");
		BString channels("—");
		BString rateText("—");
		bool rateMenu = false;
		delete device->web;
		device->web = NULL;
		device->rateParameter = -1;
		media_node_id nodeID;
		int32 instances = 1;
		media_node node;
		if ((device->audioOut || device->audioIn) && roster != NULL
			&& roster->GetInstancesFor(device->info.addon,
				device->info.flavor_id, &nodeID, &instances) == B_OK
			&& instances > 0 && roster->GetNodeFor(nodeID, &node) == B_OK) {
			media_raw_audio_format raw;
			bool haveFormat = false;
			media_input inputs[8];
			int32 count = 0;
			if (roster->GetConnectedInputsFor(node, inputs, 8, &count) == B_OK
				&& count > 0) {
				raw = inputs[0].format.u.raw_audio;
				haveFormat = true;
			} else {
				media_output outputs[8];
				if (roster->GetConnectedOutputsFor(node, outputs, 8, &count)
						== B_OK && count > 0) {
					raw = outputs[0].format.u.raw_audio;
					haveFormat = true;
				}
			}
			if (haveFormat && raw.channel_count > 0
				&& (raw.format & 0xf) != 0) {
				size_t frameSize = raw.channel_count * (raw.format & 0xf);
				buffer.SetToFormat(B_TRANSLATE("%d samples"),
					(int)(raw.buffer_size / frameSize));
				if (raw.channel_count == 2)
					channels = B_TRANSLATE("Stereo");
				else if (raw.channel_count == 1)
					channels = B_TRANSLATE("Mono");
				else {
					channels.SetToFormat(B_TRANSLATE("%d channels"),
						(int)raw.channel_count);
				}
			}

			if (roster->GetParameterWebFor(node, &device->web) == B_OK) {
				BDiscreteParameter* rate = find_rate_parameter(device->web,
					device->audioOut ? kOutputFrequencyID : kInputFrequencyID);
				if (rate == NULL) {
					// One rate for both directions.
					rate = find_rate_parameter(device->web,
						kInputFrequencyID);
				}
				if (rate != NULL) {
					device->rateParameter = rate->ID();
					int32 current = 0;
					size_t size = sizeof(current);
					bigtime_t when;
					rate->GetValue(&current, &size, &when);
					rateText = rate_text(rate, current);
					rateMenu = true;
				}
			}
			roster->ReleaseNode(node);
		}
		row->SetField(new DeviceField(rateText, rateMenu), kRateColumn);
		row->SetField(new DeviceField(buffer), kBufferColumn);
		row->SetField(new DeviceField(channels), kChannelsColumn);

		BString defaults;
		if ((device->audioOut && fHasDefaultOut
				&& same_device(device->info, fDefaultOut))
			|| (device->videoOut && fHasDefaultVideoOut
				&& same_device(device->info, fDefaultVideoOut)))
			defaults << B_TRANSLATE("Out");
		if ((device->audioIn && fHasDefaultIn
				&& same_device(device->info, fDefaultIn))
			|| (device->videoIn && fHasDefaultVideoIn
				&& same_device(device->info, fDefaultVideoIn))) {
			if (defaults.Length() > 0)
				defaults << ", ";
			defaults << B_TRANSLATE("In");
		}
		// A device that is no default shows a dash, as the other columns.
		bool canDefault = device->audioOut || device->audioIn
			|| device->videoOut || device->videoIn;
		row->SetField(new DeviceField(defaults.Length() > 0
			? defaults.String() : "—", canDefault), kDefaultColumn);
		fTable->AddRow(row);
	}
	if (fDevices.CountItems() == 0) {
		DeviceRow* row = new DeviceRow(-1);
		row->SetField(new DeviceField(B_TRANSLATE("No audio or video devices "
			"were found.")), kDeviceColumn);
		fTable->AddRow(row);
	}

	// The table is as tall as its rows, from two to five; more rows scroll.
	BRow sample;
	int32 shown = std::min(std::max((int32)fTable->CountRows(), (int32)2),
		(int32)5);
	float title = std::max(16.0f, ceilf(be_plain_font->Size() * 1.4f));
	float height = title + 1 + shown * (sample.Height() + 1) + 4;
	fTable->SetExplicitMinSize(BSize(B_SIZE_UNSET, height));
	fTable->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
	fTable->SetExplicitPreferredSize(BSize(B_SIZE_UNSET, height));
	fTable->InvalidateLayout();
	_MarkSelected();
	_UpdateArrows();
}


void
AudioDevicesView::_UpdateArrows()
{
	// The menu arrows show on the selected row only.
	for (int32 i = 0; i < fTable->CountRows(); i++) {
		DeviceRow* row = dynamic_cast<DeviceRow*>(fTable->RowAt(i));
		if (row == NULL)
			continue;
		bool selected = row->Index() >= 0 && row->Index() == fSelected;
		const int32 columns[] = { kRateColumn, kDefaultColumn };
		for (uint32 c = 0; c < B_COUNT_OF(columns); c++) {
			DeviceField* field = dynamic_cast<DeviceField*>(
				row->GetField(columns[c]));
			if (field != NULL)
				field->SetShowArrow(selected);
		}
		fTable->InvalidateRow(row);
	}
}


void
AudioDevicesView::_MarkSelected()
{
	DeviceRow* current = dynamic_cast<DeviceRow*>(fTable->CurrentSelection());
	if (current != NULL && current->Index() == fSelected)
		return;
	for (int32 i = 0; i < fTable->CountRows(); i++) {
		DeviceRow* row = dynamic_cast<DeviceRow*>(fTable->RowAt(i));
		if (row != NULL && row->Index() == fSelected && fSelected >= 0) {
			fTable->DeselectAll();
			fTable->AddToSelection(row);
			return;
		}
	}
}


void
AudioDevicesView::_ShowCellMenu(BMessage* message)
{
	int32 index;
	int32 column;
	BPoint where;
	if (message->FindInt32("index", &index) != B_OK
		|| message->FindInt32("column", &column) != B_OK
		|| message->FindPoint("where", &where) != B_OK)
		return;
	Device* device = fDevices.ItemAt(index);
	if (device == NULL)
		return;

	BPopUpMenu* menu = new BPopUpMenu("cell", false, false);
	if (column == kRateColumn) {
		BDiscreteParameter* rate = find_rate_parameter(device->web,
			device->rateParameter);
		if (rate == NULL) {
			delete menu;
			return;
		}
		int32 current = 0;
		size_t size = sizeof(current);
		bigtime_t when;
		rate->GetValue(&current, &size, &when);
		for (int32 item = 0; item < rate->CountItems(); item++) {
			BMessage* choice = new BMessage(kMsgSetRate);
			choice->AddInt32("index", index);
			choice->AddInt32("value", rate->ItemValueAt(item));
			BMenuItem* menuItem = new BMenuItem(rate->ItemNameAt(item),
				choice);
			menuItem->SetMarked(rate->ItemValueAt(item) == current);
			menu->AddItem(menuItem);
		}
	} else {
		// Which way the device is the default: Output, Input, both, or
		// none. A default is taken away by choosing another device.
		bool canOut = device->audioOut || device->videoOut;
		bool canIn = device->audioIn || device->videoIn;
		bool isOut = (device->audioOut && fHasDefaultOut
				&& same_device(device->info, fDefaultOut))
			|| (device->videoOut && fHasDefaultVideoOut
				&& same_device(device->info, fDefaultVideoOut));
		bool isIn = (device->audioIn && fHasDefaultIn
				&& same_device(device->info, fDefaultIn))
			|| (device->videoIn && fHasDefaultVideoIn
				&& same_device(device->info, fDefaultVideoIn));
		struct choice {
			const char* label;
			bool output;
			bool input;
			bool offered;
			bool marked;
		};
		const choice choices[] = {
			{ B_TRANSLATE("Output"), true, false, canOut,
				isOut && !isIn },
			{ B_TRANSLATE("Input"), false, true, canIn, isIn && !isOut },
			{ B_TRANSLATE("Output and input"), true, true, canOut && canIn,
				isOut && isIn },
		};
		for (uint32 i = 0; i < B_COUNT_OF(choices); i++) {
			if (!choices[i].offered)
				continue;
			BMessage* set = new BMessage(kMsgSetDefault);
			set->AddInt32("index", index);
			set->AddBool("output", choices[i].output);
			set->AddBool("input", choices[i].input);
			BMenuItem* item = new BMenuItem(choices[i].label, set);
			item->SetMarked(choices[i].marked);
			menu->AddItem(item);
		}
		BMenuItem* none = new BMenuItem(B_TRANSLATE("None"), NULL);
		none->SetMarked(!isOut && !isIn);
		none->SetEnabled(false);
		menu->AddItem(none);
	}
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, true);
}


void
AudioDevicesView::_SelectDevice(int32 index)
{
	if (index < 0 || index >= fDevices.CountItems()) {
		_ReleaseControlNode();
		_ShowControls();
		return;
	}
	if (index == fSelected && fHasControlNode)
		return;
	fSelected = index;
	_MarkSelected();
	_UpdateArrows();
	_ReleaseControlNode();

	Device* device = fDevices.ItemAt(index);
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster != NULL) {
		media_node_id nodeID;
		int32 instances = 1;
		status_t status;
		if (roster->GetInstancesFor(device->info.addon, device->info.flavor_id,
				&nodeID, &instances) == B_OK && instances > 0)
			status = roster->GetNodeFor(nodeID, &fControlNode);
		else {
			// As the old Media window did: the card runs while its controls
			// are shown.
			status = roster->InstantiateDormantNode(device->info,
				&fControlNode, B_FLAVOR_IS_GLOBAL);
		}
		fHasControlNode = status == B_OK;
		if (fHasControlNode) {
			roster->StartWatching(BMessenger(this), fControlNode,
				B_MEDIA_WEB_CHANGED);
		}
	}

	BString label(device->info.name);
	label << " – " << B_TRANSLATE("Hardware Controls");
	fControlsBox->SetLabel(label);
	_ShowControls();
}


void
AudioDevicesView::_ReleaseControlNode()
{
	if (!fHasControlNode)
		return;
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster != NULL) {
		roster->StopWatching(BMessenger(this), fControlNode,
			B_MEDIA_WEB_CHANGED);
		roster->ReleaseNode(fControlNode);
	}
	fHasControlNode = false;
}


void
AudioDevicesView::_ShowControls()
{
	// The group that was shown stays shown when the card rebuilds its web.
	BString shownGroup;
	if (fControlView != NULL)
		shownGroup = fControlView->ShownGroup();

	// The controls point into the web: they go first.
	while (BView* child = fControlsHolder->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	fControlView = NULL;
	delete fControlWeb;
	fControlWeb = NULL;

	BMediaRoster* roster = BMediaRoster::Roster();
	if (fHasControlNode && roster != NULL
		&& roster->GetParameterWebFor(fControlNode, &fControlWeb) != B_OK)
		fControlWeb = NULL;

	ParameterWebView* view = new ParameterWebView(fControlWeb,
		shownGroup.Length() > 0 ? shownGroup.String() : NULL);
	if (view->IsEmpty()) {
		delete view;
		BStringView* none = new BStringView("noControls",
			B_TRANSLATE("This hardware has no controls."));
		none->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		BLayoutBuilder::Group<>(fControlsHolder)
			.Add(none);
		_AlignLabels();
		return;
	}
	fControlView = view;
	BLayoutBuilder::Group<>(fControlsHolder)
		.Add(view);
	_AlignLabels();
}


void
AudioDevicesView::_AlignLabels()
{
	// The box's labels and the engine settings' labels share one column.
	float width = 0;
	BMenuField* fields[] = { fBufferField, fSurroundField, fLayoutField };
	for (uint32 i = 0; i < B_COUNT_OF(fields); i++) {
		width = std::max(width,
			ceilf(fields[i]->StringWidth(fields[i]->Label())));
	}
	if (fControlView != NULL) {
		width = std::max(width, fControlView->LabelWidth());
		fControlView->SetLabelWidth(width);
	}
	fEngineGrid->GridLayout()->SetMinColumnWidth(0, width);
}


void
AudioDevicesView::_SetRate(int32 index, int32 value)
{
	Device* device = fDevices.ItemAt(index);
	if (device == NULL || device->web == NULL || device->rateParameter < 0)
		return;
	BDiscreteParameter* rate = find_rate_parameter(device->web,
		device->rateParameter);
	if (rate == NULL)
		return;
	status_t status = rate->SetValue(&value, sizeof(value), system_time());
	if (status != B_OK) {
		BString text(B_TRANSLATE("Could not change the sample rate:\n%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		(new BAlert(B_TRANSLATE("Media"), text, B_TRANSLATE("OK")))->Go();
	}
	// The card and the mixer agree on the new format; show what they chose.
	_ScheduleRefresh();
}


void
AudioDevicesView::_SetDefaults(int32 index, bool output, bool input)
{
	Device* device = fDevices.ItemAt(index);
	if (device == NULL)
		return;
	BMediaRoster* roster = BMediaRoster::Roster();
	status_t status = B_OK;
	if (output) {
		if (device->audioOut) {
			status = r5_media_set_default_audio_device(B_PHYSICAL_OUTPUT,
				device->info);
		} else if (device->videoOut && roster != NULL)
			status = roster->SetVideoOutput(device->info);
	}
	if (input && status == B_OK) {
		if (device->audioIn) {
			status = r5_media_set_default_audio_device(B_PHYSICAL_INPUT,
				device->info);
		} else if (device->videoIn && roster != NULL)
			status = roster->SetVideoInput(device->info);
	}

	if (status != B_OK) {
		BString text(B_TRANSLATE("Could not make \"%device%\" the default:\n"
			"%error%"));
		text.ReplaceFirst("%device%", device->info.name);
		text.ReplaceFirst("%error%", strerror(status));
		(new BAlert(B_TRANSLATE("Media"), text, B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
	}
	_ReadDefaults();
	_BuildTable();
}


void
AudioDevicesView::_WatchFlavors()
{
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return;
	BMessenger messenger(this);
	roster->StopWatching(messenger, B_MEDIA_FLAVORS_CHANGED);
	roster->StartWatching(messenger, B_MEDIA_FLAVORS_CHANGED);
}


void
AudioDevicesView::_ScheduleRefresh()
{
	if (fRefreshRunner != NULL)
		return;
	BMessage refresh(kMsgRefresh);
	fRefreshRunner = new BMessageRunner(BMessenger(this), &refresh,
		kRefreshDelay, 1);
	if (fRefreshRunner->InitCheck() != B_OK) {
		delete fRefreshRunner;
		fRefreshRunner = NULL;
		BMessenger(this).SendMessage(kMsgRefresh);
	}
}


// #pragma mark - behind the lock


BMenuField*
AudioDevicesView::_MakeBufferMenu()
{
	fBufferMenu = new BPopUpMenu(B_TRANSLATE_COMMENT("Normal",
		"Keeps the sound card's usual buffer"));
	const int32 current = media_engine_buffer_frames();
	struct choice {
		int32 frames;
		const char* label;
	};
	const choice choices[] = {
		{ 0, B_TRANSLATE_COMMENT("Normal",
			"Keeps the sound card's usual buffer") },
		{ 256, B_TRANSLATE("Low Latency (256 samples)") },
		{ 128, B_TRANSLATE("Pro Audio (128 samples)") },
	};
	for (uint32 i = 0; i < B_COUNT_OF(choices); i++) {
		BMessage* message = new BMessage(kMsgEngineBuffer);
		message->AddInt32("frames", choices[i].frames);
		BMenuItem* item = new BMenuItem(choices[i].label, message);
		item->SetMarked(choices[i].frames == current);
		fBufferMenu->AddItem(item);
	}
	fBufferField = new BMenuField("buffer", B_TRANSLATE("Engine Buffer:"),
		fBufferMenu);
	return fBufferField;
}


BMenuField*
AudioDevicesView::_MakeSurroundMenu()
{
	fSurroundMenu = new BPopUpMenu(B_TRANSLATE("Off"));
	const bool current = r5_media_virtual_surround();
	for (int32 enabled = 0; enabled < 2; enabled++) {
		BMessage* message = new BMessage(kMsgSurround);
		message->AddInt32("enabled", enabled);
		BMenuItem* item = new BMenuItem(enabled != 0 ? B_TRANSLATE("On")
			: B_TRANSLATE("Off"), message);
		item->SetMarked((enabled != 0) == current);
		fSurroundMenu->AddItem(item);
	}
	fSurroundField = new BMenuField("surround",
		B_TRANSLATE("Headphone Surround:"), fSurroundMenu);
	return fSurroundField;
}


BMenuField*
AudioDevicesView::_MakeLayoutMenu()
{
	fLayoutMenu = new BPopUpMenu(B_TRANSLATE("Automatic"));
	const int32 current = media_usb_channel_layout();
	struct choice {
		int32 channels;
		const char* label;
	};
	const choice choices[] = {
		{ 0, B_TRANSLATE("Automatic") },
		{ 2, B_TRANSLATE("Stereo (2.0)") },
		{ 4, B_TRANSLATE("4 channels") },
		{ 6, B_TRANSLATE("5.1") },
		{ 8, B_TRANSLATE("7.1") },
	};
	for (uint32 i = 0; i < B_COUNT_OF(choices); i++) {
		BMessage* message = new BMessage(kMsgLayout);
		message->AddInt32("channels", choices[i].channels);
		BMenuItem* item = new BMenuItem(choices[i].label, message);
		item->SetMarked(choices[i].channels == current);
		fLayoutMenu->AddItem(item);
	}
	fLayoutField = new BMenuField("layout", B_TRANSLATE("USB Layout:"),
		fLayoutMenu);
	return fLayoutField;
}


void
AudioDevicesView::_SetEngineBuffer(int32 frames)
{
	BString error;
	status_t status = media_set_engine_buffer_frames(frames, error);
	if (status != B_OK) {
		_SaveFailed(B_TRANSLATE("Could not save the engine buffer."), error,
			status);
		mark_item(fBufferMenu, "frames", media_engine_buffer_frames());
		return;
	}
	fHint->SetText(B_TRANSLATE("Saved. Restart the media server to apply "
		"(Diagnostics)."));
}


void
AudioDevicesView::_SetSurround(bool enabled)
{
	BString error;
	status_t status = r5_media_set_virtual_surround(enabled, error);
	if (status != B_OK) {
		_SaveFailed(B_TRANSLATE("Could not save headphone surround."), error,
			status);
		mark_item(fSurroundMenu, "enabled", r5_media_virtual_surround() ? 1 : 0);
		return;
	}
	fHint->SetText(B_TRANSLATE("Saved. Restart the media server to apply "
		"(Diagnostics)."));
}


void
AudioDevicesView::_SetLayout(int32 channels)
{
	BString error;
	status_t status = media_set_usb_channel_layout(channels, error);
	if (status != B_OK) {
		_SaveFailed(B_TRANSLATE("Could not save the USB layout."), error,
			status);
		mark_item(fLayoutMenu, "channels", media_usb_channel_layout());
		return;
	}
	fHint->SetText(B_TRANSLATE("Saved. Restart the media server to apply "
		"(Diagnostics)."));
}


void
AudioDevicesView::_RefreshLock()
{
	if (!fNeedsLock)
		return;
	bool unlocked = r5_admin_change_allowed();
	if (unlocked != fUnlocked) {
		fUnlocked = unlocked;
		_UpdateLock();
	}
}


void
AudioDevicesView::_UpdateLock()
{
	fBufferField->SetEnabled(fUnlocked);
	fSurroundField->SetEnabled(fUnlocked);
	fLayoutField->SetEnabled(fUnlocked && media_has_usb_audio());
	if (fNeedsLock && !fUnlocked) {
		fHint->SetText(B_TRANSLATE("Unlock to change the engine buffer, "
			"headphone surround and USB layout."));
	} else
		fHint->SetText("");
}


void
AudioDevicesView::_SaveFailed(const char* what, const BString& error,
	status_t status)
{
	BString text(what);
	text << "\n" << (error.Length() > 0 ? error.String() : strerror(status));
	(new BAlert(B_TRANSLATE("Media"), text.String(), B_TRANSLATE("OK")))->Go();
	// A grant that ran out shows the lock closed again.
	_RefreshLock();
}
