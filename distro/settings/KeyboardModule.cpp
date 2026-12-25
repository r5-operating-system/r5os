/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Keyboard page (#5674, docs/design/mockup-keyboard.html): Haiku's Keymap
 * and the key repeat part of Input as a Settings page under Devices. Three
 * tabs, as the Date and time page has them (a BSegmentedControl over a card
 * layout, "--tab" names layout, typing and special-keys):
 *
 * - Layout: the keymap (system keymaps, then the person's own ones in
 *   ~/config/settings/Keymap) with "Save as…", the keyboard drawing (Haiku's
 *   KeyboardLayouts), Haiku's KeyboardLayoutView (keys light up when
 *   pressed, a key dragged onto another swaps them, a right click changes a
 *   modifier key) and the shortcut key, Alt (default) or Ctrl (Windows and
 *   Linux), Haiku's "Switch shortcut keys".
 * - Typing: the key repeat rate and delay (Input's KeyboardSettings), a
 *   field to try them, and "Num Lock on" at the start (the keymap's lock
 *   settings).
 * - Special keys: Haiku's modifier keys (ModifierKeysView, from Keymap's
 *   ModifierKeysWindow) and which dead keys are on.
 *
 * Everything is applied at once with Haiku's own code: the keymap is saved
 * as ~/config/settings/Key_map and used (Keymap::Save(), Keymap::Use(), as
 * Keymap's window does), input_server keeps the key repeat per person, and
 * the drawing is the "keyboard layout" of "Keymap settings", the file Keymap
 * kept it in. Without a choice of drawing, a computer with a battery gets
 * "Generic laptop" (R5's, BPowerRoster::CountBatteries() of libr5power),
 * another Haiku's Generic 105-key International. Per person, not locked.
 * Revert puts back what the page found; Defaults reloads the chosen keymap
 * as it was shipped (owner, 18 Dec 2026), the key repeat of Haiku, and the
 * drawing chosen by the computer.
 */


#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <Messenger.h>
#include <Node.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <PowerRoster.h>
#include <SegmentedControl.h>
#include <SeparatorItem.h>
#include <Slider.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <new>
#include <vector>

#include "KeyboardLayoutView.h"
#include "KeyboardSettings.h"
#include "Keymap.h"
#include "KeymapApplication.h"
#include "ModifierKeysView.h"


using BAppearanceKit::BSegmentedControl;


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Keyboard"


static const uint32 kMsgTab = 'kbTb';
static const uint32 kMsgKeymap = 'kbKm';
static const uint32 kMsgDrawing = 'kbDr';
static const uint32 kMsgSaveAs = 'kbSa';
static const uint32 kMsgShortcutKey = 'kbSk';
static const uint32 kMsgRepeatRate = 'kbRr';
static const uint32 kMsgRepeatDelay = 'kbRd';
static const uint32 kMsgNumLock = 'kbNl';
static const uint32 kMsgDeadKey = 'kbDk';
static const uint32 kMsgKeymapUpdated = 'kbKu';

enum {
	kTabLayout = 0,
	kTabTyping,
	kTabSpecialKeys
};

static const char* const kTabNames[] = { "layout", "typing", "special-keys" };

// Haiku's names: the keymap of a new account, and the drawing R5 adds.
static const char* kDefaultKeymapName = "US-International";
static const char* kLaptopDrawingName = "Generic laptop";

// The key codes of the shortcut key choice (Keymap's
// _UpdateSwitchShortcutButton()): Haiku has Command on the Alt keys,
// Windows and Linux on the Ctrl keys.
static const uint32 kLeftAltKey = 0x5d;
static const uint32 kRightAltKey = 0x5f;
static const uint32 kLeftCtrlKey = 0x5c;
static const uint32 kRightCtrlKey = 0x60;

// The delay slider has Input's four steps, 250 ms to 1 s.
static const bigtime_t kDelayStep = 250000;

// The five dead keys, the order of Keymap's dead_key_index (1 to 5), each
// with the character used when the keymap itself has none.
static const dead_key_index kDeadKeys[] = { kDeadKeyAcute, kDeadKeyGrave,
	kDeadKeyCircumflex, kDeadKeyDiaeresis, kDeadKeyTilde };
static const char* const kDeadKeyFallback[] = { "\xc2\xb4", "`", "^",
	"\xc2\xa8", "~" };


static rgb_color
hint_color()
{
	return mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 160);
}


//! ~/config/settings/Key_map, the keymap input_server uses for the person.
static status_t
current_keymap_ref(entry_ref& ref)
{
	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	path.Append("Key_map");
	return get_ref_for_path(path.Path(), &ref);
}


//! ~/config/settings/Keymap, the person's own keymaps.
static status_t
own_keymaps_path(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path, true);
	if (status != B_OK)
		return status;
	path.Append("Keymap");
	return create_directory(path.Path(), 0755);
}


//! The name of a keymap file, as Keymap reads it (Keymap::Load()).
static BString
keymap_name(const entry_ref& ref)
{
	BString name;
	BNode node(&ref);
	if (node.InitCheck() != B_OK
		|| node.ReadAttrString("keymap:name", &name) != B_OK
		|| name.IsEmpty()) {
		name = ref.name;
	}
	return name;
}


//! The file of a keymap by its name: a system keymap, else an own one.
static status_t
find_keymap(const char* name, entry_ref& ref)
{
	if (name == NULL || name[0] == '\0')
		return B_ENTRY_NOT_FOUND;

	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) == B_OK
		&& path.Append("Keymaps") == B_OK && path.Append(name) == B_OK) {
		BEntry entry(path.Path(), true);
		if (entry.Exists())
			return entry.GetRef(&ref);
	}
	if (own_keymaps_path(path) == B_OK && path.Append(name) == B_OK) {
		BEntry entry(path.Path(), true);
		if (entry.Exists())
			return entry.GetRef(&ref);
	}
	return B_ENTRY_NOT_FOUND;
}


