/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Touch screen page (#5671, docs/design/TOUCH.md, section 9, and
 * docs/design/touch-mockup/settings.html), under Devices. Listed only when a
 * touch screen or the pen of a display is present, as the Touchpad page.
 *
 * - Fingers: whether the touch screen is used, the screen it belongs to, how
 *   long is press and hold, and the circle where it is touched.
 * - Pen: whether fingers are ignored while it is near, and what its button
 *   does. Only with a pen.
 * - Try it: names what a finger did there.
 *
 * The values are in the person's ~/config/settings/Touchscreen_settings
 * (touchscreen_settings.h) and go to input_server at once. A touch screen that
 * is part of the computer always belongs to the built-in screen. For any other
 * one R5 finds the screen, or the person chooses it by its monitor key, the
 * one the Display page uses. Per person, not locked.
 */


#include "DisplayScreens.h"
#include "PointingDevices.h"
#include "SettingsFont.h"
#include "SettingsModule.h"

#include <Alert.h>
#include <Box.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <File.h>
#include <FindDirectory.h>
#include <GridView.h>
#include <GroupView.h>
#include <Input.h>
#include <InterfaceDefs.h>
#include <Invoker.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Slider.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <math.h>
#include <string.h>

#include <vector>

#include <InputServerTypes.h>
#include <R5TouchEvents.h>
#include <Themes.h>
#include <input_globals.h>
#include <touchscreen_settings.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Touch screen"


static const uint32 kMsgUse = 'tsUs';
static const uint32 kMsgDevice = 'tsDv';
static const uint32 kMsgScreen = 'tsSc';
static const uint32 kMsgHoldTime = 'tsHt';
static const uint32 kMsgCircle = 'tsCi';
static const uint32 kMsgPenNear = 'tsPn';
static const uint32 kMsgPenButton = 'tsPb';
static const uint32 kMsgKeepOff = 'tsKo';
static const uint32 kMsgKeepOffTimeout = 'tsKt';

// As long as the Display page waits for an answer.
static const bigtime_t kKeepOffTimeout = 12000000;


static bool
same_settings(const r5_touchscreen_settings& a,
	const r5_touchscreen_settings& b)
{
	BMessage first;
	BMessage second;
	r5_write_touchscreen_settings(a, first);
	r5_write_touchscreen_settings(b, second);
	return first.HasSameData(second);
}


static void
show_view(BView* view, bool show)
{
	if (show && view->IsHidden(view))
		view->Show();
	else if (!show && !view->IsHidden(view))
		view->Hide();
}


static rgb_color
quiet_color()
{
	return mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 160);
}


// #pragma mark - TryView


/*!	"Try it": a dashed field that says what a finger or the pen did there. It
	asks for the messages every program gets, so it shows what a program sees.
*/
class TryView : public BGroupView {
public:
								TryView();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MessageReceived(BMessage* message);

			void				UpdateColors();

private:
			void				_Say(const char* what);

private:
			BStringView*		fWhat;
			BTextView*			fHint;
};


/*!	The two texts are views of their own; what is done on them is done on the
	field.
*/
class ToParentFilter : public BMessageFilter {
public:
	ToParentFilter()
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE)
	{
	}

	virtual filter_result Filter(BMessage* message, BHandler** _target)
	{
		BView* view = dynamic_cast<BView*>(*_target);
		if (view == NULL || view->Parent() == NULL)
			return B_DISPATCH_MESSAGE;
		switch (message->what) {
			case B_MOUSE_DOWN:
			case B_MOUSE_MOVED:
			case B_MOUSE_UP:
			case B_MOUSE_WHEEL_CHANGED:
				*_target = view->Parent();
				break;
		}
		return B_DISPATCH_MESSAGE;
	}
};


