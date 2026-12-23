/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Keyboard shortcuts page (issue #5658, docs/design/
 * mockup-keyboard-shortcuts.html): Haiku's Shortcuts preferences as a
 * Settings page.
 *
 * The page reads and writes ~/config/settings/shortcuts_settings in Haiku's
 * format: one "spec" message per shortcut, made by Haiku's ShortcutsSpec
 * (src/preferences/shortcuts, built into this add-on) from the command, the
 * key and the four modifier states, as ShortcutsWindow::_SaveKeySet() did.
 * input_agent watches that file and reads it again after every change
 * (src/servers/input/InputAgent.cpp), so a change works at once.
 *
 * While the file is missing input_agent runs the R5 default keys
 * (R5DefaultShortcuts.h). The page shows that same list then, and the first
 * change writes it with the change, so no key is lost.
 *
 * Keys are recorded by pressing them, as Haiku's Shortcuts took the key of
 * the selected row from B_KEY_DOWN and B_UNMAPPED_KEY_DOWN. Left and right
 * modifiers are not told apart: a held modifier is ShortcutsSpec's "Either"
 * state, any other "(None)". A shortcut read from an older file keeps its
 * exact states (Left, Right, Both) until new keys are recorded for it.
 */


#include "SettingsFont.h"
#include "SettingsModule.h"

#include <Alert.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <ControlLook.h>
#include <Entry.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <GroupView.h>
#include <InterfaceDefs.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Message.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <OverlayScrollView.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <InputServerTypes.h>
#include <R5Admin.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include "KeyInfos.h"
#include "ParseCommandLine.h"
#include "R5DefaultShortcuts.h"
#include "ShortcutsFilterConstants.h"
#include "ShortcutsSpec.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Keyboard shortcuts"


static const uint32 kMsgSelect = 'ksSl';
static const uint32 kMsgAdd = 'ksAd';
static const uint32 kMsgRemove = 'ksRm';
static const uint32 kMsgKeysRecorded = 'ksKy';
static const uint32 kMsgRecordEnd = 'scre';
static const uint32 kMsgKindProgram = 'ksKp';
static const uint32 kMsgKindCommand = 'ksKc';
static const uint32 kMsgActionText = 'ksTx';
static const uint32 kMsgChoose = 'ksCh';
static const uint32 kMsgChosen = 'ksCd';

static const uint32 kModifierMask = B_SHIFT_KEY | B_CONTROL_KEY
	| B_OPTION_KEY | B_COMMAND_KEY;

// The modifier of each ShortcutsSpec meta column, in the column order of
// ShortcutsSpec.h (shift, control, command, option).
static const uint32 kColumnModifier[ShortcutsSpec::NUM_META_COLUMNS] = {
	B_SHIFT_KEY,
	B_CONTROL_KEY,
	B_COMMAND_KEY,
	B_OPTION_KEY
};

// ShortcutsSpec's states of a meta column (SetupStandardMap() in
// ShortcutsSpec.cpp): (None), Either, Left, Right, Both.
static const int32 kStateNone = 0;
static const int32 kStateEither = 1;
static const int32 kStateCount = 5;

// The Be key code of Escape (KeyInfos.cpp).
static const int32 kEscapeKey = 0x01;


// The plain words of the R5 default keys, in the order of
// R5DefaultShortcuts.h: the name of the key and what it does.
struct DefaultWords {
	const char*	key;
	const char*	action;
};

static const DefaultWords kDefaultWords[] = {
	{ B_TRANSLATE_MARK("Mute"), B_TRANSLATE_MARK("Mute or unmute the sound") },
	{ B_TRANSLATE_MARK("Volume up"), B_TRANSLATE_MARK("Turn the sound up") },
	{ B_TRANSLATE_MARK("Volume down"),
		B_TRANSLATE_MARK("Turn the sound down") },
	{ B_TRANSLATE_MARK("Brightness up"),
		B_TRANSLATE_MARK("Make the screen brighter") },
	{ B_TRANSLATE_MARK("Brightness down"),
		B_TRANSLATE_MARK("Make the screen darker") },
	{ B_TRANSLATE_MARK("Microphone mute"),
		B_TRANSLATE_MARK("Mute or unmute the microphone") },
};

static_assert(sizeof(kDefaultWords) / sizeof(kDefaultWords[0])
		== sizeof(kR5DefaultShortcuts) / sizeof(kR5DefaultShortcuts[0]),
	"one entry of kDefaultWords per R5 default shortcut");


// #pragma mark - Shortcut list


struct Shortcut {
	uint32		key;
	int32		states[ShortcutsSpec::NUM_META_COLUMNS];
	BString		command;
	bool		program;
		// shown as "Open a program"; not written, found again on load

	Shortcut()
		:
		key(0),
		program(true)
	{
		for (int32 i = 0; i < ShortcutsSpec::NUM_META_COLUMNS; i++)
			states[i] = kStateNone;
	}

