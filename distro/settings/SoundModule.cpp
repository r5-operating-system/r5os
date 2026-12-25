/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Sound page (#5679, docs/design/mockup-sound.html): the everyday parts
 * of Haiku's Media and Sounds preferences as a Settings page under System.
 * Four tabs, as the Keyboard page has them (a BSegmentedControl over a card
 * layout, "--tab" names output, input, apps and effects; the first names,
 * mixer and system-sounds, still work). The labels follow macOS and Windows
 * (owner, 18 Dec 2026):
 *
 * - Output: the output device with Test, the volume and Mute (the system
 *   mixer's master gain), virtual surround for headphones (behind the lock,
 *   with "Restart now" while the running mixer still uses the other value),
 *   the Deskbar volume control, and "Media…" for everything else.
 * - Input: the input device, its level (the sound card's input gain, when
 *   it has one) and a meter of what it hears while the tab is shown.
 * - App volume: the master volume and one volume and Mute per program that is
 *   connected to the system mixer.
 * - Sound effects: the events and their sound files (Sounds' event list,
 *   SoundEventList.cpp, and its SoundFilePanel).
 *
 * The devices and virtual surround go through libr5media (R5Media.h), the
 * calls Media and the Deskbar speaker use too. The volumes are the system
 * mixer's parameters, read and set as the Deskbar speaker does
 * (desklink's MixerControl: GetAudioMixer(), GetParameterWebFor(), the
 * B_MASTER_GAIN and B_MUTE parameters; each program is a group of the web
 * with a B_GAIN and a B_MUTE). The page watches the mixer, so a program
 * that starts or stops playing (B_MEDIA_WEB_CHANGED) and a change made
 * elsewhere (B_MEDIA_NEW_PARAMETER_VALUE) show at once. The meter is a
 * BMediaRecorder on the input, as SoundRecorder records, drawn by
 * MediaPlayer's PeakView; it runs only while the Input tab is shown.
 * A change applies at once. Revert puts back what the page found; Defaults
 * puts back virtual surround off, the volume control in the Deskbar, and
 * every volume at 0 dB without mute. The devices, the input level and the
 * system sounds have no factory setup and are left alone.
 */


#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <AdminLock.h>
#include <Alert.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ColumnTypes.h>
#include <ControlLook.h>
#include <Deskbar.h>
#include <Directory.h>
#include <Entry.h>
#include <FileGameSound.h>
#include <FindDirectory.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <LocaleRoster.h>
#include <MediaAddOn.h>
#include <MediaDefs.h>
#include <MediaFiles.h>
#include <MediaNode.h>
#include <MediaRecorder.h>
#include <MediaRoster.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <OverlayScrollView.h>
#include <ParameterWeb.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SegmentedControl.h>
#include <Slider.h>
#include <SpaceLayoutItem.h>
#include <SoundPlayer.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <Window.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <algorithm>
#include <new>

#include <R5IconView.h>
#include <R5Icons.h>
#include <R5Media.h>

#include "PeakView.h"
#include "SoundEventList.h"
#include "SoundFilePanel.h"


using BAppearanceKit::BIconView;
using BAppearanceKit::BSegmentedControl;


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Sound"


static const uint32 kMsgTab = 'sdTb';
static const uint32 kMsgOutputDevice = 'sdOd';
static const uint32 kMsgInputDevice = 'sdId';
static const uint32 kMsgTest = 'sdTe';
static const uint32 kMsgStopPlaying = 'sdSp';
static const uint32 kMsgMasterGain = 'sdMg';
static const uint32 kMsgMasterMute = 'sdMm';
static const uint32 kMsgProgramGain = 'sdPg';
static const uint32 kMsgProgramMute = 'sdPm';
static const uint32 kMsgSurround = 'sdSu';
static const uint32 kMsgRestart = 'sdRs';
static const uint32 kMsgRestartDone = 'sdRd';
static const uint32 kMsgDeskbar = 'sdDb';
static const uint32 kMsgOpenMedia = 'sdMe';
static const uint32 kMsgInputLevel = 'sdIl';
static const uint32 kMsgMeterTick = 'sdMt';
static const uint32 kMsgRefreshMedia = 'sdRm';
static const uint32 kMsgFirstRefresh = 'sdFr';
static const uint32 kMsgEventFile = 'sdEf';
static const uint32 kMsgEventNone = 'sdEn';
static const uint32 kMsgEventOther = 'sdEo';
static const uint32 kMsgEventPlay = 'sdEp';

enum {
	kTabOutput = 0,
	kTabInput,
	kTabMixer,
	kTabSystemSounds
};

static const char* const kTabNames[] = { "output", "input", "apps",
	"effects" };
// The names of the first version of the page (#5679 before the owner's
// labels), so a link made with them still opens the right tab.
static const char* const kOldTabNames[] = { "output", "input", "mixer",
	"system-sounds" };

// The Deskbar volume control: desklink's replicant, added from its file and
// removed by its name, as Media's Audio settings did.
static const char* kReplicantName = "MediaReplicant";
static const char* kDesklinkPath = "/bin/desklink";
static const char* kMediaSignature = "application/x-vnd.Haiku-Media";
// media_addon_server, where the system mixer and the system sounds play
// (B_MEDIA_ADDON_SERVER_SIGNATURE in Haiku's private MediaMisc.h).
static const char* kAddonServerSignature = "application/x-vnd.Be.addon-host";

// The test tone when the Beep event has no sound: 0.3 s of 440 Hz.
static const float kToneFrequency = 440.0f;
static const float kToneSeconds = 0.3f;
// The meter: peaks are kept as 0 to 65536 between two redraws.
static const float kPeakScale = 65536.0f;
static const bigtime_t kMeterInterval = 40000;
// A newly started media server needs a moment before its mixer is there.
static const bigtime_t kMediaSettleDelay = 1000000;
// Gains are written for at most this many channels.
static const int32 kMaxChannels = 16;


static rgb_color
hint_color()
{
	return mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 160);
}


static BStringView*
hint_view(const char* name, const char* text)
{
	BStringView* view = new BStringView(name, text);
	view->SetHighColor(hint_color());
	return view;
}


static void
show_view(BView* view, bool show)
{
	if (show && view->IsHidden(view))
		view->Show();
	else if (!show && !view->IsHidden(view))
		view->Hide();
}


// #pragma mark - mixer parameters


static float
gain_of(BContinuousParameter* parameter)
{
	if (parameter == NULL)
		return 0.0f;
	float values[kMaxChannels];
	size_t size = sizeof(values);
	bigtime_t when;
	if (parameter->GetValue(values, &size, &when) != B_OK
		|| size < sizeof(float)) {
		return 0.0f;
	}
	return values[0];
}


static void
set_gain(BContinuousParameter* parameter, float gain)
{
	if (parameter == NULL)
		return;
	int32 channels = parameter->CountChannels();
	if (channels < 1)
		channels = 1;
	if (channels > kMaxChannels)
		channels = kMaxChannels;
	float values[kMaxChannels];
	for (int32 i = 0; i < channels; i++)
		values[i] = gain;
	parameter->SetValue(values, channels * sizeof(float), 0);
}


static bool
muted(BDiscreteParameter* parameter)
{
	if (parameter == NULL)
		return false;
	int32 value = 0;
	size_t size = sizeof(value);
	bigtime_t when;
	if (parameter->GetValue(&value, &size, &when) != B_OK)
		return false;
	return value != 0;
}


static void
set_muted(BDiscreteParameter* parameter, bool mute)
{
	if (parameter == NULL)
		return;
	int32 value = mute ? 1 : 0;
	parameter->SetValue(&value, sizeof(value), 0);
}


static BParameter*
find_in_group(BParameterGroup* group, BParameter::media_parameter_type type,
	const char* kind)
{
	if (group == NULL)
		return NULL;
	for (int32 i = 0; i < group->CountParameters(); i++) {
		BParameter* parameter = group->ParameterAt(i);
		if (parameter->Type() == type && strcmp(parameter->Kind(), kind) == 0)
			return parameter;
	}
	return NULL;
}


static BContinuousParameter*
find_gain(BParameterGroup* group)
{
	for (int32 i = 0; i < group->CountParameters(); i++) {
		BParameter* parameter = group->ParameterAt(i);
		if (parameter->Type() == BParameter::B_CONTINUOUS_PARAMETER
			&& (strcmp(parameter->Kind(), B_MASTER_GAIN) == 0
				|| strcmp(parameter->Kind(), B_GAIN) == 0)) {
			return static_cast<BContinuousParameter*>(parameter);
		}
	}
	for (int32 i = 0; i < group->CountGroups(); i++) {
		BContinuousParameter* gain = find_gain(group->GroupAt(i));
		if (gain != NULL)
			return gain;
	}
	return NULL;
}


static bool
same_device(const dormant_node_info& a, const dormant_node_info& b)
{
	return a.addon == b.addon && a.flavor_id == b.flavor_id;
}


// #pragma mark - the program of a mixer input


struct SoundProgram {
	int32					id;
	BString					label;
		// the mixer's name of the connection, which it keeps the gain by
	BString					name;
	BBitmap*				icon;
	BContinuousParameter*	gain;
	BDiscreteParameter*		mute;

	SoundProgram()
		:
		id(0),
		icon(NULL),
		gain(NULL),
		mute(NULL)
	{
	}

	~SoundProgram()
	{
		delete icon;
	}
};


/*!	The program that sends the mixer input inputID: the team that owns the
	producer's port. Sounds of the system play from media_addon_server.
*/
static void
name_program(const media_node& mixer, SoundProgram* program, float iconSide)
{
	program->name = program->label;

	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster == NULL)
		return;
	media_input inputs[64];
	int32 count = 0;
	if (roster->GetConnectedInputsFor(mixer, inputs, B_COUNT_OF(inputs),
			&count) != B_OK) {
		return;
	}
	for (int32 i = 0; i < count; i++) {
		if (inputs[i].destination.id != program->id)
			continue;
		port_info portInfo;
		if (get_port_info(inputs[i].source.port, &portInfo) != B_OK)
			return;
		app_info appInfo;
		if (be_roster->GetRunningAppInfo(portInfo.team, &appInfo) != B_OK)
			return;
		if (strcasecmp(appInfo.signature, kAddonServerSignature) == 0) {
			program->name = B_TRANSLATE("Sound effects");
			return;
		}
		BString localized;
		if (BLocaleRoster::Default()->GetLocalizedFileName(localized,
				appInfo.ref) == B_OK && !localized.IsEmpty()) {
			program->name = localized;
		} else
			program->name = appInfo.ref.name;
		BPath path(&appInfo.ref);
		if (path.InitCheck() == B_OK)
			program->icon = r5_file_icon_bitmap(path.Path(), iconSide);
		return;
	}
}


