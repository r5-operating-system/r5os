/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The EQ is Haiku's "Equalizer (10 Band)" media add-on. R5's copy passes on
 * the sound card's own sample format (issue #5680), so it fits between the
 * system mixer and the card: On disconnects mixer -> card and connects
 * mixer -> EQ -> card with the same format; Off connects mixer -> card
 * again. The node is made in media_addon_server (B_FLAVOR_IS_GLOBAL), so it
 * keeps playing when Media quits. A restart of the media server connects the
 * mixer to the card again, without the EQ.
 */


#include "ChannelEQView.h"

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MediaAddOn.h>
#include <MediaRoster.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <ParameterWeb.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <R5Media.h>
#include <Slider.h>
#include <StringView.h>
#include <TimeSource.h>

#include <PromptWindow.h>

#include <algorithm>
#include <math.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Channel EQ"


static const uint32 kMsgOn = 'eqOn';
static const uint32 kMsgBypass = 'eqBp';
static const uint32 kMsgGain = 'eqGn';
static const uint32 kMsgBand = 'eqBd';
static const uint32 kMsgPreset = 'eqPr';
static const uint32 kMsgAskPresetName = 'eqAs';
static const uint32 kMsgSavePreset = 'eqSv';
static const uint32 kMsgDeletePreset = 'eqDl';

// The equalizer add-on's flavor and its parameters (EqualizerAddOn.cpp,
// EqualizerNode.h).
static const char* kEqualizerName = "Equalizer (10 Band)";
static const int32 kParameterGain = 101;
static const int32 kParameterBypass = 103;
static const int32 kParameterBands = 300;

// The sliders work in tenths of a dB.
static const float kSliderScale = 10.0f;
static const float kGainRange = 8.0f;
static const float kBandRange = 16.0f;

static const char* kSettingsFolder = "Media";
static const char* kSettingsFile = "Channel EQ";


static BParameter*
find_parameter(BParameterWeb* web, int32 id)
{
	for (int32 i = 0; web != NULL && i < web->CountParameters(); i++) {
		if (web->ParameterAt(i)->ID() == id)
			return web->ParameterAt(i);
	}
	return NULL;
}


static bool
is_equalizer(BMediaRoster* roster, const media_node& node)
{
	dormant_node_info info;
	return roster->GetDormantNodeFor(node, &info) == B_OK
		&& strcmp(info.name, kEqualizerName) == 0;
}


// The dB scale left of the bands: +16, 0 and -16 at the height of the
// first band's bar, so the marks line up with the thumbs.
class DbScaleView : public BView {
public:
	DbScaleView(BSlider* slider, float range)
		:
		BView("scale", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
		fSlider(slider),
		fRange(range)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
		SetHighUIColor(B_PANEL_TEXT_COLOR);
	}

	virtual BSize MinSize()
	{
		BString widest;
		widest.SetToFormat("+%g dB", fRange);
		return BSize(ceilf(StringWidth(widest)) + 4, 0);
	}

	virtual BSize MaxSize()
	{
		return BSize(MinSize().Width(), B_SIZE_UNLIMITED);
	}

	virtual void FrameResized(float width, float height)
	{
		Invalidate();
	}

	virtual void Draw(BRect updateRect)
	{
		if (fSlider->Window() == NULL)
			return;
		BRect bar = fSlider->BarFrame();
		bar = ConvertFromScreen(fSlider->ConvertToScreen(bar));
		font_height height;
		GetFontHeight(&height);
		float half = (height.ascent - height.descent) / 2;
		BString labels[3];
		labels[0].SetToFormat("+%g dB", fRange);
		labels[1] = "0";
		labels[2].SetToFormat("\xE2\x88\x92%g dB", fRange);
		float y[3] = { bar.top, (bar.top + bar.bottom) / 2, bar.bottom };
		for (int32 i = 0; i < 3; i++) {
			float baseline = std::min(std::max(y[i] + half, height.ascent),
				Bounds().bottom - height.descent);
			DrawString(labels[i], BPoint(Bounds().right - 2
				- StringWidth(labels[i]), baseline));
		}
	}

private:
	BSlider*	fSlider;
	float		fRange;
};


static BStringView*
value_view()
{
	BStringView* view = new BStringView("value", "");
	view->SetAlignment(B_ALIGN_CENTER);
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}