TryView::TryView()
	:
	BGroupView("try", B_VERTICAL, B_USE_SMALL_SPACING)
{
	SetFlags(Flags() | B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE);
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	float u = be_plain_font->Size() / 12.0f;
	fWhat = new BStringView("what", "");
	BFont large(be_bold_font);
	large.SetSize(roundf(be_plain_font->Size() * 1.6f));
	fWhat->SetFont(&large);
	fWhat->SetAlignment(B_ALIGN_CENTER);
	fWhat->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fWhat->AddFilter(new ToParentFilter());

	fHint = new BTextView("hint");
	fHint->MakeEditable(false);
	fHint->MakeSelectable(false);
	fHint->SetStylable(false);
	fHint->SetInsets(0, 0, 0, 0);
	fHint->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fHint->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fHint->SetAlignment(B_ALIGN_CENTER);
	fHint->SetText(B_TRANSLATE("Tap, press and hold, scroll or pinch here"));
	fHint->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fHint->AddFilter(new ToParentFilter());

	SetExplicitMinSize(BSize(roundf(u * 200.0f), roundf(u * 120.0f)));
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGlue()
		.Add(fWhat)
		.Add(fHint)
		.AddGlue();

	SetEventMask(B_PINCH_EVENTS);
	UpdateColors();
}


void
TryView::UpdateColors()
{
	rgb_color quiet = quiet_color();
	fHint->SetFontAndColor(be_plain_font, B_FONT_ALL, &quiet);
	Invalidate();
}


void
TryView::Draw(BRect updateRect)
{
	(void)updateRect;
	SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 120));
	pattern dashes = { { 0xf0, 0xf0, 0xf0, 0xf0, 0x0f, 0x0f, 0x0f, 0x0f } };
	float radius = BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CARD);
	if (radius > 0)
		StrokeRoundRect(Bounds(), radius, radius, dashes);
	else
		StrokeRect(Bounds(), dashes);
}


void
TryView::_Say(const char* what)
{
	if (strcmp(fWhat->Text(), what) != 0)
		fWhat->SetText(what);
}


void
TryView::MouseDown(BPoint where)
{
	(void)where;
	BMessage* message = Window() != NULL ? Window()->CurrentMessage() : NULL;
	if (message == NULL)
		return;

	bool secondary = message->GetInt32("buttons", 0)
		!= B_PRIMARY_MOUSE_BUTTON;
	if (message->HasInt32(R5_TOUCH_FIELD)) {
		if (secondary)
			_Say(B_TRANSLATE("Press and hold"));
		else if (message->GetInt32("clicks", 1) > 1)
			_Say(B_TRANSLATE("Double tap"));
		else
			_Say(B_TRANSLATE("Tap"));
	} else if (message->GetBool(R5_DIGITIZER_FIELD, false)) {
		_Say(secondary ? B_TRANSLATE("Button on the pen")
			: B_TRANSLATE("Pen"));
	}
}


void
TryView::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	(void)where;
	(void)transit;
	(void)dragMessage;
	BMessage* message = Window() != NULL ? Window()->CurrentMessage() : NULL;
	if (message != NULL && message->HasInt32(R5_TOUCH_FIELD)
		&& message->GetInt32("buttons", 0) != 0) {
		_Say(B_TRANSLATE_COMMENT("Drag",
			"What a finger did: it was held down and then moved"));
	}
}


void
TryView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_MOUSE_WHEEL_CHANGED:
			if (!message->HasInt32(R5_TOUCH_FIELD)) {
				// the mouse scrolls the page, if it is longer than the window
				BGroupView::MessageReceived(message);
				return;
			}
			_Say(B_TRANSLATE_COMMENT("Scroll", "What a finger did"));
			break;

		case B_PINCH_CHANGED:
			if (message->GetInt32("be:device_subtype",
					B_UNKNOWN_POINTING_DEVICE) == B_TOUCHPAD_POINTING_DEVICE) {
				break;
			}
			_Say(B_TRANSLATE_COMMENT("Pinch",
				"What two fingers did: they moved together or apart"));
			break;

		default:
			BGroupView::MessageReceived(message);
	}
}


// #pragma mark - TouchscreenModule


class TouchscreenView;


