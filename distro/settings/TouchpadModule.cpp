/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Touchpad page (#5670, docs/design/mockup-mouse-touchpad.html): the
 * touchpad half of Haiku's Input preferences as a Settings page under
 * Devices. Listed only when a touchpad is present: instantiate_settings_
 * module() returns NULL without one, and Settings leaves the add-on out. A
 * touch screen is not a touchpad (PointingDevices.h).
 *
 * - Your touchpad: a picture of the pad with the scroll edge lit and the
 *   bottom strip drawn as buttons, as set.
 * - Tapping and scrolling: tap to click and its sensitivity, scrolling with
 *   two fingers (and sideways), along the edge, natural scrolling, the
 *   bottom strip as buttons, pointer speed and acceleration, and how long
 *   the touchpad is ignored after a key (Haiku's pad blocker).
 *
 * The values are Haiku's touchpad_settings, in the person's
 * ~/config/settings/Touchpad_settings (the fields TouchpadPref writes, so
 * Input reads the same file), and go to every touchpad at once with
 * B_SET_TOUCHPAD_SETTINGS; input_server keeps them for a touchpad that
 * starts later and for the pad blocker (#5195). Speed and acceleration also
 * go through set_mouse_speed() and set_mouse_acceleration(), as Input's
 * TouchpadPref. Per person, not locked.
 */


#include "PointingDevices.h"
#include "SettingsFont.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupView.h>
#include <Input.h>
#include <InterfaceDefs.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Region.h>
#include <Slider.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <TextView.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <InputServerDevice.h>
#include <touchpad_settings.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Touchpad"


static const uint32 kMsgTap = 'tpTp';
static const uint32 kMsgTapSensitivity = 'tpTs';
static const uint32 kMsgTwoFinger = 'tpTf';
static const uint32 kMsgSideways = 'tpSw';
static const uint32 kMsgEdge = 'tpEd';
static const uint32 kMsgNatural = 'tpNs';
static const uint32 kMsgButtonStrip = 'tpBs';
static const uint32 kMsgSpeed = 'tpPs';
static const uint32 kMsgAcceleration = 'tpAc';
static const uint32 kMsgTyping = 'tpTy';

// Ignore the touchpad while typing (Haiku's pad blocker, in milliseconds; 0
// is off). Q4 of #5670.
static const uint16 kTypingDelays[] = { 0, 150, 400, 800 };
// Tap to click turned on again without a value of its own.
static const uint8 kDefaultTapSensitivity = 20;


static bool
same_settings(const touchpad_settings& a, const touchpad_settings& b)
{
	return a.scroll_twofinger == b.scroll_twofinger
		&& a.scroll_twofinger_horizontal == b.scroll_twofinger_horizontal
		&& a.scroll_rightrange == b.scroll_rightrange
		&& a.scroll_bottomrange == b.scroll_bottomrange
		&& a.scroll_xstepsize == b.scroll_xstepsize
		&& a.scroll_ystepsize == b.scroll_ystepsize
		&& a.scroll_acceleration == b.scroll_acceleration
		&& a.tapgesture_sensibility == b.tapgesture_sensibility
		&& a.padblocker_threshold == b.padblocker_threshold
		&& a.trackpad_speed == b.trackpad_speed
		&& a.trackpad_acceleration == b.trackpad_acceleration
		&& a.scroll_reverse == b.scroll_reverse
		&& a.scroll_twofinger_natural_scrolling
			== b.scroll_twofinger_natural_scrolling
		&& a.edge_motion == b.edge_motion
		&& a.finger_click == b.finger_click
		&& a.software_button_areas == b.software_button_areas;
}


static bool
edge_scrolling(const touchpad_settings& settings)
{
	return settings.scroll_rightrange > 0.000001f
		|| settings.scroll_bottomrange > 0.000001f;
}


// #pragma mark - TouchpadPicture


/*!	The touchpad in the R5 look: a rounded pad; the scroll edge at the right
	(and at the bottom, unless the bottom is the buttons) lit in the accent
	colour, as wide as it is set; the button strip at the bottom dashed in
	two halves.
*/
class TouchpadPicture : public BView {
public:
								TouchpadPicture();

	virtual	void				Draw(BRect updateRect);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			void				SetSettings(const touchpad_settings& settings);

private:
			float				_Unit() const;
			BRect				_Pad() const;

			touchpad_settings	fSettings;
};


TouchpadPicture::TouchpadPicture()
	:
	BView("touchpad picture", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fSettings(kDefaultTouchpadSettings)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


float
TouchpadPicture::_Unit() const
{
	return be_plain_font->Size() / 12.0f;
}


BSize
TouchpadPicture::MinSize()
{
	float u = _Unit();
	return BSize(roundf(u * 210.0f), roundf(u * 130.0f));
}


BSize
TouchpadPicture::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


BSize
TouchpadPicture::PreferredSize()
{
	return MinSize();
}


BRect
TouchpadPicture::_Pad() const
{
	float u = _Unit();
	float width = roundf(u * 200.0f);
	float height = roundf(u * 120.0f);
	BRect bounds = Bounds();
	float left = floorf(bounds.left + (bounds.Width() - width) / 2.0f);
	float top = floorf(bounds.top + (bounds.Height() - height) / 2.0f);
	return BRect(left, top, left + width, top + height);
}


void
TouchpadPicture::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect pad = _Pad();
	float radius = roundf(_Unit() * 10.0f);
	rgb_color fill = ui_color(B_CONTROL_BACKGROUND_COLOR);
	rgb_color border = ui_color(B_CONTROL_BORDER_COLOR);
	rgb_color lit = mix_color(fill, ui_color(B_CONTROL_HIGHLIGHT_COLOR), 80);
	rgb_color line = mix_color(fill, border, 160);
	pattern dashes = { { 0xf0, 0xf0, 0xf0, 0xf0, 0x0f, 0x0f, 0x0f, 0x0f } };

	SetHighColor(fill);
	FillRoundRect(pad, radius, radius);

	// the button strip: the bottom fifth (movement_maker.cpp)
	float stripTop = pad.bottom;
	if (fSettings.software_button_areas)
		stripTop = floorf(pad.bottom - pad.Height() / 5.0f);

	// the scroll edges, clipped to the pad
	BRegion inside;
	inside.Set(pad);
	ConstrainClippingRegion(&inside);
	if (fSettings.scroll_rightrange > 0.000001f) {
		BRect edge(floorf(pad.right - pad.Width()
				* fSettings.scroll_rightrange), pad.top, pad.right,
			stripTop - 1);
		SetHighColor(lit);
		FillRect(edge);
		SetHighColor(line);
		StrokeLine(edge.LeftTop(), edge.LeftBottom(), dashes);
	}
	if (fSettings.scroll_bottomrange > 0.000001f
		&& !fSettings.software_button_areas) {
		BRect edge(pad.left, floorf(pad.bottom - pad.Height()
				* fSettings.scroll_bottomrange), pad.right, pad.bottom);
		SetHighColor(lit);
		FillRect(edge);
		SetHighColor(line);
		StrokeLine(edge.LeftTop(), edge.RightTop(), dashes);
	}
	ConstrainClippingRegion(NULL);

	if (fSettings.software_button_areas) {
		SetHighColor(line);
		StrokeLine(BPoint(pad.left, stripTop), BPoint(pad.right, stripTop),
			dashes);
		float middle = floorf((pad.left + pad.right) / 2.0f);
		StrokeLine(BPoint(middle, stripTop), BPoint(middle, pad.bottom),
			dashes);
	}

	SetHighColor(border);
	StrokeRoundRect(pad, radius, radius);
}


void
TouchpadPicture::SetSettings(const touchpad_settings& settings)
{
	fSettings = settings;
	Invalidate();
}


// #pragma mark - TouchpadView


class TouchpadModule;


class TouchpadView : public BGroupView {
public:
								TouchpadView(TouchpadModule* module);
	virtual						~TouchpadView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				Refresh();

private:
			void				_UpdateCaption();

			TouchpadModule*		fModule;

			TouchpadPicture*	fPicture;
			BTextView*			fCaption;
			BStringView*		fAllPads;

			BCheckBox*			fTap;
			BSlider*			fTapSensitivity;
			BCheckBox*			fTwoFinger;
			BCheckBox*			fSideways;
			BCheckBox*			fEdge;
			BCheckBox*			fNatural;
			BCheckBox*			fButtonStrip;
			BSlider*			fSpeed;
			BSlider*			fAcceleration;
			BPopUpMenu*			fTypingMenu;
			BMenuField*			fTypingField;

			bool				fWatching;
};


// #pragma mark - TouchpadModule


class TouchpadModule : public SettingsModule,
	public SettingsRemadePage {
public:
								TouchpadModule();

	virtual	const char*			Identifier() const { return "touchpad"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Touchpad"); }
	virtual	const char*			Category() const { return "devices"; }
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

			void				ClearView(TouchpadView* view);
			touchpad_settings&	Settings() { return fSettings; }
			const BStringList&	Devices() const { return fDevices; }
			void				ReadDevices();
			// Sends the settings to every touchpad and writes the file.
			void				Apply();

private:
			status_t			_Read();
			status_t			_Write();

			TouchpadView*		fView;
			SettingsContext*	fContext;
			BStringList			fDevices;
			touchpad_settings	fSettings;
			touchpad_settings	fOpened;
			// what the file holds besides (Input's window place)
			BMessage			fFile;
			bool				fLoaded;
};


// #pragma mark - TouchpadView


TouchpadView::TouchpadView(TouchpadModule* module)
	:
	BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fWatching(false)
{
	float u = be_plain_font->Size() / 12.0f;
	rgb_color quiet = mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 160);

	fPicture = new TouchpadPicture();
	// The caption wraps inside the box instead of widening it: a read-only
	// BTextView, as network_hint() (NetworkPage.cpp), centred.
	fCaption = new BTextView("caption");
	fCaption->MakeEditable(false);
	fCaption->MakeSelectable(false);
	fCaption->SetStylable(false);
	fCaption->SetInsets(0, 0, 0, 0);
	fCaption->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCaption->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fCaption->SetAlignment(B_ALIGN_CENTER);
	fCaption->SetFontAndColor(be_plain_font, B_FONT_ALL, &quiet);
	fCaption->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fAllPads = new BStringView("all pads",
		B_TRANSLATE("Applies to all touchpads"));
	fAllPads->SetHighColor(quiet);
	fAllPads->SetAlignment(B_ALIGN_CENTER);
	fAllPads->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BBox* padBox = new BBox("pad box");
	padBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Your touchpad")));
	BGroupView* padGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(padGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fPicture)
		.Add(fCaption)
		.Add(fAllPads)
		.AddGlue();
	padBox->AddChild(padGroup);
	padBox->SetExplicitMinSize(BSize(roundf(u * 260.0f), B_SIZE_UNSET));
	padBox->SetExplicitMaxSize(BSize(roundf(u * 300.0f), B_SIZE_UNLIMITED));

	fTap = new BCheckBox("tap", B_TRANSLATE("Tap to click"),
		new BMessage(kMsgTap));
	fTapSensitivity = new BSlider("tap sensitivity",
		B_TRANSLATE("Tap sensitivity"), new BMessage(kMsgTapSensitivity), 1,
		50, B_HORIZONTAL);
	fTapSensitivity->SetLimitLabels(B_TRANSLATE("Low"), B_TRANSLATE("High"));
	fTwoFinger = new BCheckBox("two finger",
		B_TRANSLATE("Scroll with two fingers"), new BMessage(kMsgTwoFinger));
	fSideways = new BCheckBox("sideways", B_TRANSLATE("Also sideways"),
		new BMessage(kMsgSideways));
	fEdge = new BCheckBox("edge", B_TRANSLATE("Scroll along the edge"),
		new BMessage(kMsgEdge));
	fNatural = new BCheckBox("natural", B_TRANSLATE("Natural scrolling"),
		new BMessage(kMsgNatural));
	fButtonStrip = new BCheckBox("button strip",
		B_TRANSLATE("Bottom strip works as buttons"),
		new BMessage(kMsgButtonStrip));
	fSpeed = new BSlider("pointer speed", B_TRANSLATE("Pointer speed"),
		new BMessage(kMsgSpeed), 0, 1000, B_HORIZONTAL);
	fSpeed->SetLimitLabels(B_TRANSLATE("Slow"), B_TRANSLATE("Fast"));
	fAcceleration = new BSlider("acceleration", B_TRANSLATE("Acceleration"),
		new BMessage(kMsgAcceleration), 0, 1000, B_HORIZONTAL);
	fAcceleration->SetLimitLabels(B_TRANSLATE("Off"), B_TRANSLATE("High"));
	BSlider* sliders[] = { fTapSensitivity, fSpeed, fAcceleration };
	for (size_t i = 0; i < B_COUNT_OF(sliders); i++) {
		sliders[i]->SetHashMarks(B_HASH_MARKS_BOTTOM);
		sliders[i]->SetHashMarkCount(5);
		sliders[i]->SetModificationMessage(
			new BMessage(sliders[i]->Message()->what));
	}

	fTypingMenu = new BPopUpMenu("typing");
	const char* typingLabels[] = { B_TRANSLATE("Off"), B_TRANSLATE("Short"),
		B_TRANSLATE("Medium"), B_TRANSLATE("Long") };
	for (size_t i = 0; i < B_COUNT_OF(kTypingDelays); i++) {
		BMessage* message = new BMessage(kMsgTyping);
		message->AddInt32("delay", kTypingDelays[i]);
		fTypingMenu->AddItem(new BMenuItem(typingLabels[i], message));
	}
	fTypingField = new BMenuField("typing field",
		B_TRANSLATE("Ignore the touchpad while typing:"), fTypingMenu);

	BBox* tapBox = new BBox("tap box");
	tapBox->SetLabel(r5_settings_box_title(
		B_TRANSLATE("Tapping and scrolling")));
	BGroupView* tapGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	float indent = roundf(u * 20.0f);
	BLayoutBuilder::Group<>(tapGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fTap)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(indent, 0, 0, 0)
			.Add(fTapSensitivity)
			.End()
		.Add(fTwoFinger)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(indent, 0, 0, 0)
			.Add(fSideways)
			.AddGlue()
			.End()
		.Add(fEdge)
		.Add(fNatural)
		.Add(fButtonStrip)
		.Add(fSpeed)
		.Add(fAcceleration)
		.AddGroup(B_HORIZONTAL)
			.Add(fTypingField)
			.AddGlue()
			.End()
		.AddGlue();
	tapBox->AddChild(tapGroup);

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_VERTICAL, 0, 0)
			.Add(padBox)
			.AddGlue()
			.End()
		.Add(tapBox, 1);

	Refresh();
}


TouchpadView::~TouchpadView()
{
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
TouchpadView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	BControl* controls[] = { fTap, fTapSensitivity, fTwoFinger, fSideways,
		fEdge, fNatural, fButtonStrip, fSpeed, fAcceleration };
	for (size_t i = 0; i < B_COUNT_OF(controls); i++)
		controls[i]->SetTarget(this);
	fTypingMenu->SetTargetForItems(this);
	// Touchpads plugged in and out, as Haiku's Input window.
	fWatching = watch_input_devices(BMessenger(this), true) == B_OK;
}


void
TouchpadView::DetachedFromWindow()
{
	if (fWatching)
		watch_input_devices(BMessenger(this), false);
	fWatching = false;
	BGroupView::DetachedFromWindow();
}


void
TouchpadView::_UpdateCaption()
{
	const touchpad_settings& settings = fModule->Settings();
	bool edge = edge_scrolling(settings);
	bool strip = settings.software_button_areas;
	const char* caption;
	if (edge && strip) {
		caption = B_TRANSLATE("Scroll on the colored edge. The bottom part "
			"of the touchpad works as buttons.");
	} else if (edge)
		caption = B_TRANSLATE("Scroll on the colored edge.");
	else if (strip)
		caption = B_TRANSLATE("The bottom part of the touchpad works as "
			"buttons.");
	else
		caption = B_TRANSLATE("The whole pad moves the pointer");
	fCaption->SetText(caption);
	fCaption->InvalidateLayout();
	fPicture->SetSettings(settings);

	bool several = fModule->Devices().CountStrings() > 1;
	if (several && fAllPads->IsHidden(fAllPads))
		fAllPads->Show();
	else if (!several && !fAllPads->IsHidden(fAllPads))
		fAllPads->Hide();
}


void
TouchpadView::Refresh()
{
	if (fModule == NULL)
		return;
	const touchpad_settings& settings = fModule->Settings();

	bool tap = settings.tapgesture_sensibility > 0;
	fTap->SetValue(tap ? B_CONTROL_ON : B_CONTROL_OFF);
	fTapSensitivity->SetValue(tap ? settings.tapgesture_sensibility
		: kDefaultTapSensitivity);
	fTapSensitivity->SetEnabled(tap);
	fTwoFinger->SetValue(settings.scroll_twofinger
		? B_CONTROL_ON : B_CONTROL_OFF);
	fSideways->SetValue(settings.scroll_twofinger_horizontal
		? B_CONTROL_ON : B_CONTROL_OFF);
	fSideways->SetEnabled(settings.scroll_twofinger);
	fEdge->SetValue(edge_scrolling(settings) ? B_CONTROL_ON : B_CONTROL_OFF);
	fNatural->SetValue(settings.scroll_twofinger_natural_scrolling
		? B_CONTROL_ON : B_CONTROL_OFF);
	fButtonStrip->SetValue(settings.software_button_areas
		? B_CONTROL_ON : B_CONTROL_OFF);
	// Haiku's formulas (InputTouchpadPrefView.cpp), rounded: the value
	// written below is cut to an integer, so the cut back here would land
	// one step lower than the slider stood.
	fSpeed->SetValue((int32)round((log(settings.trackpad_speed / 8192.0)
		/ log(2)) * 1000 / 6));
	fAcceleration->SetValue((int32)round(sqrt(settings.trackpad_acceleration
		/ 16384.0) * 1000 / 4));

	// Off only when the pad blocker is off; else the nearest length.
	int32 chosen = 0;
	if (settings.padblocker_threshold != 0) {
		chosen = 1;
		for (size_t i = 2; i < B_COUNT_OF(kTypingDelays); i++) {
			if (abs((int)kTypingDelays[i] - settings.padblocker_threshold)
					< abs((int)kTypingDelays[chosen]
						- settings.padblocker_threshold)) {
				chosen = i;
			}
		}
	}
	if (BMenuItem* item = fTypingMenu->ItemAt(chosen))
		item->SetMarked(true);

	_UpdateCaption();
}


void
TouchpadView::MessageReceived(BMessage* message)
{
	if (fModule == NULL) {
		BGroupView::MessageReceived(message);
		return;
	}
	touchpad_settings& settings = fModule->Settings();

	switch (message->what) {
		case B_INPUT_DEVICES_CHANGED:
			fModule->ReadDevices();
			// A touchpad that came gets the settings of the page.
			fModule->Apply();
			_UpdateCaption();
			return;

		case kMsgTap:
			settings.tapgesture_sensibility = fTap->Value() == B_CONTROL_ON
				? (uint8)fTapSensitivity->Value() : 0;
			fTapSensitivity->SetEnabled(fTap->Value() == B_CONTROL_ON);
			break;

		case kMsgTapSensitivity:
			if (fTap->Value() == B_CONTROL_ON)
				settings.tapgesture_sensibility = (uint8)fTapSensitivity->Value();
			break;

		case kMsgTwoFinger:
			settings.scroll_twofinger = fTwoFinger->Value() == B_CONTROL_ON;
			fSideways->SetEnabled(settings.scroll_twofinger);
			break;

		case kMsgSideways:
			settings.scroll_twofinger_horizontal
				= fSideways->Value() == B_CONTROL_ON;
			break;

		case kMsgEdge:
			if (fEdge->Value() == B_CONTROL_ON) {
				settings.scroll_rightrange
					= kDefaultTouchpadSettings.scroll_rightrange;
				settings.scroll_bottomrange
					= kDefaultTouchpadSettings.scroll_bottomrange;
			} else {
				settings.scroll_rightrange = 0.0f;
				settings.scroll_bottomrange = 0.0f;
			}
			break;

		case kMsgNatural:
		{
			// Input's "Reverse scroll direction" (the edge) and "Natural
			// scrolling" (two fingers) are one choice here (Q4 of #5670).
			bool natural = fNatural->Value() == B_CONTROL_ON;
			settings.scroll_twofinger_natural_scrolling = natural;
			settings.scroll_reverse = natural;
			break;
		}

		case kMsgButtonStrip:
			settings.software_button_areas
				= fButtonStrip->Value() == B_CONTROL_ON;
			break;

		case kMsgSpeed:
			// slow = 8192, fast = 524287 (Input's TouchpadPref::SetSpeed())
			// Multiplied before the cast: Input's (int32)pow(...) * 8192 kept
			// only whole powers, in steps of 8192.
			settings.trackpad_speed = (int32)(pow(2,
				fSpeed->Value() * 6.0 / 1000) * 8192);
			break;

		case kMsgAcceleration:
			// slow = 0, fast = 262144 (TouchpadPref::SetAcceleration())
			settings.trackpad_acceleration = (int32)(pow(
				fAcceleration->Value() * 4.0 / 1000, 2) * 16384);
			break;

		case kMsgTyping:
			settings.padblocker_threshold
				= (uint16)message->GetInt32("delay", 0);
			break;

		default:
			BGroupView::MessageReceived(message);
			return;
	}

	fModule->Apply();
	_UpdateCaption();
}


// #pragma mark - TouchpadModule


TouchpadModule::TouchpadModule()
	:
	fView(NULL),
	fContext(NULL),
	fSettings(kDefaultTouchpadSettings),
	fOpened(kDefaultTouchpadSettings),
	fLoaded(false)
{
}


const char*
TouchpadModule::Description() const
{
	return B_TRANSLATE_COMMENT(
		"Tapping, scrolling and speed",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
}


const char*
TouchpadModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"touchpad trackpad tap click scroll two fingers edge natural speed "
		"typing",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
TouchpadModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (!fLoaded)
		LoadSettings(context);
	fView = new TouchpadView(this);
	return fView;
}


void
TouchpadModule::ClearView(TouchpadView* view)
{
	if (fView == view)
		fView = NULL;
}


void
TouchpadModule::ReadDevices()
{
	r5_list_pointing_devices(kPointingTouchpad, fDevices);
}


//! The fields Haiku's TouchpadPref::LoadSettings() reads; a missing one
//! keeps its default.
status_t
TouchpadModule::_Read()
{
	fSettings = kDefaultTouchpadSettings;
	fFile.MakeEmpty();

	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(TOUCHPAD_SETTINGS_FILE);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	status = file.InitCheck();
	if (status == B_OK)
		status = fFile.Unflatten(&file);
	if (status != B_OK) {
		// No file, or Haiku's old 28-byte one: the defaults, as
		// input_server since #5194.
		fFile.MakeEmpty();
		return status;
	}

	touchpad_settings& s = fSettings;
	// Not FindBool() and its kin: those clear a value that is missing.
	s.scroll_reverse = fFile.GetBool("scroll_reverse", s.scroll_reverse);
	s.scroll_twofinger = fFile.GetBool("scroll_twofinger", s.scroll_twofinger);
	s.scroll_twofinger_horizontal = fFile.GetBool("scroll_twofinger_horizontal",
		s.scroll_twofinger_horizontal);
	s.scroll_rightrange = fFile.GetFloat("scroll_rightrange",
		s.scroll_rightrange);
	s.scroll_bottomrange = fFile.GetFloat("scroll_bottomrange",
		s.scroll_bottomrange);
	s.scroll_xstepsize = fFile.GetInt16("scroll_xstepsize", s.scroll_xstepsize);
	s.scroll_ystepsize = fFile.GetInt16("scroll_ystepsize", s.scroll_ystepsize);
	s.scroll_acceleration = fFile.GetInt8("scroll_acceleration",
		s.scroll_acceleration);
	s.tapgesture_sensibility = fFile.GetInt8("tapgesture_sensibility",
		s.tapgesture_sensibility);
	s.padblocker_threshold = fFile.GetInt16("padblocker_threshold",
		s.padblocker_threshold);
	s.trackpad_speed = fFile.GetInt32("trackpad_speed", s.trackpad_speed);
	s.trackpad_acceleration = fFile.GetInt32("trackpad_acceleration",
		s.trackpad_acceleration);
	s.scroll_twofinger_natural_scrolling
		= fFile.GetBool("scroll_twofinger_natural_scrolling",
			s.scroll_twofinger_natural_scrolling);
	s.edge_motion = fFile.GetInt8("edge_motion", s.edge_motion);
	s.finger_click = fFile.GetBool("finger_click", s.finger_click);
	s.software_button_areas = fFile.GetBool("software_button_areas",
		s.software_button_areas);
	return B_OK;
}


//! Haiku's TouchpadPref::BuildSettingsMessage(), plus what the file had
//! besides (Input keeps its window place there).
static void
build_settings_message(const touchpad_settings& s, BMessage& message)
{
	message.SetBool("scroll_reverse", s.scroll_reverse);
	message.SetBool("scroll_twofinger", s.scroll_twofinger);
	message.SetBool("scroll_twofinger_horizontal",
		s.scroll_twofinger_horizontal);
	message.SetFloat("scroll_rightrange", s.scroll_rightrange);
	message.SetInt16("scroll_xstepsize", s.scroll_xstepsize);
	message.SetFloat("scroll_bottomrange", s.scroll_bottomrange);
	message.SetInt16("scroll_ystepsize", s.scroll_ystepsize);
	message.SetInt8("scroll_acceleration", s.scroll_acceleration);
	message.SetInt8("tapgesture_sensibility", s.tapgesture_sensibility);
	message.SetInt16("padblocker_threshold", s.padblocker_threshold);
	message.SetInt32("trackpad_speed", s.trackpad_speed);
	message.SetInt32("trackpad_acceleration", s.trackpad_acceleration);
	message.SetBool("scroll_twofinger_natural_scrolling",
		s.scroll_twofinger_natural_scrolling);
	message.SetInt8("edge_motion", s.edge_motion);
	message.SetBool("finger_click", s.finger_click);
	message.SetBool("software_button_areas", s.software_button_areas);
}


status_t
TouchpadModule::_Write()
{
	build_settings_message(fSettings, fFile);

	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(TOUCHPAD_SETTINGS_FILE);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status == B_OK)
		status = fFile.Flatten(&file);
	return status;
}


void
TouchpadModule::Apply()
{
	BMessage message;
	build_settings_message(fSettings, message);
	for (int32 i = 0; i < fDevices.CountStrings(); i++) {
		const char* name = fDevices.StringAt(i).String();
		// as TouchpadPref::SetSpeed() and SetAcceleration()
		set_mouse_speed(name, fSettings.trackpad_speed);
		set_mouse_acceleration(name, fSettings.trackpad_acceleration);
		BInputDevice* device = find_input_device(name);
		if (device != NULL) {
			BMessage copy(message);
			device->Control(B_SET_TOUCHPAD_SETTINGS, &copy);
			delete device;
		}
	}
	_Write();
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


status_t
TouchpadModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	ReadDevices();
	_Read();
	fOpened = fSettings;
	fLoaded = true;
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


status_t
TouchpadModule::SaveSettings(SettingsContext* context)
{
	// Apply() wrote the file at the change.
	fContext = context;
	return B_OK;
}


status_t
TouchpadModule::RevertSettings(SettingsContext* context)
{
	fContext = context;
	fSettings = fOpened;
	Apply();
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


bool
TouchpadModule::IsModified() const
{
	return !same_settings(fSettings, fOpened);
}


bool
TouchpadModule::CanApplyDefaults() const
{
	return !same_settings(fSettings, kDefaultTouchpadSettings);
}


status_t
TouchpadModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;
	fSettings = kDefaultTouchpadSettings;
	Apply();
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


//! Listed only with a touchpad (#5670): without one Settings leaves the
//! add-on out (SettingsManager, B_NO_INIT). A touchpad plugged in later
//! shows the next time Settings starts.
_EXPORT SettingsModule*
instantiate_settings_module()
{
	BStringList touchpads;
	if (r5_list_pointing_devices(kPointingTouchpad, touchpads) != B_OK
		|| touchpads.IsEmpty()) {
		return NULL;
	}
	return new TouchpadModule();
}


}