class SoundView;


// #pragma mark - SoundModule


class SoundModule : public SettingsModule,
	public SettingsRemadePage {
public:
								SoundModule();
	virtual						~SoundModule();

	virtual	const char*			Identifier() const { return "sound"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Sound"); }
	virtual	const char*			Category() const { return "system"; }
	virtual	const char*			Description() const;
	virtual	const char*			Keywords() const;
	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const;
	virtual	status_t			ApplyDefaults(SettingsContext* context);

	virtual	bool				CanRemakePage(BView* page) const;

			void				ClearView(SoundView* view);
			void				Changed();
			bool				Allowed() const;

			// The system mixer
			status_t			ReloadMixer();
			bool				HasMixer() const { return fHasMixer; }
			const media_node&	MixerNode() const { return fMixer; }
			BContinuousParameter* MasterGain() const { return fMasterGain; }
			BDiscreteParameter*	MasterMute() const { return fMasterMute; }
			int32				CountPrograms() const;
			SoundProgram*		ProgramAt(int32 index) const;

			// The input level: the sound card's input gain
			status_t			ReloadInputLevel();
			bool				HasInputNode() const { return fHasInputNode; }
			const media_node&	InputNode() const { return fInputNode; }
			BContinuousParameter* InputLevel() const { return fInputLevel; }

			// The Deskbar volume control
			bool				VolumeInDeskbar() const;
			status_t			SetVolumeInDeskbar(bool show);

			// Virtual surround, and the value the running mixer has
			void				ReadRunningSurround();
			bool				SurroundPending() const;

private:
			void				_ReleaseMixer();
			void				_ReleaseInput();
			void				_SnapshotPrograms(BMessage& into) const;
			void				_ApplyPrograms(const BMessage& from);
			void				_SnapshotEvents(BMessage& into) const;
			void				_ApplyEvents(const BMessage& from);
			bool				_EventsDiffer(const BMessage& from) const;

			SoundView*			fView;
			SettingsContext*	fContext;
			bool				fLoaded;

			bool				fHasMixer;
			media_node			fMixer;
			BParameterWeb*		fMixerWeb;
			BContinuousParameter* fMasterGain;
			BDiscreteParameter*	fMasterMute;
			BList				fPrograms;

			bool				fHasInputNode;
			media_node			fInputNode;
			BParameterWeb*		fInputWeb;
			BContinuousParameter* fInputLevel;

			bool				fRunningKnown;
			bool				fRunningSurround;

			// What the page found when it was opened
			bool				fOpenedHasOutput;
			dormant_node_info	fOpenedOutput;
			bool				fOpenedHasInput;
			dormant_node_info	fOpenedInput;
			float				fOpenedMasterGain;
			bool				fOpenedMasterMute;
			BMessage			fOpenedPrograms;
			bool				fOpenedHasInputLevel;
			float				fOpenedInputLevel;
			bool				fOpenedDeskbar;
			bool				fOpenedSurround;
			BMessage			fOpenedEvents;
};


// #pragma mark - SoundView


class SoundView : public BGroupView {
public:
								SoundView(SoundModule* module);
	virtual						~SoundView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				Refresh();
			void				RefreshEvents();
			void				AddPeak(int32 channel, float peak);
			bool				IsBusy() const;

private:
			BView*				_OutputTab();
			BView*				_InputTab();
			BView*				_MixerTab();
			BView*				_SystemSoundsTab();
			BSlider*			_GainSlider(const char* name, uint32 what,
									BContinuousParameter* gain);
			void				_FillDevices(BPopUpMenu* menu, uint64 kind,
									uint32 what);
			void				_RefreshVolumes();
			void				_RebuildPrograms();
			void				_RefreshInputLevel();
			void				_RefreshSurround();
			void				_SyncEnabled();
			void				_ShowTab(int32 index);
			void				_SetInitialVisibility();
			void				_SetLabelColumn();
			void				_SelectTab(const char* name);
			void				_WatchNodes();
			void				_StopWatchingNodes();
			void				_StartMeter();
			void				_StopMeter();
			void				_PlayFile(const entry_ref& ref);
			void				_PlayTone();
			void				_StopPlaying();
			void				_FillEventFiles();
			void				_ShowEvent(const char* name, const char* path);
			void				_ScheduleMediaRefresh();

	static	void				_RecordHook(void* cookie, bigtime_t timestamp,
									void* data, size_t size,
									const media_format& format);
	static	void				_ToneHook(void* cookie, void* buffer,
									size_t size,
									const media_raw_audio_format& format);
	static	status_t			_RestartThread(void* cookie);

			SoundModule*		fModule;
			bool				fUpdating;
			bool				fAttached;

			BSegmentedControl*	fTabs;
			BCardLayout*		fCards;

			// Output
			BPopUpMenu*			fOutputMenu;
			BMenuField*			fOutputField;
			BButton*			fTest;
			BSlider*			fVolume;
			BCheckBox*			fMute;
			BPopUpMenu*			fSurroundMenu;
			BMenuField*			fSurroundField;
			BStringView*		fSurroundHint;
			BButton*			fRestart;
			BCheckBox*			fDeskbar;
			BButton*			fMedia;
			bool				fRestarting;

			// Input
			BPopUpMenu*			fInputMenu;
			BMenuField*			fInputField;
			BStringView*		fLevelLabel;
			BStringView*		fLevelLow;
			BSlider*			fLevel;
			BStringView*		fLevelHigh;
			BStringView*		fLevelNone;
			PeakView*			fMeter;
			BGridLayout*		fOutputGrid;
			BGridLayout*		fInputGrid;
			BStringView*		fMeterHint;
			BMediaRecorder*		fRecorder;
			bool				fHasRecordNode;
			media_node			fRecordNode;
			int32				fPeaks[2];
			BMessageRunner*		fMeterRunner;

			// Mixer
			BSlider*			fMixerMaster;
			BCheckBox*			fMixerMasterMute;
			BGroupView*			fProgramRows;
			BList				fProgramSliders;
			BList				fProgramMutes;

			// Sound effects
			SoundEventList*		fEvents;
			BStringView*		fEventLabel;
			BPopUpMenu*			fFileMenu;
			BMenuField*			fFileField;
			BButton*			fEventPlay;
			BButton*			fEventOther;
			SoundFilePanel*		fFilePanel;
			BString				fEventName;
			BString				fEventPath;

			// Playing: a sound file, or the test tone
			BFileGameSound*		fFilePlayer;
			BSoundPlayer*		fTonePlayer;
			int64				fToneFrame;
			BMessageRunner*		fStopRunner;

			BMessageRunner*		fRefreshRunner;
			bool				fWatchingMixer;
			media_node			fWatchedMixer;
			bool				fWatchingInput;
			media_node			fWatchedInput;
};


SoundView::SoundView(SoundModule* module)
	:
	BGroupView("sound page", B_VERTICAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fUpdating(false),
	fAttached(false),
	fRestarting(false),
	fRecorder(NULL),
	fHasRecordNode(false),
	fMeterRunner(NULL),
	fFilePanel(NULL),
	fFilePlayer(NULL),
	fTonePlayer(NULL),
	fToneFrame(0),
	fStopRunner(NULL),
	fRefreshRunner(NULL),
	fWatchingMixer(false),
	fWatchingInput(false)
{
	fPeaks[0] = 0;
	fPeaks[1] = 0;

	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->SetFont(r5_settings_plain_font());
	fTabs->SetChosenFont(r5_settings_bold_font());
	fTabs->AddSegment(B_TRANSLATE("Output"));
	fTabs->AddSegment(B_TRANSLATE("Input"));
	fTabs->AddSegment(B_TRANSLATE("App volume"));
	fTabs->AddSegment(B_TRANSLATE("Sound effects"));
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(kTabOutput);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	cards->SetViewColor(B_TRANSPARENT_COLOR);
	fCards->AddView(_OutputTab());
	fCards->AddView(_InputTab());
	fCards->AddView(_MixerTab());
	fCards->AddView(_SystemSoundsTab());
	fCards->SetVisibleItem(kTabOutput);
	_SetLabelColumn();
	_SetInitialVisibility();

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
			.End()
		.Add(cards);
}


SoundView::~SoundView()
{
	_StopMeter();
	_StopPlaying();
	delete fRefreshRunner;
	// The panel is a handler of its own window; Sounds deletes it so too.
	delete fFilePanel;
	if (fModule != NULL)
		fModule->ClearView(this);
}


BSlider*
SoundView::_GainSlider(const char* name, uint32 what,
	BContinuousParameter* gain)
{
	// The mixer's gain in dB, as the Deskbar speaker's slider has it
	// (desklink's VolumeControl: the parameter's own range, whole dB).
	int32 low = gain != NULL ? (int32)floorf(gain->MinValue()) : -60;
	int32 high = gain != NULL ? (int32)ceilf(gain->MaxValue()) : 18;
	BSlider* slider = new BSlider(name, NULL, new BMessage(what), low, high,
		B_HORIZONTAL);
	slider->SetModificationMessage(new BMessage(what));
	slider->SetExplicitMinSize(BSize(
		roundf(be_plain_font->Size() / 12.0f * 220.0f), B_SIZE_UNSET));
	return slider;
}


BView*
SoundView::_OutputTab()
{
	fOutputMenu = new BPopUpMenu(B_TRANSLATE("None"));
	fOutputField = new BMenuField("output field",
		B_TRANSLATE("Output device:"), fOutputMenu);
	fTest = new BButton("test", B_TRANSLATE("Test"), new BMessage(kMsgTest));

	fVolume = _GainSlider("volume", kMsgMasterGain, NULL);
	fMute = new BCheckBox("mute", B_TRANSLATE("Mute"),
		new BMessage(kMsgMasterMute));

	fSurroundMenu = new BPopUpMenu(B_TRANSLATE("Off"));
	const char* surroundLabels[] = { B_TRANSLATE("Off"), B_TRANSLATE("On") };
	for (int32 i = 0; i < 2; i++) {
		BMessage* message = new BMessage(kMsgSurround);
		message->AddBool("on", i == 1);
		fSurroundMenu->AddItem(new BMenuItem(surroundLabels[i], message));
	}
	fSurroundField = new BMenuField("surround field",
		B_TRANSLATE("Headphone surround"), fSurroundMenu);
	fSurroundHint = hint_view("surround hint",
		B_TRANSLATE("Restart media server for changes to take effect?"));
	fRestart = new BButton("restart", B_TRANSLATE("Restart now"),
		new BMessage(kMsgRestart));

	fDeskbar = new BCheckBox("deskbar",
		B_TRANSLATE("Show volume in the Deskbar"),
		new BMessage(kMsgDeskbar));
	fMedia = new BButton("media", B_TRANSLATE("Media" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenMedia));
	BStringView* mediaHint = hint_view("media hint",
		B_TRANSLATE("Advanced options are available in the Media app."));

	BGridView* grid = new BGridView(B_USE_DEFAULT_SPACING,
		B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Grid<>(grid)
		.Add(fOutputField->CreateLabelLayoutItem(), 0, 0)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING, 1, 0)
			.Add(fOutputField->CreateMenuBarLayoutItem())
			.Add(fTest)
			.AddGlue()
			.End()
		.Add(new BStringView(NULL, B_TRANSLATE("Volume")), 0, 1)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING, 1, 1)
			.Add(fVolume)
			.Add(fMute)
			.End()
		.Add(fSurroundField->CreateLabelLayoutItem(), 0, 2)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING, 1, 2)
			.Add(fSurroundField->CreateMenuBarLayoutItem())
			.AddGlue()
			.End()
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING, 1, 3)
			.Add(fSurroundHint)
			.Add(fRestart)
			.AddGlue()
			.End();
	grid->GridLayout()->SetColumnWeight(1, 1.0f);
	fOutputGrid = grid->GridLayout();

	BBox* box = new BBox("output box");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("Output")));
	BGroupView* inside = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(inside)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(grid)
		.Add(fDeskbar);
	box->AddChild(inside);

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.Add(box)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(mediaHint)
			.AddGlue()
			.Add(fMedia)
			.End()
		.AddGlue();
	return tab;
}