class TouchscreenModule : public SettingsModule,
	public SettingsRemadePage {
public:
								TouchscreenModule();

	virtual	const char*			Identifier() const { return "touchscreen"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Touch screen"); }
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

	virtual	bool				CanRemakePage(BView* page) const;

			void				ClearView(TouchscreenView* view);
			r5_touchscreen_settings& Settings() { return fSettings; }
			void				ReadDevices();
			// The touch screens, without the pens.
			const std::vector<r5_digitizer>& Screens() const
									{ return fTouchScreens; }
			bool				HasPen() const { return fHasPen; }
			// The one the page shows, NULL without any.
			const r5_digitizer*	Chosen() const;
			void				Choose(int32 index);
			void				SetScreen(const char* key, const char* name);
			// Sends the settings to input_server and writes the file.
			void				Apply();

private:
			void				_Read();
			status_t			_Write(const BMessage& message);

			TouchscreenView*	fView;
			SettingsContext*	fContext;
			std::vector<r5_digitizer> fTouchScreens;
			bool				fHasPen;
			int32				fChosen;
			r5_touchscreen_settings fSettings;
			r5_touchscreen_settings fOpened;
			bool				fLoaded;
};


// #pragma mark - TouchscreenView


class TouchscreenView : public BGroupView {
public:
								TouchscreenView(TouchscreenModule* module);
	virtual						~TouchscreenView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				WindowActivated(bool active);
	virtual	void				MessageReceived(BMessage* message);

			void				Refresh();
			bool				IsAsking() const { return fAlertRunner != NULL; }
			// The touch screen went off: asks, when nothing else can turn it
			// on again.
			void				TurnedOff();

private:
			BBox*				_MakeFingersBox();
			BBox*				_MakePenBox();
			void				_FillDevices();
			void				_FillScreens();
			void				_Answered(bool keepOff);

			TouchscreenModule*	fModule;

			BView*				fNone;
			BView*				fContent;

			BBox*				fFingersBox;
			BCheckBox*			fUse;
			BPopUpMenu*			fDeviceMenu;
			BMenuField*			fDeviceField;
			BPopUpMenu*			fScreenMenu;
			BMenuField*			fScreenField;
			BSlider*			fHoldTime;
			BCheckBox*			fCircle;

			BBox*				fPenBox;
			BCheckBox*			fPenNear;
			BPopUpMenu*			fPenMenu;
			BMenuField*			fPenField;

			TryView*			fTry;

			BMessenger			fAlert;
			BMessageRunner*		fAlertRunner;
			bool				fWatching;
};


TouchscreenView::TouchscreenView(TouchscreenModule* module)
	:
	BGroupView("touchscreen", B_VERTICAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fAlertRunner(NULL),
	fWatching(false)
{
	fNone = new BStringView("none", B_TRANSLATE("No touch screen found."));

	fFingersBox = _MakeFingersBox();
	fPenBox = _MakePenBox();

	fTry = new TryView();
	BGroupView* tryGroup = new BGroupView(B_VERTICAL);
	BLayoutBuilder::Group<>(tryGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fTry);
	BBox* tryBox = new BBox("try box");
	tryBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Try it")));
	tryBox->AddChild(tryGroup);

	BGroupView* left = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(left)
		.Add(fFingersBox)
		.Add(fPenBox)
		.AddGlue();

	// two columns of the same width, "Try it" as high as the page
	BGroupView* content = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(content)
		.Add(left, 1.0f)
		.Add(tryBox, 1.0f);
	fContent = content;

	BLayoutBuilder::Group<>(this)
		.Add(fNone, 0.0f)
		.Add(fContent, 1.0f);

	Refresh();
}


TouchscreenView::~TouchscreenView()
{
	if (IsAsking()) {
		// The page goes while the question is open: that is no yes.
		_Answered(false);
	}
	if (fModule != NULL)
		fModule->ClearView(this);
}


BBox*
TouchscreenView::_MakeFingersBox()
{
	float u = be_plain_font->Size() / 12.0f;

	fUse = new BCheckBox("use", B_TRANSLATE("Use the touch screen"),
		new BMessage(kMsgUse));

	// only with more than one
	fDeviceMenu = new BPopUpMenu("touch screens");
	fDeviceField = new BMenuField("device field",
		B_TRANSLATE("Touch screen:"), fDeviceMenu);

	fScreenMenu = new BPopUpMenu("screens");
	fScreenField = new BMenuField("screen field", B_TRANSLATE("Screen:"),
		fScreenMenu);

	fHoldTime = new BSlider("press and hold", NULL,
		new BMessage(kMsgHoldTime), kMinTouchHoldTime, kMaxTouchHoldTime,
		B_HORIZONTAL);
	fHoldTime->SetModificationMessage(new BMessage(kMsgHoldTime));
	fHoldTime->SetKeyIncrementValue(50);
	fHoldTime->SetExplicitMinSize(BSize(roundf(u * 90.0f), B_SIZE_UNSET));
	BStringView* holdLabel = new BStringView("hold label",
		B_TRANSLATE("Press and hold:"));
	holdLabel->SetAlignment(B_ALIGN_RIGHT);

	fCircle = new BCheckBox("circle",
		B_TRANSLATE("Show a circle where you touch"),
		new BMessage(kMsgCircle));

	BGridView* grid = new BGridView(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING);
	BLayoutBuilder::Grid<>(grid)
		.AddMenuField(fScreenField, 0, 0, B_ALIGN_RIGHT)
		.Add(holdLabel, 0, 1)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1, 1)
			.Add(new BStringView("short", B_TRANSLATE_COMMENT("Short",
				"How long to press and hold: the short end of a slider")))
			.Add(fHoldTime, 1.0f)
			.Add(new BStringView("long", B_TRANSLATE_COMMENT("Long",
				"How long to press and hold: the long end of a slider")))
			.End()
		.SetColumnWeight(0, 0.0f)
		.SetColumnWeight(1, 1.0f);
	grid->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGroupView* group = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(group)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fDeviceField)
		.Add(fUse)
		.Add(grid)
		.Add(fCircle);

	BBox* box = new BBox("fingers box");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("Fingers")));
	box->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		// as wide as its column, not as its text
	box->AddChild(group);
	return box;
}