static BString
db_text(float value)
{
	BString text;
	if (fabsf(value) < 0.05f)
		text = "0.0";
	else
		text.SetToFormat("%+.1f", value);
	return text;
}


ChannelEQView::ChannelEQView()
	:
	MediaPage("eq"),
	fOpenOn(false),
	fOn(false),
	fHaveLiveNode(false)
{
	fValues.gain = 0.0f;
	for (int32 i = 0; i < kEQBandCount; i++)
		fValues.bands[i] = 0.0f;
	fValues.bypass = false;
	fValues.preset = "Flat";

	fOutputName = new BStringView("output", "");
	fOnBox = new BCheckBox("on", B_TRANSLATE("On"), new BMessage(kMsgOn));
	fBypassBox = new BCheckBox("bypass", B_TRANSLATE("Bypass"),
		new BMessage(kMsgBypass));
	fPresetMenu = new BPopUpMenu(B_TRANSLATE("Flat"));
	fPresetField = new BMenuField("preset", B_TRANSLATE("Preset:"),
		fPresetMenu);
	fSaveButton = new BButton("save", B_TRANSLATE("Save Preset…"),
		new BMessage(kMsgAskPresetName));
	fDeleteButton = new BButton("delete", B_TRANSLATE("Delete Preset"),
		new BMessage(kMsgDeletePreset));

	// The sliders give way first when the page is short, and stretch when
	// there is room.
	float unit = be_plain_font->Size() / 13.0f;
	float sliderHeight = ceilf(unit * 120);
	float columnWidth = ceilf(unit * 52);

	BGroupView* sliders = new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING);
	fGainSlider = new BSlider("gain", NULL, new BMessage(kMsgGain),
		(int32)(-kGainRange * kSliderScale), (int32)(kGainRange * kSliderScale),
		B_VERTICAL);
	fGainSlider->SetModificationMessage(new BMessage(kMsgGain));
	fGainSlider->SetExplicitMinSize(BSize(B_SIZE_UNSET, sliderHeight));
	fGainValue = value_view();
	BStringView* gainLabel = new BStringView(NULL, B_TRANSLATE("Gain"));
	gainLabel->SetAlignment(B_ALIGN_CENTER);
	gainLabel->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BGroupView* gainColumn = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(gainColumn)
		.Add(fGainSlider, 1)
		.Add(fGainValue)
		.Add(gainLabel);
	gainColumn->SetExplicitMinSize(BSize(ceilf(unit * 60), B_SIZE_UNSET));
	gainColumn->SetExplicitMaxSize(BSize(ceilf(unit * 60), B_SIZE_UNLIMITED));

	const char* bandNames[kEQBandCount] = {
		B_TRANSLATE("31 Hz"), B_TRANSLATE("62 Hz"), B_TRANSLATE("125 Hz"),
		B_TRANSLATE("250 Hz"), B_TRANSLATE("500 Hz"), B_TRANSLATE("1k Hz"),
		B_TRANSLATE("2k Hz"), B_TRANSLATE("4k Hz"), B_TRANSLATE("8k Hz"),
		B_TRANSLATE("16k Hz")
	};
	BGroupView* columns[kEQBandCount];
	for (int32 i = 0; i < kEQBandCount; i++) {
		BMessage* message = new BMessage(kMsgBand);
		message->AddInt32("band", i);
		fBandSliders[i] = new BSlider("band", NULL, message,
			(int32)(-kBandRange * kSliderScale),
			(int32)(kBandRange * kSliderScale), B_VERTICAL);
		fBandSliders[i]->SetModificationMessage(new BMessage(*message));
		fBandSliders[i]->SetExplicitMinSize(BSize(B_SIZE_UNSET,
			sliderHeight));
		fBandValues[i] = value_view();
		BStringView* label = new BStringView(NULL, bandNames[i]);
		label->SetAlignment(B_ALIGN_CENTER);
		label->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		columns[i] = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
		BLayoutBuilder::Group<>(columns[i])
			.Add(fBandSliders[i], 1)
			.Add(fBandValues[i])
			.Add(label);
		columns[i]->SetExplicitMinSize(BSize(columnWidth, B_SIZE_UNSET));
	}

	// The scale stands in a column of its own with the same value and name
	// rows under it, so its bar lines up with the bands' bars.
	BGroupView* scaleColumn = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(scaleColumn)
		.Add(new DbScaleView(fBandSliders[0], kBandRange), 1)
		.Add(new BStringView(NULL, " "))
		.Add(new BStringView(NULL, " "));

	BLayoutBuilder::Group<> builder(sliders);
	builder
		.Add(gainColumn)
		.AddStrut(be_control_look->DefaultItemSpacing())
		.Add(scaleColumn);
	for (int32 i = 0; i < kEQBandCount; i++)
		builder.Add(columns[i]);

	BLayoutBuilder::Group<>(this)
		.SetInsets(0)
		.AddGroup(B_HORIZONTAL)
			.Add(fOutputName)
			.Add(fOnBox)
			.Add(fBypassBox)
			.AddGlue()
			.Add(fPresetField)
			.Add(fSaveButton)
			.Add(fDeleteButton)
			.End()
		.Add(sliders, 1)
		.Add(new BStringView("note", B_TRANSLATE("On puts the EQ between the "
			"mixer and the output. After a media server restart, turn it on "
			"again.")));

	_LoadSettings();
}