BView*
SoundView::_InputTab()
{
	fInputMenu = new BPopUpMenu(B_TRANSLATE("None"));
	fInputField = new BMenuField("input field",
		B_TRANSLATE("Input device:"), fInputMenu);

	fLevelLabel = new BStringView(NULL, B_TRANSLATE("Input volume"));
	fLevelLow = new BStringView(NULL, B_TRANSLATE("Low"));
	fLevelLow->SetAlignment(B_ALIGN_RIGHT);
	fLevel = new BSlider("input level", NULL, new BMessage(kMsgInputLevel),
		0, 100, B_HORIZONTAL);
	fLevel->SetModificationMessage(new BMessage(kMsgInputLevel));
	fLevel->SetExplicitMinSize(BSize(
		roundf(be_plain_font->Size() / 12.0f * 220.0f), B_SIZE_UNSET));
	fLevelHigh = new BStringView(NULL, B_TRANSLATE("High"));
	fLevelNone = hint_view("level none",
		B_TRANSLATE("This input has no level control."));

	fMeter = new PeakView("meter", false, true);
	// PeakView keeps a transparent view color and does not fill the strip
	// under its dB labels, so whatever was drawn there before stayed
	// (a white box with "-12" over the scale). The panel color clears it.
	fMeter->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fMeter->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fMeterHint = hint_view("meter hint",
		B_TRANSLATE("Speak to test your microphone."));

	BGridView* grid = new BGridView(B_USE_DEFAULT_SPACING,
		B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Grid<>(grid)
		.Add(fInputField->CreateLabelLayoutItem(), 0, 0)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING, 1, 0)
			.Add(fInputField->CreateMenuBarLayoutItem())
			.AddGlue()
			.End()
		.Add(fLevelLabel, 0, 1)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING, 1, 1)
			.Add(fLevelLow)
			.Add(fLevel)
			.Add(fLevelHigh)
			.Add(fLevelNone)
			.AddGlue()
			.End()
		.Add(new BStringView(NULL, B_TRANSLATE("Input level")), 0, 2)
		.Add(fMeter, 1, 2)
		.AddGroup(B_HORIZONTAL, 0, 1, 3)
			.Add(fMeterHint)
			.AddGlue()
			.End();
	grid->GridLayout()->SetColumnWeight(1, 1.0f);
	fInputGrid = grid->GridLayout();

	BBox* box = new BBox("input box");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("Input")));
	BGroupView* inside = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(inside)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(grid);
	box->AddChild(inside);

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.Add(box)
		.AddGlue();
	return tab;
}


BView*
SoundView::_MixerTab()
{
	float u = be_plain_font->Size() / 12.0f;

	fMixerMaster = _GainSlider("mixer master", kMsgMasterGain, NULL);
	fMixerMasterMute = new BCheckBox("mixer master mute", B_TRANSLATE("Mute"),
		new BMessage(kMsgMasterMute));

	// One row per program, in a list that scrolls on its own, so the tab
	// keeps its height however many programs play.
	fProgramRows = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	fProgramRows->GroupLayout()->SetInsets(B_USE_SMALL_SPACING);
	fProgramRows->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	BScrollView* scroll
		= new BAppearanceKit::BOverlayScrollView("programs scroll",
			fProgramRows);
	scroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(u * 190.0f)));
	scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(u * 190.0f)));

	BBox* box = new BBox("mixer box");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("App volume")));
	BGroupView* inside = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(inside)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(new BStringView(NULL, B_TRANSLATE("Volume")))
			.Add(fMixerMaster)
			.Add(fMixerMasterMute)
			.End()
		.Add(scroll)
		.Add(hint_view("mixer hint",
			B_TRANSLATE("Apps show up here while they play sound.")));
	box->AddChild(inside);

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.Add(box)
		.AddGlue();
	return tab;
}


BView*
SoundView::_SystemSoundsTab()
{
	float u = be_plain_font->Size() / 12.0f;

	fEvents = new SoundEventList("events");
	fEvents->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	fEvents->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(u * 230.0f)));
	fEvents->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(u * 230.0f)));

	fFileMenu = new BPopUpMenu(B_TRANSLATE("None"));
	fFileField = new BMenuField("file field", NULL, fFileMenu);
	fEventLabel = new BStringView("event label", "");
	fEventPlay = new BButton("play", B_TRANSLATE("Play"),
		new BMessage(kMsgEventPlay));
	fEventOther = new BButton("other", B_TRANSLATE("Other" B_UTF8_ELLIPSIS),
		new BMessage(kMsgEventOther));

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.Add(new BAppearanceKit::BOverlayScrollView("events scroll", fEvents,
			0, false, true, B_NO_BORDER))
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(fEventLabel)
			.Add(fFileField)
			.Add(fEventPlay)
			.Add(fEventOther)
			.AddGlue()
			.End()
		.AddGlue();
	return tab;
}


void
SoundView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fAttached = true;

	fTabs->SetTarget(this);
	fTest->SetTarget(this);
	fVolume->SetTarget(this);
	fMute->SetTarget(this);
	fSurroundMenu->SetTargetForItems(this);
	fRestart->SetTarget(this);
	fDeskbar->SetTarget(this);
	fMedia->SetTarget(this);
	fLevel->SetTarget(this);
	fMixerMaster->SetTarget(this);
	fMixerMasterMute->SetTarget(this);
	fEventPlay->SetTarget(this);
	fEventOther->SetTarget(this);
	fEvents->SetTarget(BMessenger(this));

	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster != NULL) {
		BMessenger messenger(this);
		roster->StartWatching(messenger, B_MEDIA_SERVER_STARTED);
		roster->StartWatching(messenger, B_MEDIA_SERVER_QUIT);
		roster->StartWatching(messenger, B_MEDIA_FLAVORS_CHANGED);
		roster->StartWatching(messenger, B_MEDIA_DEFAULT_CHANGED);
		roster->StartWatching(messenger, B_MEDIA_NODE_CREATED);
	}

	fEvents->SetType(BMediaFiles::B_SOUNDS);
	_FillEventFiles();
	_ShowEvent(NULL, NULL);
	// The devices, volumes and programs come after the window has shown the
	// page. Filled here, the first frame with the Output or Input card did
	// not reach the screen (#5683, lead's QEMU runs); a page already shown
	// takes the same changes fine.
	Looper()->PostMessage(kMsgFirstRefresh, this);
}


/*!	Output and Input start with the parts they will show, from what the
	module read in LoadSettings(), so nothing is hidden or shown during the
	window's first layout.
*/
void
SoundView::_SetInitialVisibility()
{
	bool pending = fModule != NULL && fModule->SurroundPending();
	bool allowed = fModule != NULL && fModule->Allowed();
	if (!pending) {
		fSurroundHint->Hide();
		fRestart->Hide();
	}
	r5_admin_enable_locked(fSurroundField, true, allowed);

	bool hasLevel = fModule != NULL && fModule->InputLevel() != NULL;
	bool hasInput = fModule != NULL && fModule->HasInputNode();
	if (!hasLevel) {
		fLevelLow->Hide();
		fLevel->Hide();
		fLevelHigh->Hide();
	}
	if (hasLevel || !hasInput)
		fLevelNone->Hide();
}