BBox*
TouchscreenView::_MakePenBox()
{
	fPenNear = new BCheckBox("pen near",
		B_TRANSLATE("Ignore fingers while the pen is near"),
		new BMessage(kMsgPenNear));

	fPenMenu = new BPopUpMenu("pen button");
	const struct {
		const char*	label;
		int32		button;
	} kButtons[] = {
		{ B_TRANSLATE("Right-click"), B_SECONDARY_MOUSE_BUTTON },
		{ B_TRANSLATE("Middle click"), B_TERTIARY_MOUSE_BUTTON },
		{ B_TRANSLATE("Back"), B_MOUSE_BUTTON(4) },
		{ B_TRANSLATE("Forward"), B_MOUSE_BUTTON(5) }
	};
	for (size_t i = 0; i < B_COUNT_OF(kButtons); i++) {
		BMessage* message = new BMessage(kMsgPenButton);
		message->AddInt32("button", kButtons[i].button);
		fPenMenu->AddItem(new BMenuItem(kButtons[i].label, message));
	}
	fPenField = new BMenuField("pen field",
		B_TRANSLATE("Button on the pen:"), fPenMenu);

	BGridView* grid = new BGridView(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING);
	BLayoutBuilder::Grid<>(grid)
		.AddMenuField(fPenField, 0, 0, B_ALIGN_RIGHT)
		.SetColumnWeight(0, 0.0f)
		.SetColumnWeight(1, 1.0f);
	grid->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGroupView* group = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(group)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fPenNear)
		.Add(grid);

	BBox* box = new BBox("pen box");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("Pen")));
	box->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	box->AddChild(group);
	return box;
}


void
TouchscreenView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	BControl* controls[] = { fUse, fHoldTime, fCircle, fPenNear };
	for (size_t i = 0; i < B_COUNT_OF(controls); i++)
		controls[i]->SetTarget(this);
	fDeviceMenu->SetTargetForItems(this);
	fScreenMenu->SetTargetForItems(this);
	fPenMenu->SetTargetForItems(this);
	// Touch screens plugged in and out, as the Mouse page.
	fWatching = watch_input_devices(BMessenger(this), true) == B_OK;
}


void
TouchscreenView::DetachedFromWindow()
{
	if (fWatching)
		watch_input_devices(BMessenger(this), false);
	fWatching = false;
	BGroupView::DetachedFromWindow();
}


void
TouchscreenView::WindowActivated(bool active)
{
	BGroupView::WindowActivated(active);
	// a monitor can have come or gone
	if (active && fModule != NULL)
		_FillScreens();
}