	bool operator==(const Shortcut& other) const
	{
		if (key != other.key || command != other.command)
			return false;
		for (int32 i = 0; i < ShortcutsSpec::NUM_META_COLUMNS; i++) {
			if (states[i] != other.states[i])
				return false;
		}
		return true;
	}

	bool operator!=(const Shortcut& other) const
	{
		return !(*this == other);
	}

	// The modifiers that must be held, left and right alike.
	uint32 Modifiers() const
	{
		uint32 modifiers = 0;
		for (int32 i = 0; i < ShortcutsSpec::NUM_META_COLUMNS; i++) {
			if (states[i] != kStateNone)
				modifiers |= kColumnModifier[i];
		}
		return modifiers;
	}

	void SetModifiers(uint32 modifiers)
	{
		for (int32 i = 0; i < ShortcutsSpec::NUM_META_COLUMNS; i++) {
			states[i] = (modifiers & kColumnModifier[i]) != 0
				? kStateEither : kStateNone;
		}
	}

	bool IsComplete() const
	{
		return key != 0 && !command.IsEmpty();
	}
};

typedef std::vector<Shortcut> ShortcutList;


static bool
lists_equal(const ShortcutList& a, const ShortcutList& b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); i++) {
		if (a[i] != b[i])
			return false;
	}
	return true;
}


/*!	True when the command is one program without arguments: a single word
	(ParseCommandLine's rules, quotes allowed) that is not one of the
	built-in commands (*Beep, *InsertString, ...) and names a file.
*/
static bool
is_program(const char* command)
{
	if (command == NULL || command[0] == '\0' || command[0] == '*')
		return false;
	int32 argc = 0;
	char** argv = ParseArgvFromString(command, argc);
	bool program = false;
	if (argv != NULL && argc == 1) {
		BEntry entry(argv[0], true);
		program = entry.Exists() && entry.IsFile();
	}
	FreeArgv(argv);
	return program;
}


//! The path of a program command, without quotes.
static BString
program_path(const char* command)
{
	BString path;
	int32 argc = 0;
	char** argv = ParseArgvFromString(command, argc);
	if (argv != NULL && argc >= 1)
		path = argv[0];
	FreeArgv(argv);
	return path;
}


//! A path as one word of a command line (ParseArgvFromString()).
static BString
program_command(const char* path)
{
	BString command(path);
	if (command.FindFirst(' ') >= 0 || command.FindFirst('\t') >= 0) {
		command.ReplaceAll("\"", "\\\"");
		command.Prepend("\"");
		command.Append("\"");
	}
	return command;
}


static ShortcutList
default_shortcuts()
{
	ShortcutList list;
	for (int32 i = 0; i < kR5DefaultShortcutCount; i++) {
		Shortcut shortcut;
		shortcut.key = kR5DefaultShortcuts[i].key;
		shortcut.command = kR5DefaultShortcuts[i].command;
		shortcut.program = false;
		list.push_back(shortcut);
	}
	return list;
}


static status_t
settings_path(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	return path.Append(SHORTCUTS_SETTING_FILE_NAME);
}


/*!	Reads the person's shortcuts. Without a file these are the R5 default
	keys, the list input_agent runs then. Only the fields ShortcutsSpec
	writes for the preferences are read ("command", "key", "mcidx"); the
	archived objects in the file are input_agent's.
*/
static ShortcutList
read_shortcuts()
{
	BPath path;
	if (settings_path(path) != B_OK)
		return ShortcutList();

	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() == B_ENTRY_NOT_FOUND)
		return default_shortcuts();

	ShortcutList list;
	BMessage settings;
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		return list;

	BMessage spec;
	for (int32 i = 0; settings.FindMessage("spec", i, &spec) == B_OK; i++) {
		Shortcut shortcut;
		const char* command;
		if (spec.FindString("command", &command) == B_OK)
			shortcut.command = command;
		int32 key;
		if (spec.FindInt32("key", &key) == B_OK)
			shortcut.key = (uint32)key;
		for (int32 j = 0; j < ShortcutsSpec::NUM_META_COLUMNS; j++) {
			int32 state;
			if (spec.FindInt32("mcidx", j, &state) == B_OK && state >= 0
				&& state < kStateCount) {
				shortcut.states[j] = state;
			}
		}
		shortcut.program = shortcut.command.IsEmpty()
			|| is_program(shortcut.command.String());
		list.push_back(shortcut);
	}
	return list;
}