/*!	One label column on Output and Input, as wide as the widest label and
	without extra space, so the controls of both tabs start at one x (the
	File types page's way). Weight 0 alone left Input's label column wider
	(lead's QEMU shots of 79e605440e: controls at x 657 against 496), so the
	column also gets that width as its maximum.
*/
void
SoundView::_SetLabelColumn()
{
	const char* labels[] = { fOutputField->Label(), B_TRANSLATE("Volume"),
		fSurroundField->Label(), fInputField->Label(), fLevelLabel->Text(),
		B_TRANSLATE("Input level") };
	float width = 0;
	for (size_t i = 0; i < B_COUNT_OF(labels); i++) {
		if (labels[i] != NULL)
			width = std::max(width, ceilf(be_plain_font->StringWidth(labels[i])));
	}
	// A menu field's label item adds the label spacing (BMenuField::
	// LabelLayoutItem::BaseMinSize()); the column is as wide as that.
	width += be_control_look->DefaultLabelSpacing();
	BGridLayout* grids[] = { fOutputGrid, fInputGrid };
	for (size_t i = 0; i < B_COUNT_OF(grids); i++) {
		grids[i]->SetColumnWeight(0, 0.0f);
		grids[i]->SetMinColumnWidth(0, width);
		grids[i]->SetMaxColumnWidth(0, width);
	}
}


void
SoundView::DetachedFromWindow()
{
	_StopMeter();
	_StopPlaying();
	_StopWatchingNodes();
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster != NULL) {
		BMessenger messenger(this);
		roster->StopWatching(messenger, B_MEDIA_SERVER_STARTED);
		roster->StopWatching(messenger, B_MEDIA_SERVER_QUIT);
		roster->StopWatching(messenger, B_MEDIA_FLAVORS_CHANGED);
		roster->StopWatching(messenger, B_MEDIA_DEFAULT_CHANGED);
		roster->StopWatching(messenger, B_MEDIA_NODE_CREATED);
	}
	delete fRefreshRunner;
	fRefreshRunner = NULL;
	fAttached = false;
	BGroupView::DetachedFromWindow();
}


/*!	Everything from the media services and the settings again: the devices,
	the volumes, the programs, the input level and virtual surround.
*/
void
SoundView::Refresh()
{
	if (fModule == NULL)
		return;

	_StopWatchingNodes();
	fModule->ReloadMixer();
	fModule->ReloadInputLevel();
	_WatchNodes();

	fUpdating = true;
	_FillDevices(fOutputMenu, B_PHYSICAL_OUTPUT, kMsgOutputDevice);
	_FillDevices(fInputMenu, B_PHYSICAL_INPUT, kMsgInputDevice);
	fDeskbar->SetValue(fModule->VolumeInDeskbar()
		? B_CONTROL_ON : B_CONTROL_OFF);
	fUpdating = false;

	_RefreshVolumes();
	_RebuildPrograms();
	_RefreshInputLevel();
	_RefreshSurround();
	_SyncEnabled();

	if (fTabs->Value() == kTabInput) {
		_StopMeter();
		// Media events refresh a hidden page too; it listens only on screen.
		if (!IsHidden())
			_StartMeter();
	}
}


void
SoundView::RefreshEvents()
{
	fEvents->SetType(BMediaFiles::B_SOUNDS);
	_ShowEvent(NULL, NULL);
}


void
SoundView::_FillDevices(BPopUpMenu* menu, uint64 kind, uint32 what)
{
	while (BMenuItem* item = menu->RemoveItem((int32)0))
		delete item;

	BMessage devices;
	dormant_node_info current;
	bool hasCurrent = r5_media_get_default_audio_device(kind, &current)
		== B_OK;
	if (r5_media_get_audio_devices(kind, &devices) == B_OK) {
		const void* data;
		ssize_t size;
		for (int32 i = 0; devices.FindData("device", B_RAW_TYPE, i, &data,
				&size) == B_OK; i++) {
			if (size != sizeof(dormant_node_info))
				continue;
			const dormant_node_info* info = (const dormant_node_info*)data;
			BMessage* message = new BMessage(what);
			message->AddData("device", B_RAW_TYPE, info, size);
			BMenuItem* item = new BMenuItem(info->name, message);
			item->SetMarked(hasCurrent && same_device(*info, current));
			menu->AddItem(item);
		}
	}
	menu->SetTargetForItems(this);
	menu->SetLabelFromMarked(true);
	if (menu->FindMarked() == NULL && menu->Superitem() != NULL)
		menu->Superitem()->SetLabel(B_TRANSLATE("None"));
}


void
SoundView::_RefreshVolumes()
{
	BContinuousParameter* gain = fModule->MasterGain();
	BDiscreteParameter* mute = fModule->MasterMute();

	fUpdating = true;
	BSlider* sliders[] = { fVolume, fMixerMaster };
	BCheckBox* mutes[] = { fMute, fMixerMasterMute };
	for (int32 i = 0; i < 2; i++) {
		if (gain != NULL) {
			sliders[i]->SetLimits((int32)floorf(gain->MinValue()),
				(int32)ceilf(gain->MaxValue()));
			sliders[i]->SetValue((int32)roundf(gain_of(gain)));
		}
		sliders[i]->SetEnabled(gain != NULL);
		mutes[i]->SetValue(muted(mute) ? B_CONTROL_ON : B_CONTROL_OFF);
		mutes[i]->SetEnabled(mute != NULL);
	}

	for (int32 i = 0; i < fModule->CountPrograms(); i++) {
		SoundProgram* program = fModule->ProgramAt(i);
		BSlider* slider = (BSlider*)fProgramSliders.ItemAt(i);
		BCheckBox* box = (BCheckBox*)fProgramMutes.ItemAt(i);
		if (program == NULL || slider == NULL || box == NULL)
			continue;
		slider->SetValue((int32)roundf(gain_of(program->gain)));
		box->SetValue(muted(program->mute) ? B_CONTROL_ON : B_CONTROL_OFF);
	}
	fUpdating = false;
}


void
SoundView::_RebuildPrograms()
{
	while (BView* child = fProgramRows->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	// The glue at the end is a layout item, not a view: it goes too, or
	// every rebuild leaves one more above the new rows.
	BGroupLayout* rows = fProgramRows->GroupLayout();
	while (BLayoutItem* item = rows->RemoveItem((int32)0))
		delete item;
	fProgramSliders.MakeEmpty();
	fProgramMutes.MakeEmpty();

	float iconSide = roundf(be_plain_font->Size() / 12.0f * 16.0f);
	for (int32 i = 0; i < fModule->CountPrograms(); i++) {
		SoundProgram* program = fModule->ProgramAt(i);

		BMessage* gainMessage = new BMessage(kMsgProgramGain);
		gainMessage->AddInt32("index", i);
		BSlider* slider = _GainSlider("program volume", kMsgProgramGain,
			program->gain);
		slider->SetMessage(gainMessage);
		BMessage* modification = new BMessage(kMsgProgramGain);
		modification->AddInt32("index", i);
		slider->SetModificationMessage(modification);
		slider->SetValue((int32)roundf(gain_of(program->gain)));

		BMessage* muteMessage = new BMessage(kMsgProgramMute);
		muteMessage->AddInt32("index", i);
		BCheckBox* mute = new BCheckBox("program mute", B_TRANSLATE("Mute"),
			muteMessage);
		mute->SetValue(muted(program->mute) ? B_CONTROL_ON : B_CONTROL_OFF);
		mute->SetEnabled(program->mute != NULL);

		BIconView* icon = new BIconView("program icon", program->icon);
		icon->SetExplicitMinSize(BSize(iconSide, iconSide));
		BStringView* name = new BStringView("program name",
			program->name.String());
		name->SetExplicitMinSize(BSize(roundf(be_plain_font->Size() / 12.0f
			* 150.0f), B_SIZE_UNSET));
		name->SetExplicitMaxSize(name->ExplicitMinSize());
		name->SetTruncation(B_TRUNCATE_END);

		BGroupView* row = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
		BLayoutBuilder::Group<>(row)
			.Add(icon)
			.Add(name)
			.Add(slider)
			.Add(mute);
		fProgramRows->AddChild(row);

		if (fAttached) {
			slider->SetTarget(this);
			mute->SetTarget(this);
		}
		fProgramSliders.AddItem(slider);
		fProgramMutes.AddItem(mute);
	}
	fProgramRows->GroupLayout()->AddItem(
		BSpaceLayoutItem::CreateGlue());
}


void
SoundView::_RefreshInputLevel()
{
	BContinuousParameter* level = fModule->InputLevel();
	bool has = level != NULL;
	show_view(fLevelLow, has);
	show_view(fLevel, has);
	show_view(fLevelHigh, has);
	show_view(fLevelNone, !has && fModule->HasInputNode());
	if (!has)
		return;

	// The card's own range, whatever its unit, in 100 steps.
	float low = level->MinValue();
	float high = level->MaxValue();
	float value = gain_of(level);
	fUpdating = true;
	fLevel->SetValue(high > low
		? (int32)roundf((value - low) / (high - low) * 100.0f) : 0);
	fUpdating = false;
}


void
SoundView::_RefreshSurround()
{
	bool on = r5_media_virtual_surround();
	BMenuItem* item = fSurroundMenu->ItemAt(on ? 1 : 0);
	if (item != NULL)
		item->SetMarked(true);

	bool pending = fModule->SurroundPending();
	show_view(fSurroundHint, pending || fRestarting);
	show_view(fRestart, pending || fRestarting);
	fRestart->SetEnabled(!fRestarting);
	if (fRestarting) {
		fSurroundHint->SetText(B_TRANSLATE("Restarting the sound "
			"system" B_UTF8_ELLIPSIS));
	} else {
		fSurroundHint->SetText(B_TRANSLATE("Restart media server for "
			"changes to take effect?"));
	}
}


void
SoundView::_SyncEnabled()
{
	bool allowed = fModule->Allowed();
	r5_admin_enable_locked(fSurroundField, !fRestarting, allowed);
	fTest->SetEnabled(fModule->HasMixer());
}


void
SoundView::_ShowTab(int32 index)
{
	if (index < kTabOutput || index > kTabSystemSounds)
		return;
	fTabs->SetValue(index);
	fCards->SetVisibleItem(index);
	// The meter listens only while it is shown.
	if (index == kTabInput)
		_StartMeter();
	else
		_StopMeter();
	// The window's line about the lock: only Output waits for it.
	if (Window() != NULL)
		Window()->PostMessage(kMsgAdminLockedParts);
}


void
SoundView::_SelectTab(const char* name)
{
	for (size_t i = 0; i < B_COUNT_OF(kTabNames); i++) {
		if (strcmp(name, kTabNames[i]) == 0
			|| strcmp(name, kOldTabNames[i]) == 0) {
			_ShowTab(i);
		}
	}
}


void
SoundView::_WatchNodes()
{
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster == NULL)
		return;
	BMessenger messenger(this);
	if (fModule->HasMixer() && roster->StartWatching(messenger,
			fModule->MixerNode(), B_MEDIA_WILDCARD) == B_OK) {
		fWatchingMixer = true;
		fWatchedMixer = fModule->MixerNode();
	}
	if (fModule->HasInputNode() && roster->StartWatching(messenger,
			fModule->InputNode(), B_MEDIA_NEW_PARAMETER_VALUE) == B_OK) {
		fWatchingInput = true;
		fWatchedInput = fModule->InputNode();
	}
}