void
TouchscreenView::_FillDevices()
{
	while (BMenuItem* item = fDeviceMenu->RemoveItem((int32)0))
		delete item;

	const std::vector<r5_digitizer>& screens = fModule->Screens();
	int32 number = 0;
	for (size_t i = 0; i < screens.size(); i++) {
		// input_server's name counts tablets, which says nothing to a person
		BString label;
		if (screens[i].builtIn)
			label = B_TRANSLATE("Built-in touch screen");
		else {
			BString count;
			count << ++number;
			label = B_TRANSLATE("Touch screen %number%");
			label.ReplaceFirst("%number%", count);
		}
		BMessage* message = new BMessage(kMsgDevice);
		message->AddInt32("index", i);
		BMenuItem* item = new BMenuItem(label, message);
		item->SetMarked(&screens[i] == fModule->Chosen());
		fDeviceMenu->AddItem(item);
	}
	if (Window() != NULL)
		fDeviceMenu->SetTargetForItems(this);

	show_view(fDeviceField, screens.size() > 1);
	show_view(fFingersBox, !screens.empty());
	show_view(fPenBox, fModule->HasPen());
	show_view(fNone, screens.empty() && !fModule->HasPen());
	show_view(fContent, !screens.empty() || fModule->HasPen());
}


void
TouchscreenView::_FillScreens()
{
	while (BMenuItem* item = fScreenMenu->RemoveItem((int32)0))
		delete item;
	const r5_digitizer* device = fModule->Chosen();
	if (device == NULL)
		return;

	if (device->builtIn) {
		// the glass and the panel are one
		BMenuItem* item = new BMenuItem(B_TRANSLATE("Built-in screen"), NULL);
		item->SetMarked(true);
		fScreenMenu->AddItem(item);
		return;
	}

	const r5_touchscreen_settings& settings = fModule->Settings();
	int32 index = r5_find_touch_choice(settings, device->name, device->size);
	BString chosen;
	if (index >= 0)
		chosen = settings.choices[index].key;

	BMessage* message = new BMessage(kMsgScreen);
	BMenuItem* automatic = new BMenuItem(B_TRANSLATE_COMMENT("Automatic",
		"The screen of a touch screen: R5 finds it by its size"), message);
	fScreenMenu->AddItem(automatic);
	automatic->SetMarked(chosen.IsEmpty());

	BObjectList<DisplayScreen, true> screens(4);
	display_screens_get(screens);
	BStringList keys;
	for (int32 i = 0; DisplayScreen* screen = screens.ItemAt(i); i++) {
		// one that does not say what it is cannot be found again
		if (screen->key.IsEmpty() || keys.HasString(screen->key))
			continue;
		keys.Add(screen->key);
		message = new BMessage(kMsgScreen);
		message->AddString("key", screen->key);
		message->AddString("name", screen->name);
		BMenuItem* item = new BMenuItem(screen->name, message);
		fScreenMenu->AddItem(item);
		if (screen->key == chosen)
			item->SetMarked(true);
	}
	if (!chosen.IsEmpty() && !keys.HasString(chosen)) {
		BString label(B_TRANSLATE("%screen% (not connected)"));
		label.ReplaceFirst("%screen%", settings.choices[index].screen);
		message = new BMessage(kMsgScreen);
		message->AddString("key", chosen);
		message->AddString("name", settings.choices[index].screen);
		BMenuItem* item = new BMenuItem(label, message);
		fScreenMenu->AddItem(item);
		item->SetMarked(true);
	}
	if (Window() != NULL)
		fScreenMenu->SetTargetForItems(this);
}


void
TouchscreenView::Refresh()
{
	if (fModule == NULL)
		return;
	const r5_touchscreen_settings& settings = fModule->Settings();

	// on again, by hand or with Revert or Defaults: nothing left to ask
	if (settings.enabled)
		_Answered(true);

	_FillDevices();
	_FillScreens();

	fUse->SetValue(settings.enabled ? B_CONTROL_ON : B_CONTROL_OFF);
	fHoldTime->SetValue(settings.holdTime);
	fCircle->SetValue(settings.showCircle ? B_CONTROL_ON : B_CONTROL_OFF);
	fScreenField->SetEnabled(settings.enabled);
	fHoldTime->SetEnabled(settings.enabled);
	fCircle->SetEnabled(settings.enabled);

	fPenNear->SetValue(settings.penIgnoresFingers
		? B_CONTROL_ON : B_CONTROL_OFF);
	for (int32 i = 0; BMenuItem* item = fPenMenu->ItemAt(i); i++) {
		item->SetMarked(item->Message()->GetInt32("button", 0)
			== settings.penButton);
	}
}


