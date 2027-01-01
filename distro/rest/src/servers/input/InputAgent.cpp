/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	input_agent: the input helper of one person, run as that person.

	input_server runs as uid 0 and stays on its own desktop
	(docs/MULTIUSER.md). Login starts this program for each person, as that
	person, on their desktop. It registers with input_server over the admin
	port, where the kernel names its uid. It does two things for the person
	on screen, and nothing for anybody else:

	- It shows the bottom line of an input method (Haiku's
	  BottomlineWindow). input_server sends the input method events of the
	  person on screen to their own agent only, and types the confirmed text
	  itself.
	- It runs the person's keyboard shortcuts (the Shortcuts preferences,
	  ~/config/settings/shortcuts_settings). Haiku ran them in the
	  shortcut_catcher filter inside input_server, so a shortcut started a
	  program as uid 0, and any program could hand that filter an archived
	  object to run. Here the agent reads the person's own file and gives
	  input_server only plain data: the key and a table of the modifier
	  states that match. When a key event matches, input_server sends it
	  here; the agent runs the shortcut as the person and gives back the
	  events it made (typed keys, mouse moves). input_server takes those only
	  from the agent of the person on screen, and never on Sign in, the lock
	  or the administrator prompt.
	- It starts the person's screen saver. input_server's screen_saver
	  filter still notices that nobody typed or moved the mouse, with the
	  person's settings sent from here, and asks this agent to start
	  /boot/system/bin/screen_blanker. Haiku started it from input_server, as
	  uid 0, by signature.
*/


#include <Application.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <PathFinder.h>
#include <PathMonitor.h>
#include <Roster.h>
#include <StringList.h>

#include <R5Admin.h>

#include <fcntl.h>
#include <new>
#include <string.h>
#include <strings.h>
#include <syslog.h>
#include <unistd.h>

#include <vector>

#include "BitFieldTesters.h"
#include "BottomlineWindow.h"
#include "CommandActuators.h"
#include "InputServerTypes.h"
#include "KeyInfos.h"
#include "R5DefaultShortcuts.h"
#include "ScreenSaverSettings.h"
#include "ShortcutsFilterConstants.h"


static const char* kSignature = "application/x-vnd.R5OS-input_agent";
static const char* kInputServerSignature = "application/x-vnd.Be-input_server";

static const uint32 kMsgShortcutsChanged = 'Isch';


struct Shortcut {
	int32				key;
	BitFieldTester*		tester;
	CommandActuator*	actuator;
};


class InputAgentApp : public BApplication {
public:
								InputAgentApp();
	virtual						~InputAgentApp();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

private:
			bool				_FromInputServer(const BMessage* message);
			void				_Register();
			void				_LoadShortcuts();
			void				_DeleteShortcuts();
			void				_LoadDefaultShortcuts();
			void				_HandleInputMethodEvent(BMessage* event);
			void				_HandleShortcut(BMessage* event);
			void				_StartScreenSaver();

			BottomlineWindow*	fWindow;
			BPath				fSettingsPath;
			ScreenSaverSettings	fScreenSaverSettings;
			std::vector<Shortcut> fShortcuts;
			int32				fSerial;
			uint8				fToken[kAgentTokenSize];
			bool				fHasToken;
};


InputAgentApp::InputAgentApp()
	:
	BApplication(kSignature),
	fWindow(NULL),
	fSerial(0),
	fHasToken(false)
{
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd >= 0) {
		fHasToken = read(fd, fToken, sizeof(fToken)) == (ssize_t)sizeof(fToken);
		close(fd);
	}
}


InputAgentApp::~InputAgentApp()
{
	_DeleteShortcuts();
}