/*!	Writes the shortcuts as Haiku's ShortcutsWindow::_SaveKeySet() did: one
	ShortcutsSpec archive per shortcut, with the BitFieldTester and the
	CommandActuator that input_agent runs. A shortcut without keys or without
	an action is not written: it could not run.
*/
static status_t
write_shortcuts(const ShortcutList& list)
{
	BPath path;
	status_t status = settings_path(path);
	if (status != B_OK)
		return status;

	ShortcutsSpec::InitializeMetaMaps();

	BMessage settings;
	for (size_t i = 0; i < list.size(); i++) {
		const Shortcut& shortcut = list[i];
		if (!shortcut.IsComplete())
			continue;

		BMessage fields;
		fields.AddString("command", shortcut.command);
		fields.AddInt32("key", (int32)shortcut.key);
		for (int32 j = 0; j < ShortcutsSpec::NUM_META_COLUMNS; j++)
			fields.AddInt32("mcidx", shortcut.states[j]);

		ShortcutsSpec spec(&fields);
		BMessage archive;
		status = spec.Archive(&archive);
		if (status != B_OK)
			return status;
		settings.AddMessage("spec", &archive);
	}

	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	return settings.Flatten(&file);
}


// #pragma mark - Words


/*!	The name of a modifier from the key it is on, as R5's menus name it
	(MenuPrivate::R5ShortcutLabel(), Haiku's key caps): the command
	modifier is Alt on a standard keymap.
*/
static const char*
modifier_name(uint32 keyCode, const char* name)
{
	switch (keyCode) {
		case 0x5c:
		case 0x60:
			return "Ctrl";
		case 0x5d:
		case 0x5f:
			return "Alt";
		case 0x66:
		case 0x67:
			return "Opt";
	}
	return name;
}


static BString
modifiers_text(uint32 modifiers)
{
	key_map* map = NULL;
	char* chars = NULL;
	get_key_map(&map, &chars);

	const char* names[4] = { NULL, NULL, NULL, NULL };
	if ((modifiers & B_SHIFT_KEY) != 0)
		names[0] = "Shift";
	if ((modifiers & B_OPTION_KEY) != 0) {
		names[1] = modifier_name(map != NULL ? map->left_option_key : 0,
			"Opt");
	}
	if ((modifiers & B_CONTROL_KEY) != 0) {
		names[2] = modifier_name(map != NULL ? map->left_control_key : 0,
			"Ctrl");
	}
	if ((modifiers & B_COMMAND_KEY) != 0) {
		names[3] = modifier_name(map != NULL ? map->left_command_key : 0,
			"Alt");
	}
	free(map);
	free(chars);

	BString text;
	for (int32 i = 0; i < 4; i++) {
		if (names[i] == NULL)
			continue;
		text << names[i] << " + ";
	}
	return text;
}


static BString
key_text(uint32 key)
{
	for (int32 i = 0; i < kR5DefaultShortcutCount; i++) {
		if (kR5DefaultShortcuts[i].key == key)
			return B_TRANSLATE_NOCOLLECT(kDefaultWords[i].key);
	}
	if (key > 0 && key <= 0xff) {
		const char* name = GetKeyName(key);
		if (name != NULL)
			return name;
	}
	BString text;
	text.SetToFormat("%s %#" B_PRIx32, B_TRANSLATE("Key"), key);
	return text;
}


static BString
keys_text(const Shortcut& shortcut)
{
	if (shortcut.key == 0)
		return B_TRANSLATE("Not set");
	BString text = modifiers_text(shortcut.Modifiers());
	text << key_text(shortcut.key);
	return text;
}


static BString
action_text(const Shortcut& shortcut)
{
	if (shortcut.command.IsEmpty())
		return B_TRANSLATE("No action yet");

	for (int32 i = 0; i < kR5DefaultShortcutCount; i++) {
		if (shortcut.command == kR5DefaultShortcuts[i].command)
			return B_TRANSLATE_NOCOLLECT(kDefaultWords[i].action);
	}

	BString text;
	if (shortcut.program) {
		BPath path(program_path(shortcut.command.String()).String());
		text = B_TRANSLATE("Open %app%");
		text.ReplaceFirst("%app%",
			path.Leaf() != NULL ? path.Leaf() : shortcut.command.String());
	} else {
		text = B_TRANSLATE("Run: %command%");
		text.ReplaceFirst("%command%", shortcut.command);
	}
	return text;
}


// #pragma mark - Keys field


class KeysField;


/*!	Lets the person's shortcuts wait while the field records, so that a
	combination that is in use comes here instead of running (#5659). When
	input_server does not answer, the field records only free combinations.
*/
static void
set_record_keys(bool record)
{
	BMessage request(IS_R5_RECORD_KEYS);
	request.AddBool("record", record);
	BMessage reply;
	r5_admin_send(BMessenger("application/x-vnd.Be-input_server"), &request,
		&reply, 1000000);
}


/*!	Takes the keys while the field records, before the window: BWindow would
	otherwise use Command and Escape combinations as its own shortcuts.
*/
class KeysFilter : public BMessageFilter {
public:
	KeysFilter(KeysField* field)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
		fField(field)
	{
	}