void
SoundView::_StopWatchingNodes()
{
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	BMessenger messenger(this);
	if (fWatchingMixer && roster != NULL)
		roster->StopWatching(messenger, fWatchedMixer, B_MEDIA_WILDCARD);
	if (fWatchingInput && roster != NULL) {
		roster->StopWatching(messenger, fWatchedInput,
			B_MEDIA_NEW_PARAMETER_VALUE);
	}
	fWatchingMixer = false;
	fWatchingInput = false;
}


// #pragma mark - the input meter


void
SoundView::_StartMeter()
{
	if (fRecorder != NULL || !fAttached)
		return;

	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster == NULL || !BMediaRoster::IsRunning()
		|| roster->GetAudioInput(&fRecordNode) != B_OK) {
		fMeterHint->SetText(B_TRANSLATE("There is no input to listen to."));
		return;
	}
	fHasRecordNode = true;

	// SoundRecorder's way (RecorderWindow::MakeRecordConnection()): a free
	// output of the input, in its own format.
	media_output output;
	int32 count = 0;
	if (roster->GetFreeOutputsFor(fRecordNode, &output, 1, &count,
			B_MEDIA_RAW_AUDIO) != B_OK || count < 1) {
		fMeterHint->SetText(B_TRANSLATE("Another app is using this "
			"input."));
		_StopMeter();
		return;
	}

	fRecorder = new(std::nothrow) BMediaRecorder("Sound settings meter",
		B_MEDIA_RAW_AUDIO);
	if (fRecorder == NULL || fRecorder->InitCheck() != B_OK) {
		_StopMeter();
		return;
	}
	media_format accepted;
	accepted.type = B_MEDIA_RAW_AUDIO;
	accepted.u.raw_audio = media_raw_audio_format::wildcard;
	fRecorder->SetAcceptedFormat(accepted);

	media_format format;
	format.type = B_MEDIA_RAW_AUDIO;
	format.u.raw_audio = output.format.u.raw_audio;
	if (fRecorder->SetHooks(&_RecordHook, NULL, this) != B_OK
		|| fRecorder->Connect(fRecordNode, &output, &format) != B_OK
		|| fRecorder->Start() != B_OK) {
		fMeterHint->SetText(B_TRANSLATE("Couldn't read the level of this "
			"input."));
		_StopMeter();
		return;
	}

	uint32 channels = fRecorder->Format().u.raw_audio.channel_count;
	fMeter->SetChannelCount(channels >= 2 ? 2 : 1);
	fMeterHint->SetText(B_TRANSLATE("Speak to test your microphone."));

	BMessage tick(kMsgMeterTick);
	fMeterRunner = new BMessageRunner(BMessenger(this), &tick,
		kMeterInterval);
}


void
SoundView::_StopMeter()
{
	delete fMeterRunner;
	fMeterRunner = NULL;

	if (fRecorder != NULL) {
		if (fRecorder->IsRunning())
			fRecorder->Stop(true);
		if (fRecorder->IsConnected())
			fRecorder->Disconnect();
		fRecorder->SetHooks(NULL, NULL, NULL);
		delete fRecorder;
		fRecorder = NULL;
	}
	if (fHasRecordNode) {
		BMediaRoster* roster = BMediaRoster::CurrentRoster();
		if (roster != NULL)
			roster->ReleaseNode(fRecordNode);
		fHasRecordNode = false;
	}
	atomic_set(&fPeaks[0], 0);
	atomic_set(&fPeaks[1], 0);
}


void
SoundView::AddPeak(int32 channel, float peak)
{
	if (channel < 0 || channel > 1)
		return;
	if (peak > 1.0f)
		peak = 1.0f;
	int32 value = (int32)(peak * kPeakScale);
	// Keep the largest peak until the next redraw.
	int32 old = atomic_get(&fPeaks[channel]);
	while (value > old) {
		int32 seen = atomic_test_and_set(&fPeaks[channel], value, old);
		if (seen == old)
			break;
		old = seen;
	}
}


/*!	Runs in the recorder's thread, once per buffer: the largest sample of
	each of the first two channels.
*/
void
SoundView::_RecordHook(void* cookie, bigtime_t timestamp, void* data,
	size_t size, const media_format& format)
{
	(void)timestamp;
	SoundView* view = (SoundView*)cookie;
	const media_raw_audio_format& raw = format.u.raw_audio;
	uint32 channels = raw.channel_count > 0 ? raw.channel_count : 1;
	float peaks[2] = { 0.0f, 0.0f };

	switch (raw.format) {
		case media_raw_audio_format::B_AUDIO_FLOAT:
		{
			const float* samples = (const float*)data;
			size_t count = size / sizeof(float);
			for (size_t i = 0; i < count; i++) {
				float value = fabsf(samples[i]);
				uint32 channel = (i % channels) > 0 ? 1 : 0;
				if (value > peaks[channel])
					peaks[channel] = value;
			}
			break;
		}
		case media_raw_audio_format::B_AUDIO_INT:
		{
			const int32* samples = (const int32*)data;
			size_t count = size / sizeof(int32);
			for (size_t i = 0; i < count; i++) {
				float value = fabsf(samples[i] / 2147483648.0f);
				uint32 channel = (i % channels) > 0 ? 1 : 0;
				if (value > peaks[channel])
					peaks[channel] = value;
			}
			break;
		}
		case media_raw_audio_format::B_AUDIO_SHORT:
		{
			const int16* samples = (const int16*)data;
			size_t count = size / sizeof(int16);
			for (size_t i = 0; i < count; i++) {
				float value = fabsf(samples[i] / 32768.0f);
				uint32 channel = (i % channels) > 0 ? 1 : 0;
				if (value > peaks[channel])
					peaks[channel] = value;
			}
			break;
		}
		default:
			return;
	}

	view->AddPeak(0, peaks[0]);
	view->AddPeak(1, channels > 1 ? peaks[1] : peaks[0]);
}


// #pragma mark - playing


//! A sound plays, or the media services restart.
bool
SoundView::IsBusy() const
{
	return fRestarting || fTonePlayer != NULL
		|| (fFilePlayer != NULL && fFilePlayer->IsPlaying());
}


void
SoundView::_StopPlaying()
{
	delete fStopRunner;
	fStopRunner = NULL;
	if (fFilePlayer != NULL) {
		fFilePlayer->StopPlaying();
		delete fFilePlayer;
		fFilePlayer = NULL;
	}
	if (fTonePlayer != NULL) {
		fTonePlayer->Stop();
		delete fTonePlayer;
		fTonePlayer = NULL;
	}
}


void
SoundView::_PlayFile(const entry_ref& ref)
{
	_StopPlaying();
	fFilePlayer = new(std::nothrow) BFileGameSound(&ref, false);
	if (fFilePlayer == NULL || fFilePlayer->InitCheck() != B_OK) {
		delete fFilePlayer;
		fFilePlayer = NULL;
		return;
	}
	fFilePlayer->StartPlaying();
}


/*!	Runs in the sound player's thread: kToneSeconds of a sine, faded in and
	out over 10 ms so it does not click, then silence.
*/
void
SoundView::_ToneHook(void* cookie, void* buffer, size_t size,
	const media_raw_audio_format& format)
{
	SoundView* view = (SoundView*)cookie;
	memset(buffer, 0, size);
	if (format.format != media_raw_audio_format::B_AUDIO_FLOAT)
		return;

	uint32 channels = format.channel_count > 0 ? format.channel_count : 1;
	float rate = format.frame_rate > 0 ? format.frame_rate : 48000.0f;
	int64 length = (int64)(kToneSeconds * rate);
	int64 fade = (int64)(0.01f * rate);
	float* samples = (float*)buffer;
	size_t frames = size / (sizeof(float) * channels);
	for (size_t i = 0; i < frames; i++, view->fToneFrame++) {
		int64 frame = view->fToneFrame;
		if (frame >= length)
			break;
		float level = 0.3f;
		if (frame < fade)
			level *= (float)frame / fade;
		else if (length - frame < fade)
			level *= (float)(length - frame) / fade;
		float value = level * sinf(2.0f * (float)M_PI * kToneFrequency
			* frame / rate);
		for (uint32 channel = 0; channel < channels; channel++)
			samples[i * channels + channel] = value;
	}
}


void
SoundView::_PlayTone()
{
	_StopPlaying();
	media_raw_audio_format format = media_raw_audio_format::wildcard;
	format.frame_rate = 48000.0f;
	format.channel_count = 2;
	format.format = media_raw_audio_format::B_AUDIO_FLOAT;
	format.byte_order = B_MEDIA_HOST_ENDIAN;
	fToneFrame = 0;
	fTonePlayer = new(std::nothrow) BSoundPlayer(&format,
		"Sound settings test", &_ToneHook, NULL, this);
	if (fTonePlayer == NULL || fTonePlayer->InitCheck() != B_OK) {
		delete fTonePlayer;
		fTonePlayer = NULL;
		return;
	}
	fTonePlayer->SetHasData(true);
	fTonePlayer->Start();

	// The player is stopped from here, never from its own thread.
	BMessage stop(kMsgStopPlaying);
	fStopRunner = new BMessageRunner(BMessenger(this), &stop,
		(bigtime_t)((kToneSeconds + 0.3f) * 1000000), 1);
}


// #pragma mark - system sounds