ChannelEQView::~ChannelEQView()
{
	_ReleaseLiveNode();
}


void
ChannelEQView::AttachedToWindow()
{
	MediaPage::AttachedToWindow();
	BMessenger messenger(this);
	fOnBox->SetTarget(messenger);
	fBypassBox->SetTarget(messenger);
	fSaveButton->SetTarget(messenger);
	fDeleteButton->SetTarget(messenger);
	fGainSlider->SetTarget(messenger);
	for (int32 i = 0; i < kEQBandCount; i++)
		fBandSliders[i]->SetTarget(messenger);

	_ReadState();
	fOpenOn = fOn;
	fOpenValues = fValues;
	_BuildPresetMenu();
	_ShowValues();
}


void
ChannelEQView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOn:
			_SetOn(fOnBox->Value() == B_CONTROL_ON);
			break;
		case kMsgBypass:
		{
			fValues.bypass = fBypassBox->Value() == B_CONTROL_ON;
			int32 value = fValues.bypass ? 1 : 0;
			_ApplyParameter(kParameterBypass, &value, sizeof(value));
			_SaveSettings();
			break;
		}
		case kMsgGain:
		{
			fValues.gain = fGainSlider->Value() / kSliderScale;
			fValues.preset = "";
			_ShowNumbers();
			_ApplyParameter(kParameterGain, &fValues.gain, sizeof(float));
			_BuildPresetMenu();
			_SaveSettings();
			break;
		}
		case kMsgBand:
		{
			int32 band;
			if (message->FindInt32("band", &band) != B_OK || band < 0
				|| band >= kEQBandCount)
				break;
			fValues.bands[band] = fBandSliders[band]->Value() / kSliderScale;
			fValues.preset = "";
			_ShowNumbers();
			_ApplyParameter(kParameterBands + band, &fValues.bands[band],
				sizeof(float));
			_BuildPresetMenu();
			_SaveSettings();
			break;
		}
		case kMsgPreset:
		{
			const char* name;
			if (message->FindString("name", &name) == B_OK)
				_ChoosePreset(name);
			break;
		}
		case kMsgAskPresetName:
		{
			PromptWindow* prompt = new PromptWindow(
				B_TRANSLATE("Save Preset"), B_TRANSLATE("Name:"), NULL,
				BMessenger(this), new BMessage(kMsgSavePreset));
			prompt->CenterIn(Window()->Frame());
			prompt->Show();
			break;
		}
		case kMsgSavePreset:
		{
			const char* name;
			if (message->FindString("text", &name) == B_OK && name[0] != '\0')
				_SavePreset(name);
			break;
		}
		case kMsgDeletePreset:
			_DeletePreset();
			break;

		default:
			MediaPage::MessageReceived(message);
			break;
	}
}


void
ChannelEQView::Shown()
{
	// Another program may have connected the mixer differently.
	_ReadState();
	_ShowValues();
}


void
ChannelEQView::MediaServicesChanged(bool running)
{
	_ReleaseLiveNode();
	fOn = false;
	if (running)
		_ReadState();
	_ShowValues();
}


void
ChannelEQView::Revert()
{
	fValues = fOpenValues;
	_SaveSettings();
	if (fOn != fOpenOn)
		_SetOn(fOpenOn);
	else
		_ApplyAll();
	_BuildPresetMenu();
	_ShowValues();
}