	virtual	filter_result		Filter(BMessage* message, BHandler** target);

private:
			KeysField*			fField;
};


/*!	The Keys field: click it and press the combination. It sends
	kMsgKeysRecorded with "key" and "modifiers" to its target. Escape alone
	stops without a change.
*/
class KeysField : public BView {
public:
								KeysField(const char* name);

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				WindowActivated(bool active);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();

			void				SetTarget(BMessenger target)
									{ fTarget = target; }
			void				SetText(const char* text);
			void				SetEnabled(bool enabled);
			void				StartRecording();
			void				StopRecording();
			bool				IsRecording() const { return fRecording; }

			// From KeysFilter, while recording.
			bool				TakeKey(BMessage* message);
			void				TakeModifiers(BMessage* message);

private:
			bool				_IsModifierKey(uint32 key) const;

			BMessenger			fTarget;
			BString				fText;
			BString				fHeld;
			KeysFilter*			fFilter;
			key_map*			fKeyMap;
			char*				fKeyChars;
			BMessageRunner*		fEndRunner;
			bool				fRecording;
			bool				fEnabled;
};


filter_result
KeysFilter::Filter(BMessage* message, BHandler** target)
{
	(void)target;
	if (!fField->IsRecording())
		return B_DISPATCH_MESSAGE;

	switch (message->what) {
		case B_KEY_DOWN:
		case B_UNMAPPED_KEY_DOWN:
			fField->TakeKey(message);
			return B_SKIP_MESSAGE;
		case B_KEY_UP:
		case B_UNMAPPED_KEY_UP:
			return B_SKIP_MESSAGE;
		case B_MODIFIERS_CHANGED:
			fField->TakeModifiers(message);
			break;
	}
	return B_DISPATCH_MESSAGE;
}


KeysField::KeysField(const char* name)
	:
	BView(name, B_WILL_DRAW | B_NAVIGABLE | B_FRAME_EVENTS),
	fFilter(NULL),
	fKeyMap(NULL),
	fKeyChars(NULL),
	fEndRunner(NULL),
	fRecording(false),
	fEnabled(true)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
KeysField::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (fFilter == NULL) {
		fFilter = new KeysFilter(this);
		Window()->AddCommonFilter(fFilter);
	}
}


void
KeysField::DetachedFromWindow()
{
	StopRecording();
	if (fFilter != NULL) {
		Window()->RemoveCommonFilter(fFilter);
		delete fFilter;
		fFilter = NULL;
	}
	BView::DetachedFromWindow();
}


void
KeysField::Draw(BRect updateRect)
{
	BRect rect = Bounds();
	rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	uint32 flags = 0;
	if (!fEnabled)
		flags |= BControlLook::B_DISABLED;
	if (fRecording || (IsFocus() && Window()->IsActive()))
		flags |= BControlLook::B_FOCUSED;
	be_control_look->DrawTextControlBorder(this, rect, updateRect, base,
		flags);

	SetHighColor(base);
	FillRect(rect);

	BString text = fRecording
		? (fHeld.IsEmpty() ? BString(B_TRANSLATE("Press the keys…"))
			: BString(fHeld) << "…")
		: fText;
	rgb_color color = ui_color(B_DOCUMENT_TEXT_COLOR);
	if (!fEnabled || fRecording)
		color = tint_color(color, B_DISABLED_LABEL_TINT);
	SetHighColor(color);
	SetLowColor(base);

	font_height height;
	GetFontHeight(&height);
	BString truncated(text);
	TruncateString(&truncated, B_TRUNCATE_END, rect.Width() - 4);
	DrawString(truncated.String(), BPoint(rect.left + 3,
		floorf((rect.top + rect.bottom + height.ascent - height.descent)
			/ 2)));
}


void
KeysField::MouseDown(BPoint where)
{
	(void)where;
	if (!fEnabled)
		return;
	MakeFocus(true);
	StartRecording();
}


void
KeysField::KeyDown(const char* bytes, int32 numBytes)
{
	// Not recording (the field has the focus by Tab): Space or Enter starts.
	if (fEnabled && numBytes == 1
		&& (bytes[0] == B_SPACE || bytes[0] == B_ENTER)) {
		StartRecording();
		return;
	}
	BView::KeyDown(bytes, numBytes);
}


void
KeysField::MakeFocus(bool focus)
{
	BView::MakeFocus(focus);
	if (!focus)
		StopRecording();
	Invalidate();
}


void
KeysField::WindowActivated(bool active)
{
	// Keys pressed in another window are not this field's; a field left
	// waiting would show "Press the keys…" after the person comes back.
	BView::WindowActivated(active);
	if (!active)
		StopRecording();
}


BSize
KeysField::MinSize()
{
	font_height height;
	GetFontHeight(&height);
	float u = be_plain_font->Size() / 12.0f;
	return BSize(roundf(u * 200),
		ceilf(height.ascent + height.descent + height.leading) + 8);
}


