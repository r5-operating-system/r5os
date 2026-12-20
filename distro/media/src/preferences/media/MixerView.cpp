/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The strips come from the mixer's web as the Sound page reads it (issue
 * #5679): the group "Gain controls" holds the master output first and then
 * one group per input, each with a name, a B_MUTE and a B_GAIN (or
 * B_MASTER_GAIN) parameter. Since #5680 each group also has a hidden B_LEVEL
 * parameter: the loudest sample of left and right since the last read. The
 * meters are MediaPlayer's PeakView, standing (SetVertical()).
 */


#include "MixerView.h"

#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <MediaRoster.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <ParameterWeb.h>
#include <PopUpMenu.h>
#include <Slider.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <Window.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ParameterWebView.h"
#include "PeakView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Mixer"


static const uint32 kMsgFader = 'mxFd';
static const uint32 kMsgMute = 'mxMu';
static const uint32 kMsgPoll = 'mxPl';
static const uint32 kMsgSetup = 'mxSt';
static const uint32 kMsgMapping = 'mxMp';

// About 15 meter updates a second.
static const bigtime_t kPollInterval = 66000;
// The fader works in tenths of a dB.
static const float kFaderScale = 10.0f;

// The mixer's own settings, in AudioMixer's encoding PARAM_ETC(etc), which
// is (etc << 16) | 0x4 (AudioMixer.cpp).
static int32
mixer_setting_id(int32 etc)
{
	return (etc << 16) | 0x4;
}


struct setup_item {
	int32		etc;
	const char*	label;
};


// A strip's name in two lines: as many words as fit on the first, the rest
// on the second, shortened only when a single word is wider than the strip.
static void
split_name(const BString& name, const BFont& font, float width,
	BString& first, BString& second)
{
	first = name;
	second = "";
	if (font.StringWidth(name) <= width)
		return;
	int32 cut = -1;
	for (int32 i = name.FindFirst(' '); i >= 0; i = name.FindFirst(' ', i + 1)) {
		BString head;
		name.CopyInto(head, 0, i);
		if (font.StringWidth(head) > width)
			break;
		cut = i;
	}
	if (cut < 0) {
		font.TruncateString(&first, B_TRUNCATE_END, width);
		return;
	}
	name.CopyInto(first, 0, cut);
	name.CopyInto(second, cut + 1, name.Length() - cut - 1);
	font.TruncateString(&second, B_TRUNCATE_END, width);
}


static float
read_gain(BContinuousParameter* parameter)
{
	float values[16];
	size_t size = sizeof(values);
	bigtime_t when;
	if (parameter->GetValue(values, &size, &when) != B_OK
		|| size < sizeof(float))
		return 0.0f;
	return values[0];
}


static int32
read_discrete(BDiscreteParameter* parameter)
{
	int32 value = 0;
	size_t size = sizeof(value);
	bigtime_t when;
	if (parameter->GetValue(&value, &size, &when) != B_OK)
		return 0;
	return value;
}


static status_t
write_gain(BContinuousParameter* parameter, float dB)
{
	// A gain of several channels gets the same value on each.
	float values[16];
	int32 count = parameter->CountChannels();
	if (count < 1)
		count = 1;
	if (count > 16)
		count = 16;
	for (int32 i = 0; i < count; i++)
		values[i] = dB;
	return parameter->SetValue(values, count * sizeof(float), -1);
}


static BString
gain_text(float dB)
{
	// -0.04 dB shows as 0.0 dB, not -0.0 dB.
	if (fabsf(dB) < 0.05f)
		dB = 0.0f;
	BString text;
	text.SetToFormat(B_TRANSLATE("%.1f dB"), dB);
	return text;
}