void
TouchscreenView::MessageReceived(BMessage* message)
{
	if (fModule == NULL) {
		BGroupView::MessageReceived(message);
		return;
	}
	r5_touchscreen_settings& settings = fModule->Settings();

	switch (message->what) {
		case B_INPUT_DEVICES_CHANGED:
			fModule->ReadDevices();
			Refresh();
			return;

		case B_COLORS_UPDATED:
			fTry->UpdateColors();
			BGroupView::MessageReceived(message);
			return;

		case kMsgDevice:
			fModule->Choose(message->GetInt32("index", 0));
			Refresh();
			return;

		case kMsgUse:
			settings.enabled = fUse->Value() == B_CONTROL_ON;
			fModule->Apply();
			Refresh();
			if (!settings.enabled)
				TurnedOff();
			return;

		case kMsgKeepOff:
			_Answered(message->GetInt32("which", 0) == 1);
			return;

		case kMsgKeepOffTimeout:
			_Answered(false);
			return;

		case kMsgScreen:
			fModule->SetScreen(message->GetString("key", ""),
				message->GetString("name", ""));
			break;

		case kMsgHoldTime:
			settings.holdTime = fHoldTime->Value();
			break;

		case kMsgCircle:
			settings.showCircle = fCircle->Value() == B_CONTROL_ON;
			break;

		case kMsgPenNear:
			settings.penIgnoresFingers = fPenNear->Value() == B_CONTROL_ON;
			break;

		case kMsgPenButton:
			settings.penButton = message->GetInt32("button",
				B_SECONDARY_MOUSE_BUTTON);
			break;

		default:
			BGroupView::MessageReceived(message);
			return;
	}

	fModule->Apply();
}


/*!	Without a mouse or touchpad a finger cannot turn the touch screen on again:
	then it comes back by itself unless the person says it can stay off, as a
	new resolution on the Display page.
*/
void
TouchscreenView::TurnedOff()
{
	BStringList mice;
	BStringList touchpads;
	r5_list_pointing_devices(kPointingMouse, mice);
	r5_list_pointing_devices(kPointingTouchpad, touchpads);
	if (!mice.IsEmpty() || !touchpads.IsEmpty() || IsAsking())
		return;

	fAlertRunner = new BMessageRunner(BMessenger(this),
		new BMessage(kMsgKeepOffTimeout), kKeepOffTimeout, 1);
	BAlert* alert = new BAlert(B_TRANSLATE("Touch screen"),
		B_TRANSLATE("Do you wish to keep the touch screen off?\n"
			"There is no mouse or touchpad to turn it on again. It works "
			"again after 12 seconds."),
		B_TRANSLATE("Undo"), B_TRANSLATE("Keep off"), NULL, B_WIDTH_AS_USUAL,
		B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	// The alert deletes itself once it is answered; a messenger may stay.
	fAlert = BMessenger(alert);
	alert->Go(new BInvoker(new BMessage(kMsgKeepOff), this));
}


void
TouchscreenView::_Answered(bool keepOff)
{
	if (!IsAsking())
		return;
	fAlert.SendMessage(B_QUIT_REQUESTED);
	delete fAlertRunner;
	fAlertRunner = NULL;

	if (!keepOff && fModule != NULL && !fModule->Settings().enabled) {
		fModule->Settings().enabled = true;
		fModule->Apply();
		Refresh();
	}
}


// #pragma mark - TouchscreenModule


TouchscreenModule::TouchscreenModule()
	:
	fView(NULL),
	fContext(NULL),
	fHasPen(false),
	fChosen(0),
	fLoaded(false)
{
}


const char*
TouchscreenModule::Description() const
{
	return B_TRANSLATE_COMMENT(
		"Fingers, pen and on-screen keyboard",
		"Fixed text (owner, 25 Dec 2026): translate the meaning, keep it short");
}


const char*
TouchscreenModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"touch screen touchscreen finger tap press hold circle pen stylus "
		"pinch tablet",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
TouchscreenModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (!fLoaded)
		LoadSettings(context);
	fView = new TouchscreenView(this);
	return fView;
}