BSize
KeysField::MaxSize()
{
	BSize size = MinSize();
	size.width = roundf(size.width * 1.4f);
	return size;
}


void
KeysField::SetText(const char* text)
{
	fText = text;
	Invalidate();
}


void
KeysField::SetEnabled(bool enabled)
{
	if (fEnabled == enabled)
		return;
	fEnabled = enabled;
	if (!enabled)
		StopRecording();
	SetFlags(enabled ? Flags() | B_NAVIGABLE : Flags() & ~B_NAVIGABLE);
	Invalidate();
}


void
KeysField::MessageReceived(BMessage* message)
{
	if (message->what == kMsgRecordEnd)
		StopRecording();
	else
		BView::MessageReceived(message);
}


void
KeysField::StartRecording()
{
	if (fRecording || !fEnabled)
		return;
	free(fKeyMap);
	free(fKeyChars);
	fKeyMap = NULL;
	fKeyChars = NULL;
	get_key_map(&fKeyMap, &fKeyChars);
	fHeld = "";
	fRecording = true;
	set_record_keys(true);
	// input_server records no longer than this, so the field does not either
	BMessage end(kMsgRecordEnd);
	fEndRunner = new BMessageRunner(BMessenger(this), &end,
		kRecordKeysTimeout, 1);
	Invalidate();
}


void
KeysField::StopRecording()
{
	if (!fRecording)
		return;
	fRecording = false;
	delete fEndRunner;
	fEndRunner = NULL;
	set_record_keys(false);
	free(fKeyMap);
	free(fKeyChars);
	fKeyMap = NULL;
	fKeyChars = NULL;
	Invalidate();
}


bool
KeysField::_IsModifierKey(uint32 key) const
{
	if (fKeyMap == NULL)
		return false;
	const uint32 keys[] = {
		fKeyMap->caps_key, fKeyMap->scroll_key, fKeyMap->num_key,
		fKeyMap->left_shift_key, fKeyMap->right_shift_key,
		fKeyMap->left_command_key, fKeyMap->right_command_key,
		fKeyMap->left_control_key, fKeyMap->right_control_key,
		fKeyMap->left_option_key, fKeyMap->right_option_key
	};
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		if (keys[i] != 0 && keys[i] == key)
			return true;
	}
	return false;
}


bool
KeysField::TakeKey(BMessage* message)
{
	int32 key;
	if (message->FindInt32("key", &key) != B_OK || key <= 0)
		return false;
	if (_IsModifierKey((uint32)key))
		return false;

	uint32 modifiers = (uint32)message->GetInt32("modifiers", 0)
		& kModifierMask;
	StopRecording();
	if (key == kEscapeKey && modifiers == 0)
		return true;

	BMessage recorded(kMsgKeysRecorded);
	recorded.AddInt32("key", key);
	recorded.AddInt32("modifiers", (int32)modifiers);
	fTarget.SendMessage(&recorded);
	return true;
}


void
KeysField::TakeModifiers(BMessage* message)
{
	uint32 modifiers = (uint32)message->GetInt32("modifiers", 0)
		& kModifierMask;
	fHeld = modifiers_text(modifiers);
	Invalidate();
}


// #pragma mark - View


class ShortcutsModule;


class ShortcutsView : public BGroupView {
public:
								ShortcutsView(ShortcutsModule* module);
	virtual						~ShortcutsView();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				ApplyList(const ShortcutList& list);

private:
			int32				_Selected() const;
			bool				_BoxValid() const;
			void				_Select(int32 index);
			void				_UpdateBox();
			void				_KeysRecorded(int32 key, uint32 modifiers);
			void				_SetKind(bool program);
			void				_ActionTextChanged();
			void				_ProgramChosen(BMessage* message);

			ShortcutsModule*	fModule;
			ShortcutList		fList;
			BColumnListView*	fListView;
			BButton*			fAddButton;
			BButton*			fRemoveButton;
			BBox*				fBox;
			BStringView*		fBoxTitle;
			BStringView*		fKeysLabel;
			KeysField*			fKeysField;
			BStringView*		fKeysHint;
			BStringView*		fActionLabel;
			BPopUpMenu*			fKindMenu;
			BMenuField*			fKindField;
			BMenuItem*			fProgramItem;
			BMenuItem*			fCommandItem;
			BTextControl*		fActionText;
			BButton*			fChooseButton;
			BFilePanel*			fFilePanel;
			int32				fBoxIndex;
				// the shortcut the box shows
			bool				fUpdating;
};


class ShortcutsModule : public SettingsModule {
public:
								ShortcutsModule();