// The full web of the system mixer, the media theme's groups under the same
// tabs as the hardware controls (ParameterWebView): the input and output
// channel mapping the mixer offers when remapping is allowed.
class ChannelMappingWindow : public BWindow {
public:
	ChannelMappingWindow(const media_node& mixer)
		:
		BWindow(BRect(0, 0, 599, 399), B_TRANSLATE("Channel Mapping"),
			B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
		fWeb(NULL),
		fView(NULL)
	{
		BMediaRoster* roster = BMediaRoster::Roster();
		if (roster != NULL
			&& roster->GetParameterWebFor(mixer, &fWeb) == B_OK) {
			ParameterWebView* view = new ParameterWebView(fWeb);
			if (view->IsEmpty())
				delete view;
			else
				fView = view;
		}
		if (fView == NULL) {
			fView = new BStringView("none",
				B_TRANSLATE("The system mixer is not running."));
		}
		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.Add(new BStringView("hint", B_TRANSLATE("Turn on \"Allow "
				"output channel remapping\" or \"Allow input channel "
				"remapping\" under Setup to map the channels.")))
			.Add(fView, 1);
		CenterOnScreen();
	}

	virtual ~ChannelMappingWindow()
	{
		// The controls point into the web: they go first.
		if (fView != NULL) {
			fView->RemoveSelf();
			delete fView;
		}
		delete fWeb;
	}

private:
	BParameterWeb*	fWeb;
	BView*			fView;
};


MixerView::MixerView()
	:
	MediaPage("mixer"),
	fConnected(false),
	fWeb(NULL),
	fHaveOpenValues(false),
	fPollRunner(NULL),
	fShown(false)
{
	fStripHolder = new BGroupView("strips", B_HORIZONTAL,
		B_USE_SMALL_SPACING);

	BBox* setupBox = new BBox("setup");
	setupBox->SetLabel(B_TRANSLATE("Mixer Setup"));
	fSetupHolder = new BGroupView("setupControls", B_VERTICAL,
		B_USE_SMALL_SPACING);
	fSetupHolder->GroupLayout()->SetInsets(B_USE_DEFAULT_SPACING,
		B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING);
	setupBox->AddChild(fSetupHolder);

	fStatus = new BStringView("status", "");

	BLayoutBuilder::Group<>(this)
		.SetInsets(0)
		.Add(fStripHolder, 1)
		.Add(setupBox)
		.Add(fStatus);
}


MixerView::~MixerView()
{
	_StopPolling();
	_Clear();
	_Disconnect();
}


void
MixerView::AttachedToWindow()
{
	MediaPage::AttachedToWindow();
	if (_Connect() == B_OK)
		_Build();
	else
		_Clear();
}


void
MixerView::DetachedFromWindow()
{
	_StopPolling();
	_Disconnect();
	MediaPage::DetachedFromWindow();
}


void
MixerView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFader:
		{
			int32 index;
			int32 value;
			if (message->FindInt32("index", &index) == B_OK
				&& message->FindInt32("be:value", &value) == B_OK)
				_SetGain(index, value / kFaderScale);
			break;
		}
		case kMsgMute:
		{
			int32 index;
			int32 value;
			if (message->FindInt32("index", &index) == B_OK
				&& message->FindInt32("be:value", &value) == B_OK)
				_SetMute(index, value != 0);
			break;
		}
		case kMsgSetup:
		{
			int32 id;
			int32 value;
			if (message->FindInt32("id", &id) != B_OK || fWeb == NULL)
				break;
			if (message->FindInt32("value", &value) != B_OK
				&& message->FindInt32("be:value", &value) != B_OK)
				break;
			for (int32 i = 0; i < fWeb->CountParameters(); i++) {
				BParameter* parameter = fWeb->ParameterAt(i);
				if (parameter->ID() == id) {
					parameter->SetValue(&value, sizeof(value), -1);
					break;
				}
			}
			break;
		}
		case kMsgMapping:
			_OpenChannelMapping();
			break;
		case kMsgPoll:
			_PollLevels();
			break;

		case B_MEDIA_WEB_CHANGED:
			// A program joined or left the mixer, or a setting changed the
			// controls.
			_Build();
			break;
		case B_MEDIA_NEW_PARAMETER_VALUE:
			_ReadValues();
			break;

		default:
			MediaPage::MessageReceived(message);
			break;
	}
}


void
MixerView::Shown()
{
	fShown = true;
	_StartPolling();
}


void
MixerView::Hidden()
{
	fShown = false;
	_StopPolling();
}