//! Keymap's own settings file, "Keymap settings" (KeymapWindow.cpp).
static status_t
keymap_settings_path(BPath& path, bool create)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path, create);
	if (status != B_OK)
		return status;
	return path.Append("Keymap settings");
}


//! The drawing the person chose, or an empty string.
static BString
read_drawing_choice()
{
	BString choice;
	BPath path;
	if (keymap_settings_path(path, false) != B_OK)
		return choice;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage settings;
	if (file.InitCheck() == B_OK && settings.Unflatten(&file) == B_OK)
		settings.FindString("keyboard layout", &choice);
	return choice;
}


/*!	Writes the drawing the person chose; an empty one removes the choice.
	The other values in the file (Keymap's window frame) stay.
*/
static status_t
write_drawing_choice(const char* choice)
{
	BPath path;
	status_t status = keymap_settings_path(path, true);
	if (status != B_OK)
		return status;

	BMessage settings('keym');
	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() == B_OK && settings.Unflatten(&file) != B_OK)
		settings.MakeEmpty();
	file.Unset();

	settings.RemoveName("keyboard layout");
	if (choice != NULL && choice[0] != '\0')
		settings.AddString("keyboard layout", choice);

	status = file.SetTo(path.Path(), B_WRITE_ONLY | B_CREATE_FILE
		| B_ERASE_FILE);
	if (status != B_OK)
		return status;
	return settings.Flatten(&file);
}


/*!	The drawing without a choice: "Generic laptop" on a computer with a
	battery, else empty (Haiku's Generic 105-key International).
*/
static BString
automatic_drawing()
{
	BPowerRoster power;
	if (power.CountBatteries() <= 0)
		return BString();

	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK
		|| path.Append("KeyboardLayouts") != B_OK
		|| path.Append(kLaptopDrawingName) != B_OK) {
		return BString();
	}
	BEntry entry(path.Path());
	return entry.Exists() ? BString(path.Path()) : BString();
}


static bool
compare_labels(const std::pair<BString, entry_ref>& a,
	const std::pair<BString, entry_ref>& b)
{
	return a.first.ICompare(b.first) < 0;
}


// #pragma mark - KeyboardDrawing


/*!	Haiku's KeyboardLayoutView, as high as its drawing needs at the width it
	has: the keys keep their proportions and fill the width.
*/
class KeyboardDrawing : public KeyboardLayoutView {
public:
	KeyboardDrawing()
		:
		KeyboardLayoutView("keyboard drawing")
	{
		float u = be_plain_font->Size() / 12.0f;
		SetExplicitMinSize(BSize(roundf(u * 360.0f), roundf(u * 110.0f)));
	}

	virtual bool HasHeightForWidth()
	{
		return true;
	}

	virtual void GetHeightForWidth(float width, float* _min, float* _max,
		float* _preferred)
	{
		float u = be_plain_font->Size() / 12.0f;
		BRect bounds = GetKeyboardLayout()->Bounds();
		float height = roundf(u * 110.0f);
		if (bounds.Width() > 0)
			height = ceilf(width * bounds.Height() / bounds.Width());
		// The rest of the tab keeps its room at font 12 (#5674).
		height = std::max(roundf(u * 110.0f),
			std::min(height, roundf(u * 290.0f)));
		if (_min != NULL)
			*_min = height;
		if (_max != NULL)
			*_max = height;
		if (_preferred != NULL)
			*_preferred = height;
	}
};


// #pragma mark - KeymapMessageFilter


/*!	KeyboardLayoutView's menus (remove a key, change a modifier key) send
	their messages to the window, as in Keymap. In Settings that window is
	not this page: the filter hands those two messages to the page.
*/
class KeymapMessageFilter : public BMessageFilter {
public:
	KeymapMessageFilter(BHandler* page)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
		fPage(page)
	{
	}

	virtual filter_result Filter(BMessage* message, BHandler** _target)
	{
		if (message->what == kMsgUpdateNormalKeys
			|| message->what == kMsgUpdateModifierKeys) {
			*_target = fPage;
		}
		return B_DISPATCH_MESSAGE;
	}

private:
	BHandler*	fPage;
};


// #pragma mark - KeyboardView


class KeyboardModule;


class KeyboardView : public BGroupView {
public:
								KeyboardView(KeyboardModule* module);
	virtual						~KeyboardView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				WindowActivated(bool active);
	virtual	void				MessageReceived(BMessage* message);

			void				Refresh();
			void				FillKeymaps();

private:
			BView*				_LayoutTab();
			BView*				_TypingTab();
			BView*				_SpecialKeysTab();
			void				_FillDrawings(BMenu* menu, BDirectory directory);
			void				_MarkDrawing(BMenu* menu, const char* path);
			void				_ShowTab(int32 index);
			void				_SelectTab(const char* name);
			void				_SaveAs();

			KeyboardModule*		fModule;

			BSegmentedControl*	fTabs;
			BCardLayout*		fCards;

			BPopUpMenu*			fKeymapMenu;
			BMenuField*			fKeymapField;
			BPopUpMenu*			fDrawingMenu;
			BMenuField*			fDrawingField;
			BButton*			fSaveAs;
			KeyboardDrawing*	fDrawing;
			BSegmentedControl*	fShortcutKey;

			BSlider*			fRepeatRate;
			BSlider*			fRepeatDelay;
			BTextControl*		fTryField;
			BCheckBox*			fNumLock;

			ModifierKeysView*	fModifierKeys;
			BCheckBox*			fDeadKeys[B_COUNT_OF(kDeadKeys)];