	virtual	const char*			Identifier() const { return "shortcuts"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Keyboard shortcuts"); }
	virtual	const char*			Category() const { return "personalization"; }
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

			const ShortcutList&	Current() const { return fCurrent; }
			void				Change(const ShortcutList& list);
			void				ClearView(ShortcutsView* view);

private:
			status_t			_Apply(const ShortcutList& list);

			ShortcutsView*		fView;
			SettingsContext*	fContext;
			ShortcutList		fOriginal;
			ShortcutList		fCurrent;
			bool				fLoaded;
};


ShortcutsView::ShortcutsView(ShortcutsModule* module)
	:
	BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fFilePanel(NULL),
	fBoxIndex(-1),
	fUpdating(false)
{
	float u = be_plain_font->Size() / 12.0f;

	fListView = new BColumnListView("shortcuts", B_WILL_DRAW | B_NAVIGABLE,
		B_FANCY_BORDER, false);
	fListView->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	fListView->SetSortingEnabled(false);
	fListView->SetSelectionMessage(new BMessage(kMsgSelect));
	fListView->AddColumn(new BStringColumn(B_TRANSLATE("Shortcut"),
		roundf(u * 200), roundf(u * 80), roundf(u * 600), B_TRUNCATE_END), 0);
	fListView->AddColumn(new BStringColumn(B_TRANSLATE("Action"),
		roundf(u * 440), roundf(u * 80), roundf(u * 2000), B_TRUNCATE_END),
		1);
	fListView->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(u * 120)));

	fAddButton = new BButton("add", B_TRANSLATE("Add shortcut"),
		new BMessage(kMsgAdd));
	fRemoveButton = new BButton("remove", B_TRANSLATE("Remove"),
		new BMessage(kMsgRemove));

	fKeysLabel = new BStringView("keys label", B_TRANSLATE("Keys:"));
	fKeysField = new KeysField("keys");
	// Its slot is wider than its largest size; keep it under the action menu.
	fKeysField->SetExplicitAlignment(
		BAlignment(B_ALIGN_LEFT, B_ALIGN_VERTICAL_CENTER));
	fKeysHint = new BStringView("keys hint",
		B_TRANSLATE("Click and press the keys. Esc cancels."));
	fKeysHint->SetHighUIColor(B_PANEL_TEXT_COLOR, B_DISABLED_LABEL_TINT);
	fKeysHint->SetTruncation(B_TRUNCATE_END);
	fKeysHint->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));

	fActionLabel = new BStringView("action label", B_TRANSLATE("Action:"));
	fKindMenu = new BPopUpMenu("kind");
	fProgramItem = new BMenuItem(B_TRANSLATE("Open an app"),
		new BMessage(kMsgKindProgram));
	fCommandItem = new BMenuItem(B_TRANSLATE("Run a command"),
		new BMessage(kMsgKindCommand));
	fKindMenu->AddItem(fProgramItem);
	fKindMenu->AddItem(fCommandItem);
	fKindField = new BMenuField("kind", NULL, fKindMenu);
	fActionText = new BTextControl("action", NULL, "",
		new BMessage(kMsgActionText));
	fChooseButton = new BButton("choose", B_TRANSLATE("Choose…"),
		new BMessage(kMsgChoose));

	fBox = new BBox("selected shortcut");
	fBoxTitle = r5_settings_box_title(B_TRANSLATE("Shortcut"));
	fBox->SetLabel(fBoxTitle);
	BGroupView* inner = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(inner)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(fKeysLabel, 0, 0)
			.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING, 1, 0)
				.Add(fKeysField)
				.Add(fKeysHint, 1.0f)
				.End()
			.Add(fActionLabel, 0, 1)
			.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1, 1)
				.Add(fKindField, 0.0f)
				.Add(fActionText, 1.0f)
				.Add(fChooseButton, 0.0f)
				.End()
			.SetColumnWeight(1, 1.0f)
			.End();
	fBox->AddChild(inner);

	BLayoutBuilder::Group<>(this)
		.Add(new BAppearanceKit::BOverlayScrollView("shortcuts scroll",
			fListView, 0, false, true, B_NO_BORDER), 1.0f)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.Add(fAddButton)
			.Add(fRemoveButton)
			.AddGlue()
			.End()
		.Add(fBox, 0.0f);

	if (fModule != NULL)
		ApplyList(fModule->Current());
}


ShortcutsView::~ShortcutsView()
{
	delete fFilePanel;
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
ShortcutsView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fListView->SetTarget(this);
	fAddButton->SetTarget(this);
	fRemoveButton->SetTarget(this);
	fKindMenu->SetTargetForItems(this);
	fActionText->SetTarget(this);
	fChooseButton->SetTarget(this);
	fKeysField->SetTarget(BMessenger(this));
}