void
MixerView::MediaServicesChanged(bool running)
{
	_StopPolling();
	_Clear();
	_Disconnect();
	if (running && _Connect() == B_OK)
		_Build();
	if (fShown)
		_StartPolling();
}


void
MixerView::Revert()
{
	if (!fHaveOpenValues)
		return;
	for (int32 i = 0; i < fStrips.CountItems(); i++) {
		Strip* strip = fStrips.ItemAt(i);
		for (int32 j = 0; j < fOpenValues.CountItems(); j++) {
			Saved* saved = fOpenValues.ItemAt(j);
			if (saved->name != strip->name)
				continue;
			if (strip->gain != NULL)
				write_gain(strip->gain, saved->gain);
			if (strip->mute != NULL)
				strip->mute->SetValue(&saved->mute, sizeof(int32), -1);
			break;
		}
	}
	_ReadValues();
}


void
MixerView::Defaults()
{
	// Every channel at 0 dB and not muted, as on the Sound page.
	for (int32 i = 0; i < fStrips.CountItems(); i++) {
		Strip* strip = fStrips.ItemAt(i);
		if (strip->gain != NULL)
			write_gain(strip->gain, 0.0f);
		if (strip->mute != NULL) {
			int32 off = 0;
			strip->mute->SetValue(&off, sizeof(off), -1);
		}
	}
	_ReadValues();
}


// #pragma mark -


status_t
MixerView::_Connect()
{
	if (fConnected)
		return B_OK;
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return B_ERROR;
	status_t status = roster->GetAudioMixer(&fMixer);
	if (status != B_OK)
		return status;
	fConnected = true;
	BMessenger messenger(this);
	roster->StartWatching(messenger, fMixer, B_MEDIA_WEB_CHANGED);
	roster->StartWatching(messenger, fMixer, B_MEDIA_NEW_PARAMETER_VALUE);
	return B_OK;
}


void
MixerView::_Disconnect()
{
	if (!fConnected)
		return;
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster != NULL) {
		BMessenger messenger(this);
		roster->StopWatching(messenger, fMixer, B_MEDIA_WEB_CHANGED);
		roster->StopWatching(messenger, fMixer, B_MEDIA_NEW_PARAMETER_VALUE);
		roster->ReleaseNode(fMixer);
	}
	fConnected = false;
}