			BFilePanel*			fSavePanel;
			KeymapMessageFilter* fFilter;
			bool				fUpdating;
};


// #pragma mark - KeyboardModule


class KeyboardModule : public SettingsModule,
	public SettingsRemadePage {
public:
								KeyboardModule();
	virtual						~KeyboardModule();

	virtual	const char*			Identifier() const { return "keyboard"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Keyboard"); }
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

			void				ClearView(KeyboardView* view);
			void				SetTarget(BMessenger target);

			// The keymap
			Keymap&				CurrentMap() { return fCurrent; }
			const BString&		KeymapName() const { return fName; }
			status_t			ShippedKeymap(Keymap& keymap) const;
			const char*			TranslatedKeymapName(const char* name);
			const char*			TranslatedDrawingName(const char* name);
			status_t			ChooseKeymap(const entry_ref& ref);
			status_t			SaveKeymapAs(const entry_ref& ref,
									const char* name);
			void				Apply();

			int32				ShortcutKey();
			void				SetShortcutKey(int32 choice);
			bool				NumLockAtStart();
			void				SetNumLockAtStart(bool on);
			bool				DeadKeyOn(int32 index);
			void				SetDeadKeyOn(int32 index, bool on);

			// Key repeat
			int32				RepeatRate() const;
			bigtime_t			RepeatDelay() const;
			void				SetRepeatRate(int32 rate);
			void				SetRepeatDelay(bigtime_t delay);

			// The drawing: the person's choice, or the automatic one.
			const BString&		DrawingChoice() const { return fDrawing; }
			BString				DrawingPath() const;
			void				ChooseDrawing(const char* path);

private:
			void				_Changed();

			KeyboardView*		fView;
			SettingsContext*	fContext;
			BCatalog			fKeymapCatalog;

			Keymap				fCurrent;
			Keymap				fOpened;
			BString				fName;
			BString				fOpenedName;

			KeyboardSettings*	fRepeat;
			int32				fOpenedRate;
			bigtime_t			fOpenedDelay;

			BString				fDrawing;
			BString				fOpenedDrawing;
			BString				fAutomaticDrawing;
			bool				fLoaded;
};


// #pragma mark - KeyboardView


KeyboardView::KeyboardView(KeyboardModule* module)
	:
	BGroupView("keyboard page", B_VERTICAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fSavePanel(NULL),
	fFilter(NULL),
	fUpdating(false)
{
	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->SetFont(r5_settings_plain_font());
	fTabs->SetChosenFont(r5_settings_bold_font());
	fTabs->AddSegment(B_TRANSLATE("Layout"));
	fTabs->AddSegment(B_TRANSLATE("Typing"));
	fTabs->AddSegment(B_TRANSLATE("Special keys"));
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(kTabLayout);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	cards->SetViewColor(B_TRANSPARENT_COLOR);
	fCards->AddView(_LayoutTab());
	fCards->AddView(_TypingTab());
	fCards->AddView(_SpecialKeysTab());
	fCards->SetVisibleItem(kTabLayout);

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
			.End()
		.Add(cards);

	FillKeymaps();
	Refresh();
}


KeyboardView::~KeyboardView()
{
	delete fSavePanel;
	if (fModule != NULL)
		fModule->ClearView(this);
}


BView*
KeyboardView::_LayoutTab()
{
	fKeymapMenu = new BPopUpMenu("keymaps");
	fKeymapField = new BMenuField("keymap field", B_TRANSLATE("Layout:"),
		fKeymapMenu);

	fDrawingMenu = new BPopUpMenu("drawings");
	// Haiku's order (KeymapWindow::_AddKeyboardLayouts()): the person's
	// drawings first, then the system's; a name already there is skipped.
	directory_which dataDirectories[] = {
		B_USER_NONPACKAGED_DATA_DIRECTORY,
		B_USER_DATA_DIRECTORY,
		B_SYSTEM_NONPACKAGED_DATA_DIRECTORY,
		B_SYSTEM_DATA_DIRECTORY,
	};
	for (size_t i = 0; i < B_COUNT_OF(dataDirectories); i++) {
		BPath path;
		if (find_directory(dataDirectories[i], &path) != B_OK
			|| path.Append("KeyboardLayouts") != B_OK) {
			continue;
		}
		BDirectory directory;
		if (directory.SetTo(path.Path()) == B_OK)
			_FillDrawings(fDrawingMenu, directory);
	}
	fDrawingField = new BMenuField("drawing field", B_TRANSLATE("Keyboard:"),
		fDrawingMenu);

	fSaveAs = new BButton("save as", B_TRANSLATE("Save as" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSaveAs));

	fDrawing = new KeyboardDrawing();
	fDrawing->SetKeymap(&fModule->CurrentMap());

	BStringView* hint = new BStringView("drawing hint",
		B_TRANSLATE("Press a key to see it. Drag one key onto another to swap "
			"them, or right-click a key for more options."));
	hint->SetHighColor(hint_color());

	fShortcutKey = new BSegmentedControl("shortcut key",
		new BMessage(kMsgShortcutKey));
	fShortcutKey->SetFont(r5_settings_plain_font());
	fShortcutKey->AddSegment(B_TRANSLATE("Alt (default)"));
	fShortcutKey->AddSegment(B_TRANSLATE("Ctrl (Windows and Linux)"));

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.AddGroup(B_HORIZONTAL)
			.Add(fKeymapField)
			.Add(fDrawingField)
			.Add(fSaveAs)
			.AddGlue()
			.End()
		.Add(fDrawing)
		.Add(hint)
		.AddGroup(B_HORIZONTAL)
			.Add(new BStringView("shortcut label",
				B_TRANSLATE("Shortcut key:")))
			.Add(fShortcutKey)
			.AddGlue()
			.End()
		.AddGlue();
	return tab;
}


BView*
KeyboardView::_TypingTab()
{
	float u = be_plain_font->Size() / 12.0f;

	// Input's sliders (KeyboardView.cpp), one row each with the words at
	// both ends beside the bar, as on the Mouse page.
	fRepeatRate = new BSlider("repeat rate", NULL,
		new BMessage(kMsgRepeatRate), 20, 300, B_HORIZONTAL);
	fRepeatRate->SetHashMarks(B_HASH_MARKS_BOTTOM);
	fRepeatRate->SetHashMarkCount(5);
	fRepeatDelay = new BSlider("repeat delay", NULL,
		new BMessage(kMsgRepeatDelay), 1, 4, B_HORIZONTAL);
	fRepeatDelay->SetHashMarks(B_HASH_MARKS_BOTTOM);
	fRepeatDelay->SetHashMarkCount(4);

	BSlider* sliders[] = { fRepeatRate, fRepeatDelay };
	const char* names[] = { B_TRANSLATE("Repeat rate"),
		B_TRANSLATE("Delay until repeat") };
	const char* lowWords[] = { B_TRANSLATE("Slow"), B_TRANSLATE("Short") };
	const char* highWords[] = { B_TRANSLATE("Fast"), B_TRANSLATE("Long") };
	BGridView* grid = new BGridView(B_USE_DEFAULT_SPACING,
		B_USE_SMALL_SPACING);
	for (size_t i = 0; i < B_COUNT_OF(sliders); i++) {
		sliders[i]->SetExplicitMinSize(BSize(roundf(u * 200.0f),
			B_SIZE_UNSET));
		BStringView* low = new BStringView(NULL, lowWords[i]);
		low->SetAlignment(B_ALIGN_RIGHT);
		BLayoutBuilder::Grid<>(grid)
			.Add(new BStringView(NULL, names[i]), 0, i)
			.Add(low, 1, i)
			.Add(sliders[i], 2, i)
			.Add(new BStringView(NULL, highWords[i]), 3, i);
	}
	grid->GridLayout()->SetColumnWeight(2, 1.0f);

	fTryField = new BTextControl("try field", B_TRANSLATE("Try it here:"),
		"", NULL);

	BBox* repeatBox = new BBox("repeat box");
	repeatBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Key repeat")));
	BGroupView* repeatGroup = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(repeatGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(grid)
		.Add(fTryField);
	repeatBox->AddChild(repeatGroup);

	fNumLock = new BCheckBox("num lock", B_TRANSLATE("Num Lock on"),
		new BMessage(kMsgNumLock));

	BBox* startBox = new BBox("start box");
	startBox->SetLabel(r5_settings_box_title(B_TRANSLATE("At start")));
	BGroupView* startGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(startGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fNumLock);
	startBox->AddChild(startGroup);

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.Add(repeatBox)
		.Add(startBox)
		.AddGlue();
	return tab;
}


BView*
KeyboardView::_SpecialKeysTab()
{
	fModifierKeys = new ModifierKeysView();

	BBox* modifierBox = new BBox("modifier box");
	modifierBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Modifier keys")));
	BGroupView* modifierGroup = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(modifierGroup)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fModifierKeys);
	modifierBox->AddChild(modifierGroup);

	const char* labels[] = {
		B_TRANSLATE("Acute ( \xc2\xb4 )"),
		B_TRANSLATE("Grave ( ` )"),
		B_TRANSLATE("Circumflex ( ^ )"),
		B_TRANSLATE("Diaeresis ( \xc2\xa8 )"),
		B_TRANSLATE("Tilde ( ~ )")
	};
	BStringView* deadHint = new BStringView("dead hint",
		B_TRANSLATE("A dead key adds an accent to the next letter."));
	deadHint->SetHighColor(hint_color());

	BGroupView* deadGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<> deadBuilder(deadGroup);
	deadBuilder.SetInsets(B_USE_DEFAULT_SPACING);
	for (size_t i = 0; i < B_COUNT_OF(kDeadKeys); i++) {
		BMessage* message = new BMessage(kMsgDeadKey);
		message->AddInt32("index", i);
		fDeadKeys[i] = new BCheckBox(NULL, labels[i], message);
		deadBuilder.Add(fDeadKeys[i]);
	}
	deadBuilder.Add(deadHint);

	BBox* deadBox = new BBox("dead box");
	deadBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Dead keys")));
	deadBox->AddChild(deadGroup);

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.AddGroup(B_VERTICAL, 0, 1.0f)
				.Add(modifierBox)
				.AddGlue()
				.End()
			.AddGroup(B_VERTICAL, 0, 1.0f)
				.Add(deadBox)
				.AddGlue()
				.End()
			.End()
		.AddGlue();
	return tab;
}


/*!	KeymapWindow::_AddKeyboardLayoutMenu(): a submenu for a folder, an item
	with the file's ref for a drawing, names from Keymap's catalog.
*/
void
KeyboardView::_FillDrawings(BMenu* menu, BDirectory directory)
{
	entry_ref ref;
	while (directory.GetNextRef(&ref) == B_OK) {
		const char* label = fModule->TranslatedDrawingName(ref.name);
		if (menu->FindItem(label) != NULL)
			continue;

		BDirectory subdirectory;
		subdirectory.SetTo(&ref);
		if (subdirectory.InitCheck() == B_OK) {
			BMenu* submenu = new BMenu(label);
			_FillDrawings(submenu, subdirectory);
			menu->AddItem(submenu, (int32)0);
		} else {
			BPath path(&ref);
			BMessage* message = new BMessage(kMsgDrawing);
			message->AddString("path", path.Path());
			menu->AddItem(new BMenuItem(label, message), (int32)0);
		}
	}
}


//! KeymapWindow::_MarkKeyboardLayoutItem(), by path.
void
KeyboardView::_MarkDrawing(BMenu* menu, const char* path)
{
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		item->SetMarked(false);
		if (BMenu* submenu = item->Submenu()) {
			_MarkDrawing(submenu, path);
			continue;
		}
		const char* itemPath;
		if (item->Message() != NULL
			&& item->Message()->FindString("path", &itemPath) == B_OK
			&& strcmp(itemPath, path) == 0) {
			item->SetMarked(true);
		}
	}
}


//! The system keymaps, a line, then the person's own ones.
void
KeyboardView::FillKeymaps()
{
	while (BMenuItem* item = fKeymapMenu->RemoveItem((int32)0))
		delete item;

	BPath paths[2];
	bool found[2] = { false, false };
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &paths[0]) == B_OK
		&& paths[0].Append("Keymaps") == B_OK) {
		found[0] = true;
	}
	found[1] = own_keymaps_path(paths[1]) == B_OK;

	for (int32 list = 0; list < 2; list++) {
		if (!found[list])
			continue;
		std::vector<std::pair<BString, entry_ref> > entries;
		BDirectory directory(paths[list].Path());
		entry_ref ref;
		while (directory.GetNextRef(&ref) == B_OK) {
			BString label = list == 0
				? BString(fModule->TranslatedKeymapName(ref.name))
				: BString(ref.name);
			entries.push_back(std::make_pair(label, ref));
		}
		if (entries.empty())
			continue;
		std::sort(entries.begin(), entries.end(), compare_labels);

		if (list == 1 && fKeymapMenu->CountItems() > 0)
			fKeymapMenu->AddItem(new BSeparatorItem());
		for (size_t i = 0; i < entries.size(); i++) {
			BMessage* message = new BMessage(kMsgKeymap);
			message->AddRef("ref", &entries[i].second);
			BMenuItem* item = new BMenuItem(entries[i].first.String(),
				message);
			fKeymapMenu->AddItem(item);
		}
	}
	if (Window() != NULL)
		fKeymapMenu->SetTargetForItems(this);
}