void
InputAgentApp::ReadyToRun()
{
	InitKeyIndices();

	// The person's own settings: this program runs as that person.
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &fSettingsPath) == B_OK)
		fSettingsPath.Append(SHORTCUTS_SETTING_FILE_NAME);
	if (fSettingsPath.InitCheck() == B_OK) {
		BPrivate::BPathMonitor::StartWatching(fSettingsPath.Path(),
			B_WATCH_STAT | B_WATCH_FILES_ONLY, be_app_messenger);
	}
	_LoadShortcuts();
	fScreenSaverSettings.Load();
	BPrivate::BPathMonitor::StartWatching(
		fScreenSaverSettings.Path().Path(),
		B_WATCH_STAT | B_WATCH_FILES_ONLY, be_app_messenger);

	// input_server forgets the agent when it restarts: register again.
	be_roster->StartWatching(be_app_messenger, B_REQUEST_LAUNCHED);
	_Register();
}


void
InputAgentApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_INPUT_METHOD_EVENT:
			if (_FromInputServer(message))
				_HandleInputMethodEvent(message);
			break;

		case B_KEY_DOWN:
		case B_KEY_UP:
		case B_UNMAPPED_KEY_DOWN:
		case B_UNMAPPED_KEY_UP:
			if (_FromInputServer(message))
				_HandleShortcut(message);
			break;

		case B_PATH_MONITOR:
		{
			// Any program can write to this port, so this only makes the
			// agent read its own files again.
			_LoadShortcuts();
			fScreenSaverSettings.Load();
			_Register();
			break;
		}

		case IS_R5_START_SCREEN_SAVER:
			if (_FromInputServer(message))
				_StartScreenSaver();
			break;

		case B_SOME_APP_LAUNCHED:
		{
			const char* signature;
			if (message->FindString("be:signature", &signature) == B_OK
				&& strcasecmp(signature, kInputServerSignature) == 0) {
				_Register();
			}
			break;
		}

		default:
			BApplication::MessageReceived(message);
			break;
	}
}


/*!	True when \a message carries the token this agent gave input_server.
	Another program can write to this port, but it cannot read the token:
	it went to input_server over the admin port.
*/
bool
InputAgentApp::_FromInputServer(const BMessage* message)
{
	if (!fHasToken)
		return false;
	const void* data;
	ssize_t size;
	if (message->FindData(kAgentTokenField, B_RAW_TYPE, &data, &size) != B_OK
		|| size != (ssize_t)kAgentTokenSize) {
		return false;
	}
	uint8 difference = 0;
	for (int32 i = 0; i < kAgentTokenSize; i++)
		difference |= ((const uint8*)data)[i] ^ fToken[i];
	return difference == 0;
}


void
InputAgentApp::_Register()
{
	BMessenger inputServer(kInputServerSignature);
	if (!inputServer.IsValid() || !fHasToken)
		return;

	BMessage request(IS_R5_REGISTER_INPUT_AGENT);
	request.AddMessenger("messenger", be_app_messenger);
	request.AddData(kAgentTokenField, B_RAW_TYPE, fToken, sizeof(fToken));
	request.AddInt32("serial", fSerial);
	request.AddInt32("saver_flags", fScreenSaverSettings.TimeFlags());
	request.AddInt64("saver_blank_time", fScreenSaverSettings.BlankTime());
	request.AddInt32("saver_blank_corner",
		fScreenSaverSettings.BlankCorner());
	request.AddInt32("saver_never_corner",
		fScreenSaverSettings.NeverBlankCorner());

	uint8 table[kShortcutModifierTableSize];
	for (size_t i = 0; i < fShortcuts.size(); i++) {
		memset(table, 0, sizeof(table));
		for (uint32 state = 0; state < kShortcutModifierStates; state++) {
			if (fShortcuts[i].tester->IsMatching(
					r5_shortcut_modifiers_for_index(state))) {
				table[state / 8] |= 1 << (state % 8);
			}
		}
		request.AddInt32("key", fShortcuts[i].key);
		request.AddData("modifiers", B_RAW_TYPE, table, sizeof(table), true,
			fShortcuts.size());
	}

	BMessage reply;
	status_t status = r5_admin_send(inputServer, &request, &reply, 2000000);
	if (status == B_OK)
		status = reply.GetInt32("status", B_ERROR);
	if (status != B_OK) {
		syslog(LOG_WARNING, "input_agent: registering with input_server "
			"failed: %s\n", strerror(status));
	}
}