void
ChannelEQView::Defaults()
{
	// Flat, not bypassed, and off.
	fValues.gain = 0.0f;
	for (int32 i = 0; i < kEQBandCount; i++)
		fValues.bands[i] = 0.0f;
	fValues.bypass = false;
	fValues.preset = "Flat";
	_SaveSettings();
	if (fOn)
		_SetOn(false);
	_BuildPresetMenu();
	_ShowValues();
}


// #pragma mark - the chain


bool
ChannelEQView::_FindChain(media_node* eq)
{
	// Is the mixer's output connected to an equalizer?
	BMediaRoster* roster = BMediaRoster::Roster();
	media_node mixer;
	if (roster == NULL || roster->GetAudioMixer(&mixer) != B_OK)
		return false;
	bool found = false;
	media_output output;
	int32 count = 0;
	if (roster->GetConnectedOutputsFor(mixer, &output, 1, &count) == B_OK
		&& count > 0) {
		media_node node;
		media_node_id id = roster->NodeIDFor(output.destination.port);
		if (id > 0 && roster->GetNodeFor(id, &node) == B_OK) {
			if (is_equalizer(roster, node)) {
				*eq = node;
				found = true;
			} else
				roster->ReleaseNode(node);
		}
	}
	roster->ReleaseNode(mixer);
	return found;
}


status_t
ChannelEQView::_EqualizerNode(media_node* node)
{
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return B_ERROR;
	dormant_node_info info;
	int32 count = 1;
	status_t status = roster->GetDormantNodes(&info, &count, NULL, NULL,
		kEqualizerName);
	if (status != B_OK)
		return status;
	if (count < 1)
		return B_NAME_NOT_FOUND;

	// One that is not in use is used again; Media does not leave more of
	// them in media_addon_server than needed.
	media_node_id ids[8];
	int32 instances = 8;
	if (roster->GetInstancesFor(info.addon, info.flavor_id, ids, &instances)
			== B_OK) {
		for (int32 i = 0; i < instances; i++) {
			media_node candidate;
			if (roster->GetNodeFor(ids[i], &candidate) != B_OK)
				continue;
			media_input input;
			int32 free = 0;
			if (roster->GetFreeInputsFor(candidate, &input, 1, &free,
					B_MEDIA_RAW_AUDIO) == B_OK && free > 0) {
				*node = candidate;
				return B_OK;
			}
			roster->ReleaseNode(candidate);
		}
	}
	return roster->InstantiateDormantNode(info, node, B_FLAVOR_IS_GLOBAL);
}


status_t
ChannelEQView::_Insert(BString& error)
{
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return B_ERROR;

	media_node mixer;
	status_t status = roster->GetAudioMixer(&mixer);
	if (status != B_OK) {
		error = B_TRANSLATE("The system mixer is not running.");
		return status;
	}
	media_output mixerOutput;
	int32 count = 0;
	status = roster->GetConnectedOutputsFor(mixer, &mixerOutput, 1, &count);
	if (status != B_OK || count < 1) {
		roster->ReleaseNode(mixer);
		error = B_TRANSLATE("The mixer plays to no output.");
		return status != B_OK ? status : B_ERROR;
	}
	media_destination cardInput = mixerOutput.destination;
	media_node_id cardID = roster->NodeIDFor(cardInput.port);
	media_format format = mixerOutput.format;

	media_node eq;
	status = _EqualizerNode(&eq);
	if (status != B_OK) {
		roster->ReleaseNode(mixer);
		error = B_TRANSLATE("The equalizer could not be started.");
		return status;
	}
	media_input eqInput;
	media_output eqOutput;
	int32 freeInputs = 0;
	int32 freeOutputs = 0;
	roster->GetFreeInputsFor(eq, &eqInput, 1, &freeInputs, B_MEDIA_RAW_AUDIO);
	roster->GetFreeOutputsFor(eq, &eqOutput, 1, &freeOutputs,
		B_MEDIA_RAW_AUDIO);
	if (freeInputs < 1 || freeOutputs < 1) {
		roster->ReleaseNode(eq);
		roster->ReleaseNode(mixer);
		error = B_TRANSLATE("The equalizer is in use.");
		return B_BUSY;
	}

	// The EQ runs on the clock of the mixer, which is the card's.
	BTimeSource* timeSource = roster->MakeTimeSourceFor(mixer);
	if (timeSource != NULL)
		roster->SetTimeSourceFor(eq.node, timeSource->ID());

	status = roster->Disconnect(mixer.node, mixerOutput.source, cardID,
		cardInput);
	media_output connectedOutput;
	media_input connectedInput;
	media_format first = format;
	if (status == B_OK) {
		status = roster->Connect(mixerOutput.source, eqInput.destination,
			&first, &connectedOutput, &connectedInput);
	}
	if (status == B_OK) {
		media_output eqConnected;
		media_input cardConnected;
		media_format second = first;
		status = roster->Connect(eqOutput.source, cardInput, &second,
			&eqConnected, &cardConnected);
		if (status != B_OK) {
			roster->Disconnect(mixer.node, connectedOutput.source, eq.node,
				connectedInput.destination);
		}
	}
	if (status != B_OK) {
		// The mixer plays to the card again, as before.
		media_output freeOutput;
		int32 free = 0;
		if (roster->GetFreeOutputsFor(mixer, &freeOutput, 1, &free,
				B_MEDIA_RAW_AUDIO) == B_OK && free > 0) {
			media_format again = format;
			roster->Connect(freeOutput.source, cardInput, &again,
				&connectedOutput, &connectedInput);
		}
		error.SetToFormat(B_TRANSLATE("The equalizer could not be put "
			"between the mixer and the output: %s"), strerror(status));
		if (timeSource != NULL)
			timeSource->Release();
		roster->ReleaseNode(eq);
		roster->ReleaseNode(mixer);
		return status;
	}

	if (timeSource != NULL) {
		roster->StartNode(eq, timeSource->Now());
		timeSource->Release();
	}
	roster->ReleaseNode(mixer);
	_ReleaseLiveNode();
	fLiveNode = eq;
	fHaveLiveNode = true;
	return B_OK;
}