void
SoundView::_FillEventFiles()
{
	while (BMenuItem* item = fFileMenu->RemoveItem((int32)0))
		delete item;

	fFileMenu->AddItem(new BMenuItem(B_TRANSLATE("None"),
		new BMessage(kMsgEventNone)));
	fFileMenu->AddSeparatorItem();

	// Sounds' HWindow::_SetupMenuField(): the files in the sounds folders.
	directory_which directories[] = {
		B_SYSTEM_SOUNDS_DIRECTORY,
		B_SYSTEM_NONPACKAGED_SOUNDS_DIRECTORY,
		B_USER_SOUNDS_DIRECTORY,
		B_USER_NONPACKAGED_SOUNDS_DIRECTORY,
	};
	for (size_t i = 0; i < B_COUNT_OF(directories); i++) {
		BPath path;
		BDirectory directory;
		if (find_directory(directories[i], &path) != B_OK
			|| directory.SetTo(path.Path()) != B_OK) {
			continue;
		}
		BEntry entry;
		while (directory.GetNextEntry(&entry, true) == B_OK) {
			if (entry.IsDirectory())
				continue;
			BPath filePath;
			entry_ref ref;
			if (entry.GetPath(&filePath) != B_OK || entry.GetRef(&ref) != B_OK
				|| fFileMenu->FindItem(filePath.Leaf()) != NULL) {
				continue;
			}
			BMessage* message = new BMessage(kMsgEventFile);
			message->AddRef("refs", &ref);
			fFileMenu->AddItem(new BMenuItem(filePath.Leaf(), message));
		}
	}
	fFileMenu->SetTargetForItems(this);
}


void
SoundView::_ShowEvent(const char* name, const char* path)
{
	fEventName = name != NULL ? name : "";
	fEventPath = path != NULL ? path : "";
	bool selected = !fEventName.IsEmpty();

	if (selected) {
		SoundEventRow* row = fEvents->RowFor(name);
		BString label(B_TRANSLATE("Sound for %event%:"));
		BStringField* field = row != NULL
			? (BStringField*)row->GetField(kEventColumn) : NULL;
		label.ReplaceFirst("%event%",
			field != NULL ? field->String() : name);
		fEventLabel->SetText(label.String());
	} else
		fEventLabel->SetText(B_TRANSLATE("Choose an event to give it a "
			"sound."));

	BMenuItem* marked = NULL;
	if (fEventPath.IsEmpty())
		marked = fFileMenu->ItemAt(0);
	else {
		BPath filePath(fEventPath.String());
		marked = fFileMenu->FindItem(filePath.Leaf());
		if (marked == NULL) {
			// A file elsewhere, chosen with Other…: listed as well.
			entry_ref ref;
			if (get_ref_for_path(fEventPath.String(), &ref) == B_OK) {
				BMessage* message = new BMessage(kMsgEventFile);
				message->AddRef("refs", &ref);
				marked = new BMenuItem(filePath.Leaf(), message);
				fFileMenu->AddItem(marked, 2);
				marked->SetTarget(this);
			}
		}
	}
	fFileMenu->SetLabelFromMarked(true);
	if (marked != NULL)
		marked->SetMarked(true);

	fFileField->SetEnabled(selected);
	fEventOther->SetEnabled(selected);
	fEventPlay->SetEnabled(selected && !fEventPath.IsEmpty());
}


void
SoundView::_ScheduleMediaRefresh()
{
	if (fRefreshRunner != NULL)
		return;
	BMessage refresh(kMsgRefreshMedia);
	fRefreshRunner = new BMessageRunner(BMessenger(this), &refresh,
		kMediaSettleDelay, 1);
}


status_t
SoundView::_RestartThread(void* cookie)
{
	BMessenger* messenger = (BMessenger*)cookie;
	r5_media_restart_services();
	messenger->SendMessage(kMsgRestartDone);
	delete messenger;
	return B_OK;
}


void
SoundView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTab:
			_ShowTab(fTabs->Value());
			break;

		case kMsgPageArguments:
		{
			// "--tab <name>", from the Sounds launcher ("effects")
			BStringList arguments;
			message->FindStrings("args", &arguments);
			for (int32 i = 0; i + 1 < arguments.CountStrings(); i++) {
				if (arguments.StringAt(i) == "--tab")
					_SelectTab(arguments.StringAt(i + 1).String());
			}
			break;
		}

		case kMsgRefreshPage:
			// The lock opened or closed, or the page was shown again.
			_RefreshSurround();
			_SyncEnabled();
			if (fTabs->Value() == kTabInput && !fRestarting && !IsHidden())
				_StartMeter();
			break;

		case kMsgOutputDevice:
		case kMsgInputDevice:
		{
			const void* data;
			ssize_t size;
			if (fUpdating || message->FindData("device", B_RAW_TYPE, &data,
					&size) != B_OK || size != sizeof(dormant_node_info)) {
				break;
			}
			const dormant_node_info* info = (const dormant_node_info*)data;
			uint64 kind = message->what == kMsgOutputDevice
				? B_PHYSICAL_OUTPUT : B_PHYSICAL_INPUT;
			if (kind == B_PHYSICAL_INPUT)
				_StopMeter();
			status_t status = r5_media_set_default_audio_device(kind, *info);
			if (status != B_OK) {
				BString text(B_TRANSLATE("Couldn't use \"%device%\":\n"
					"%error%"));
				text.ReplaceFirst("%device%", info->name);
				text.ReplaceFirst("%error%", strerror(status));
				BAlert* alert = new BAlert(B_TRANSLATE("Sound"), text,
					B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
					B_STOP_ALERT);
				alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
				alert->Go(NULL);
			}
			fModule->Changed();
			// The menus show what the media server uses now.
			Refresh();
			break;
		}

		case kMsgTest:
		{
			// The Beep event's sound, else a short tone.
			entry_ref ref;
			if (BMediaFiles().GetRefFor(BMediaFiles::B_SOUNDS, "Beep", &ref)
					== B_OK && BEntry(&ref).Exists()) {
				_PlayFile(ref);
			} else
				_PlayTone();
			break;
		}

		case kMsgStopPlaying:
			_StopPlaying();
			break;

		case kMsgMasterGain:
		{
			if (fUpdating)
				break;
			BSlider* source = NULL;
			message->FindPointer("source", (void**)&source);
			int32 value = source != NULL ? source->Value() : fVolume->Value();
			set_gain(fModule->MasterGain(), value);
			fUpdating = true;
			fVolume->SetValue(value);
			fMixerMaster->SetValue(value);
			fUpdating = false;
			fModule->Changed();
			break;
		}

		case kMsgMasterMute:
		{
			if (fUpdating)
				break;
			BCheckBox* source = NULL;
			message->FindPointer("source", (void**)&source);
			bool mute = source != NULL
				? source->Value() == B_CONTROL_ON
				: fMute->Value() == B_CONTROL_ON;
			set_muted(fModule->MasterMute(), mute);
			fUpdating = true;
			fMute->SetValue(mute ? B_CONTROL_ON : B_CONTROL_OFF);
			fMixerMasterMute->SetValue(mute ? B_CONTROL_ON : B_CONTROL_OFF);
			fUpdating = false;
			fModule->Changed();
			break;
		}

		case kMsgProgramGain:
		case kMsgProgramMute:
		{
			int32 index;
			if (fUpdating || message->FindInt32("index", &index) != B_OK)
				break;
			SoundProgram* program = fModule->ProgramAt(index);
			if (program == NULL)
				break;
			if (message->what == kMsgProgramGain) {
				BSlider* slider = (BSlider*)fProgramSliders.ItemAt(index);
				if (slider != NULL)
					set_gain(program->gain, slider->Value());
			} else {
				BCheckBox* box = (BCheckBox*)fProgramMutes.ItemAt(index);
				if (box != NULL)
					set_muted(program->mute, box->Value() == B_CONTROL_ON);
			}
			fModule->Changed();
			break;
		}

		case kMsgSurround:
		{
			bool on;
			if (fUpdating || message->FindBool("on", &on) != B_OK
				|| !fModule->Allowed()) {
				break;
			}
			if (on != r5_media_virtual_surround()) {
				BString error;
				status_t status = r5_media_set_virtual_surround(on, error);
				if (status != B_OK) {
					BString text(B_TRANSLATE("Couldn't save headphone "
						"surround:\n%error%"));
					text.ReplaceFirst("%error%", error.IsEmpty()
						? strerror(status) : error.String());
					BAlert* alert = new BAlert(B_TRANSLATE("Sound"), text,
						B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
						B_STOP_ALERT);
					alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
					alert->Go(NULL);
				}
				fModule->Changed();
			}
			_RefreshSurround();
			break;
		}

		case kMsgRestart:
		{
			if (fRestarting)
				break;
			BMessenger* messenger = new BMessenger(this);
			thread_id thread = spawn_thread(&_RestartThread,
				"restart media services", B_NORMAL_PRIORITY, messenger);
			if (thread < 0 || resume_thread(thread) != B_OK) {
				// A thread that never ran is killed, so it cannot start
				// later with the messenger deleted here.
				if (thread >= 0)
					kill_thread(thread);
				delete messenger;
				break;
			}
			fRestarting = true;
			_StopMeter();
			_RefreshSurround();
			_SyncEnabled();
			break;
		}

		case kMsgRestartDone:
			// The media server comes back by itself (launch_daemon); the
			// page refreshes on B_MEDIA_SERVER_STARTED.
			_ScheduleMediaRefresh();
			break;

		case kMsgDeskbar:
			if (fUpdating)
				break;
			fModule->SetVolumeInDeskbar(fDeskbar->Value() == B_CONTROL_ON);
			fUpdating = true;
			fDeskbar->SetValue(fModule->VolumeInDeskbar()
				? B_CONTROL_ON : B_CONTROL_OFF);
			fUpdating = false;
			fModule->Changed();
			break;

		case kMsgOpenMedia:
		{
			status_t status = be_roster->Launch(kMediaSignature);
			if (status == B_ALREADY_RUNNING) {
				app_info info;
				if (be_roster->GetAppInfo(kMediaSignature, &info) == B_OK)
					be_roster->ActivateApp(info.team);
			}
			break;
		}

		case kMsgInputLevel:
		{
			BContinuousParameter* level = fModule->InputLevel();
			if (fUpdating || level == NULL)
				break;
			float low = level->MinValue();
			float high = level->MaxValue();
			set_gain(level, low + (high - low) * fLevel->Value() / 100.0f);
			fModule->Changed();
			break;
		}

		case kMsgMeterTick:
		{
			// Another page was chosen: Settings hides this one without
			// detaching it. Plain IsHidden(): is the page on screen. The
			// meter starts again on kMsgRefreshPage.
			if (IsHidden()) {
				_StopMeter();
				break;
			}
			int32 left = atomic_get_and_set(&fPeaks[0], 0);
			int32 right = atomic_get_and_set(&fPeaks[1], 0);
			fMeter->SetMax(left / kPeakScale, 0);
			fMeter->SetMax(right / kPeakScale, 1);
			break;
		}

		case kMsgFirstRefresh:
			Refresh();
			break;

		case kMsgRefreshMedia:
			delete fRefreshRunner;
			fRefreshRunner = NULL;
			if (fRestarting) {
				fRestarting = false;
				fModule->ReadRunningSurround();
			}
			Refresh();
			break;

		case B_MEDIA_SERVER_STARTED:
			fModule->ReadRunningSurround();
			_ScheduleMediaRefresh();
			break;

		case B_MEDIA_SERVER_QUIT:
			_StopMeter();
			_StopWatchingNodes();
			_ScheduleMediaRefresh();
			break;

		case B_MEDIA_NODE_CREATED:
		case B_MEDIA_FLAVORS_CHANGED:
		case B_MEDIA_DEFAULT_CHANGED:
			// A new mixer, a sound card plugged in, or another program
			// chose another device. One card sends several of these.
			_ScheduleMediaRefresh();
			break;

		case B_MEDIA_WEB_CHANGED:
			// A program started or stopped playing.
			_StopWatchingNodes();
			fModule->ReloadMixer();
			fModule->ReloadInputLevel();
			_WatchNodes();
			_RefreshVolumes();
			_RebuildPrograms();
			_RefreshInputLevel();
			break;

		case B_SCREEN_CHANGED:
			// the programs' icons, sharp for the scale the desktop has now
			_StopWatchingNodes();
			fModule->ReloadMixer();
			_WatchNodes();
			_RefreshVolumes();
			_RebuildPrograms();
			BView::MessageReceived(message);
			break;

		case B_MEDIA_NEW_PARAMETER_VALUE:
			// A volume changed elsewhere: the Deskbar speaker or Media.
			_RefreshVolumes();
			_RefreshInputLevel();
			break;

		case kMsgSoundEventSelected:
		{
			const char* name = NULL;
			const char* path = NULL;
			message->FindString("name", &name);
			message->FindString("path", &path);
			_ShowEvent(name, path);
			break;
		}

		case kMsgEventFile:
		case B_REFS_RECEIVED:
		case B_SIMPLE_DATA:
		{
			entry_ref ref;
			if (fEventName.IsEmpty() || message->FindRef("refs", &ref) != B_OK)
				break;
			BPath path(&ref);
			if (path.InitCheck() != B_OK)
				break;
			fEvents->SetPathFor(fEventName.String(), path.Path());
			_ShowEvent(fEventName.String(), path.Path());
			fModule->Changed();
			break;
		}

		case kMsgEventNone:
			if (fEventName.IsEmpty())
				break;
			fEvents->SetPathFor(fEventName.String(), NULL);
			_ShowEvent(fEventName.String(), NULL);
			fModule->Changed();
			break;

		case kMsgEventOther:
			if (fFilePanel == NULL) {
				fFilePanel = new SoundFilePanel(this);
				fFilePanel->SetTarget(BMessenger(this));
			}
			fFilePanel->Show();
			break;

		case kMsgEventPlay:
		{
			entry_ref ref;
			if (!fEventPath.IsEmpty()
				&& get_ref_for_path(fEventPath.String(), &ref) == B_OK) {
				_PlayFile(ref);
			}
			break;
		}

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - SoundModule


