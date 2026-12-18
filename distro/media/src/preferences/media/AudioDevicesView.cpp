/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The devices come from libr5media (audio, the list the Sound page and the
 * Deskbar speaker show) and BMediaRoster::GetDormantNodes() (video), as the
 * old Media window found them. The sample rate is the sound card node's own
 * frequency parameter; the buffer size and channels are read from the
 * node's connection. A row's radio button picks the device whose hardware
 * controls (its parameter web, drawn by BMediaTheme) show under the table.
 */


#include "AudioDevicesView.h"

#include <AdminLock.h>
#include <Alert.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <Font.h>
#include <GridLayoutBuilder.h>
#include <GridView.h>
#include <LayoutItem.h>
#include <LayoutBuilder.h>
#include <MediaRoster.h>
#include <MediaTheme.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <ParameterWeb.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <R5Icons.h>
#include <R5Media.h>
#include <SeparatorView.h>
#include <String.h>
#include <StringView.h>

#include <stdio.h>
#include <string.h>

#include "MediaDriverSettings.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Audio devices"


static const uint32 kMsgSelectDevice = 'adSl';
static const uint32 kMsgSetRate = 'adRt';
static const uint32 kMsgDefaultOut = 'adDo';
static const uint32 kMsgDefaultIn = 'adDi';
static const uint32 kMsgEngineBuffer = 'adEb';
static const uint32 kMsgSurround = 'adSu';
static const uint32 kMsgLayout = 'adLa';
static const uint32 kMsgLock = 'adLk';
static const uint32 kMsgLockRefresh = 'adLr';
static const uint32 kMsgRefresh = 'adRf';

// The grant runs out after a few minutes; the lock follows it.
static const bigtime_t kLockRefreshInterval = 15000000;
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


static BStringView*
cell(const char* text, bool bold = false)
{
	BStringView* view = new BStringView(NULL, text);
	if (bold)
		view->SetFont(be_bold_font);
	view->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_CENTER));
	return view;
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
	fLockRunner(NULL),
	fRefreshRunner(NULL)
{
	fTableHolder = new BGroupView("table", B_VERTICAL, 0);
	fGrid = NULL;

	fDefaultOutButton = new BButton("defaultOut",
		B_TRANSLATE("Use for output"), new BMessage(kMsgDefaultOut));
	fDefaultInButton = new BButton("defaultIn",
		B_TRANSLATE("Use for input"), new BMessage(kMsgDefaultIn));
	fControlsHolder = new BGroupView("controls", B_VERTICAL, 0);

	fControlsBox = new BBox("hardware");
	fControlsBox->SetLabel(B_TRANSLATE("Hardware Controls"));
	BGroupView* controlsGroup = new BGroupView(B_VERTICAL,
		B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(controlsGroup)
		.SetInsets(B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING,
			B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fDefaultOutButton)
			.Add(fDefaultInButton)
			.End()
		.Add(fControlsHolder, 1);
	fControlsBox->AddChild(controlsGroup);

	fLockButton = new BButton("lock", "", new BMessage(kMsgLock));
	fHint = new BStringView("hint", "");
	fHint->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this)
		.SetInsets(0)
		.Add(fTableHolder)
		.Add(fControlsBox, 1)
		.AddGroup(B_HORIZONTAL)
			.Add(_MakeBufferMenu())
			.Add(_MakeSurroundMenu())
			.Add(_MakeLayoutMenu())
			.AddGlue()
			.Add(fLockButton)
			.End()
		.Add(fHint);

	fNeedsLock = !media_driver_settings_writable();
	fUnlocked = !fNeedsLock;
	r5_button_set_lock(fLockButton, true,
		fLockButton->PreferredSize().Height());
	if (!fNeedsLock)
		fLockButton->Hide();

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
	fDefaultOutButton->SetTarget(messenger);
	fDefaultInButton->SetTarget(messenger);
	fBufferMenu->SetTargetForItems(messenger);
	fSurroundMenu->SetTargetForItems(messenger);
	fLayoutMenu->SetTargetForItems(messenger);
	fLockButton->SetTarget(messenger);
	if (fNeedsLock && fLockRunner == NULL) {
		BMessage refresh(kMsgLockRefresh);
		fLockRunner = new BMessageRunner(messenger, &refresh,
			kLockRefreshInterval);
	}
	_WatchFlavors();
	_BuildTable();
	if (fSelected < 0 && fDevices.CountItems() > 0)
		_SelectDevice(0);
}