status_t
ChannelEQView::_Remove(BString& error)
{
	BMediaRoster* roster = BMediaRoster::Roster();
	media_node eq;
	if (roster == NULL || !_FindChain(&eq))
		return B_OK;

	media_node mixer;
	status_t status = roster->GetAudioMixer(&mixer);
	if (status != B_OK) {
		roster->ReleaseNode(eq);
		return status;
	}
	media_output mixerOutput;
	media_output eqOutput;
	int32 mixerCount = 0;
	int32 eqCount = 0;
	roster->GetConnectedOutputsFor(mixer, &mixerOutput, 1, &mixerCount);
	roster->GetConnectedOutputsFor(eq, &eqOutput, 1, &eqCount);
	if (mixerCount < 1 || eqCount < 1) {
		roster->ReleaseNode(eq);
		roster->ReleaseNode(mixer);
		error = B_TRANSLATE("The equalizer is not connected as expected.");
		return B_ERROR;
	}
	media_destination cardInput = eqOutput.destination;
	media_node_id cardID = roster->NodeIDFor(cardInput.port);
	media_format format = eqOutput.format;

	roster->Disconnect(eq.node, eqOutput.source, cardID, cardInput);
	roster->Disconnect(mixer.node, mixerOutput.source, eq.node,
		mixerOutput.destination);

	media_output freeOutput;
	int32 free = 0;
	status = roster->GetFreeOutputsFor(mixer, &freeOutput, 1, &free,
		B_MEDIA_RAW_AUDIO);
	if (status == B_OK && free > 0) {
		media_output connectedOutput;
		media_input connectedInput;
		status = roster->Connect(freeOutput.source, cardInput, &format,
			&connectedOutput, &connectedInput);
	} else if (status == B_OK)
		status = B_ERROR;
	if (status != B_OK) {
		error.SetToFormat(B_TRANSLATE("The mixer could not be connected to "
			"the output again: %s. Restart the media server (Diagnostics)."),
			strerror(status));
	}

	roster->StopNode(eq, 0, true);
	roster->ReleaseNode(eq);
	roster->ReleaseNode(mixer);
	_ReleaseLiveNode();
	return status;
}


void
ChannelEQView::_ReleaseLiveNode()
{
	if (!fHaveLiveNode)
		return;
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster != NULL)
		roster->ReleaseNode(fLiveNode);
	fHaveLiveNode = false;
}