bool
TouchscreenModule::CanRemakePage(BView* page) const
{
	(void)page;
	return fView == NULL || !fView->IsAsking();
}


void
TouchscreenModule::ClearView(TouchscreenView* view)
{
	if (fView == view)
		fView = NULL;
}


void
TouchscreenModule::ReadDevices()
{
	std::vector<r5_digitizer> digitizers;
	r5_list_digitizers(digitizers);

	BString chosen;
	if (Chosen() != NULL)
		chosen = Chosen()->name;
	fTouchScreens.clear();
	fHasPen = false;
	fChosen = 0;
	for (size_t i = 0; i < digitizers.size(); i++) {
		if (digitizers[i].pen) {
			fHasPen = true;
			continue;
		}
		if (digitizers[i].name == chosen)
			fChosen = fTouchScreens.size();
		fTouchScreens.push_back(digitizers[i]);
	}
}


const r5_digitizer*
TouchscreenModule::Chosen() const
{
	return fChosen < (int32)fTouchScreens.size()
		? &fTouchScreens[fChosen] : NULL;
}


void
TouchscreenModule::Choose(int32 index)
{
	if (index >= 0 && index < (int32)fTouchScreens.size())
		fChosen = index;
}


void
TouchscreenModule::SetScreen(const char* key, const char* name)
{
	const r5_digitizer* device = Chosen();
	if (device == NULL || device->builtIn)
		return;
	std::vector<const char*> connected;
	for (size_t i = 0; i < fTouchScreens.size(); i++)
		connected.push_back(fTouchScreens[i].name.String());
	r5_set_touch_choice(fSettings, device->name, device->size, key, name,
		connected.data(), connected.size());
}


void
TouchscreenModule::_Read()
{
	fSettings = r5_touchscreen_settings();

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append(TOUCHSCREEN_SETTINGS_FILE) != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage message;
	if (file.InitCheck() == B_OK && message.Unflatten(&file) == B_OK)
		r5_read_touchscreen_settings(message, fSettings);
}


status_t
TouchscreenModule::_Write(const BMessage& message)
{
	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(TOUCHSCREEN_SETTINGS_FILE);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status == B_OK)
		status = message.Flatten(&file);
	return status;
}


void
TouchscreenModule::Apply()
{
	BMessage settings;
	r5_write_touchscreen_settings(fSettings, settings);

	BMessage command(IS_R5_SET_TOUCHSCREEN_SETTINGS);
	BMessage reply;
	command.AddMessage("settings", &settings);
	_control_input_server_(&command, &reply);

	_Write(settings);
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


status_t
TouchscreenModule::LoadSettings(SettingsContext* context)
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
TouchscreenModule::SaveSettings(SettingsContext* context)
{
	// Apply() wrote the file at the change.
	fContext = context;
	return B_OK;
}


status_t
TouchscreenModule::RevertSettings(SettingsContext* context)
{
	fContext = context;
	bool wasEnabled = fSettings.enabled;
	fSettings = fOpened;
	Apply();
	if (fView != NULL) {
		fView->Refresh();
		if (wasEnabled && !fSettings.enabled)
			fView->TurnedOff();
	}
	return B_OK;
}


bool
TouchscreenModule::IsModified() const
{
	return !same_settings(fSettings, fOpened);
}


bool
TouchscreenModule::CanApplyDefaults() const
{
	return !same_settings(fSettings, r5_touchscreen_settings());
}


status_t
TouchscreenModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;
	fSettings = r5_touchscreen_settings();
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


//! Listed only with a touch screen or the pen of a display, as the Touchpad
//! page. One that is plugged in later shows the next time Settings starts.
_EXPORT SettingsModule*
instantiate_settings_module()
{
	std::vector<r5_digitizer> digitizers;
	if (r5_list_digitizers(digitizers) != B_OK || digitizers.empty())
		return NULL;
	return new TouchscreenModule();
}


}