void
KeyboardView::Refresh()
{
	if (fModule == NULL)
		return;
	fUpdating = true;

	// The keymap, by its name: the first item that has it, as Keymap's
	// _SelectCurrentMap() looks at the system keymaps first.
	const BString& name = fModule->KeymapName();
	bool marked = false;
	for (int32 i = 0; i < fKeymapMenu->CountItems(); i++) {
		BMenuItem* item = fKeymapMenu->ItemAt(i);
		entry_ref ref;
		bool match = !marked && item->Message() != NULL
			&& item->Message()->FindRef("ref", &ref) == B_OK
			&& name == ref.name;
		item->SetMarked(match);
		marked = marked || match;
	}

	// The drawing; Haiku's default when the file is gone.
	KeyboardLayout* layout = fDrawing->GetKeyboardLayout();
	BString path = fModule->DrawingPath();
	if (path.IsEmpty() || layout->Load(path.String()) != B_OK) {
		layout->SetDefault();
		path = "";
	}
	_MarkDrawing(fDrawingMenu, path.String());
	if (path.IsEmpty()) {
		if (BMenuItem* item = fDrawingMenu->FindItem(
				fModule->TranslatedDrawingName(layout->Name())))
			item->SetMarked(true);
	}
	fDrawing->SetKeyboardLayout(layout);
	fDrawing->SetKeymap(&fModule->CurrentMap());
	fDrawing->InvalidateLayout();

	fShortcutKey->SetValue(fModule->ShortcutKey());

	fRepeatRate->SetValue(fModule->RepeatRate());
	fRepeatDelay->SetValue((int32)(fModule->RepeatDelay() / kDelayStep));
	fNumLock->SetValue(fModule->NumLockAtStart()
		? B_CONTROL_ON : B_CONTROL_OFF);

	Keymap shipped;
	fModifierKeys->SetMap(fModule->CurrentMap().Map(),
		fModule->ShippedKeymap(shipped) == B_OK ? &shipped.Map() : NULL);
	for (size_t i = 0; i < B_COUNT_OF(kDeadKeys); i++) {
		fDeadKeys[i]->SetValue(fModule->DeadKeyOn(i)
			? B_CONTROL_ON : B_CONTROL_OFF);
	}

	fUpdating = false;
}


