/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Mouse page (#5670, docs/design/mockup-mouse-touchpad.html): the mouse
 * half of Haiku's Input preferences as a Settings page under Devices.
 *
 * - "Mouse:" chooses the mouse when there is more than one (Haiku keeps the
 *   settings per device); the menu follows mice plugged in and out
 *   (watch_input_devices(), as Input's window).
 * - Buttons: a picture of the mouse; a click on a button chooses it, and the
 *   menu under the picture sets what it does (Haiku's button map). Left-
 *   handed swaps the first two buttons. "Buttons:" is Haiku's mouse type.
 * - Moving and clicking: pointer speed, acceleration and double-click speed
 *   with Haiku's formulas (InputMouse.cpp), the scroll speed and natural
 *   scrolling of the wheel (R5, IS_R5_SET_MOUSE_WHEEL), a double-click test
 *   area, and the pointer size (r5_cursor_scale, as Input's slider).
 * - More: window focus folds open to Haiku's focus mode and Accept first
 *   click (app_server, for every mouse).
 *
 * Every value goes to input_server or app_server at once through Haiku's
 * MouseSettings (src/preferences/input, unchanged). Revert puts back every
 * mouse the page touched; Defaults the chosen mouse and the values for all.
 * Per person, not locked.
 */


#include "PointingDevices.h"
#include "SettingsFont.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupView.h>
#include <Input.h>
#include <InterfaceDefs.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <PopUpMenu.h>
#include <Region.h>
#include <Slider.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <Window.h>

#include <math.h>

#include <algorithm>
#include <map>

#include <InputServerTypes.h>

#include "DialogPane.h"
#include "MouseSettings.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Mouse"


static const uint32 kMsgDevice = 'msDv';
static const uint32 kMsgButtonChosen = 'msBc';
static const uint32 kMsgButtonFunction = 'msBf';
static const uint32 kMsgLeftHanded = 'msLh';
static const uint32 kMsgButtonCount = 'msBn';
static const uint32 kMsgPointerSpeed = 'msPs';
static const uint32 kMsgAcceleration = 'msAc';
static const uint32 kMsgScrollSpeed = 'msSs';
static const uint32 kMsgClickSpeed = 'msCs';
static const uint32 kMsgNatural = 'msNs';
static const uint32 kMsgPointerSize = 'msSz';
static const uint32 kMsgMoreSwitch = 'msMo';
static const uint32 kMsgFocusMode = 'msFm';
static const uint32 kMsgFirstClick = 'msFc';

// The pointer sizes of the menu (Q2 of #5670): Input's slider goes 1 to 2.
static const float kPointerSizes[] = { 1.0f, 1.5f, 2.0f };


//! The scroll speed slider goes 0 to 100; the middle is one step (100 %).
static int32
wheel_speed_from_slider(int32 value)
{
	int32 speed = (int32)roundf(kR5WheelSpeedMin
		* powf(2.0f, value * 4.0f / 100.0f));
	if (speed < kR5WheelSpeedMin)
		speed = kR5WheelSpeedMin;
	if (speed > kR5WheelSpeedMax)
		speed = kR5WheelSpeedMax;
	return speed;
}


static int32
slider_from_wheel_speed(int32 speed)
{
	if (speed < kR5WheelSpeedMin)
		speed = kR5WheelSpeedMin;
	return (int32)roundf(log2f(speed / (float)kR5WheelSpeedMin) * 25.0f);
}


//! Haiku's Input: the picture shows 1, 2, 3 as left, middle, right.
static int32
button_from_visual(int32 type, int32 visual)
{
	if (type < 3)
		return visual;
	if (visual == 1)
		return 2;
	if (visual == 2)
		return 1;
	return visual;
}


static int32
mapping_number(uint32 mapping)
{
	// B_MOUSE_BUTTON(n) is 1 << (n - 1)
	for (int32 i = 0; i < B_MAX_MOUSE_BUTTONS; i++) {
		if (mapping == (uint32)B_MOUSE_BUTTON(i + 1))
			return i + 1;
	}
	return 1;
}


static const char*
button_name(int32 type, int32 index)
{
	if (type == 1)
		return B_TRANSLATE("Button");
	switch (index) {
		case 0:
			return B_TRANSLATE("Left button");
		case 1:
			return B_TRANSLATE("Right button");
		case 2:
			return B_TRANSLATE("Middle button");
		case 3:
			return B_TRANSLATE("Button 4");
		case 4:
			return B_TRANSLATE("Button 5");
		default:
			return B_TRANSLATE("Button 6");
	}
}


static const char*
function_name(int32 number)
{
	switch (number) {
		case 1:
			return B_TRANSLATE("Click");
		case 2:
			return B_TRANSLATE("Right-click");
		case 3:
			return B_TRANSLATE("Middle click");
		case 4:
			return B_TRANSLATE("Back");
		case 5:
			return B_TRANSLATE("Forward");
		default:
			return B_TRANSLATE("Button 6");
	}
}


// #pragma mark - MousePicture


/*!	A mouse in the R5 look: a rounded body in the control colours with its
	buttons across the top, the chosen one in the accent colour. With three
	buttons the middle one is the wheel. A click chooses a button and sends
	kMsgButtonChosen with "button" (Haiku's index: 0 left, 1 right, 2 middle).
*/
class MousePicture : public BView {
public:
								MousePicture();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			void				SetType(int32 type);
			void				SetChosen(int32 button);
			void				SetTarget(BMessenger target)
									{ fTarget = target; }

private:
			float				_Unit() const;
			BRect				_Body() const;
			BRect				_ButtonRect(int32 visual) const;

			BMessenger			fTarget;
			int32				fType;
			int32				fChosen;
};


MousePicture::MousePicture()
	:
	BView("mouse picture", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fType(3),
	fChosen(0)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


float
MousePicture::_Unit() const
{
	return be_plain_font->Size() / 12.0f;
}


BSize
MousePicture::MinSize()
{
	float u = _Unit();
	return BSize(roundf(u * 100.0f), roundf(u * 144.0f));
}


BSize
MousePicture::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


BSize
MousePicture::PreferredSize()
{
	return MinSize();
}


BRect
MousePicture::_Body() const
{
	float u = _Unit();
	float width = roundf(u * 96.0f);
	float height = roundf(u * 140.0f);
	BRect bounds = Bounds();
	float left = floorf(bounds.left + (bounds.Width() - width) / 2.0f);
	float top = floorf(bounds.top + (bounds.Height() - height) / 2.0f);
	return BRect(left, top, left + width, top + height);
}


//! The button at a place across the top, left to right.
BRect
MousePicture::_ButtonRect(int32 visual) const
{
	BRect body = _Body();
	float height = roundf(body.Height() * 0.39f);
	float left = body.left;
	float width = body.Width();
	float from;
	float to;
	if (fType == 3) {
		// left and right halves, the wheel in the middle
		const float edges[] = { 0.0f, 0.44f, 0.56f, 1.0f };
		from = edges[visual];
		to = edges[visual + 1];
	} else {
		from = (float)visual / fType;
		to = (float)(visual + 1) / fType;
	}
	BRect rect(floorf(left + width * from), body.top,
		floorf(left + width * to), body.top + height);
	if (fType == 3 && visual == 1) {
		// the wheel: a pill in the gap between the two buttons
		rect.InsetBy(0, roundf(height * 0.18f));
	}
	return rect;
}


void
MousePicture::Draw(BRect updateRect)
{
	(void)updateRect;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);

	BRect body = _Body();
	float radius = roundf(body.Width() / 2.0f);
	rgb_color fill = ui_color(B_CONTROL_BACKGROUND_COLOR);
	rgb_color border = ui_color(B_CONTROL_BORDER_COLOR);
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	rgb_color line = mix_color(fill, border, 160);

	// the body: round at the top, a little less at the bottom
	SetHighColor(fill);
	FillRoundRect(body, radius, radius * 0.9f);
	SetPenSize(1.0f);

	// the chosen button in the accent colour, clipped to the body
	BRect buttonsArea(body.left, body.top, body.right,
		_ButtonRect(0).bottom);
	for (int32 visual = 0; visual < fType; visual++) {
		if (button_from_visual(fType, visual) != fChosen)
			continue;
		BRect rect = _ButtonRect(visual);
		SetHighColor(accent);
		if (fType == 3 && visual == 1) {
			FillRoundRect(rect, rect.Width() / 2, rect.Width() / 2);
		} else {
			// only the part inside the body
			BRegion inside(rect);
			ConstrainClippingRegion(&inside);
			FillRoundRect(body, radius, radius * 0.9f);
			ConstrainClippingRegion(NULL);
		}
	}

	// the lines between the buttons, and the edge of the buttons area
	SetHighColor(line);
	StrokeLine(BPoint(body.left + roundf(radius * 0.12f), buttonsArea.bottom),
		BPoint(body.right - roundf(radius * 0.12f), buttonsArea.bottom));
	if (fType == 3) {
		// both buttons get an edge next to the wheel, the same on each side
		BRect left = _ButtonRect(0);
		BRect right = _ButtonRect(2);
		StrokeLine(BPoint(left.right, left.top + 1),
			BPoint(left.right, left.bottom));
		StrokeLine(BPoint(right.left, right.top + 1),
			BPoint(right.left, right.bottom));
	} else {
		for (int32 visual = 1; visual < fType; visual++) {
			BRect rect = _ButtonRect(visual);
			StrokeLine(BPoint(rect.left, rect.top + 1),
				BPoint(rect.left, rect.bottom));
		}
	}
	if (fType == 3) {
		BRect wheel = _ButtonRect(1);
		if (button_from_visual(fType, 1) != fChosen) {
			SetHighColor(mix_color(fill, border, 90));
			FillRoundRect(wheel, wheel.Width() / 2, wheel.Width() / 2);
		}
		SetHighColor(border);
		StrokeRoundRect(wheel, wheel.Width() / 2, wheel.Width() / 2);
	}

	SetHighColor(border);
	StrokeRoundRect(body, radius, radius * 0.9f);

	if (IsFocus()) {
		SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
		StrokeRect(Bounds());
	}
}


void
MousePicture::MouseDown(BPoint where)
{
	for (int32 visual = 0; visual < fType; visual++) {
		if (!_ButtonRect(visual).Contains(where))
			continue;
		int32 button = button_from_visual(fType, visual);
		SetChosen(button);
		BMessage message(kMsgButtonChosen);
		message.AddInt32("button", button);
		fTarget.SendMessage(&message);
		return;
	}
}


void
MousePicture::SetType(int32 type)
{
	if (type < 1)
		type = 1;
	if (type > B_MAX_MOUSE_BUTTONS)
		type = B_MAX_MOUSE_BUTTONS;
	fType = type;
	if (fChosen >= fType)
		fChosen = 0;
	Invalidate();
}


void
MousePicture::SetChosen(int32 button)
{
	if (button < 0 || button >= fType)
		button = 0;
	fChosen = button;
	Invalidate();
}


// #pragma mark - DoubleClickArea


/*!	"Double-click here to test": a dashed box that turns to the accent
	colour at a double click and back at the next one.
*/
class DoubleClickArea : public BView {
public:
								DoubleClickArea();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();

private:
			bool				fLit;
};


DoubleClickArea::DoubleClickArea()
	:
	BView("double-click test", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fLit(false)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


BSize
DoubleClickArea::MinSize()
{
	font_height height;
	GetFontHeight(&height);
	float line = ceilf(height.ascent + height.descent);
	float u = be_plain_font->Size() / 12.0f;
	return BSize(StringWidth(B_TRANSLATE("Double-click here to test"))
		+ line * 2.0f, std::max(roundf(u * 36.0f), line + 4.0f));
}


BSize
DoubleClickArea::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


void
DoubleClickArea::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	if (fLit) {
		SetHighColor(mix_color(panel, ui_color(B_CONTROL_HIGHLIGHT_COLOR),
			96));
		FillRect(bounds);
	}

	// a dashed edge
	SetHighColor(mix_color(panel, text, 120));
	pattern dashes = { { 0xf0, 0xf0, 0xf0, 0xf0, 0x0f, 0x0f, 0x0f, 0x0f } };
	StrokeRect(bounds, dashes);

	const char* label = fLit ? B_TRANSLATE("It works. Double-click again")
		: B_TRANSLATE("Double-click here to test");
	font_height height;
	GetFontHeight(&height);
	SetHighColor(mix_color(panel, text, 190));
	SetLowColor(fLit ? mix_color(panel,
		ui_color(B_CONTROL_HIGHLIGHT_COLOR), 96) : panel);
	float width = StringWidth(label);
	DrawString(label, BPoint(floorf((bounds.Width() - width) / 2.0f),
		floorf((bounds.Height() + height.ascent - height.descent) / 2.0f)));
}


void
DoubleClickArea::MouseDown(BPoint where)
{
	(void)where;
	BMessage* current = Window() != NULL ? Window()->CurrentMessage() : NULL;
	int32 clicks = current != NULL ? current->GetInt32("clicks", 1) : 1;
	if (clicks == 2) {
		fLit = !fLit;
		Invalidate();
	}
}


// #pragma mark - MouseView


class MouseModule;


class MouseView : public BGroupView {
public:
								MouseView(MouseModule* module);
	virtual						~MouseView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				Refresh();
			void				FillDevices();

private:
			void				_UpdateButtonControls();
			MouseSettings*		_Settings() const;

			MouseModule*		fModule;

			BPopUpMenu*			fDeviceMenu;
			BMenuField*			fDeviceField;

			MousePicture*		fPicture;
			BPopUpMenu*			fFunctionMenu;
			BMenuField*			fFunctionField;
			BCheckBox*			fLeftHanded;
			BPopUpMenu*			fCountMenu;
			BMenuField*			fCountField;

			BSlider*			fPointerSpeed;
			BSlider*			fAcceleration;
			BSlider*			fScrollSpeed;
			BSlider*			fClickSpeed;
			BCheckBox*			fNatural;
			BPopUpMenu*			fSizeMenu;
			BMenuField*			fSizeField;

			PaneSwitch*			fMoreSwitch;
			BGroupView*			fMoreGroup;
			BPopUpMenu*			fFocusMenu;
			BMenuField*			fFocusField;
			BCheckBox*			fFirstClick;

			BStringView*		fNoMouse;
			BGroupView*			fContent;

			int32				fChosenButton;
			bool				fWatching;
};


// #pragma mark - MouseModule


class MouseModule : public SettingsModule,
	public SettingsRemadePage {
public:
								MouseModule();
	virtual						~MouseModule();

	virtual	const char*			Identifier() const { return "mouse"; }
	virtual	const char*			Name() const { return B_TRANSLATE("Mouse"); }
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

			void				ClearView(MouseView* view);
			void				Changed();

			// The mice and the chosen one.
			const BStringList&	Devices() const { return fDevices; }
			void				ReadDevices();
			const char*			Chosen() const;
			void				Choose(const char* name);
			MouseSettings*		Settings();

			// The wheel of the chosen mouse.
			int32				WheelSpeed() const;
			bool				WheelReverse() const;
			void				SetWheel(int32 speed, bool reverse);

			// The pointer size, for every mouse.
			float				PointerScale() const { return fScale; }
			void				SetPointerScale(float scale);

private:
	struct Wheel {
		int32	speed;
		bool	reverse;
		int32	openedSpeed;
		bool	openedReverse;
	};

			Wheel*				_Wheel(const char* name);
			void				_DeleteAll();

			MouseView*			fView;
			SettingsContext*	fContext;
			BStringList			fDevices;
			BString				fChosen;
			std::map<BString, MouseSettings*> fSettings;
			std::map<BString, Wheel> fWheels;
			float				fScale;
			float				fOpenedScale;
			bool				fLoaded;
};


// #pragma mark - MouseView


MouseView::MouseView(MouseModule* module)
	:
	BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fChosenButton(0),
	fWatching(false)
{
	float u = be_plain_font->Size() / 12.0f;

	fDeviceMenu = new BPopUpMenu("mice");
	fDeviceField = new BMenuField("mouse field", B_TRANSLATE("Mouse:"),
		fDeviceMenu);

	// Buttons
	BStringView* buttonsHint = new BStringView("buttons hint",
		B_TRANSLATE("Click a button to choose what it does"));
	buttonsHint->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 160));
	fPicture = new MousePicture();

	fFunctionMenu = new BPopUpMenu("function");
	for (int32 i = 1; i <= B_MAX_MOUSE_BUTTONS; i++) {
		BMessage* message = new BMessage(kMsgButtonFunction);
		message->AddInt32("function", i);
		fFunctionMenu->AddItem(new BMenuItem(function_name(i), message));
	}
	fFunctionField = new BMenuField("function field",
		button_name(3, 0), fFunctionMenu);

	fLeftHanded = new BCheckBox("left handed",
		B_TRANSLATE("Left-handed (swap left and right)"),
		new BMessage(kMsgLeftHanded));

	fCountMenu = new BPopUpMenu("count");
	for (int32 i = 1; i <= B_MAX_MOUSE_BUTTONS; i++) {
		BString label;
		label << i;
		BMessage* message = new BMessage(kMsgButtonCount);
		message->AddInt32("count", i);
		fCountMenu->AddItem(new BMenuItem(label.String(), message));
	}
	fCountField = new BMenuField("count field", B_TRANSLATE("Buttons:"),
		fCountMenu);

	BBox* buttonsBox = new BBox("buttons box");
	buttonsBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Buttons")));
	BGroupView* buttonsGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(buttonsGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(buttonsHint)
		.Add(fPicture)
		.AddGroup(B_HORIZONTAL)
			.Add(fFunctionField)
			.AddGlue()
			.End()
		.Add(fLeftHanded)
		.AddGroup(B_HORIZONTAL)
			.Add(fCountField)
			.AddGlue()
			.End()
		.AddGlue();
	buttonsBox->AddChild(buttonsGroup);

	// Moving and clicking: one row per slider, its name, then the words at
	// both ends on the same line as the bar ("Slow [---o---] Fast"), so the
	// page fits the window without a scrollbar at font 12.
	fPointerSpeed = new BSlider("pointer speed", NULL,
		new BMessage(kMsgPointerSpeed), 0, 1000, B_HORIZONTAL);
	fAcceleration = new BSlider("acceleration", NULL,
		new BMessage(kMsgAcceleration), 0, 1000, B_HORIZONTAL);
	fScrollSpeed = new BSlider("scroll speed", NULL,
		new BMessage(kMsgScrollSpeed), 0, 100, B_HORIZONTAL);
	fClickSpeed = new BSlider("double-click speed", NULL,
		new BMessage(kMsgClickSpeed), 0, 1000, B_HORIZONTAL);
	BSlider* sliders[] = { fPointerSpeed, fAcceleration, fScrollSpeed,
		fClickSpeed };
	const char* sliderNames[] = { B_TRANSLATE("Pointer speed"),
		B_TRANSLATE("Acceleration"), B_TRANSLATE("Scroll speed"),
		B_TRANSLATE("Double-click speed") };
	const char* lowWords[] = { B_TRANSLATE("Slow"), B_TRANSLATE("Off"),
		B_TRANSLATE("Slow"), B_TRANSLATE("Slow") };
	const char* highWords[] = { B_TRANSLATE("Fast"), B_TRANSLATE("High"),
		B_TRANSLATE("Fast"), B_TRANSLATE("Fast") };
	BGridView* sliderGrid = new BGridView(B_USE_DEFAULT_SPACING,
		B_USE_SMALL_SPACING);
	for (size_t i = 0; i < B_COUNT_OF(sliders); i++) {
		sliders[i]->SetModificationMessage(
			new BMessage(sliders[i]->Message()->what));
		sliders[i]->SetExplicitMinSize(BSize(roundf(u * 120.0f),
			B_SIZE_UNSET));
		BStringView* low = new BStringView(NULL, lowWords[i]);
		low->SetAlignment(B_ALIGN_RIGHT);
		BLayoutBuilder::Grid<>(sliderGrid)
			.Add(new BStringView(NULL, sliderNames[i]), 0, i)
			.Add(low, 1, i)
			.Add(sliders[i], 2, i)
			.Add(new BStringView(NULL, highWords[i]), 3, i);
	}
	sliderGrid->GridLayout()->SetColumnWeight(2, 1.0f);

	DoubleClickArea* testArea = new DoubleClickArea();

	fNatural = new BCheckBox("natural",
		B_TRANSLATE("Natural scrolling (content follows your fingers)"),
		new BMessage(kMsgNatural));

	fSizeMenu = new BPopUpMenu("pointer size");
	const char* sizeLabels[] = { B_TRANSLATE("Normal"), B_TRANSLATE("Large"),
		B_TRANSLATE("Extra large") };
	for (size_t i = 0; i < B_COUNT_OF(kPointerSizes); i++) {
		BMessage* message = new BMessage(kMsgPointerSize);
		message->AddFloat("scale", kPointerSizes[i]);
		fSizeMenu->AddItem(new BMenuItem(sizeLabels[i], message));
	}
	fSizeField = new BMenuField("pointer size field",
		B_TRANSLATE("Pointer size:"), fSizeMenu);

	// More: window focus (Haiku's focus mode and Accept first click), folded
	// with Haiku's disclosure triangle (Tracker's PaneSwitch).
	fMoreSwitch = new PaneSwitch("more switch");
	fMoreSwitch->SetLabels(B_TRANSLATE("Window focus"),
		B_TRANSLATE("Window focus"));
	fMoreSwitch->SetMessage(new BMessage(kMsgMoreSwitch));

	fFocusMenu = new BPopUpMenu("focus");
	const char* focusLabels[] = { B_TRANSLATE("Click to focus and raise"),
		B_TRANSLATE("Click to focus"), B_TRANSLATE("Focus follows mouse") };
	const mode_mouse focusModes[] = { B_NORMAL_MOUSE, B_CLICK_TO_FOCUS_MOUSE,
		B_FOCUS_FOLLOWS_MOUSE };
	for (size_t i = 0; i < B_COUNT_OF(focusModes); i++) {
		BMessage* message = new BMessage(kMsgFocusMode);
		message->AddInt32("mode", focusModes[i]);
		fFocusMenu->AddItem(new BMenuItem(focusLabels[i], message));
	}
	fFocusField = new BMenuField("focus field", B_TRANSLATE("Focus mode:"),
		fFocusMenu);
	fFirstClick = new BCheckBox("first click",
		B_TRANSLATE("Click an inactive window to use it"), new BMessage(kMsgFirstClick));

	fMoreGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(fMoreGroup)
		.SetInsets(roundf(u * 20.0f), 0, 0, 0)
		.AddGroup(B_HORIZONTAL)
			.Add(fFocusField)
			.AddGlue()
			.End()
		.Add(fFirstClick);
	fMoreGroup->Hide();

	BBox* movingBox = new BBox("moving box");
	movingBox->SetLabel(r5_settings_box_title(
		B_TRANSLATE("Moving and clicking")));
	BGroupView* movingGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(movingGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(sliderGrid)
		.Add(testArea);
	movingBox->AddChild(movingGroup);

	// Scrolling and pointer: in the right column under Moving and clicking,
	// so the page fits the window without a scrollbar at font 12.
	BBox* pointerBox = new BBox("pointer box");
	pointerBox->SetLabel(r5_settings_box_title(
		B_TRANSLATE("Scrolling and pointer")));
	BGroupView* pointerGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(pointerGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fNatural)
		.AddGroup(B_HORIZONTAL)
			.Add(fSizeField)
			.AddGlue()
			.End()
		.Add(fMoreSwitch)
		.Add(fMoreGroup);
	pointerBox->AddChild(pointerGroup);

	// The left column is as wide as its labels need, never cut off.
	BGroupView* leftColumn = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(leftColumn)
		.Add(buttonsBox)
		.AddGlue();

	BGroupView* rightColumn = new BGroupView(B_VERTICAL,
		B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(rightColumn)
		.Add(movingBox)
		.Add(pointerBox)
		.AddGlue();

	fNoMouse = new BStringView("no mouse", B_TRANSLATE("No mouse found."));

	fContent = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(fContent)
		.Add(leftColumn, 0)
		.Add(rightColumn, 1);

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_HORIZONTAL)
			.Add(fDeviceField)
			.AddGlue()
			.End()
		.Add(fNoMouse)
		.Add(fContent)
		.AddGlue();

	FillDevices();
	Refresh();
}


MouseView::~MouseView()
{
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
MouseView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fDeviceMenu->SetTargetForItems(this);
	fPicture->SetTarget(BMessenger(this));
	fFunctionMenu->SetTargetForItems(this);
	fLeftHanded->SetTarget(this);
	fCountMenu->SetTargetForItems(this);
	fPointerSpeed->SetTarget(this);
	fAcceleration->SetTarget(this);
	fScrollSpeed->SetTarget(this);
	fClickSpeed->SetTarget(this);
	fNatural->SetTarget(this);
	fSizeMenu->SetTargetForItems(this);
	fMoreSwitch->SetTarget(this);
	fFocusMenu->SetTargetForItems(this);
	fFirstClick->SetTarget(this);
	// Mice plugged in and out, as Haiku's Input window.
	fWatching = watch_input_devices(BMessenger(this), true) == B_OK;
}


void
MouseView::DetachedFromWindow()
{
	if (fWatching)
		watch_input_devices(BMessenger(this), false);
	fWatching = false;
	BGroupView::DetachedFromWindow();
}


MouseSettings*
MouseView::_Settings() const
{
	return fModule != NULL ? fModule->Settings() : NULL;
}


void
MouseView::FillDevices()
{
	while (BMenuItem* item = fDeviceMenu->RemoveItem((int32)0))
		delete item;
	if (fModule == NULL)
		return;

	const BStringList& devices = fModule->Devices();
	for (int32 i = 0; i < devices.CountStrings(); i++) {
		BMessage* message = new BMessage(kMsgDevice);
		message->AddString("name", devices.StringAt(i));
		BMenuItem* item = new BMenuItem(devices.StringAt(i).String(),
			message);
		item->SetMarked(devices.StringAt(i) == fModule->Chosen());
		fDeviceMenu->AddItem(item);
	}
	if (Window() != NULL)
		fDeviceMenu->SetTargetForItems(this);

	// With one mouse there is nothing to choose.
	bool several = devices.CountStrings() > 1;
	if (several && fDeviceField->IsHidden(fDeviceField))
		fDeviceField->Show();
	else if (!several && !fDeviceField->IsHidden(fDeviceField))
		fDeviceField->Hide();

	bool none = devices.CountStrings() == 0;
	if (none && !fContent->IsHidden(fContent))
		fContent->Hide();
	else if (!none && fContent->IsHidden(fContent))
		fContent->Show();
	if (none && fNoMouse->IsHidden(fNoMouse))
		fNoMouse->Show();
	else if (!none && !fNoMouse->IsHidden(fNoMouse))
		fNoMouse->Hide();
}


void
MouseView::Refresh()
{
	MouseSettings* settings = _Settings();
	if (settings == NULL || fModule == NULL)
		return;

	fPicture->SetType(settings->MouseType());
	if (fChosenButton >= settings->MouseType())
		fChosenButton = 0;
	fPicture->SetChosen(fChosenButton);
	_UpdateButtonControls();

	// Haiku's formulas (Input's SettingsView::UpdateFromSettings()), rounded:
	// the value written below is cut to an integer, so the cut back here
	// would land one step lower than the slider stood.
	fPointerSpeed->SetValue((int32)round((log(settings->MouseSpeed() / 8192.0)
		/ log(2)) * 1000 / 6));
	fAcceleration->SetValue((int32)round(sqrt(settings->AccelerationFactor()
		/ 16384.0) * 1000 / 4));
	fClickSpeed->SetValue((int32)((1000000LL - settings->ClickSpeed())
		/ 1000));
	fScrollSpeed->SetValue(slider_from_wheel_speed(fModule->WheelSpeed()));
	fNatural->SetValue(fModule->WheelReverse()
		? B_CONTROL_ON : B_CONTROL_OFF);

	// the nearest size of the menu
	float scale = fModule->PointerScale();
	int32 nearest = 0;
	for (size_t i = 1; i < B_COUNT_OF(kPointerSizes); i++) {
		if (fabsf(kPointerSizes[i] - scale)
				< fabsf(kPointerSizes[nearest] - scale)) {
			nearest = i;
		}
	}
	if (BMenuItem* item = fSizeMenu->ItemAt(nearest))
		item->SetMarked(true);

	for (int32 i = 0; i < fFocusMenu->CountItems(); i++) {
		BMenuItem* item = fFocusMenu->ItemAt(i);
		item->SetMarked(item->Message()->GetInt32("mode", -1)
			== settings->MouseMode());
	}
	fFirstClick->SetValue(settings->AcceptFirstClick()
		? B_CONTROL_ON : B_CONTROL_OFF);
	fFirstClick->SetEnabled(settings->MouseMode() != B_FOCUS_FOLLOWS_MOUSE);
}


void
MouseView::_UpdateButtonControls()
{
	MouseSettings* settings = _Settings();
	if (settings == NULL)
		return;

	int32 type = settings->MouseType();
	fFunctionField->SetLabel(button_name(type, fChosenButton));
	int32 number = mapping_number(settings->Mapping(fChosenButton));
	for (int32 i = 0; i < fFunctionMenu->CountItems(); i++) {
		BMenuItem* item = fFunctionMenu->ItemAt(i);
		item->SetMarked(item->Message()->GetInt32("function", 0) == number);
	}

	fLeftHanded->SetEnabled(type >= 2);
	fLeftHanded->SetValue(settings->Mapping(0) == B_SECONDARY_MOUSE_BUTTON
		&& settings->Mapping(1) == B_PRIMARY_MOUSE_BUTTON
			? B_CONTROL_ON : B_CONTROL_OFF);

	if (BMenuItem* item = fCountMenu->ItemAt(type - 1))
		item->SetMarked(true);
}


void
MouseView::MessageReceived(BMessage* message)
{
	MouseSettings* settings = _Settings();

	switch (message->what) {
		case B_INPUT_DEVICES_CHANGED:
			if (fModule != NULL) {
				fModule->ReadDevices();
				FillDevices();
				Refresh();
			}
			break;

		case kMsgDevice:
		{
			const char* name;
			if (fModule != NULL && message->FindString("name", &name) == B_OK) {
				fModule->Choose(name);
				fChosenButton = 0;
				Refresh();
			}
			break;
		}

		case kMsgButtonChosen:
			fChosenButton = message->GetInt32("button", 0);
			_UpdateButtonControls();
			break;

		case kMsgButtonFunction:
			if (settings != NULL) {
				int32 function = message->GetInt32("function", 1);
				settings->SetMapping(fChosenButton, B_MOUSE_BUTTON(function));
				_UpdateButtonControls();
				fModule->Changed();
			}
			break;

		case kMsgLeftHanded:
			if (settings != NULL) {
				bool left = fLeftHanded->Value() == B_CONTROL_ON;
				uint32 first = settings->Mapping(0);
				uint32 second = settings->Mapping(1);
				bool swapped = first == B_SECONDARY_MOUSE_BUTTON
					&& second == B_PRIMARY_MOUSE_BUTTON;
				if (left != swapped) {
					if (left) {
						settings->SetMapping(0, B_SECONDARY_MOUSE_BUTTON);
						settings->SetMapping(1, B_PRIMARY_MOUSE_BUTTON);
					} else {
						settings->SetMapping(0, B_PRIMARY_MOUSE_BUTTON);
						settings->SetMapping(1, B_SECONDARY_MOUSE_BUTTON);
					}
				}
				_UpdateButtonControls();
				fModule->Changed();
			}
			break;

		case kMsgButtonCount:
			if (settings != NULL) {
				settings->SetMouseType(message->GetInt32("count", 3));
				fPicture->SetType(settings->MouseType());
				if (fChosenButton >= settings->MouseType())
					fChosenButton = 0;
				fPicture->SetChosen(fChosenButton);
				_UpdateButtonControls();
				fModule->Changed();
			}
			break;

		case kMsgPointerSpeed:
			if (settings != NULL) {
				// slow = 8192, fast = 524287 (Input's InputMouse.cpp)
				// Multiplied before the cast: Input's (int32)pow(...) * 8192
				// kept only whole powers, in steps of 8192.
				settings->SetMouseSpeed((int32)(pow(2,
					fPointerSpeed->Value() * 6.0 / 1000) * 8192));
				fModule->Changed();
			}
			break;

		case kMsgAcceleration:
			if (settings != NULL) {
				// slow = 0, fast = 262144 (Input's InputMouse.cpp)
				settings->SetAccelerationFactor((int32)(pow(
					fAcceleration->Value() * 4.0 / 1000, 2) * 16384));
				fModule->Changed();
			}
			break;

		case kMsgClickSpeed:
			if (settings != NULL) {
				// slow = 1000000, fast = 0 (Input's InputMouse.cpp)
				settings->SetClickSpeed(1000000LL
					- fClickSpeed->Value() * 1000);
				fModule->Changed();
			}
			break;

		case kMsgScrollSpeed:
		case kMsgNatural:
			if (fModule != NULL) {
				fModule->SetWheel(
					wheel_speed_from_slider(fScrollSpeed->Value()),
					fNatural->Value() == B_CONTROL_ON);
				fModule->Changed();
			}
			break;

		case kMsgPointerSize:
			if (fModule != NULL) {
				fModule->SetPointerScale(message->GetFloat("scale", 1.0f));
				fModule->Changed();
			}
			break;

		case kMsgMoreSwitch:
			if (fMoreSwitch->Value() == B_CONTROL_ON) {
				if (fMoreGroup->IsHidden(fMoreGroup))
					fMoreGroup->Show();
			} else if (!fMoreGroup->IsHidden(fMoreGroup))
				fMoreGroup->Hide();
			break;

		case kMsgFocusMode:
			if (settings != NULL) {
				mode_mouse mode
					= (mode_mouse)message->GetInt32("mode", B_NORMAL_MOUSE);
				settings->SetMouseMode(mode);
				fFirstClick->SetEnabled(mode != B_FOCUS_FOLLOWS_MOUSE);
				fModule->Changed();
			}
			break;

		case kMsgFirstClick:
			if (settings != NULL) {
				settings->SetAcceptFirstClick(
					fFirstClick->Value() == B_CONTROL_ON);
				fModule->Changed();
			}
			break;

		default:
			BGroupView::MessageReceived(message);
	}
}


// #pragma mark - MouseModule


MouseModule::MouseModule()
	:
	fView(NULL),
	fContext(NULL),
	fScale(1.0f),
	fOpenedScale(1.0f),
	fLoaded(false)
{
}


MouseModule::~MouseModule()
{
	_DeleteAll();
}


void
MouseModule::_DeleteAll()
{
	std::map<BString, MouseSettings*>::iterator it;
	for (it = fSettings.begin(); it != fSettings.end(); ++it)
		delete it->second;
	fSettings.clear();
	fWheels.clear();
}


const char*
MouseModule::Description() const
{
	return B_TRANSLATE_COMMENT("Pointer speed, clicks and scrolling",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
}


const char*
MouseModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"mouse pointer cursor speed acceleration scroll wheel double-click "
		"buttons left-handed focus",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
MouseModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (!fLoaded)
		LoadSettings(context);
	fView = new MouseView(this);
	return fView;
}


void
MouseModule::ClearView(MouseView* view)
{
	if (fView == view)
		fView = NULL;
}


void
MouseModule::Changed()
{
	// Every value is already with input_server or app_server.
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


void
MouseModule::ReadDevices()
{
	r5_list_pointing_devices(kPointingMouse, fDevices);
	if (fChosen.IsEmpty() || !fDevices.HasString(fChosen)) {
		fChosen = fDevices.CountStrings() > 0 ? fDevices.StringAt(0)
			: BString();
	}
}


const char*
MouseModule::Chosen() const
{
	return fChosen.String();
}


void
MouseModule::Choose(const char* name)
{
	if (name != NULL && fDevices.HasString(name))
		fChosen = name;
}


/*!	Haiku's MouseSettings of the chosen mouse. It reads the values the
	first time, and keeps them as the ones to revert to.
*/
MouseSettings*
MouseModule::Settings()
{
	if (fChosen.IsEmpty())
		return NULL;
	std::map<BString, MouseSettings*>::iterator it = fSettings.find(fChosen);
	if (it != fSettings.end())
		return it->second;
	MouseSettings* settings = new(std::nothrow) MouseSettings(fChosen);
	if (settings != NULL)
		fSettings[fChosen] = settings;
	return settings;
}


MouseModule::Wheel*
MouseModule::_Wheel(const char* name)
{
	if (name == NULL || name[0] == '\0')
		return NULL;
	std::map<BString, Wheel>::iterator it = fWheels.find(name);
	if (it == fWheels.end()) {
		Wheel wheel;
		r5_get_mouse_wheel(name, wheel.speed, wheel.reverse);
		wheel.openedSpeed = wheel.speed;
		wheel.openedReverse = wheel.reverse;
		it = fWheels.insert(std::make_pair(BString(name), wheel)).first;
	}
	Wheel* found = &it->second;
	return found;
}


int32
MouseModule::WheelSpeed() const
{
	Wheel* wheel = const_cast<MouseModule*>(this)->_Wheel(fChosen);
	return wheel != NULL ? wheel->speed : kR5DefaultWheelSpeed;
}


bool
MouseModule::WheelReverse() const
{
	Wheel* wheel = const_cast<MouseModule*>(this)->_Wheel(fChosen);
	return wheel != NULL ? wheel->reverse : kR5DefaultWheelReverse;
}


void
MouseModule::SetWheel(int32 speed, bool reverse)
{
	Wheel* wheel = _Wheel(fChosen);
	if (wheel == NULL)
		return;
	if (wheel->speed == speed && wheel->reverse == reverse)
		return;
	if (r5_set_mouse_wheel(fChosen, speed, reverse) == B_OK) {
		wheel->speed = speed;
		wheel->reverse = reverse;
	}
}


void
MouseModule::SetPointerScale(float scale)
{
	if (scale == fScale)
		return;
	if (r5_write_pointer_scale(scale) == B_OK)
		fScale = scale;
}


status_t
MouseModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	_DeleteAll();
	ReadDevices();
	fScale = r5_read_pointer_scale();
	fOpenedScale = fScale;
	fLoaded = true;
	if (fView != NULL) {
		fView->FillDevices();
		fView->Refresh();
	}
	return B_OK;
}


status_t
MouseModule::SaveSettings(SettingsContext* context)
{
	// input_server saves the mouse values itself; the pointer size is
	// written when it changes.
	fContext = context;
	return B_OK;
}


status_t
MouseModule::RevertSettings(SettingsContext* context)
{
	fContext = context;
	std::map<BString, MouseSettings*>::iterator it;
	for (it = fSettings.begin(); it != fSettings.end(); ++it) {
		if (it->second->IsRevertable())
			it->second->Revert();
	}
	std::map<BString, Wheel>::iterator wheel;
	for (wheel = fWheels.begin(); wheel != fWheels.end(); ++wheel) {
		Wheel& value = wheel->second;
		if (value.speed != value.openedSpeed
			|| value.reverse != value.openedReverse) {
			if (r5_set_mouse_wheel(wheel->first, value.openedSpeed,
					value.openedReverse) == B_OK) {
				value.speed = value.openedSpeed;
				value.reverse = value.openedReverse;
			}
		}
	}
	SetPointerScale(fOpenedScale);
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


bool
MouseModule::IsModified() const
{
	std::map<BString, MouseSettings*>::const_iterator it;
	for (it = fSettings.begin(); it != fSettings.end(); ++it) {
		if (it->second->IsRevertable())
			return true;
	}
	std::map<BString, Wheel>::const_iterator wheel;
	for (wheel = fWheels.begin(); wheel != fWheels.end(); ++wheel) {
		if (wheel->second.speed != wheel->second.openedSpeed
			|| wheel->second.reverse != wheel->second.openedReverse) {
			return true;
		}
	}
	return fScale != fOpenedScale;
}


bool
MouseModule::CanApplyDefaults() const
{
	MouseSettings* settings = const_cast<MouseModule*>(this)->Settings();
	return (settings != NULL && settings->IsDefaultable())
		|| WheelSpeed() != kR5DefaultWheelSpeed
		|| WheelReverse() != kR5DefaultWheelReverse
		|| fScale != 1.0f;
}


status_t
MouseModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;
	// Haiku's Defaults(): the chosen mouse, and the focus values that are
	// the same for every mouse.
	MouseSettings* settings = Settings();
	if (settings != NULL)
		settings->Defaults();
	SetWheel(kR5DefaultWheelSpeed, kR5DefaultWheelReverse);
	SetPointerScale(1.0f);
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
	return new MouseModule();
}


}