void
ShortcutsView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSelect:
			if (!fUpdating) {
				fKeysField->StopRecording();
				// An action typed for the shortcut the box showed is kept;
				// BTextControl sends its message only later.
				_ActionTextChanged();
				_UpdateBox();
			}
			break;

		case kMsgAdd:
		{
			_ActionTextChanged();
			ShortcutList list = fList;
			list.push_back(Shortcut());
			fModule->Change(list);
			_Select((int32)fList.size() - 1);
			fKeysField->MakeFocus(true);
			fKeysField->StartRecording();
			break;
		}

		case kMsgRemove:
		{
			_ActionTextChanged();
			int32 index = _Selected();
			if (index < 0 || index >= (int32)fList.size())
				break;
			ShortcutList list = fList;
			list.erase(list.begin() + index);
			fModule->Change(list);
			if (!fList.empty())
				_Select(std::min(index, (int32)fList.size() - 1));
			break;
		}

		case kMsgKeysRecorded:
		{
			int32 key;
			int32 modifiers;
			if (message->FindInt32("key", &key) == B_OK
				&& message->FindInt32("modifiers", &modifiers) == B_OK) {
				_KeysRecorded(key, (uint32)modifiers);
			}
			break;
		}

		case kMsgKindProgram:
			_SetKind(true);
			break;

		case kMsgKindCommand:
			_SetKind(false);
			break;

		case kMsgActionText:
			_ActionTextChanged();
			break;

		case kMsgChoose:
		{
			if (fFilePanel == NULL) {
				BMessenger target(this);
				fFilePanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
					B_FILE_NODE, false, new BMessage(kMsgChosen));
				BPath apps;
				if (find_directory(B_SYSTEM_APPS_DIRECTORY, &apps) == B_OK)
					fFilePanel->SetPanelDirectory(apps.Path());
			}
			fFilePanel->Show();
			break;
		}

		case kMsgChosen:
			_ProgramChosen(message);
			break;

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
ShortcutsView::ApplyList(const ShortcutList& list)
{
	// Revert and Defaults replace the list: stop waiting for keys first.
	fKeysField->StopRecording();
	int32 selected = _Selected();
	fUpdating = true;
	fList = list;
	fListView->Clear();
	for (size_t i = 0; i < fList.size(); i++) {
		BRow* row = new BRow();
		row->SetField(new BStringField(keys_text(fList[i]).String()), 0);
		row->SetField(new BStringField(action_text(fList[i]).String()), 1);
		fListView->AddRow(row);
	}
	if (selected >= (int32)fList.size())
		selected = (int32)fList.size() - 1;
	if (selected >= 0) {
		BRow* row = fListView->RowAt(selected);
		if (row != NULL)
			fListView->AddToSelection(row);
	}
	fUpdating = false;
	_UpdateBox();
}


int32
ShortcutsView::_Selected() const
{
	BRow* row = fListView->CurrentSelection();
	if (row == NULL)
		return -1;
	return fListView->IndexOf(row);
}


bool
ShortcutsView::_BoxValid() const
{
	return fBoxIndex >= 0 && fBoxIndex < (int32)fList.size();
}


void
ShortcutsView::_Select(int32 index)
{
	BRow* row = fListView->RowAt(index);
	if (row == NULL)
		return;
	fUpdating = true;
	fListView->DeselectAll();
	fListView->AddToSelection(row);
	fListView->ScrollTo(row);
	fUpdating = false;
	_UpdateBox();
}


void
ShortcutsView::_UpdateBox()
{
	int32 index = _Selected();
	bool selected = index >= 0 && index < (int32)fList.size();
	fBoxIndex = selected ? index : -1;

	fRemoveButton->SetEnabled(selected);
	fKeysField->SetEnabled(selected);
	fKindField->SetEnabled(selected);
	fActionText->SetEnabled(selected);

	if (!selected) {
		fBoxTitle->SetText(B_TRANSLATE("Shortcut"));
		fKeysField->SetText("");
		fActionText->SetText("");
		fProgramItem->SetMarked(true);
		fChooseButton->SetEnabled(false);
		return;
	}

	const Shortcut& shortcut = fList[index];
	BString keys = keys_text(shortcut);
	fBoxTitle->SetText(keys.String());
	fKeysField->SetText(keys.String());
	if (shortcut.program) {
		fProgramItem->SetMarked(true);
		fActionText->SetText(
			program_path(shortcut.command.String()).String());
	} else {
		fCommandItem->SetMarked(true);
		fActionText->SetText(shortcut.command.String());
	}
	fChooseButton->SetEnabled(shortcut.program);
	// The button's own state: this also runs while the page is hidden.
	if (fChooseButton->IsHidden(fChooseButton) == shortcut.program) {
		if (shortcut.program)
			fChooseButton->Show();
		else
			fChooseButton->Hide();
	}
}