void
ChannelEQView::_ReadState()
{
	media_node eq;
	fOn = _FindChain(&eq);
	// Also when the chain is gone (another program or a new output
	// disconnected it): the sliders then stop talking to the old node.
	_ReleaseLiveNode();
	if (fOn) {
		fLiveNode = eq;
		fHaveLiveNode = true;
		// The running EQ shows what it does now.
		BParameterWeb* web = NULL;
		BMediaRoster* roster = BMediaRoster::Roster();
		if (roster->GetParameterWebFor(fLiveNode, &web) == B_OK) {
			float value;
			size_t size = sizeof(value);
			bigtime_t when;
			BParameter* parameter = find_parameter(web, kParameterGain);
			if (parameter != NULL
				&& parameter->GetValue(&value, &size, &when) == B_OK)
				fValues.gain = value;
			for (int32 i = 0; i < kEQBandCount; i++) {
				parameter = find_parameter(web, kParameterBands + i);
				size = sizeof(value);
				if (parameter != NULL
					&& parameter->GetValue(&value, &size, &when) == B_OK)
					fValues.bands[i] = value;
			}
			int32 bypass = 0;
			size = sizeof(bypass);
			parameter = find_parameter(web, kParameterBypass);
			if (parameter != NULL
				&& parameter->GetValue(&bypass, &size, &when) == B_OK)
				fValues.bypass = bypass != 0;
			delete web;
		}
	}

	dormant_node_info output;
	BString name;
	if (r5_media_get_default_audio_device(B_PHYSICAL_OUTPUT, &output) == B_OK)
		name.SetToFormat(B_TRANSLATE("Output: %s"), output.name);
	else
		name = B_TRANSLATE("Output: none");
	fOutputName->SetText(name);
}


void
ChannelEQView::_ApplyAll()
{
	if (!fHaveLiveNode)
		return;
	_ApplyParameter(kParameterGain, &fValues.gain, sizeof(float));
	for (int32 i = 0; i < kEQBandCount; i++) {
		_ApplyParameter(kParameterBands + i, &fValues.bands[i],
			sizeof(float));
	}
	int32 bypass = fValues.bypass ? 1 : 0;
	_ApplyParameter(kParameterBypass, &bypass, sizeof(bypass));
}


void
ChannelEQView::_ApplyParameter(int32 id, const void* value, size_t size)
{
	if (!fHaveLiveNode)
		return;
	BMediaRoster* roster = BMediaRoster::Roster();
	BParameterWeb* web = NULL;
	if (roster == NULL || roster->GetParameterWebFor(fLiveNode, &web) != B_OK)
		return;
	BParameter* parameter = find_parameter(web, id);
	if (parameter != NULL)
		parameter->SetValue(value, size, -1);
	delete web;
}


void
ChannelEQView::_ShowValues()
{
	fOnBox->SetValue(fOn ? B_CONTROL_ON : B_CONTROL_OFF);
	fBypassBox->SetValue(fValues.bypass ? B_CONTROL_ON : B_CONTROL_OFF);
	fGainSlider->SetValue((int32)roundf(fValues.gain * kSliderScale));
	for (int32 i = 0; i < kEQBandCount; i++) {
		fBandSliders[i]->SetValue(
			(int32)roundf(fValues.bands[i] * kSliderScale));
	}
	_ShowNumbers();
	_UpdateControls();
}


void
ChannelEQView::_SetOn(bool on)
{
	BString error;
	status_t status = on ? _Insert(error) : _Remove(error);
	if (status == B_OK && on)
		_ApplyAll();
	if (status != B_OK && error.Length() > 0) {
		(new BAlert(B_TRANSLATE("Media"), error, B_TRANSLATE("OK"), NULL,
			NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
	}
	media_node eq;
	fOn = _FindChain(&eq);
	if (fOn) {
		BMediaRoster::Roster()->ReleaseNode(eq);
	}
	fOnBox->SetValue(fOn ? B_CONTROL_ON : B_CONTROL_OFF);
	_UpdateControls();
}


void
ChannelEQView::_UpdateControls()
{
	bool own = fValues.preset.Length() > 0 && fValues.preset != "Flat";
	fDeleteButton->SetEnabled(own && fPresets.HasMessage(fValues.preset));
}


void
ChannelEQView::_ShowNumbers()
{
	// The value under each slider, as it moves.
	fGainValue->SetText(db_text(fValues.gain));
	for (int32 i = 0; i < kEQBandCount; i++)
		fBandValues[i]->SetText(db_text(fValues.bands[i]));
}


// #pragma mark - settings and presets


void
ChannelEQView::_LoadSettings()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return;
	path.Append(kSettingsFolder);
	path.Append(kSettingsFile);
	BFile file(path.Path(), B_READ_ONLY);
	BMessage settings;
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		return;

	float value;
	if (settings.FindFloat("gain", &value) == B_OK)
		fValues.gain = value;
	for (int32 i = 0; i < kEQBandCount; i++) {
		if (settings.FindFloat("band", i, &value) == B_OK)
			fValues.bands[i] = value;
	}
	bool bypass;
	if (settings.FindBool("bypass", &bypass) == B_OK)
		fValues.bypass = bypass;
	const char* preset;
	if (settings.FindString("preset", &preset) == B_OK)
		fValues.preset = preset;
	settings.FindMessage("presets", &fPresets);
}


void
ChannelEQView::_SaveSettings()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return;
	path.Append(kSettingsFolder);
	create_directory(path.Path(), 0755);
	path.Append(kSettingsFile);

	BMessage settings;
	settings.AddFloat("gain", fValues.gain);
	for (int32 i = 0; i < kEQBandCount; i++)
		settings.AddFloat("band", fValues.bands[i]);
	settings.AddBool("bypass", fValues.bypass);
	settings.AddString("preset", fValues.preset);
	settings.AddMessage("presets", &fPresets);

	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() == B_OK)
		settings.Flatten(&file);
}