void
InputAgentApp::_DeleteShortcuts()
{
	for (size_t i = 0; i < fShortcuts.size(); i++) {
		delete fShortcuts[i].tester;
		delete fShortcuts[i].actuator;
	}
	fShortcuts.clear();
}


/*!	The shortcuts of a person without shortcuts_settings
	(R5DefaultShortcuts.h): the volume, brightness and microphone keys, with
	no modifier pressed, as the Shortcuts preferences would write them.
*/
void
InputAgentApp::_LoadDefaultShortcuts()
{
	const uint32 modifiers = B_SHIFT_KEY | B_CONTROL_KEY | B_OPTION_KEY
		| B_COMMAND_KEY;
	for (int32 i = 0; i < kR5DefaultShortcutCount; i++) {
		CommandActuator* actuator
			= CreateCommandActuator(kR5DefaultShortcuts[i].command);
		if (actuator == NULL)
			continue;
		BitFieldTester* tester = new(std::nothrow) HasBitsFieldTester(0,
			modifiers);
		if (tester == NULL) {
			delete actuator;
			continue;
		}
		Shortcut shortcut = { (int32)kR5DefaultShortcuts[i].key, tester,
			actuator };
		fShortcuts.push_back(shortcut);
	}
}


/*!	Reads the person's shortcuts, as KeyCommandMap did in input_server
	(FILE_UPDATED), but in this program, as the person.
*/
void
InputAgentApp::_LoadShortcuts()
{
	_DeleteShortcuts();
	// A new serial: an event input_server matched against the old list is
	// not run against the new one.
	fSerial++;

	if (fSettingsPath.InitCheck() != B_OK)
		return;

	BFile file(fSettingsPath.Path(), B_READ_ONLY);
	if (file.InitCheck() == B_ENTRY_NOT_FOUND) {
		// Nobody made the file yet: the keys of the keyboard still work.
		_LoadDefaultShortcuts();
		return;
	}
	BMessage settings;
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		return;

	BStringList trackerAddOns;
	BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY, "Tracker",
		trackerAddOns);

	BMessage spec;
	for (int32 i = 0; settings.FindMessage("spec", i, &spec) == B_OK; i++) {
		if (fShortcuts.size() >= kMaxShortcuts) {
			syslog(LOG_WARNING, "input_agent: only the first %d shortcuts "
				"are used\n", (int)kMaxShortcuts);
			break;
		}

		int32 key;
		BMessage testerMessage;
		BMessage actuatorMessage;
		if (spec.FindInt32("key", &key) != B_OK
			|| spec.FindMessage("act", &actuatorMessage) != B_OK
			|| spec.FindMessage("modtester", &testerMessage) != B_OK) {
			continue;
		}

		// Tracker runs the shortcuts of its own add-ons.
		BString command;
		if (spec.FindString("command", &command) == B_OK) {
			bool trackerAddOn = false;
			for (int32 j = 0; j < trackerAddOns.CountStrings(); j++) {
				if (command.StartsWith(trackerAddOns.StringAt(j))) {
					trackerAddOn = true;
					break;
				}
			}
			if (trackerAddOn)
				continue;
		}

		// The person's own file, in the person's own program.
		BArchivable* archive = instantiate_object(&testerMessage);
		BitFieldTester* tester = dynamic_cast<BitFieldTester*>(archive);
		if (tester == NULL) {
			delete archive;
			continue;
		}
		archive = instantiate_object(&actuatorMessage);
		CommandActuator* actuator = dynamic_cast<CommandActuator*>(archive);
		if (actuator == NULL) {
			delete archive;
			delete tester;
			continue;
		}

		Shortcut shortcut = { key, tester, actuator };
		fShortcuts.push_back(shortcut);
	}
}