void
AudioDevicesView::DetachedFromWindow()
{
	delete fLockRunner;
	fLockRunner = NULL;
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
			int32 index;
			if (message->FindInt32("index", &index) == B_OK)
				_SelectDevice(index);
			break;
		}
		case kMsgSetRate:
		{
			int32 index;
			int32 value;
			if (message->FindInt32("index", &index) == B_OK
				&& message->FindInt32("value", &value) == B_OK)
				_SetRate(index, value);
			break;
		}
		case kMsgDefaultOut:
			_MakeDefault(fSelected, true);
			break;
		case kMsgDefaultIn:
			_MakeDefault(fSelected, false);
			break;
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
		case kMsgLock:
			if (fUnlocked)
				r5_admin_relock();
			else
				r5_admin_prompt_unlock(BMessenger(this));
			_RefreshLock();
			break;
		case kMsgAdminLockChanged:
		case kMsgLockRefresh:
			_RefreshLock();
			break;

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
	// The whole table is made again: devices come and go with hot-plug.
	fGrid = NULL;
	while (BView* child = fTableHolder->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}

	BGridView* grid = new BGridView(B_USE_DEFAULT_SPACING,
		B_USE_SMALL_SPACING);
	BGridLayout* layout = grid->GridLayout();
	fGrid = layout;
	layout->AddView(cell(B_TRANSLATE("Device"), true), 0, 0);
	layout->AddView(cell(B_TRANSLATE("I/O"), true), 1, 0);
	layout->AddView(cell(B_TRANSLATE("Sample Rate"), true), 2, 0);
	layout->AddView(cell(B_TRANSLATE("I/O Buffer Size"), true), 3, 0);
	layout->AddView(cell(B_TRANSLATE("Channels"), true), 4, 0);
	layout->AddView(cell(B_TRANSLATE("Default"), true), 5, 0);

	BMediaRoster* roster = BMediaRoster::Roster();
	for (int32 i = 0; i < fDevices.CountItems(); i++) {
		Device* device = fDevices.ItemAt(i);
		int32 row = i + 1;

		BMessage* select = new BMessage(kMsgSelectDevice);
		select->AddInt32("index", i);
		BRadioButton* name = new BRadioButton(NULL, device->info.name,
			select);
		if (i == fSelected)
			name->SetValue(B_CONTROL_ON);
		layout->AddView(name, 0, row);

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
		layout->AddView(cell(io), 1, row);

		// Rate, buffer and channels of a card that runs now. A card with no
		// node is not started only to fill the table.
		BString buffer("—");
		BString channels("—");
		BView* rateView = NULL;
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
					BPopUpMenu* menu = new BPopUpMenu("rate");
					for (int32 item = 0; item < rate->CountItems(); item++) {
						BMessage* message = new BMessage(kMsgSetRate);
						message->AddInt32("index", i);
						message->AddInt32("value", rate->ItemValueAt(item));
						BString label(rate->ItemNameAt(item));
						BMenuItem* menuItem = new BMenuItem(label, message);
						menuItem->SetMarked(rate->ItemValueAt(item) == current);
						menu->AddItem(menuItem);
					}
					menu->SetTargetForItems(this);
					BMenuField* field = new BMenuField(NULL, NULL, menu);
					rateView = field;
				}
			}
			roster->ReleaseNode(node);
		}
		layout->AddView(rateView != NULL ? rateView : cell("—"), 2, row);
		layout->AddView(cell(buffer), 3, row);
		layout->AddView(cell(channels), 4, row);

		BString defaults;
		if (device->audioOut && fHasDefaultOut
			&& same_device(device->info, fDefaultOut))
			defaults << B_TRANSLATE("Out");
		if (device->audioIn && fHasDefaultIn
			&& same_device(device->info, fDefaultIn)) {
			if (defaults.Length() > 0)
				defaults << ", ";
			defaults << B_TRANSLATE("In");
		}
		if (device->videoIn && fHasDefaultVideoIn
			&& same_device(device->info, fDefaultVideoIn))
			defaults << B_TRANSLATE("Default video input");
		if (device->videoOut && fHasDefaultVideoOut
			&& same_device(device->info, fDefaultVideoOut))
			defaults << B_TRANSLATE("Default video output");
		layout->AddView(cell(defaults), 5, row);
	}
	if (fDevices.CountItems() == 0) {
		layout->AddView(cell(B_TRANSLATE("No audio or video devices were "
			"found.")), 0, 1, 6);
	}
	layout->SetMinColumnWidth(0, be_plain_font->StringWidth("M") * 14);

	BLayoutBuilder::Group<>(fTableHolder)
		.Add(grid)
		.Add(new BSeparatorView(B_HORIZONTAL));
	if (Window() != NULL) {
		for (int32 i = 0; i < fDevices.CountItems(); i++) {
			BView* view = layout->ItemAt(0, i + 1) != NULL
				? layout->ItemAt(0, i + 1)->View() : NULL;
			BRadioButton* radio = dynamic_cast<BRadioButton*>(view);
			if (radio != NULL)
				radio->SetTarget(this);
		}
	}
}