void
ChannelEQView::_BuildPresetMenu()
{
	while (BMenuItem* item = fPresetMenu->RemoveItem((int32)0))
		delete item;

	BMessage* flat = new BMessage(kMsgPreset);
	flat->AddString("name", "Flat");
	BMenuItem* flatItem = new BMenuItem(B_TRANSLATE("Flat"), flat);
	fPresetMenu->AddItem(flatItem);

	// The person's own presets, one field per name.
	char* name;
	type_code type;
	bool first = true;
	for (int32 i = 0; fPresets.GetInfo(B_MESSAGE_TYPE, i, &name, &type)
			== B_OK; i++) {
		if (first) {
			fPresetMenu->AddSeparatorItem();
			first = false;
		}
		BMessage* message = new BMessage(kMsgPreset);
		message->AddString("name", name);
		BMenuItem* item = new BMenuItem(name, message);
		item->SetMarked(fValues.preset == name);
		fPresetMenu->AddItem(item);
	}
	if (fValues.preset == "Flat")
		flatItem->SetMarked(true);
	fPresetMenu->SetTargetForItems(this);

	BMenuItem* label = fPresetMenu->Superitem();
	if (label != NULL) {
		if (fValues.preset == "Flat")
			label->SetLabel(B_TRANSLATE("Flat"));
		else if (fValues.preset.Length() > 0)
			label->SetLabel(fValues.preset);
		else
			label->SetLabel(B_TRANSLATE("Custom"));
	}
	_UpdateControls();
}


void
ChannelEQView::_ChoosePreset(const char* name)
{
	if (strcmp(name, "Flat") == 0) {
		fValues.gain = 0.0f;
		for (int32 i = 0; i < kEQBandCount; i++)
			fValues.bands[i] = 0.0f;
	} else {
		BMessage preset;
		if (fPresets.FindMessage(name, &preset) != B_OK)
			return;
		preset.FindFloat("gain", &fValues.gain);
		for (int32 i = 0; i < kEQBandCount; i++)
			preset.FindFloat("band", i, &fValues.bands[i]);
	}
	fValues.preset = name;
	_ApplyAll();
	_SaveSettings();
	_BuildPresetMenu();
	_ShowValues();
}


void
ChannelEQView::_SavePreset(const char* name)
{
	if (strcmp(name, "Flat") == 0 || strcmp(name, B_TRANSLATE("Flat")) == 0) {
		(new BAlert(B_TRANSLATE("Media"), B_TRANSLATE("Flat is built in. "
			"Choose another name."), B_TRANSLATE("OK")))->Go(NULL);
		return;
	}
	BMessage preset;
	preset.AddFloat("gain", fValues.gain);
	for (int32 i = 0; i < kEQBandCount; i++)
		preset.AddFloat("band", fValues.bands[i]);
	fPresets.RemoveName(name);
	fPresets.AddMessage(name, &preset);
	fValues.preset = name;
	_SaveSettings();
	_BuildPresetMenu();
}


void
ChannelEQView::_DeletePreset()
{
	if (fValues.preset.Length() == 0 || fValues.preset == "Flat")
		return;
	fPresets.RemoveName(fValues.preset);
	fValues.preset = "";
	_SaveSettings();
	_BuildPresetMenu();
}