void
KeyboardView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fTabs->SetTarget(this);
	fKeymapMenu->SetTargetForItems(this);
	fDrawingMenu->SetTargetForItems(this);
	for (int32 i = 0; i < fDrawingMenu->CountItems(); i++) {
		if (BMenu* submenu = fDrawingMenu->SubmenuAt(i))
			submenu->SetTargetForItems(this);
	}
	fSaveAs->SetTarget(this);
	fShortcutKey->SetTarget(this);
	fRepeatRate->SetTarget(this);
	fRepeatDelay->SetTarget(this);
	fNumLock->SetTarget(this);
	for (size_t i = 0; i < B_COUNT_OF(kDeadKeys); i++)
		fDeadKeys[i]->SetTarget(this);
	fModifierKeys->SetTarget(BMessenger(this));

	if (fModule != NULL)
		fModule->SetTarget(BMessenger(this));
	fFilter = new KeymapMessageFilter(this);
	Window()->AddCommonFilter(fFilter);
}


void
KeyboardView::DetachedFromWindow()
{
	if (fFilter != NULL && Window() != NULL) {
		Window()->RemoveCommonFilter(fFilter);
		delete fFilter;
		fFilter = NULL;
	}
	if (fModule != NULL)
		fModule->SetTarget(BMessenger());
	BGroupView::DetachedFromWindow();
}