void
InputAgentApp::_HandleInputMethodEvent(BMessage* event)
{
	int32 opcode;
	if (event->FindInt32("be:opcode", &opcode) != B_OK)
		return;

	if (opcode == B_INPUT_METHOD_STOPPED) {
		if (fWindow != NULL) {
			fWindow->PostMessage(B_QUIT_REQUESTED);
			fWindow = NULL;
		}
		return;
	}

	if (fWindow == NULL && opcode == B_INPUT_METHOD_STARTED)
		fWindow = new(std::nothrow) BottomlineWindow();
	if (fWindow == NULL)
		return;

	// input_server types the confirmed text; the key presses made here are
	// not used.
	event->RemoveName(kAgentTokenField);
	EventList keyEvents;
	fWindow->HandleInputMethodEvent(event, keyEvents);
	for (int32 i = 0; i < keyEvents.CountItems(); i++)
		delete keyEvents.ItemAt(i);
}


/*!	A key event that matched one of this person's shortcuts. As
	ShortcutsServerFilter::Filter() and CommandExecutor did in input_server:
	the shortcut either keeps the key event, replaces it with the events it
	made, or swallows it; and it may run something afterwards (start a
	program, send a message), here as the person.
*/
void
InputAgentApp::_HandleShortcut(BMessage* event)
{
	int32 index;
	int32 serial;
	if (event->FindInt32(kShortcutIndexField, &index) != B_OK
		|| event->FindInt32(kShortcutSerialField, &serial) != B_OK
		|| serial != fSerial || index < 0
		|| index >= (int32)fShortcuts.size()) {
		return;
	}

	BMessage mouse(B_MOUSE_MOVED);
	BPoint where;
	if (event->FindPoint(kShortcutWhereField, &where) == B_OK)
		mouse.AddPoint("where", where);
	mouse.AddInt32("buttons", event->GetInt32(kShortcutButtonsField, 0));

	BMessage key(*event);
	key.RemoveName(kAgentTokenField);
	key.RemoveName(kShortcutIndexField);
	key.RemoveName(kShortcutSerialField);
	key.RemoveName(kShortcutWhereField);
	key.RemoveName(kShortcutButtonsField);

	CommandActuator* actuator = fShortcuts[index].actuator;
	BList newEvents;
	void* asyncData = NULL;
	filter_result result = actuator->KeyEvent(&key, &newEvents, &asyncData,
		&mouse);

	// input_server's _FilterEvent(): new events replace the key event when
	// the result is B_DISPATCH_MESSAGE; B_SKIP_MESSAGE drops both.
	BMessage inject(IS_R5_INJECT_INPUT_EVENTS);
	if (result == B_DISPATCH_MESSAGE) {
		if (newEvents.CountItems() == 0)
			inject.AddMessage("event", &key);
		for (int32 i = 0; i < newEvents.CountItems()
				&& i < kMaxInjectedEvents; i++) {
			inject.AddMessage("event", (BMessage*)newEvents.ItemAt(i));
		}
	}
	for (int32 i = 0; i < newEvents.CountItems(); i++)
		delete (BMessage*)newEvents.ItemAt(i);

	if (inject.HasMessage("event")) {
		BMessenger inputServer(kInputServerSignature);
		BMessage reply;
		r5_admin_send(inputServer, &inject, &reply, 1000000);
	}

	if (asyncData != NULL)
		actuator->KeyEventAsync(&key, asyncData);
}


/*!	By path, not by signature: anybody can change which program a
	signature starts (the application hint).
*/
void
InputAgentApp::_StartScreenSaver()
{
	if (be_roster->IsRunning(SCREEN_BLANKER_SIG))
		return;
	BPath path;
	if (find_directory(B_SYSTEM_BIN_DIRECTORY, &path) != B_OK
		|| path.Append("screen_blanker") != B_OK) {
		return;
	}
	entry_ref ref;
	if (get_ref_for_path(path.Path(), &ref) != B_OK)
		return;
	status_t status = be_roster->Launch(&ref);
	if (status != B_OK && status != B_ALREADY_RUNNING) {
		syslog(LOG_WARNING, "input_agent: starting the screen saver failed: "
			"%s\n", strerror(status));
	}
}


int
main()
{
	InputAgentApp app;
	app.Run();
	return 0;
}