void
AudioDevicesView::_MarkSelected()
{
	if (fGrid == NULL)
		return;
	for (int32 i = 0; i < fDevices.CountItems(); i++) {
		BLayoutItem* item = fGrid->ItemAt(0, i + 1);
		BRadioButton* radio = item != NULL
			? dynamic_cast<BRadioButton*>(item->View()) : NULL;
		if (radio != NULL)
			radio->SetValue(i == fSelected ? B_CONTROL_ON : B_CONTROL_OFF);
	}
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
	fDefaultOutButton->SetEnabled(device->audioOut || device->videoOut);
	fDefaultInButton->SetEnabled(device->audioIn || device->videoIn);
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
	while (BView* child = fControlsHolder->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	delete fControlWeb;
	fControlWeb = NULL;

	BView* view = NULL;
	BMediaRoster* roster = BMediaRoster::Roster();
	if (fHasControlNode && roster != NULL
		&& roster->GetParameterWebFor(fControlNode, &fControlWeb) == B_OK) {
		BRect hint(fControlsHolder->Bounds());
		view = BMediaTheme::ViewFor(fControlWeb, &hint);
	}
	if (view == NULL) {
		BStringView* none = new BStringView("noControls",
			B_TRANSLATE("This hardware has no controls."));
		none->SetAlignment(B_ALIGN_CENTER);
		none->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		view = none;
	}
	BLayoutBuilder::Group<>(fControlsHolder)
		.Add(view)
		.AddGlue();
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
AudioDevicesView::_MakeDefault(int32 index, bool output)
{
	Device* device = fDevices.ItemAt(index);
	if (device == NULL)
		return;
	status_t status = B_BAD_VALUE;
	BMediaRoster* roster = BMediaRoster::Roster();
	if (output && device->audioOut) {
		status = r5_media_set_default_audio_device(B_PHYSICAL_OUTPUT,
			device->info);
	} else if (!output && device->audioIn) {
		status = r5_media_set_default_audio_device(B_PHYSICAL_INPUT,
			device->info);
	} else if (roster != NULL && output && device->videoOut)
		status = roster->SetVideoOutput(device->info);
	else if (roster != NULL && !output && device->videoIn)
		status = roster->SetVideoInput(device->info);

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
	fBufferMenu = new BPopUpMenu(B_TRANSLATE("Normal"));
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
	fHint->SetText(B_TRANSLATE("Saved. Restart the audio engine to apply "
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
	fHint->SetText(B_TRANSLATE("Saved. Restart the audio engine to apply "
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
	fHint->SetText(B_TRANSLATE("Saved. Restart the audio engine to apply "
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
	if (fNeedsLock) {
		r5_button_set_lock(fLockButton, !fUnlocked,
			fLockButton->Frame().IsValid() ? fLockButton->Frame().Height()
				: fLockButton->PreferredSize().Height());
	}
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