void
KeyboardView::WindowActivated(bool active)
{
	BGroupView::WindowActivated(active);
	// The try field stops waiting for keys while the person is elsewhere.
	if (!active && fTryField->TextView()->IsFocus())
		fTryField->TextView()->MakeFocus(false);
}


void
KeyboardView::_ShowTab(int32 index)
{
	if (index < kTabLayout || index > kTabSpecialKeys)
		return;
	fTabs->SetValue(index);
	fCards->SetVisibleItem(index);
}


void
KeyboardView::_SelectTab(const char* name)
{
	for (size_t i = 0; i < B_COUNT_OF(kTabNames); i++) {
		if (strcmp(name, kTabNames[i]) == 0)
			_ShowTab(i);
	}
}


void
KeyboardView::_SaveAs()
{
	if (fSavePanel == NULL) {
		BPath path;
		entry_ref directory;
		if (own_keymaps_path(path) != B_OK
			|| get_ref_for_path(path.Path(), &directory) != B_OK) {
			return;
		}
		BMessenger messenger(this);
		fSavePanel = new BFilePanel(B_SAVE_PANEL, &messenger, &directory,
			B_FILE_NODE, false, NULL);
	}
	fSavePanel->SetSaveText(fModule->KeymapName().String());
	fSavePanel->Show();
}


void
KeyboardView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTab:
			_ShowTab(fTabs->Value());
			break;

		case kMsgPageArguments:
		{
			// "--tab <name>"
			BStringList arguments;
			message->FindStrings("args", &arguments);
			for (int32 i = 0; i + 1 < arguments.CountStrings(); i++) {
				if (arguments.StringAt(i) == "--tab")
					_SelectTab(arguments.StringAt(i + 1).String());
			}
			break;
		}

		case kMsgKeymap:
		{
			entry_ref ref;
			if (fModule != NULL && message->FindRef("ref", &ref) == B_OK
				&& fModule->ChooseKeymap(ref) != B_OK) {
				// gone since the menu was filled
				FillKeymaps();
			}
			Refresh();
			break;
		}

		case kMsgDrawing:
		{
			const char* path;
			if (fModule != NULL && message->FindString("path", &path) == B_OK)
				fModule->ChooseDrawing(path);
			Refresh();
			break;
		}

		case kMsgSaveAs:
			_SaveAs();
			break;

		case B_SAVE_REQUESTED:
		{
			entry_ref directory;
			const char* name;
			if (fModule != NULL
				&& message->FindRef("directory", &directory) == B_OK
				&& message->FindString("name", &name) == B_OK) {
				BDirectory folder(&directory);
				BEntry entry(&folder, name);
				entry_ref ref;
				if (entry.GetRef(&ref) == B_OK
					&& fModule->SaveKeymapAs(ref, name) == B_OK) {
					FillKeymaps();
				}
			}
			Refresh();
			break;
		}

		case kMsgShortcutKey:
			if (!fUpdating && fModule != NULL) {
				fModule->SetShortcutKey(fShortcutKey->Value());
				Refresh();
			}
			break;

		case kMsgRepeatRate:
			if (!fUpdating && fModule != NULL)
				fModule->SetRepeatRate(fRepeatRate->Value());
			break;

		case kMsgRepeatDelay:
			if (!fUpdating && fModule != NULL)
				fModule->SetRepeatDelay(fRepeatDelay->Value() * kDelayStep);
			break;

		case kMsgNumLock:
			if (!fUpdating && fModule != NULL) {
				fModule->SetNumLockAtStart(fNumLock->Value() == B_CONTROL_ON);
				Refresh();
			}
			break;

		case kMsgDeadKey:
		{
			int32 index = message->GetInt32("index", -1);
			if (!fUpdating && fModule != NULL && index >= 0
				&& index < (int32)B_COUNT_OF(kDeadKeys)) {
				fModule->SetDeadKeyOn(index,
					fDeadKeys[index]->Value() == B_CONTROL_ON);
				Refresh();
			}
			break;
		}

		case kMsgUpdateNormalKeys:
		{
			// KeymapWindow: "Remove" in a key's menu
			uint32 keyCode;
			bool unset;
			if (fModule != NULL
				&& message->FindUInt32("keyCode", &keyCode) == B_OK
				&& message->FindBool("unset", &unset) == B_OK && unset) {
				fModule->CurrentMap().SetKey(keyCode, modifiers(), 0, "", 0);
				fModule->Apply();
				Refresh();
			}
			break;
		}

		case kMsgUpdateModifierKeys:
		{
			// KeymapWindow: from a key's menu and from the modifier keys
			if (fModule == NULL)
				break;
			static const struct {
				const char*	field;
				uint32		modifier;
			} kModifierFields[] = {
				{ "left_shift_key", B_LEFT_SHIFT_KEY },
				{ "right_shift_key", B_RIGHT_SHIFT_KEY },
				{ "left_control_key", B_LEFT_CONTROL_KEY },
				{ "right_control_key", B_RIGHT_CONTROL_KEY },
				{ "left_option_key", B_LEFT_OPTION_KEY },
				{ "right_option_key", B_RIGHT_OPTION_KEY },
				{ "left_command_key", B_LEFT_COMMAND_KEY },
				{ "right_command_key", B_RIGHT_COMMAND_KEY },
				{ "menu_key", B_MENU_KEY },
				{ "caps_key", B_CAPS_LOCK },
				{ "num_key", B_NUM_LOCK },
				{ "scroll_key", B_SCROLL_LOCK }
			};
			bool unset;
			if (message->FindBool("unset", &unset) != B_OK)
				unset = false;
			for (size_t i = 0; i < B_COUNT_OF(kModifierFields); i++) {
				uint32 keyCode;
				if (message->FindUInt32(kModifierFields[i].field, &keyCode)
						== B_OK) {
					fModule->CurrentMap().SetModifier(unset ? 0x00 : keyCode,
						kModifierFields[i].modifier);
				}
			}
			fModule->Apply();
			Refresh();
			break;
		}

		case kMsgKeymapUpdated:
			// A key dropped on another in the drawing.
			if (fModule != NULL) {
				fModule->Apply();
				Refresh();
			}
			break;

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - KeyboardModule