void
MixerView::_Clear()
{
	// The views point into the web: they go first.
	while (BView* child = fStripHolder->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	// The glue after the strips is a layout item, not a view: it goes too,
	// or every rebuild leaves one more in front of the new strips.
	BGroupLayout* strips = fStripHolder->GroupLayout();
	while (BLayoutItem* item = strips->RemoveItem((int32)0))
		delete item;
	while (BView* child = fSetupHolder->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	fStrips.MakeEmpty();
	delete fWeb;
	fWeb = NULL;
	fStatus->SetText(B_TRANSLATE("The system mixer is not running."));
}


void
MixerView::_Build()
{
	_Clear();
	BMediaRoster* roster = BMediaRoster::Roster();
	if (!fConnected || roster == NULL
		|| roster->GetParameterWebFor(fMixer, &fWeb) != B_OK) {
		fWeb = NULL;
		return;
	}
	fStatus->SetText("");

	// The first top group is "Gain controls": the master, then the inputs.
	BParameterGroup* gains = fWeb->CountGroups() > 0 ? fWeb->GroupAt(0)
		: NULL;
	for (int32 i = 0; gains != NULL && i < gains->CountGroups(); i++)
		_AddStrip(gains->GroupAt(i), i == 0);
	fStripHolder->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	if (fStrips.CountItems() <= 1) {
		fStatus->SetText(B_TRANSLATE("No program is playing through the "
			"mixer now."));
	}

	_BuildSetup();
	_ReadValues();
	if (!fHaveOpenValues)
		_SaveOpenValues();
}


void
MixerView::_AddStrip(BParameterGroup* group, bool master)
{
	Strip* strip = new Strip();
	strip->gain = NULL;
	strip->mute = NULL;
	strip->level = NULL;

	BString name;
	for (int32 i = 0; i < group->CountParameters(); i++) {
		BParameter* parameter = group->ParameterAt(i);
		const char* kind = parameter->Kind();
		if (parameter->Type() == BParameter::B_NULL_PARAMETER
			&& strcmp(kind, B_WEB_BUFFER_INPUT) == 0 && name.Length() == 0)
			name = parameter->Name();
		else if (parameter->Type() == BParameter::B_CONTINUOUS_PARAMETER
			&& (strcmp(kind, B_GAIN) == 0 || strcmp(kind, B_MASTER_GAIN) == 0))
			strip->gain = static_cast<BContinuousParameter*>(parameter);
		else if (parameter->Type() == BParameter::B_DISCRETE_PARAMETER
			&& strcmp(kind, B_MUTE) == 0)
			strip->mute = static_cast<BDiscreteParameter*>(parameter);
		else if (parameter->Type() == BParameter::B_CONTINUOUS_PARAMETER
			&& strcmp(kind, B_LEVEL) == 0)
			strip->level = static_cast<BContinuousParameter*>(parameter);
	}
	if (strip->gain == NULL && strip->mute == NULL) {
		// The master of a mixer with no output has no controls.
		delete strip;
		return;
	}
	strip->name = name;
	int32 index = fStrips.CountItems();

	BString label = name;
	if (master) {
		label = strip->gain != NULL && strip->gain->CountChannels() > 2
			? B_TRANSLATE("Main Out") : B_TRANSLATE("Stereo Out");
	}

	// Every strip has the same width; the name takes two lines.
	float unit = be_plain_font->Size() / 13.0f;
	float stripWidth = ceilf(unit * 104);
	float textWidth = stripWidth - ceilf(unit * 12);

	BMessage* faderMessage = new BMessage(kMsgFader);
	faderMessage->AddInt32("index", index);
	float minimum = strip->gain != NULL ? strip->gain->MinValue() : -60.0f;
	float maximum = strip->gain != NULL ? strip->gain->MaxValue() : 18.0f;
	strip->fader = new BSlider("fader", NULL, faderMessage,
		(int32)(minimum * kFaderScale), (int32)(maximum * kFaderScale),
		B_VERTICAL);
	strip->fader->SetModificationMessage(new BMessage(*faderMessage));
	// The faders and meters give way first when the page is short, and
	// stretch when there is room.
	strip->fader->SetExplicitMinSize(BSize(B_SIZE_UNSET, ceilf(unit * 100)));
	strip->fader->SetExplicitMaxSize(BSize(
		strip->fader->PreferredSize().Width(), B_SIZE_UNLIMITED));
	strip->fader->SetEnabled(strip->gain != NULL);

	// MediaPlayer's meter, standing, with its levels and a small dB scale.
	strip->meter = new PeakView("meter", false, true);
	strip->meter->SetVertical(true);
	strip->meter->SetChannelCount(2);
	float meterWidth = strip->meter->MinSize().Width();
	strip->meter->SetExplicitMinSize(BSize(meterWidth, ceilf(unit * 100)));
	strip->meter->SetExplicitMaxSize(BSize(meterWidth, B_SIZE_UNLIMITED));

	strip->value = new BStringView("value", "");
	strip->value->SetAlignment(B_ALIGN_CENTER);
	strip->value->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BMessage* muteMessage = new BMessage(kMsgMute);
	muteMessage->AddInt32("index", index);
	strip->muteBox = new BCheckBox("mute", B_TRANSLATE("Mute"), muteMessage);
	strip->muteBox->SetEnabled(strip->mute != NULL);

	BFont titleFont(master ? be_bold_font : be_plain_font);
	BString first;
	BString second;
	split_name(label, titleFont, textWidth, first, second);
	BStringView* title = new BStringView("name", first);
	BStringView* title2 = new BStringView("name2", second);
	BStringView* titles[] = { title, title2 };
	for (uint32 t = 0; t < B_COUNT_OF(titles); t++) {
		titles[t]->SetAlignment(B_ALIGN_CENTER);
		titles[t]->SetFont(&titleFont);
		titles[t]->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
		titles[t]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		if (name.Length() > 0)
			titles[t]->SetToolTip(name);
	}
	if (second.Length() == 0) {
		// The second line keeps its height, so the faders line up.
		title2->SetText(" ");
	}

	BBox* box = new BBox("strip");
	BGroupView* inner = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(inner)
		.SetInsets(B_USE_SMALL_SPACING)
		.AddGroup(B_VERTICAL, 0)
			.Add(title)
			.Add(title2)
			.End()
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1)
			.AddGlue()
			.Add(strip->fader)
			.Add(strip->meter)
			.AddGlue()
			.End()
		.Add(strip->value)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(strip->muteBox)
			.AddGlue()
			.End();
	box->AddChild(inner);
	box->SetExplicitMinSize(BSize(stripWidth, B_SIZE_UNSET));
	box->SetExplicitMaxSize(BSize(stripWidth, B_SIZE_UNLIMITED));
	fStripHolder->GroupLayout()->AddView(box);

	strip->fader->SetTarget(this);
	strip->muteBox->SetTarget(this);
	fStrips.AddItem(strip);
}


void
MixerView::_BuildSetup()
{
	if (fWeb == NULL)
		return;

	// The labels name what each of the mixer's settings does.
	const setup_item checks[] = {
		{ 10, B_TRANSLATE("Headroom: lower the output by 3 dB") },
		{ 30, B_TRANSLATE("Pan control on stereo channels") },
		{ 80, B_TRANSLATE("Lock output format") },
		{ 90, B_TRANSLATE("Lock input format") },
	};
	const setup_item menus[] = {
		{ 70, B_TRANSLATE("Sample Rate Conversion:") },
		{ 60, B_TRANSLATE("Input Gain Mode:") },
	};

	BGroupView* menuRow = new BGroupView(B_HORIZONTAL);
	for (uint32 m = 0; m < B_COUNT_OF(menus); m++) {
		BDiscreteParameter* parameter = NULL;
		for (int32 i = 0; i < fWeb->CountParameters(); i++) {
			if (fWeb->ParameterAt(i)->ID() == mixer_setting_id(menus[m].etc)
				&& fWeb->ParameterAt(i)->Type()
					== BParameter::B_DISCRETE_PARAMETER) {
				parameter = static_cast<BDiscreteParameter*>(
					fWeb->ParameterAt(i));
			}
		}
		if (parameter == NULL)
			continue;
		int32 current = read_discrete(parameter);
		BPopUpMenu* menu = new BPopUpMenu("setting");
		for (int32 item = 0; item < parameter->CountItems(); item++) {
			BMessage* message = new BMessage(kMsgSetup);
			message->AddInt32("id", parameter->ID());
			message->AddInt32("value", parameter->ItemValueAt(item));
			BMenuItem* menuItem = new BMenuItem(parameter->ItemNameAt(item),
				message);
			menuItem->SetMarked(parameter->ItemValueAt(item) == current);
			menu->AddItem(menuItem);
		}
		menu->SetTargetForItems(this);
		menuRow->GroupLayout()->AddView(new BMenuField(NULL, menus[m].label,
			menu));
	}
	menuRow->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	fSetupHolder->GroupLayout()->AddView(menuRow);

	BGroupView* checkRow = new BGroupView(B_HORIZONTAL);
	BGroupView* left = new BGroupView(B_VERTICAL, 0);
	BGroupView* right = new BGroupView(B_VERTICAL, 0);
	for (uint32 c = 0; c < B_COUNT_OF(checks); c++) {
		BDiscreteParameter* parameter = NULL;
		for (int32 i = 0; i < fWeb->CountParameters(); i++) {
			if (fWeb->ParameterAt(i)->ID() == mixer_setting_id(checks[c].etc)
				&& fWeb->ParameterAt(i)->Type()
					== BParameter::B_DISCRETE_PARAMETER) {
				parameter = static_cast<BDiscreteParameter*>(
					fWeb->ParameterAt(i));
			}
		}
		if (parameter == NULL)
			continue;
		BMessage* message = new BMessage(kMsgSetup);
		message->AddInt32("id", parameter->ID());
		BCheckBox* box = new BCheckBox(NULL, checks[c].label, message);
		box->SetValue(read_discrete(parameter) != 0 ? B_CONTROL_ON
			: B_CONTROL_OFF);
		(c % 2 == 0 ? left : right)->GroupLayout()->AddView(box);
		box->SetTarget(this);
	}
	// Channel Mapping sits at the end of the check boxes, so the box keeps
	// two rows and fits under the strips at 1030 by 610.
	BButton* mapping = new BButton("mapping",
		B_TRANSLATE("Channel Mapping…"), new BMessage(kMsgMapping));
	checkRow->GroupLayout()->AddView(left);
	checkRow->GroupLayout()->AddView(right);
	checkRow->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	BGroupView* buttonColumn = new BGroupView(B_VERTICAL, 0);
	buttonColumn->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	buttonColumn->GroupLayout()->AddView(mapping);
	checkRow->GroupLayout()->AddView(buttonColumn);
	fSetupHolder->GroupLayout()->AddView(checkRow);
	mapping->SetTarget(this);
}


void
MixerView::_ReadValues()
{
	for (int32 i = 0; i < fStrips.CountItems(); i++) {
		Strip* strip = fStrips.ItemAt(i);
		if (strip->gain != NULL) {
			float dB = read_gain(strip->gain);
			strip->fader->SetValue((int32)roundf(dB * kFaderScale));
			strip->value->SetText(gain_text(dB));
		}
		if (strip->mute != NULL) {
			strip->muteBox->SetValue(read_discrete(strip->mute) != 0
				? B_CONTROL_ON : B_CONTROL_OFF);
		}
	}
}


void
MixerView::_SetGain(int32 index, float dB)
{
	Strip* strip = fStrips.ItemAt(index);
	if (strip == NULL || strip->gain == NULL)
		return;
	write_gain(strip->gain, dB);
	strip->value->SetText(gain_text(dB));
}


void
MixerView::_SetMute(int32 index, bool mute)
{
	Strip* strip = fStrips.ItemAt(index);
	if (strip == NULL || strip->mute == NULL)
		return;
	int32 value = mute ? 1 : 0;
	strip->mute->SetValue(&value, sizeof(value), -1);
}


void
MixerView::_PollLevels()
{
	for (int32 i = 0; i < fStrips.CountItems(); i++) {
		Strip* strip = fStrips.ItemAt(i);
		if (strip->level == NULL)
			continue;
		float peaks[2] = { 0.0f, 0.0f };
		size_t size = sizeof(peaks);
		bigtime_t when;
		if (strip->level->GetValue(peaks, &size, &when) != B_OK
			|| size < sizeof(peaks))
			continue;
		strip->meter->SetMax(peaks[0], 0);
		strip->meter->SetMax(peaks[1], 1);
	}
}


void
MixerView::_StartPolling()
{
	if (fPollRunner != NULL || Window() == NULL)
		return;
	BMessage poll(kMsgPoll);
	fPollRunner = new BMessageRunner(BMessenger(this), &poll, kPollInterval);
	if (fPollRunner->InitCheck() != B_OK) {
		delete fPollRunner;
		fPollRunner = NULL;
	}
}


void
MixerView::_StopPolling()
{
	delete fPollRunner;
	fPollRunner = NULL;
}


void
MixerView::_OpenChannelMapping()
{
	if (!fConnected)
		return;
	(new ChannelMappingWindow(fMixer))->Show();
}


void
MixerView::_SaveOpenValues()
{
	// Revert puts back each channel the window saw when it opened, by name;
	// a program that joined later keeps its level.
	fOpenValues.MakeEmpty();
	for (int32 i = 0; i < fStrips.CountItems(); i++) {
		Strip* strip = fStrips.ItemAt(i);
		Saved* saved = new Saved();
		saved->name = strip->name;
		saved->gain = strip->gain != NULL ? read_gain(strip->gain) : 0.0f;
		saved->mute = strip->mute != NULL ? read_discrete(strip->mute) : 0;
		fOpenValues.AddItem(saved);
	}
	fHaveOpenValues = true;
}