SoundModule::SoundModule()
	:
	fView(NULL),
	fContext(NULL),
	fLoaded(false),
	fHasMixer(false),
	fMixerWeb(NULL),
	fMasterGain(NULL),
	fMasterMute(NULL),
	fHasInputNode(false),
	fInputWeb(NULL),
	fInputLevel(NULL),
	fRunningKnown(false),
	fRunningSurround(false),
	fOpenedHasOutput(false),
	fOpenedHasInput(false),
	fOpenedMasterGain(0.0f),
	fOpenedMasterMute(false),
	fOpenedHasInputLevel(false),
	fOpenedInputLevel(0.0f),
	fOpenedDeskbar(true),
	fOpenedSurround(false)
{
}


SoundModule::~SoundModule()
{
	_ReleaseMixer();
	_ReleaseInput();
}


const char*
SoundModule::Description() const
{
	return B_TRANSLATE_COMMENT("Speakers, microphones and volume",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
}


const char*
SoundModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"sound audio volume mute speaker headphones output input microphone "
		"mixer surround beep media sounds events effects apps",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
SoundModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (!fLoaded)
		LoadSettings(context);
	fView = new SoundView(this);
	return fView;
}


bool
SoundModule::CanRemakePage(BView* page) const
{
	(void)page;
	return fView == NULL || !fView->IsBusy();
}


void
SoundModule::ClearView(SoundView* view)
{
	if (fView == view)
		fView = NULL;
}