KeyboardModule::KeyboardModule()
	:
	fView(NULL),
	fContext(NULL),
	fKeymapCatalog("x-vnd.Haiku-Keymap"),
	fRepeat(NULL),
	fOpenedRate(kb_default_key_repeat_rate),
	fOpenedDelay(kb_default_key_repeat_delay),
	fLoaded(false)
{
}


KeyboardModule::~KeyboardModule()
{
	fCurrent.SetTarget(BMessenger(), NULL);
	delete fRepeat;
}


const char*
KeyboardModule::Description() const
{
	return B_TRANSLATE_COMMENT("Layout, key repeat and modifier keys",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
}


const char*
KeyboardModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"keyboard keymap layout keys repeat delay typing dead modifier shift "
		"control alt option command caps num lock shortcut",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
KeyboardModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (!fLoaded)
		LoadSettings(context);
	fView = new KeyboardView(this);
	return fView;
}


void
KeyboardModule::ClearView(KeyboardView* view)
{
	if (fView == view)
		fView = NULL;
}


/*!	Where a key dropped on another in the drawing is reported (Keymap's
	modification message); none while the page is not shown.
*/
void
KeyboardModule::SetTarget(BMessenger target)
{
	fCurrent.SetTarget(target, target.IsValid()
		? new BMessage(kMsgKeymapUpdated) : NULL);
}


const char*
KeyboardModule::TranslatedKeymapName(const char* name)
{
	// The names are in Keymap's catalog (KeymapNames.h).
	return fKeymapCatalog.GetString(name, "KeymapNames");
}


const char*
KeyboardModule::TranslatedDrawingName(const char* name)
{
	return fKeymapCatalog.GetString(name, "KeyboardLayoutNames");
}