/*!	New keys for the selected shortcut. A combination that another shortcut
	already has asks whether to replace that one.
*/
void
ShortcutsView::_KeysRecorded(int32 key, uint32 modifiers)
{
	if (!_BoxValid())
		return;
	int32 index = fBoxIndex;

	ShortcutList list = fList;
	for (int32 i = 0; i < (int32)list.size(); i++) {
		if (i == index || list[i].key != (uint32)key
			|| list[i].Modifiers() != modifiers) {
			continue;
		}

		Shortcut probe;
		probe.key = (uint32)key;
		probe.SetModifiers(modifiers);
		BString text(B_TRANSLATE("%keys% is already used for \"%action%\". "
			"Use it for this instead?"));
		text.ReplaceFirst("%keys%", keys_text(probe));
		text.ReplaceFirst("%action%", action_text(list[i]));
		BAlert* alert = new BAlert(B_TRANSLATE("Keyboard shortcuts"),
			text.String(), B_TRANSLATE("Cancel"), B_TRANSLATE("Replace"),
			NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		if (alert->Go() != 1)
			return;

		list.erase(list.begin() + i);
		if (i < index)
			index--;
		break;
	}

	list[index].key = (uint32)key;
	list[index].SetModifiers(modifiers);
	fModule->Change(list);
	_Select(index);
}


void
ShortcutsView::_SetKind(bool program)
{
	if (!_BoxValid())
		return;
	int32 index = fBoxIndex;
	if (fList[index].program == program)
		return;

	ShortcutList list = fList;
	Shortcut& shortcut = list[index];
	shortcut.program = program;
	// The text stays; a program path becomes one word of a command line.
	if (program) {
		shortcut.command = program_command(
			program_path(shortcut.command.String()).String());
	}
	fModule->Change(list);
}


void
ShortcutsView::_ActionTextChanged()
{
	if (!_BoxValid())
		return;
	int32 index = fBoxIndex;

	ShortcutList list = fList;
	Shortcut& shortcut = list[index];
	BString text(fActionText->Text());
	text.Trim();
	shortcut.command = shortcut.program
		? program_command(text.String()) : text;
	if (shortcut.command == fList[index].command)
		return;
	fModule->Change(list);
}


void
ShortcutsView::_ProgramChosen(BMessage* message)
{
	entry_ref ref;
	if (message->FindRef("refs", &ref) != B_OK)
		return;
	BPath path(&ref);
	if (path.InitCheck() != B_OK)
		return;
	fActionText->SetText(path.Path());
	_ActionTextChanged();
}


// #pragma mark - Module


ShortcutsModule::ShortcutsModule()
	:
	fView(NULL),
	fContext(NULL),
	fLoaded(false)
{
	// The key names of the keymap (KeyInfos.cpp), as Haiku's Shortcuts
	// main() does.
	InitKeyIndices();
}


const char*
ShortcutsModule::Description() const
{
	return B_TRANSLATE_COMMENT(
		"Keyboard shortcuts for apps and commands",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
}


const char*
ShortcutsModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"shortcut shortcuts hotkey key keys keyboard combination program "
		"command volume brightness mute",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
ShortcutsModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (!fLoaded) {
		fCurrent = read_shortcuts();
		fOriginal = fCurrent;
		fLoaded = true;
	}
	fView = new ShortcutsView(this);
	return fView;
}


void
ShortcutsModule::ClearView(ShortcutsView* view)
{
	if (fView == view)
		fView = NULL;
}


void
ShortcutsModule::Change(const ShortcutList& list)
{
	fCurrent = list;
	if (fView != NULL)
		fView->ApplyList(fCurrent);
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
	else
		_Apply(fCurrent);
}


status_t
ShortcutsModule::_Apply(const ShortcutList& list)
{
	status_t status = write_shortcuts(list);
	if (status != B_OK) {
		BString text(B_TRANSLATE("Couldn't save the keyboard shortcuts: "
			"%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Keyboard shortcuts"),
			text.String(), B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
			B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
	}
	return status;
}


status_t
ShortcutsModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	fCurrent = read_shortcuts();
	fOriginal = fCurrent;
	fLoaded = true;
	if (fView != NULL)
		fView->ApplyList(fCurrent);
	return B_OK;
}


status_t
ShortcutsModule::SaveSettings(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	return _Apply(fCurrent);
}


status_t
ShortcutsModule::RevertSettings(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	fCurrent = fOriginal;
	if (fView != NULL)
		fView->ApplyList(fCurrent);
	return _Apply(fCurrent);
}


bool
ShortcutsModule::IsModified() const
{
	return !lists_equal(fCurrent, fOriginal);
}


bool
ShortcutsModule::CanApplyDefaults() const
{
	return !lists_equal(fCurrent, default_shortcuts());
}


status_t
ShortcutsModule::ApplyDefaults(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	fCurrent = default_shortcuts();
	if (fView != NULL)
		fView->ApplyList(fCurrent);
	return _Apply(fCurrent);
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
	return new ShortcutsModule();
}


}