void
SoundModule::Changed()
{
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


bool
SoundModule::Allowed() const
{
	return fContext != NULL && fContext->AdminChangeAllowed();
}


void
SoundModule::_ReleaseMixer()
{
	for (int32 i = 0; i < fPrograms.CountItems(); i++)
		delete (SoundProgram*)fPrograms.ItemAt(i);
	fPrograms.MakeEmpty();
	fMasterGain = NULL;
	fMasterMute = NULL;
	delete fMixerWeb;
	fMixerWeb = NULL;
	if (fHasMixer) {
		BMediaRoster* roster = BMediaRoster::CurrentRoster();
		if (roster != NULL)
			roster->ReleaseNode(fMixer);
		fHasMixer = false;
	}
}


/*!	The system mixer's web (AudioMixer::UpdateParameterWeb()): the master is
	the group with B_MASTER_GAIN, each connected program a group with a
	B_WEB_BUFFER_INPUT null parameter (its name), B_MUTE and B_GAIN.
*/
status_t
SoundModule::ReloadMixer()
{
	_ReleaseMixer();
	if (!BMediaRoster::IsRunning())
		return B_MEDIA_SYSTEM_FAILURE;
	status_t status;
	BMediaRoster* roster = BMediaRoster::Roster(&status);
	if (roster == NULL)
		return status;
	status = roster->GetAudioMixer(&fMixer);
	if (status != B_OK)
		return status;
	fHasMixer = true;
	status = roster->GetParameterWebFor(fMixer, &fMixerWeb);
	if (status != B_OK) {
		fMixerWeb = NULL;
		return status;
	}

	float iconSide = roundf(be_plain_font->Size() / 12.0f * 16.0f);
	for (int32 i = 0; i < fMixerWeb->CountParameters(); i++) {
		BParameter* parameter = fMixerWeb->ParameterAt(i);
		if (parameter->Type() != BParameter::B_CONTINUOUS_PARAMETER)
			continue;
		BParameterGroup* group = parameter->Group();
		if (strcmp(parameter->Kind(), B_MASTER_GAIN) == 0) {
			if (fMasterGain != NULL)
				continue;
			fMasterGain = static_cast<BContinuousParameter*>(parameter);
			fMasterMute = static_cast<BDiscreteParameter*>(find_in_group(
				group, BParameter::B_DISCRETE_PARAMETER, B_MUTE));
		} else if (strcmp(parameter->Kind(), B_GAIN) == 0) {
			SoundProgram* program = new(std::nothrow) SoundProgram;
			if (program == NULL)
				continue;
			// PARAM_GAIN(id) is the input's id << 16 (AudioMixer.cpp).
			program->id = parameter->ID() >> 16;
			program->gain = static_cast<BContinuousParameter*>(parameter);
			program->mute = static_cast<BDiscreteParameter*>(find_in_group(
				group, BParameter::B_DISCRETE_PARAMETER, B_MUTE));
			BParameter* label = find_in_group(group,
				BParameter::B_NULL_PARAMETER, B_WEB_BUFFER_INPUT);
			program->label = label != NULL ? label->Name() : "";
			name_program(fMixer, program, iconSide);
			fPrograms.AddItem(program);
		}
	}
	return B_OK;
}


int32
SoundModule::CountPrograms() const
{
	return fPrograms.CountItems();
}


SoundProgram*
SoundModule::ProgramAt(int32 index) const
{
	return (SoundProgram*)fPrograms.ItemAt(index);
}


void
SoundModule::_ReleaseInput()
{
	fInputLevel = NULL;
	delete fInputWeb;
	fInputWeb = NULL;
	if (fHasInputNode) {
		BMediaRoster* roster = BMediaRoster::CurrentRoster();
		if (roster != NULL)
			roster->ReleaseNode(fInputNode);
		fHasInputNode = false;
	}
}


/*!	The input device's own web. HDA has a group "Input" with the gain of
	each recording channel (hda_multi_audio.cpp, S_INPUT); its first gain is
	the level. A card without such a group has no level here.
*/
status_t
SoundModule::ReloadInputLevel()
{
	_ReleaseInput();
	if (!BMediaRoster::IsRunning())
		return B_MEDIA_SYSTEM_FAILURE;
	status_t status;
	BMediaRoster* roster = BMediaRoster::Roster(&status);
	if (roster == NULL)
		return status;
	status = roster->GetAudioInput(&fInputNode);
	if (status != B_OK)
		return status;
	fHasInputNode = true;
	status = roster->GetParameterWebFor(fInputNode, &fInputWeb);
	if (status != B_OK) {
		fInputWeb = NULL;
		return status;
	}

	const char* names[] = { "Input", "Record", "Capture",
		B_TRANSLATE("Input") };
	for (int32 i = 0; i < fInputWeb->CountGroups() && fInputLevel == NULL;
			i++) {
		BParameterGroup* group = fInputWeb->GroupAt(i);
		for (size_t j = 0; j < B_COUNT_OF(names); j++) {
			if (strcasecmp(group->Name(), names[j]) == 0) {
				fInputLevel = find_gain(group);
				break;
			}
		}
	}
	return B_OK;
}


bool
SoundModule::VolumeInDeskbar() const
{
	return BDeskbar().HasItem(kReplicantName);
}


status_t
SoundModule::SetVolumeInDeskbar(bool show)
{
	BDeskbar deskbar;
	if (show == deskbar.HasItem(kReplicantName))
		return B_OK;
	if (!show)
		return deskbar.RemoveItem(kReplicantName);

	BEntry entry(kDesklinkPath, true);
	entry_ref ref;
	status_t status = entry.GetRef(&ref);
	if (status != B_OK)
		return status;
	int32 id;
	return deskbar.AddItem(&ref, &id);
}


void
SoundModule::ReadRunningSurround()
{
	bool running;
	status_t status = r5_media_get_running_virtual_surround(&running);
	if (status == B_OK) {
		fRunningKnown = true;
		fRunningSurround = running;
	} else
		fRunningKnown = false;
}


/*!	True when the file says otherwise than the running mixer started with.
	When that start value is not known (the file was written after the
	media services started, before this page saw them), a restart is
	offered too.
*/
bool
SoundModule::SurroundPending() const
{
	if (!BMediaRoster::IsRunning())
		return false;
	if (!fRunningKnown)
		return true;
	return r5_media_virtual_surround() != fRunningSurround;
}


void
SoundModule::_SnapshotPrograms(BMessage& into) const
{
	into.MakeEmpty();
	for (int32 i = 0; i < CountPrograms(); i++) {
		SoundProgram* program = ProgramAt(i);
		into.AddString("label", program->label);
		into.AddFloat("gain", gain_of(program->gain));
		into.AddBool("mute", muted(program->mute));
	}
}


void
SoundModule::_ApplyPrograms(const BMessage& from)
{
	for (int32 i = 0; i < CountPrograms(); i++) {
		SoundProgram* program = ProgramAt(i);
		const char* label;
		for (int32 j = 0; from.FindString("label", j, &label) == B_OK; j++) {
			if (program->label != label)
				continue;
			float gain = from.FindFloat("gain", j);
			bool mute = from.FindBool("mute", j);
			if (gain_of(program->gain) != gain)
				set_gain(program->gain, gain);
			if (muted(program->mute) != mute)
				set_muted(program->mute, mute);
			break;
		}
	}
}


void
SoundModule::_SnapshotEvents(BMessage& into) const
{
	into.MakeEmpty();
	BMediaFiles files;
	files.RewindRefs(BMediaFiles::B_SOUNDS);
	BString name;
	entry_ref ref;
	while (files.GetNextRef(&name, &ref) == B_OK) {
		BPath path(&ref);
		into.AddString("name", name);
		into.AddString("path", path.InitCheck() == B_OK && ref.name != NULL
			&& ref.name[0] != '\0' ? path.Path() : "");
	}
}


bool
SoundModule::_EventsDiffer(const BMessage& from) const
{
	BMessage now;
	_SnapshotEvents(now);
	const char* name;
	for (int32 i = 0; from.FindString("name", i, &name) == B_OK; i++) {
		BString path = from.FindString("path", i);
		const char* nowName;
		for (int32 j = 0; now.FindString("name", j, &nowName) == B_OK; j++) {
			if (strcmp(name, nowName) != 0)
				continue;
			if (path != now.FindString("path", j))
				return true;
			break;
		}
	}
	return false;
}


void
SoundModule::_ApplyEvents(const BMessage& from)
{
	BMessage now;
	_SnapshotEvents(now);
	const char* name;
	for (int32 i = 0; from.FindString("name", i, &name) == B_OK; i++) {
		BString path = from.FindString("path", i);
		const char* nowName;
		for (int32 j = 0; now.FindString("name", j, &nowName) == B_OK; j++) {
			if (strcmp(name, nowName) != 0)
				continue;
			if (path != now.FindString("path", j)) {
				// Sounds' way: an empty ref is no sound.
				entry_ref ref;
				if (!path.IsEmpty())
					get_ref_for_path(path.String(), &ref);
				BMediaFiles().SetRefFor(BMediaFiles::B_SOUNDS, name, ref);
			}
			break;
		}
	}
}


status_t
SoundModule::LoadSettings(SettingsContext* context)
{
	fContext = context;

	fOpenedHasOutput = r5_media_get_default_audio_device(B_PHYSICAL_OUTPUT,
		&fOpenedOutput) == B_OK;
	fOpenedHasInput = r5_media_get_default_audio_device(B_PHYSICAL_INPUT,
		&fOpenedInput) == B_OK;

	ReloadMixer();
	fOpenedMasterGain = gain_of(fMasterGain);
	fOpenedMasterMute = muted(fMasterMute);
	_SnapshotPrograms(fOpenedPrograms);

	ReloadInputLevel();
	fOpenedHasInputLevel = fInputLevel != NULL;
	fOpenedInputLevel = gain_of(fInputLevel);

	fOpenedDeskbar = VolumeInDeskbar();
	fOpenedSurround = r5_media_virtual_surround();
	ReadRunningSurround();
	_SnapshotEvents(fOpenedEvents);

	fLoaded = true;
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


status_t
SoundModule::SaveSettings(SettingsContext* context)
{
	// Every value is applied when it changes.
	fContext = context;
	return B_OK;
}


status_t
SoundModule::RevertSettings(SettingsContext* context)
{
	fContext = context;

	dormant_node_info current;
	if (fOpenedHasOutput && (r5_media_get_default_audio_device(
			B_PHYSICAL_OUTPUT, &current) != B_OK
		|| !same_device(current, fOpenedOutput))) {
		r5_media_set_default_audio_device(B_PHYSICAL_OUTPUT, fOpenedOutput);
	}
	if (fOpenedHasInput && (r5_media_get_default_audio_device(
			B_PHYSICAL_INPUT, &current) != B_OK
		|| !same_device(current, fOpenedInput))) {
		r5_media_set_default_audio_device(B_PHYSICAL_INPUT, fOpenedInput);
	}

	ReloadMixer();
	if (fMasterGain != NULL)
		set_gain(fMasterGain, fOpenedMasterGain);
	if (fMasterMute != NULL)
		set_muted(fMasterMute, fOpenedMasterMute);
	_ApplyPrograms(fOpenedPrograms);

	ReloadInputLevel();
	if (fOpenedHasInputLevel && fInputLevel != NULL)
		set_gain(fInputLevel, fOpenedInputLevel);

	SetVolumeInDeskbar(fOpenedDeskbar);
	if (Allowed() && r5_media_virtual_surround() != fOpenedSurround) {
		BString error;
		r5_media_set_virtual_surround(fOpenedSurround, error);
	}
	_ApplyEvents(fOpenedEvents);

	Changed();
	if (fView != NULL) {
		fView->Refresh();
		fView->RefreshEvents();
	}
	return B_OK;
}


bool
SoundModule::IsModified() const
{
	dormant_node_info current;
	if (fOpenedHasOutput && (r5_media_get_default_audio_device(
			B_PHYSICAL_OUTPUT, &current) != B_OK
		|| !same_device(current, fOpenedOutput))) {
		return true;
	}
	if (fOpenedHasInput && (r5_media_get_default_audio_device(
			B_PHYSICAL_INPUT, &current) != B_OK
		|| !same_device(current, fOpenedInput))) {
		return true;
	}
	if ((fMasterGain != NULL && gain_of(fMasterGain) != fOpenedMasterGain)
		|| (fMasterMute != NULL && muted(fMasterMute) != fOpenedMasterMute)) {
		return true;
	}
	BMessage programs;
	_SnapshotPrograms(programs);
	const char* label;
	for (int32 i = 0; programs.FindString("label", i, &label) == B_OK; i++) {
		const char* opened;
		for (int32 j = 0; fOpenedPrograms.FindString("label", j, &opened)
				== B_OK; j++) {
			if (strcmp(label, opened) != 0)
				continue;
			if (programs.FindFloat("gain", i)
					!= fOpenedPrograms.FindFloat("gain", j)
				|| programs.FindBool("mute", i)
					!= fOpenedPrograms.FindBool("mute", j)) {
				return true;
			}
			break;
		}
	}
	if (fOpenedHasInputLevel && fInputLevel != NULL
		&& gain_of(fInputLevel) != fOpenedInputLevel) {
		return true;
	}
	return VolumeInDeskbar() != fOpenedDeskbar
		|| r5_media_virtual_surround() != fOpenedSurround
		|| _EventsDiffer(fOpenedEvents);
}


bool
SoundModule::CanApplyDefaults() const
{
	if (!VolumeInDeskbar())
		return true;
	if (Allowed() && r5_media_virtual_surround())
		return true;
	if ((fMasterGain != NULL && gain_of(fMasterGain) != 0.0f)
		|| muted(fMasterMute)) {
		return true;
	}
	for (int32 i = 0; i < CountPrograms(); i++) {
		SoundProgram* program = ProgramAt(i);
		if ((program->gain != NULL && gain_of(program->gain) != 0.0f)
			|| muted(program->mute)) {
			return true;
		}
	}
	return false;
}


/*!	The factory setup (owner, 18 Dec 2026): virtual surround off, the volume
	control in the Deskbar, the volume and every program at 0 dB without
	mute. The devices, the input level and the system sounds have none.
*/
status_t
SoundModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;

	SetVolumeInDeskbar(true);
	if (Allowed() && r5_media_virtual_surround()) {
		BString error;
		r5_media_set_virtual_surround(false, error);
	}

	ReloadMixer();
	set_gain(fMasterGain, 0.0f);
	set_muted(fMasterMute, false);
	for (int32 i = 0; i < CountPrograms(); i++) {
		SoundProgram* program = ProgramAt(i);
		set_gain(program->gain, 0.0f);
		set_muted(program->mute, false);
	}

	Changed();
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


extern "C" {


_EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


_EXPORT SettingsModule*
instantiate_settings_module()
{
	return new SoundModule();
}


}