void
KeyboardModule::_Changed()
{
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


/*!	KeymapWindow::_UseKeymap(): saves the keymap as the person's Key_map,
	under its name, and has input_server use it.
*/
void
KeyboardModule::Apply()
{
	entry_ref ref;
	if (current_keymap_ref(ref) != B_OK)
		return;
	fCurrent.SetName(fName.String());
	if (fCurrent.Save(ref) != B_OK)
		return;
	fCurrent.Use();
	_Changed();
}


status_t
KeyboardModule::ChooseKeymap(const entry_ref& ref)
{
	status_t status = fCurrent.Load(ref);
	if (status != B_OK)
		return status;
	fName = keymap_name(ref);
	Apply();
	return B_OK;
}


//! Keymap's B_SAVE_REQUESTED: the keymap under a new name, in use too.
status_t
KeyboardModule::SaveKeymapAs(const entry_ref& ref, const char* name)
{
	fCurrent.SetName(name);
	status_t status = fCurrent.Save(ref);
	if (status != B_OK) {
		fCurrent.SetName(fName.String());
		return status;
	}
	fName = name;
	Apply();
	return B_OK;
}


/*!	0: Alt (default), 1: Ctrl (Windows and Linux), -1: neither, when the
	modifier keys were set otherwise.
*/
int32
KeyboardModule::ShortcutKey()
{
	const key_map& map = fCurrent.Map();
	if (map.left_command_key == kLeftAltKey
		&& map.left_control_key == kLeftCtrlKey) {
		return 0;
	}
	if (map.left_command_key == kLeftCtrlKey
		&& map.left_control_key == kLeftAltKey) {
		return 1;
	}
	return -1;
}


/*!	Keymap's _SwitchShortcutKeys() swaps the Command and Control keys; the
	page sets the chosen side, so a choice also works from neither.
*/
void
KeyboardModule::SetShortcutKey(int32 choice)
{
	if (choice != 0 && choice != 1)
		return;
	key_map& map = fCurrent.Map();
	bool haiku = choice == 0;
	map.left_command_key = haiku ? kLeftAltKey : kLeftCtrlKey;
	map.right_command_key = haiku ? kRightAltKey : kRightCtrlKey;
	map.left_control_key = haiku ? kLeftCtrlKey : kLeftAltKey;
	map.right_control_key = haiku ? kRightCtrlKey : kRightAltKey;
	Apply();
}


bool
KeyboardModule::NumLockAtStart()
{
	return (fCurrent.Map().lock_settings & B_NUM_LOCK) != 0;
}


/*!	The keymap's lock settings (#3801). The keyboard applies new locks at
	once, so Num Lock also turns on or off now.
*/
void
KeyboardModule::SetNumLockAtStart(bool on)
{
	key_map& map = fCurrent.Map();
	if (on)
		map.lock_settings |= B_NUM_LOCK;
	else
		map.lock_settings &= ~(uint32)B_NUM_LOCK;
	Apply();
}


bool
KeyboardModule::DeadKeyOn(int32 index)
{
	BString trigger;
	fCurrent.GetDeadKeyTrigger(kDeadKeys[index], trigger);
	return !trigger.IsEmpty();
}


/*!	Off: the dead key has no trigger (Haiku's "<none>"). On: the trigger of
	the keymap as it was shipped, else the character of the label
	(owner's choice, 18 Dec 2026).
*/
void
KeyboardModule::SetDeadKeyOn(int32 index, bool on)
{
	BString trigger;
	if (on) {
		Keymap shipped;
		if (ShippedKeymap(shipped) == B_OK)
			shipped.GetDeadKeyTrigger(kDeadKeys[index], trigger);
		if (trigger.IsEmpty())
			trigger = kDeadKeyFallback[index];
	}
	fCurrent.SetDeadKeyTrigger(kDeadKeys[index], trigger);
	Apply();
}


//! The chosen keymap as it was shipped, or Haiku's default one.
status_t
KeyboardModule::ShippedKeymap(Keymap& keymap) const
{
	entry_ref ref;
	if (find_keymap(fName.String(), ref) != B_OK
		&& find_keymap(kDefaultKeymapName, ref) != B_OK) {
		return B_ENTRY_NOT_FOUND;
	}
	return keymap.Load(ref);
}


int32
KeyboardModule::RepeatRate() const
{
	return fRepeat != NULL ? fRepeat->KeyboardRepeatRate()
		: kb_default_key_repeat_rate;
}


bigtime_t
KeyboardModule::RepeatDelay() const
{
	return fRepeat != NULL ? fRepeat->KeyboardRepeatDelay()
		: kb_default_key_repeat_delay;
}


void
KeyboardModule::SetRepeatRate(int32 rate)
{
	if (fRepeat == NULL || rate == fRepeat->KeyboardRepeatRate())
		return;
	fRepeat->SetKeyboardRepeatRate(rate);
	_Changed();
}


void
KeyboardModule::SetRepeatDelay(bigtime_t delay)
{
	if (fRepeat == NULL || delay == fRepeat->KeyboardRepeatDelay())
		return;
	fRepeat->SetKeyboardRepeatDelay(delay);
	_Changed();
}


//! The drawing to show: the person's choice, else the computer's.
BString
KeyboardModule::DrawingPath() const
{
	return fDrawing.IsEmpty() ? fAutomaticDrawing : fDrawing;
}


void
KeyboardModule::ChooseDrawing(const char* path)
{
	BString choice(path);
	if (choice == fDrawing)
		return;
	if (write_drawing_choice(choice.String()) == B_OK)
		fDrawing = choice;
	_Changed();
}


status_t
KeyboardModule::LoadSettings(SettingsContext* context)
{
	fContext = context;

	// KeymapWindow: the person's Key_map, else what input_server uses.
	// Both copies are read, never assigned: Keymap's operator= leaves a
	// freed modification message behind when the other one has none.
	entry_ref ref;
	if (current_keymap_ref(ref) == B_OK && fCurrent.Load(ref) == B_OK
		&& fOpened.Load(ref) == B_OK) {
		fName = keymap_name(ref);
	} else {
		fCurrent.SetToCurrent();
		fOpened.SetToCurrent();
		fName = "";
	}
	fOpenedName = fName;

	delete fRepeat;
	fRepeat = new(std::nothrow) KeyboardSettings();
	fOpenedRate = RepeatRate();
	fOpenedDelay = RepeatDelay();

	fDrawing = read_drawing_choice();
	fOpenedDrawing = fDrawing;
	fAutomaticDrawing = automatic_drawing();

	fLoaded = true;
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


status_t
KeyboardModule::SaveSettings(SettingsContext* context)
{
	// Every value is saved when it changes.
	fContext = context;
	return B_OK;
}


/*!	KeymapWindow::_RevertKeymap(): the keymap from when the page was opened
	is saved as Key_map and loaded again (never Keymap's operator=, which
	would drop the modification message), the key repeat and the drawing
	go back too.
*/
status_t
KeyboardModule::RevertSettings(SettingsContext* context)
{
	fContext = context;

	entry_ref ref;
	// Also after Save as… with no key changed: then only the name differs.
	if ((fCurrent != fOpened || fName != fOpenedName)
		&& current_keymap_ref(ref) == B_OK) {
		fOpened.SetName(fOpenedName.String());
		if (fOpened.Save(ref) == B_OK && fCurrent.Load(ref) == B_OK) {
			fName = fOpenedName;
			fCurrent.Use();
		}
	}

	SetRepeatRate(fOpenedRate);
	SetRepeatDelay(fOpenedDelay);
	if (fDrawing != fOpenedDrawing
		&& write_drawing_choice(fOpenedDrawing.String()) == B_OK) {
		fDrawing = fOpenedDrawing;
	}

	_Changed();
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


bool
KeyboardModule::IsModified() const
{
	return fCurrent != fOpened || fName != fOpenedName
		|| RepeatRate() != fOpenedRate || RepeatDelay() != fOpenedDelay
		|| fDrawing != fOpenedDrawing;
}


bool
KeyboardModule::CanApplyDefaults() const
{
	if (RepeatRate() != kb_default_key_repeat_rate
		|| RepeatDelay() != kb_default_key_repeat_delay
		|| !fDrawing.IsEmpty()) {
		return true;
	}
	Keymap shipped;
	return ShippedKeymap(shipped) == B_OK && shipped != fCurrent;
}


/*!	The chosen keymap as it was shipped (swapped keys, modifier keys, dead
	keys, Num Lock and the shortcut key back), Haiku's key repeat, and the
	drawing the computer chooses.
*/
status_t
KeyboardModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;

	entry_ref ref;
	if (find_keymap(fName.String(), ref) == B_OK
		|| find_keymap(kDefaultKeymapName, ref) == B_OK) {
		if (fCurrent.Load(ref) == B_OK) {
			fName = keymap_name(ref);
			Apply();
		}
	}

	SetRepeatRate(kb_default_key_repeat_rate);
	SetRepeatDelay(kb_default_key_repeat_delay);
	if (!fDrawing.IsEmpty() && write_drawing_choice("") == B_OK)
		fDrawing = "";

	_Changed();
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
	return new KeyboardModule();
}


}
