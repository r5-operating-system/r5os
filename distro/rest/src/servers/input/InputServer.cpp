/*
 * Copyright 2002-2013 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "InputServer.h"
#include "InputServerTypes.h"
#include "BottomlineWindow.h"
#include "MethodReplicant.h"

#include <driver_settings.h>
#include <keyboard_mouse_driver.h>
#include <R5Admin.h>
#include <safemode_defs.h>
#include <drivers/safemode_settings.h>

#include <AppServerLink.h>
#include <MessagePrivate.h>
#include <ObjectListPrivate.h>
#include <RosterPrivate.h>

#include <Autolock.h>
#include <Deskbar.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Message.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <MessageRunner.h>
// SPDX-SnippetEnd
#include <OS.h>
#include <Path.h>
#include <Roster.h>
#include <String.h>

#include <stdio.h>
#include <strings.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <syslog.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <errno.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <image.h>
#include <pwd.h>
#include <unistd.h>

#include <DataIO.h>
#include <touchpad_settings.h>
#include <touchscreen_settings.h>
// SPDX-SnippetEnd

#include "SystemKeymap.h"
	// this is an automatically generated file

#include <ServerProtocol.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "R5PointerMove.h"
#include "R5TouchScreenPlace.h"

#include <R5TouchEvents.h>
// SPDX-SnippetEnd

using std::nothrow;


// Global InputServer member variables.

InputServer* gInputServer;

BList InputServer::gInputFilterList;
BLocker InputServer::gInputFilterListLocker("is_filter_queue_sem");

BList InputServer::gInputMethodList;
BLocker InputServer::gInputMethodListLocker("is_method_queue_sem");

KeymapMethod InputServer::gKeymapMethod;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static BLocker sEventStateLocker("is_event_state");
static BLocker sInputStateLocker("is_input_state");
static thread_id sEventLoopThread = -1;
// Display step 4 (docs/DISPLAY-CORE.md): fFrame is the whole desktop, which
// may be more than one screen. A device with absolute coordinates (touch
// screen, tablet) maps onto the main screen.
static BRect sMainFrame(0, 0, 799, 599);
// Where the pointer was put at start: while it is still there, it was not
// moved, and a new screen layout puts it in the middle of the main screen.
static BPoint sStartPosition(-1, -1);
// Every screen from the last IS_SCREEN_BOUNDS_UPDATED (#4760): where it is
// on the desktop, in client coordinates, and app_server's id for it. A new
// layout keeps the pointer on the screen it was on.
static const int32 kMaxScreens = 16;
static BRect sScreenFrames[kMaxScreens];
static int32 sScreenIds[kMaxScreens];
static int32 sScreenCount = 0;
// Display scaling (docs/design/SCALING.md): the pointer moves in pixels, and
// so do fMousePos and every frame above. Programs count in logical units:
// "where" is logical for the filters, the input methods and
// set_mouse_position(), and kRealWhereField carries the exact pixel through
// them. With every screen at 1 there is no such field and nothing is
// converted.
// Under sInputStateLocker.
static bool sScaled = false;
static float sScreenScales[kMaxScreens];
static BRect sScreenLogical[kMaxScreens];
static const char* kRealWhereField = "_r5_real_where";
// Which screen is part of the computer and how large each one is, for a touch
// screen (docs/design/TOUCH.md, 2). Under sInputStateLocker.
static r5_touch_screen_info sTouchScreens[kMaxScreens];
// What the person on screen chose for them. Under sInputStateLocker.
static r5_touchscreen_settings sTouchSettings;
// The buttons of the last mouse event, for a shortcut that clicks
// (input_agent). Under sInputStateLocker.
static int32 sMouseButtons = 0;
// BKeymap's limit for the characters of a keymap (audit R19).
static const uint32 kMaxKeymapCharsSize = 16 * 1024;
// The sender of an admin request, as the kernel named it, stamped by
// _AdminRequest() for MessageReceived() (with this start's secret).
static const char* kStampUidField = "_r5_is_sender_uid";
static const char* kStampGidField = "_r5_is_sender_gid";
static const char* kStampTeamField = "_r5_is_sender_team";
static const char* kStampSecretField = "_r5_is_sender_secret";
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The keymap and the touchpad settings, under a home (home layout, 9 Dec
// 2026: the person on screen, else uid 0's own).
static const char* kKeymapRelative = "config/settings/Key_map";
static const char* kTouchpadRelative = "config/settings/" TOUCHPAD_SETTINGS_FILE;
static const char* kTouchscreenRelative
	= "config/settings/" TOUCHSCREEN_SETTINGS_FILE;
// for either file
static const size_t kMaxTouchpadSettingsSize = 64 * 1024;
// Posted by _AdminRequest() to the looper: the person on screen changed.
static const uint32 kMsgSettingsUid = 'Irsu';
// SPDX-SnippetEnd


extern "C" _EXPORT BView* instantiate_deskbar_item();


// #pragma mark - InputDeviceListItem


InputDeviceListItem::InputDeviceListItem(BInputServerDevice& serverDevice,
		const input_device_ref& device)
	:
	fServerDevice(&serverDevice),
	fDevice(),
	fRunning(false)
{
	fDevice.name = strdup(device.name);
	fDevice.type = device.type;
	fDevice.cookie = device.cookie;
}


InputDeviceListItem::~InputDeviceListItem()
{
	free(fDevice.name);
}


void
InputDeviceListItem::Start()
{
	PRINT(("  Starting: %s\n", fDevice.name));
	status_t err = fServerDevice->Start(fDevice.name, fDevice.cookie);
	if (err != B_OK) {
		PRINTERR(("      error: %s (%" B_PRIx32 ")\n", strerror(err), err));
	}
	fRunning = err == B_OK;
}


void
InputDeviceListItem::Stop()
{
	PRINT(("  Stopping: %s\n", fDevice.name));
	fServerDevice->Stop(fDevice.name, fDevice.cookie);
	fRunning = false;
}


void
InputDeviceListItem::Control(uint32 code, BMessage* message)
{
	fServerDevice->Control(fDevice.name, fDevice.cookie, code, message);
}


bool
InputDeviceListItem::HasName(const char* name) const
{
	if (name == NULL)
		return false;

	return !strcmp(name, fDevice.name);
}


bool
InputDeviceListItem::HasType(input_device_type type) const
{
	return type == fDevice.type;
}


bool
InputDeviceListItem::Matches(const char* name, input_device_type type) const
{
	if (name != NULL)
		return HasName(name);

	return HasType(type);
}


//	#pragma mark -


InputServer::InputServer()
	:
	BApplication(INPUTSERVER_SIGNATURE),
	fKeyboardID(0),
	fInputDeviceListLocker("input server device list"),
	fKeyboardSettings(),
	fMouseSettings(),
	fChars(NULL),
	fScreen(B_MAIN_SCREEN_ID),
	fEventQueueLock("input server event queue"),
	fReplicantMessenger(NULL),
	fInputMethodWindow(NULL),
	fInputMethodAware(false),
	fCursorSem(-1),
	fAppServerPort(-1),
	fAppServerTeam(-1),
	fCursorArea(-1),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fAdminPort(-1),
	fPointerGuarded(0),
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fInputMethodLineLock("input method line"),
	fInputMethodUid(0),
	fInputMethodLineShown(false),
	fScreenSaverHoldSerial(0),
	fScreenSaverHoldTime(0),
	fRecordTeam(-1),
	fRecordEnd(0),
	fRecordKey(0),
	fRecordStopping(false),
	fGuardKnown(0),
	fStampReady(false),
	fInjectedButtons(false),
	fRealEventLock("input server real events"),
	fNextRealEvent(0),
	fRandomFD(-1),
	fRandomUsed(sizeof(fRandomPool)),
	fSettingsUid(0),
	fTouchpadLock("input server touchpad settings"),
	fPadBlockerThreshold(kDefaultTouchpadSettings.padblocker_threshold)
// SPDX-SnippetEnd
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Without a secret no stamped request is trusted: every request then
	// counts as nobody's (fails closed).
	{
		int fd = open("/dev/urandom", O_RDONLY);
		if (fd >= 0) {
			fStampReady = read(fd, fStampSecret, sizeof(fStampSecret))
				== (ssize_t)sizeof(fStampSecret);
			close(fd);
		}
		if (!fStampReady)
			syslog(LOG_ERR, "input_server: no random secret, requests are "
				"refused\n");
	}
	// The ids of real events (_MarkRealEvent()). Without them a uid 0
	// window takes no key and no click (fails closed).
	for (int32 i = 0; i < kMaxRealEvents; i++)
		fRealEvents[i].sent = 0;
	fRandomFD = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fCursorBuffer = NULL;
	if (r5_admin_port_start("input_server admin", &InputServer::_AdminRequest,
			this, &fAdminPort) != B_OK) {
		fAdminPort = -1;
	}
// SPDX-SnippetEnd
	CALLED();
	gInputServer = this;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// uid 0's touchpad settings until Login names a person (#5195); the
	// touchpads and the padblocker filter ask for them.
	{
		BMessage touchpad;
		_ReadTouchpadSettings(touchpad);
		_SetTouchpadSettings(touchpad);
	}
// SPDX-SnippetEnd

	set_thread_priority(find_thread(NULL), B_URGENT_DISPLAY_PRIORITY);
		// elevate priority for client interaction

	_StartEventLoop();

	_InitKeyboardMouseStates();

	fAddOnManager = new(std::nothrow) ::AddOnManager();
	if (fAddOnManager != NULL) {
		// We need to Run() the AddOnManager looper after having loaded
		// the initial add-ons, otherwise we may deadlock when the looper
		// thread for some reason already receives node monitor notifications
		// while we are still locked ourselves and are executing LoadState()
		// at the same time (which may lock the add-on looper thread).
		// NOTE: At first sight this may look like we may loose node monitor
		// notifications while the thread is not yet running, but in fact those
		// message should just pile up and be processed later.
		fAddOnManager->LoadState();
		fAddOnManager->Run();
	}

	BMessenger messenger(this);
	BRoster().StartWatching(messenger, B_REQUEST_LAUNCHED);
}


InputServer::~InputServer()
{
	CALLED();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fAdminPort >= 0) {
		r5_admin_port_stop(fAdminPort);
		fAdminPort = -1;
	}
// SPDX-SnippetEnd
	if (fAddOnManager->Lock())
		fAddOnManager->Quit();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fEventLooperPort >= 0) {
		delete_port(fEventLooperPort);
		fEventLooperPort = -1;
	}
	if (sEventLoopThread >= B_OK) {
		status_t dummy;
		wait_for_thread(sEventLoopThread, &dummy);
		sEventLoopThread = -1;
	}

	_ReleaseInput(NULL);
	delete[] fChars;
// SPDX-SnippetEnd
}


void
InputServer::ArgvReceived(int32 argc, char** argv)
{
	CALLED();

	if (argc == 2 && strcmp(argv[1], "-q") == 0) {
		PRINT(("InputServer::ArgvReceived - Restarting ...\n"));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// "input_server -q" from anybody restarted it, and a restarted
		// input_server forgot the pointer guard of the administrator
		// prompt. Only uid 0 may restart it.
		if (!_SenderIsSystem(CurrentMessage())) {
			syslog(LOG_WARNING, "input_server: refused -q from a program "
				"that is not uid 0\n");
			return;
		}
		BMessage quit(B_QUIT_REQUESTED);
		_PostLocal(&quit);
// SPDX-SnippetEnd
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The screen \a point is on, or the nearest one; -1 before app_server told
	where they are. sInputStateLocker held.
*/
static int32
nearest_screen(const BRect* frames, BPoint point)
{
	int32 best = -1;
	float bestDistance = 0;
	for (int32 i = 0; i < sScreenCount; i++) {
		float x = max_c(frames[i].left, min_c(frames[i].right, point.x));
		float y = max_c(frames[i].top, min_c(frames[i].bottom, point.y));
		float distance = (x - point.x) * (x - point.x)
			+ (y - point.y) * (y - point.y);
		if (best < 0 || distance < bestDistance) {
			best = i;
			bestDistance = distance;
		}
	}
	return best;
}


/*!	The logical unit a pixel belongs to, as app_server says it
	(r5_scale_map::UnitX(), src/servers/app/R5Scale.h).
*/
static BPoint
real_to_logical(BPoint real)
{
	int32 index = sScaled ? nearest_screen(sScreenFrames, real) : -1;
	if (index < 0)
		return real;
	BPoint from = sScreenFrames[index].LeftTop();
	BPoint to = sScreenLogical[index].LeftTop();
	float scale = sScreenScales[index];
	return BPoint(
		to.x + ceil((floor(real.x - from.x) + 0.5) / scale) - 1,
		to.y + ceil((floor(real.y - from.y) + 0.5) / scale) - 1);
}


//!	The first pixel of a logical unit (r5_scale_map::EdgeX()).
static BPoint
logical_to_real(BPoint logical)
{
	int32 index = sScaled ? nearest_screen(sScreenLogical, logical) : -1;
	if (index < 0)
		return logical;
	BPoint from = sScreenLogical[index].LeftTop();
	BPoint to = sScreenFrames[index].LeftTop();
	float scale = sScreenScales[index];
	return BPoint(
		to.x + floor(floor(logical.x - from.x) * scale + 0.5),
		to.y + floor(floor(logical.y - from.y) * scale + 0.5));
}


static void
set_point(BMessage* message, const char* name, BPoint point)
{
	if (message->ReplacePoint(name, point) != B_OK)
		message->AddPoint(name, point);
}


// SPDX-SnippetEnd
void
InputServer::_InitKeyboardMouseStates()
{
	CALLED();
	// This is where we determine the screen resolution from the app_server and
	// find the center of the screen
	// fMousePos is then set to the center of the screen.

	fFrame = fScreen.Frame();
	if (fFrame == BRect(0, 0, 0, 0))
		fFrame = BRect(0, 0, 799, 599);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	sMainFrame = fFrame;
// SPDX-SnippetEnd
	fMousePos = BPoint((int32)((fFrame.right + 1) / 2),
		(int32)((fFrame.bottom + 1) / 2));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	sStartPosition = fMousePos;
	syslog(LOG_INFO, "input_server: screen %d,%d %dx%d, pointer starts at"
		" %d,%d\n", (int)fFrame.left, (int)fFrame.top,
		(int)fFrame.IntegerWidth() + 1, (int)fFrame.IntegerHeight() + 1,
		(int)fMousePos.x, (int)fMousePos.y);
// SPDX-SnippetEnd

	memset(&fKeyInfo, 0, sizeof(fKeyInfo));

	if (_LoadKeymap() != B_OK)
		_LoadSystemKeymap();

	BMessage msg(B_MOUSE_MOVED);
	HandleSetMousePosition(&msg, &msg);

	fActiveMethod = &gKeymapMethod;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	True when \a offset is a string of \a chars: its length byte and that
	many bytes after it lie within \a charsSize.
*/
static bool
keymap_offset_is_sane(int32 offset, const char* chars, uint32 charsSize)
{
	if (offset < 0 || (uint32)offset >= charsSize)
		return false;
	return (uint32)offset + 1 + (uint8)chars[offset] <= charsSize;
}


/*!	True when the keymap \a keys (host byte order) with \a chars can be used
	as it is: version 3 (BKeymap's), the modifier keys real key codes, and
	every offset in the nine maps and the five dead key tables a string
	within \a charsSize (keymap_offset_is_sane()). Offset 0, which most keys
	without a character use, is checked too: the readers read chars[0].
*/
static bool
keymap_is_sane(const key_map& keys, const char* chars, uint32 charsSize)
{
	if (keys.version != 3 || chars == NULL || charsSize == 0
		|| charsSize > kMaxKeymapCharsSize) {
		return false;
	}

	const uint32 modifierKeys[] = {
		keys.caps_key, keys.scroll_key, keys.num_key, keys.left_shift_key,
		keys.right_shift_key, keys.left_command_key, keys.right_command_key,
		keys.left_control_key, keys.right_control_key, keys.left_option_key,
		keys.right_option_key, keys.menu_key
	};
	for (size_t i = 0; i < sizeof(modifierKeys) / sizeof(modifierKeys[0]);
			i++) {
		if (modifierKeys[i] >= 128)
			return false;
	}

	const int32* maps[] = {
		keys.control_map, keys.option_caps_shift_map, keys.option_caps_map,
		keys.option_shift_map, keys.option_map, keys.caps_shift_map,
		keys.caps_map, keys.shift_map, keys.normal_map
	};
	for (size_t map = 0; map < sizeof(maps) / sizeof(maps[0]); map++) {
		for (int32 key = 0; key < 128; key++) {
			if (!keymap_offset_is_sane(maps[map][key], chars, charsSize))
				return false;
		}
	}

	const int32* deadKeys[] = {
		keys.acute_dead_key, keys.grave_dead_key, keys.circumflex_dead_key,
		keys.dieresis_dead_key, keys.tilde_dead_key
	};
	for (size_t table = 0; table < sizeof(deadKeys) / sizeof(deadKeys[0]);
			table++) {
		for (int32 i = 0; i < 32; i++) {
			if (!keymap_offset_is_sane(deadKeys[table][i], chars, charsSize))
				return false;
		}
	}
	return true;
}
// SPDX-SnippetEnd


status_t
InputServer::_LoadKeymap()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// input_server runs as uid 0, and its settings folder may belong to a
	// person: the file is opened without following a symbolic link (audit
	// R10; a link to a secret file would come back from get_key_map()), and
	// its size is checked before it is used (audit R19).
	// Since the home layout of 9 Dec 2026 it is the Key_map of the person
	// on screen (_SettingsHome()), which the Keymap preference wrote; before
	// the first Sign in uid 0's own. r5_admin_read_home_file() follows
	// no link anywhere from the home down and takes only a regular file of
	// the owner of the home (or of root).
	BString home;
	bool person = _SettingsHome(home);
	BMallocIO file;
	const size_t maxSize
		= sizeof(key_map) + sizeof(uint32) + kMaxKeymapCharsSize;
	status_t status = r5_admin_read_home_file(person ? home.String() : NULL,
		kKeymapRelative, file, maxSize);
	if (person && status == B_ENTRY_NOT_FOUND) {
		// No keymap chosen yet: the one of Sign in, as before the layout,
		// when everyone used the same file.
		status = r5_admin_read_home_file(NULL, kKeymapRelative, file,
			maxSize);
	}
	if (status != B_OK)
		return status;

	key_map keys;
	uint32 charsSize;
	char* chars = NULL;
	status = B_BAD_VALUE;
	if (file.Read(&keys, sizeof(keys)) == (ssize_t)sizeof(keys)
		&& file.Read(&charsSize, sizeof(charsSize))
			== (ssize_t)sizeof(charsSize)) {
		charsSize = B_BENDIAN_TO_HOST_INT32(charsSize);
		// Haiku's keymaps are a few KiB (BKeymap allows 16 KiB).
		if (charsSize > 0 && charsSize <= kMaxKeymapCharsSize) {
			chars = new(std::nothrow) char[charsSize];
			if (chars == NULL)
				status = B_NO_MEMORY;
			else if (file.Read(chars, charsSize) == (ssize_t)charsSize)
				status = B_OK;
		}
	}
	if (status != B_OK) {
		delete[] chars;
		return status;
	}

	for (uint32 i = 0; i < sizeof(keys) / 4; i++)
		((uint32*)&keys)[i] = B_BENDIAN_TO_HOST_INT32(((uint32*)&keys)[i]);

	// The file may be a person's (review C follow-up): get_key_map(),
	// BKeymap and the keyboard add-on index the characters by these
	// offsets without a check, so a bad one would crash input_server or
	// type its memory. The caller falls back to the system keymap.
	if (!keymap_is_sane(keys, chars, charsSize)) {
		syslog(LOG_WARNING, "input_server: refused a damaged keymap, using "
			"the system keymap\n");
		delete[] chars;
		return B_BAD_DATA;
	}

	fKeys = keys;
	delete[] fChars;
	fChars = chars;
	fCharsSize = charsSize;
	return B_OK;
// SPDX-SnippetEnd
}


status_t
InputServer::_LoadSystemKeymap()
{
	delete[] fChars;
	fKeys = kSystemKeymap;
	fCharsSize = kSystemKeyCharsSize;
	fChars = new (nothrow) char[fCharsSize];
	if (fChars == NULL)
		return B_NO_MEMORY;

	memcpy(fChars, kSystemKeyChars, fCharsSize);

	// TODO: why are we doing this?
	return _SaveKeymap(true);
}


status_t
InputServer::_SaveKeymap(bool isDefault)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Written without following a symbolic link (audit R10): a link in a
	// settings folder a person owns must not make uid 0 write elsewhere.
	key_map keys = fKeys;
	for (uint32 i = 0; i < sizeof(keys) / sizeof(uint32); i++)
		((uint32*)&keys)[i] = B_HOST_TO_BENDIAN_INT32(((uint32*)&keys)[i]);
	uint32 size = B_HOST_TO_BENDIAN_INT32(fCharsSize);

	BMallocIO data;
	if (data.Write(&keys, sizeof(keys)) != (ssize_t)sizeof(keys)
		|| data.Write(&size, sizeof(size)) != (ssize_t)sizeof(size)
		|| data.Write(fChars, fCharsSize) != (ssize_t)fCharsSize)
		return B_NO_MEMORY;

	BString home;
	if (_SettingsHome(home)) {
		// The person on screen (home layout, 9 Dec 2026): a new file that
		// belongs to them, written by r5_admin_replace_home_file(). The
		// system keymap that _LoadSystemKeymap() falls back to is not
		// written into their home. The name the Keymap preference gave
		// the keymap is kept.
		if (isDefault)
			return B_OK;
		char name[B_FILE_NAME_LENGTH];
		ssize_t nameSize = -1;
		int old = r5_admin_open_nofollow(home.String(), kKeymapRelative,
			O_RDONLY);
		if (old >= 0) {
			nameSize = fs_read_attr(old, "keymap:name", B_STRING_TYPE, 0,
				name, sizeof(name) - 1);
			close(old);
		}
		status_t status = r5_admin_replace_home_file(home.String(),
			kKeymapRelative, data.Buffer(), data.BufferLength(), 0644);
		if (status == B_OK && nameSize > 0) {
			name[nameSize] = '\0';
			int fd = r5_admin_open_nofollow(home.String(), kKeymapRelative,
				O_WRONLY);
			if (fd >= 0) {
				fs_write_attr(fd, "keymap:name", B_STRING_TYPE, 0, name,
					strlen(name) + 1);
				close(fd);
			}
		}
		return status;
	}

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return B_BAD_VALUE;

	int fd = r5_admin_open_nofollow(path.Path(), "Key_map",
		O_WRONLY | O_CREAT | O_TRUNC, 0, 0644);
	if (fd < 0) {
		status_t error = errno;
		PRINTERR(("error %s\n", strerror(error)));
		return error;
	}

	status_t status = B_OK;
	if (write(fd, data.Buffer(), data.BufferLength())
			!= (ssize_t)data.BufferLength())
		status = B_IO_ERROR;

	// don't bother reporting an error if this fails, since this isn't fatal
	// the keymap will still be functional, and will just be identified as
	// (Current) in prefs instead of its actual name
	if (status == B_OK && isDefault) {
		fs_write_attr(fd, "keymap:name", B_STRING_TYPE, 0, kSystemKeymapName,
			strlen(kSystemKeymapName) + 1);
	}
	close(fd);
	return status;
// SPDX-SnippetEnd
}


bool
InputServer::QuitRequested()
{
	CALLED();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Anybody could send B_QUIT_REQUESTED (audit, quit hole). The
	// registrar's shutdown and input_server's own -q are uid 0.
	BMessage* current = CurrentMessage();
	if (current != NULL && !_SenderIsSystem(current)) {
		syslog(LOG_WARNING, "input_server: refused a quit from a program "
			"that is not uid 0\n");
		return false;
	}
// SPDX-SnippetEnd
	if (!BApplication::QuitRequested())
		return false;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	{
		BMessage shuttingDown(SYSTEM_SHUTTING_DOWN);
		_PostLocal(&shuttingDown);
	}
// SPDX-SnippetEnd

	bool shutdown = false;
	CurrentMessage()->FindBool("_shutdown_", &shutdown);

	// Don't actually quit when the system is being shutdown
	if (shutdown) {
		return false;
	} else {
		fAddOnManager->SaveState();

		delete_port(fEventLooperPort);
			// the event looper thread will exit after this
		fEventLooperPort = -1;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (sEventLoopThread >= B_OK) {
			status_t dummy;
			wait_for_thread(sEventLoopThread, &dummy);
			sEventLoopThread = -1;
		}
// SPDX-SnippetEnd
		return true;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	input_server ends only through QuitRequested(): BApplication::Quit()
	posts _QUIT_ when another thread calls it, and none does.
*/
void
InputServer::DispatchMessage(BMessage* message, BHandler* handler)
{
	if (message->what == _QUIT_) {
		syslog(LOG_WARNING, "input_server: refused to end\n");
		return;
	}
	BApplication::DispatchMessage(message, handler);
}
// SPDX-SnippetEnd


void
InputServer::ReadyToRun()
{
	CALLED();

	// say hello to the app_server

	BPrivate::AppServerLink link;
	link.StartMessage(AS_REGISTER_INPUT_SERVER);
	link.Flush();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

	// Haiku #13754: USB/PS2 add-ons often register before the HID driver is
	// ready after first boot. Retry Start() a few times.
	BMessage retry(IS_RETRY_UNSTARTED_DEVICES);
	retry.AddInt32("attempt", 0);
	// A BMessageRunner's message reaches the looper without a sender:
	// input_server's own mark says it is ours (r5_admin_mark_local()).
	r5_admin_mark_local(&retry);
	BMessageRunner::StartSending(this, &retry, 2000000, 1);
// SPDX-SnippetEnd
}


status_t
InputServer::_AcquireInput(BMessage& message, BMessage& reply)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BAutolock _(sEventStateLocker);
	_ReleaseInput(&message);

	// TODO: it currently just gets everything we have
	area_id area;
	if (message.FindInt32("cursor area", &area) == B_OK) {
		// try to clone the area
		fCursorBuffer = NULL;

		fCursorSem = create_sem(0, "cursor semaphore");
		if (fCursorSem >= B_OK) {
			fCursorArea = clone_area("input server cursor", (void**)&fCursorBuffer,
				B_ANY_ADDRESS, B_READ_AREA | B_WRITE_AREA, area);
			if (fCursorArea < B_OK) {
				delete_sem(fCursorSem);
				fCursorSem = -1;
				fCursorBuffer = NULL;
			}
		}
	}
// SPDX-SnippetEnd

	if (message.FindInt32("remote team", &fAppServerTeam) != B_OK)
		fAppServerTeam = -1;

	fAppServerPort = create_port(200, "input server target");
	if (fAppServerPort < B_OK) {
		_ReleaseInput(&message);
		return fAppServerPort;
	}

	reply.AddBool("has keyboard", true);
	reply.AddBool("has mouse", true);
	reply.AddInt32("event port", fAppServerPort);

	if (fCursorBuffer != NULL) {
		// cursor shared buffer is supported
		reply.AddInt32("cursor semaphore", fCursorSem);
	}

	return B_OK;
}


void
InputServer::_ReleaseInput(BMessage* /*message*/)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BAutolock _(sEventStateLocker);

	fCursorBuffer = NULL;
	if (fCursorSem >= 0) {
		delete_sem(fCursorSem);
		fCursorSem = -1;
	}
	if (fCursorArea >= 0) {
		delete_area(fCursorArea);
		fCursorArea = -1;
	}

	if (fAppServerPort >= 0) {
		delete_port(fAppServerPort);
		fAppServerPort = -1;
	}
	fAppServerTeam = -1;
// SPDX-SnippetEnd
}


void
InputServer::MessageReceived(BMessage* message)
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (r5_admin_port_reply(message, fAdminPort))
		return;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Who may ask what (docs/MULTIUSER.md; audit R7 and R15). The sender is
	// the one the kernel named on the admin port (_Sender()), never the
	// reply address. What comes straight to the public port has no sender:
	// key info is zeros there, and every change is refused.
	{
		status_t refused = B_OK;
		switch (message->what) {
			case IS_GET_MOUSE_TYPE:
			case IS_GET_MOUSE_ACCELERATION:
			case IS_GET_KEY_REPEAT_DELAY:
			case IS_GET_MODIFIER_KEY:
			case IS_GET_MOUSE_SPEED:
			case IS_GET_MOUSE_MAP:
			case IS_GET_KEYBOARD_ID:
			case IS_GET_CLICK_SPEED:
			case IS_GET_KEY_REPEAT_RATE:
			case IS_GET_KEY_MAP:
			case IS_R5_GET_MOUSE_WHEEL:
			{
				// The Handle*() calls change a setting when its field is
				// there, also for a question: a question keeps only the
				// fields a question has.
				BStringList names;
				char* name;
				type_code type;
				for (int32 i = 0; message->GetInfo(B_ANY_TYPE, i, &name,
						&type) == B_OK; i++) {
					if (strcmp(name, "mouse_name") != 0
						&& strcmp(name, "modifier") != 0)
						names.Add(name);
				}
				for (int32 i = 0; i < names.CountStrings(); i++)
					message->RemoveName(names.StringAt(i).String());
				break;
			}

			case IS_GET_KEY_INFO:
			case IS_GET_MODIFIERS:
			case IS_FIND_DEVICES:
			case IS_IS_DEVICE_RUNNING:
				// HandleGetKeyInfo() and HandleGetModifiers() decide who
				// sees the keys.
				break;

			case IS_SET_MOUSE_TYPE:
			case IS_SET_MOUSE_ACCELERATION:
			case IS_SET_KEY_REPEAT_DELAY:
			case IS_SET_MODIFIER_KEY:
			case IS_SET_KEYBOARD_LOCKS:
			case IS_SET_MOUSE_SPEED:
			case IS_SET_MOUSE_MAP:
			case IS_SET_CLICK_SPEED:
			case IS_SET_KEY_REPEAT_RATE:
			case IS_RESTORE_KEY_MAP:
			case IS_SET_METHOD:
			case IS_FOCUS_IM_AWARE_VIEW:
			case IS_R5_SET_MOUSE_WHEEL:
			case IS_R5_SET_TOUCHSCREEN_SETTINGS:
			case IS_UNFOCUS_IM_AWARE_VIEW:
			case IS_CONTROL_DEVICES:
			case IS_METHOD_REGISTER:
				if (!_MayChangeSettings(message))
					refused = B_NOT_ALLOWED;
				break;

			case IS_SET_MOUSE_POSITION:
				// The person on screen, once Login said whether the
				// administrator prompt guards the pointer.
				if (!_SenderIsSystem(message)
					&& (!_MayChangeSettings(message)
						|| atomic_get(&fGuardKnown) == 0)) {
					refused = B_NOT_ALLOWED;
				}
				break;

			case IS_WATCH_DEVICES:
			{
				// Only a messenger of the sender's own team.
				r5_admin_sender sender;
				BMessenger target;
				if (!_Sender(message, sender)
					|| message->FindMessenger("target", &target) != B_OK
					|| target.Team() != sender.team) {
					refused = B_NOT_ALLOWED;
				}
				break;
			}

			case IS_START_DEVICE:
			case IS_STOP_DEVICE:
			{
				r5_admin_sender sender;
				if (!_Sender(message, sender)
					|| (sender.uid != 0 && !r5_admin_sender_elevated(sender)))
					refused = B_NOT_ALLOWED;
				break;
			}

			case SYSTEM_SHUTTING_DOWN:
			case IS_RETRY_UNSTARTED_DEVICES:
			case IS_SAVE_SETTINGS:
			case IS_SAVE_KEYMAP:
			case IS_SET_KEYBOARD_ID:
			case kMsgSettingsUid:
				// The keyboard ID comes only from the keyboard add-on, in
				// this team, which marks it. The saves come only from
				// input_server itself (_SaveLater()), after a change that
				// was allowed; the person on screen only from its admin
				// port (Login).
				if (!_SenderIsSystem(message))
					refused = B_NOT_ALLOWED;
				break;

			case IS_ACQUIRE_INPUT:
			case IS_RELEASE_INPUT:
			case IS_SCREEN_BOUNDS_UPDATED:
			{
				// Only app_server takes the input stream and the cursor,
				// and says where the screens are.
				r5_admin_sender sender;
				if (!_Sender(message, sender) || sender.uid != 0
					|| !_TeamRuns(sender.team,
						"/boot/system/servers/app_server")) {
					refused = B_NOT_ALLOWED;
				} else if (message->what == IS_ACQUIRE_INPUT) {
					message->RemoveName("remote team");
					message->AddInt32("remote team", sender.team);
				}
				break;
			}
		}
		if (refused != B_OK) {
			syslog(LOG_WARNING, "input_server: refused %.4s\n",
				(char*)&message->what);
			BMessage refusal;
			refusal.AddInt32("status", refused);
			message->SendReply(&refusal);
			return;
		}
	}
// SPDX-SnippetEnd

	BMessage reply;
	status_t status = B_OK;

	PRINT(("%s what:%c%c%c%c\n", __PRETTY_FUNCTION__, (char)(message->what >> 24),
		(char)(message->what >> 16), (char)(message->what >> 8), (char)message->what));

	switch (message->what) {
		case IS_SET_METHOD:
			HandleSetMethod(message);
			break;
		case IS_GET_MOUSE_TYPE:
			status = HandleGetSetMouseType(message, &reply);
			break;
		case IS_SET_MOUSE_TYPE:
			status = HandleGetSetMouseType(message, &reply);
			break;
		case IS_GET_MOUSE_ACCELERATION:
			status = HandleGetSetMouseAcceleration(message, &reply);
			break;
		case IS_SET_MOUSE_ACCELERATION:
			status = HandleGetSetMouseAcceleration(message, &reply);
			break;
		case IS_GET_KEY_REPEAT_DELAY:
			status = HandleGetSetKeyRepeatDelay(message, &reply);
			break;
		case IS_SET_KEY_REPEAT_DELAY:
			status = HandleGetSetKeyRepeatDelay(message, &reply);
			break;
		case IS_GET_KEY_INFO:
			status = HandleGetKeyInfo(message, &reply);
			break;
		case IS_GET_MODIFIERS:
			status = HandleGetModifiers(message, &reply);
			break;
		case IS_GET_MODIFIER_KEY:
			status = HandleGetModifierKey(message, &reply);
			break;
		case IS_SET_MODIFIER_KEY:
			status = HandleSetModifierKey(message, &reply);
			break;
		case IS_SET_KEYBOARD_LOCKS:
			status = HandleSetKeyboardLocks(message, &reply);
			break;
		case IS_GET_MOUSE_SPEED:
			status = HandleGetSetMouseSpeed(message, &reply);
			break;
		case IS_SET_MOUSE_SPEED:
			status = HandleGetSetMouseSpeed(message, &reply);
			break;
		case IS_SET_MOUSE_POSITION:
			status = HandleSetMousePosition(message, &reply);
			break;
		case IS_GET_MOUSE_MAP:
			status = HandleGetSetMouseMap(message, &reply);
			break;
		case IS_SET_MOUSE_MAP:
			status = HandleGetSetMouseMap(message, &reply);
			break;
		case IS_GET_KEYBOARD_ID:
			status = HandleGetSetKeyboardID(message, &reply);
			break;
		case IS_SET_KEYBOARD_ID:
			status = HandleGetSetKeyboardID(message, &reply);
			break;
		case IS_GET_CLICK_SPEED:
			status = HandleGetSetClickSpeed(message, &reply);
			break;
		case IS_SET_CLICK_SPEED:
			status = HandleGetSetClickSpeed(message, &reply);
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case IS_R5_GET_MOUSE_WHEEL:
		case IS_R5_SET_MOUSE_WHEEL:
			status = _HandleGetSetMouseWheel(message, &reply);
			break;
		case IS_R5_SET_TOUCHSCREEN_SETTINGS:
		{
			BMessage settings;
			status = message->FindMessage("settings", &settings);
			if (status == B_OK)
				_SetTouchscreenSettings(settings);
			break;
		}
// SPDX-SnippetEnd
		case IS_GET_KEY_REPEAT_RATE:
			status = HandleGetSetKeyRepeatRate(message, &reply);
			break;
		case IS_SET_KEY_REPEAT_RATE:
			status = HandleGetSetKeyRepeatRate(message, &reply);
			break;
		case IS_GET_KEY_MAP:
			status = HandleGetSetKeyMap(message, &reply);
			break;
		case IS_RESTORE_KEY_MAP:
			status = HandleGetSetKeyMap(message, &reply);
			break;
		case IS_FOCUS_IM_AWARE_VIEW:
			status = HandleFocusUnfocusIMAwareView(message, &reply);
			break;
		case IS_UNFOCUS_IM_AWARE_VIEW:
			status = HandleFocusUnfocusIMAwareView(message, &reply);
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case IS_RETRY_UNSTARTED_DEVICES:
		{
			int32 attempt = 0;
			message->FindInt32("attempt", &attempt);

			int32 pending = 0;
			{
				BAutolock lock(fInputDeviceListLocker);
				for (int32 i = 0; i < fInputDeviceList.CountItems(); i++) {
					InputDeviceListItem* item
						= (InputDeviceListItem*)fInputDeviceList.ItemAt(i);
					if (item == NULL || item->Running())
						continue;
					item->Start();
					if (item->Running()) {
						_DeviceStarted(*item);
						BMessage notify(IS_NOTIFY_DEVICE);
						notify.AddBool("started", true);
						notify.AddString("name", item->Name());
						notify.AddInt32("type", item->Type());
						fAddOnManager->PostMessage(&notify);
					} else
						pending++;
				}
			}

			if (pending > 0 && attempt < 10) {
				BMessage retry(IS_RETRY_UNSTARTED_DEVICES);
				retry.AddInt32("attempt", attempt + 1);
				r5_admin_mark_local(&retry);
				BMessageRunner::StartSending(this, &retry, 2000000, 1);
			}
			break;
		}
// SPDX-SnippetEnd

		// app_server communication
		case IS_ACQUIRE_INPUT:
			status = _AcquireInput(*message, reply);
			break;
		case IS_RELEASE_INPUT:
			_ReleaseInput(message);
			return;
		case IS_SCREEN_BOUNDS_UPDATED:
		{
			// This is what the R5 app_server sends us when the screen
			// configuration changes
			BRect frame;
			if (message->FindRect("screen_bounds", &frame) != B_OK)
				frame = fScreen.Frame();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The R5 app_server sends the main screen and every screen of
			// the shown desktop (Desktop::_R5AddScreens()). This BScreen is
			// not asked: it belongs to input_server's own desktop (uid 0),
			// which is hidden after Sign in, one offscreen screen whose
			// frame in client coordinates is the screen left of the main
			// screen (QEMU, 1 Dec 2026: "main -1280,0 1280x800"). Another
			// sender (Haiku's) means one screen: the main screen is all.
			BRect mainFrame;
			if (message->FindRect("be:main_bounds", &mainFrame) != B_OK
				|| !mainFrame.IsValid())
				mainFrame = frame;
			BRect newFrames[kMaxScreens];
			int32 newIds[kMaxScreens];
			BRect newLogical[kMaxScreens];
			float newScales[kMaxScreens];
			r5_touch_screen_info newTouch[kMaxScreens];
			int32 newCount = 0;
			for (int32 i = 0; newCount < kMaxScreens; i++) {
				BRect screenFrame;
				int32 id;
				if (message->FindRect("be:screen_frame", i, &screenFrame) != B_OK
					|| message->FindInt32("be:screen_id", i, &id) != B_OK)
					break;
				newFrames[newCount] = screenFrame;
				newIds[newCount] = id;
				// display scaling: without it the frame itself
				if (message->FindRect("be:screen_logical", i,
						&newLogical[newCount]) != B_OK)
					newLogical[newCount] = screenFrame;
				if (message->FindFloat("be:screen_scale", i,
						&newScales[newCount]) != B_OK
					|| !(newScales[newCount] >= 1.0f))
					newScales[newCount] = 1.0f;
				newTouch[newCount].frame = screenFrame;
				if (message->FindInt32("be:screen_built_in", i,
						&newTouch[newCount].builtIn) != B_OK)
					newTouch[newCount].builtIn = R5_BUILT_IN_UNKNOWN;
				if (message->FindPoint("be:screen_size", i,
						&newTouch[newCount].size) != B_OK)
					newTouch[newCount].size = BPoint(0, 0);
				strlcpy(newTouch[newCount].key,
					message->GetString("be:screen_key", i, ""),
					sizeof(newTouch[newCount].key));
				newCount++;
			}
			if (newCount == 0) {
				newFrames[0] = mainFrame;
				newLogical[0] = mainFrame;
				newScales[0] = 1.0f;
				newIds[0] = 0;
				newTouch[0].frame = mainFrame;
				newTouch[0].builtIn = R5_BUILT_IN_UNKNOWN;
				newTouch[0].size = BPoint(0, 0);
				newTouch[0].key[0] = '\0';
				newCount = 1;
			}

			BPoint pos;
			BMessage set;
			{
				BAutolock _(sInputStateLocker);
				BRect oldMain = sMainFrame;
				sMainFrame = mainFrame;
				bool sameScreens = newCount == sScreenCount;
				for (int32 i = 0; sameScreens && i < newCount; i++) {
					sameScreens = newIds[i] == sScreenIds[i]
						&& newFrames[i] == sScreenFrames[i];
				}
				// another scale leaves the pointer on its pixel
				sScaled = false;
				for (int32 i = 0; i < newCount; i++) {
					sScreenLogical[i] = newLogical[i];
					sScreenScales[i] = newScales[i];
					sTouchScreens[i] = newTouch[i];
					sScaled |= newScales[i] != 1.0f;
				}
				if (frame == fFrame && oldMain == sMainFrame && sameScreens
					&& fMousePos != sStartPosition) {
					syslog(LOG_INFO, "input_server: screen bounds unchanged,"
						" pointer stays at %d,%d\n", (int)fMousePos.x,
						(int)fMousePos.y);
					break;
				}

				// Where the pointer goes:
				// - not moved since start: the middle of the main screen, as
				//   mutter puts it on the primary monitor at start
				//   (init_pointer_position(), src/backends/meta-backend.c);
				// - on a screen that is still there: the same place on that
				//   screen, scaled when its mode changed (Haiku scales over
				//   its one screen); the main screen may move on the desktop
				//   (a screen came in, another main screen was chosen) and
				//   the pointer does not jump to another screen;
				// - its screen is gone: the middle of the main screen.
				// Otherwise (outside every screen) it keeps its place.
				const char* rule = "kept";
				int32 oldIndex = -1;
				for (int32 i = 0; i < sScreenCount && oldIndex < 0; i++) {
					if (sScreenFrames[i].Contains(fMousePos))
						oldIndex = i;
				}
				int32 newIndex = -1;
				for (int32 i = 0; oldIndex >= 0 && i < newCount; i++) {
					if (newIds[i] == sScreenIds[oldIndex])
						newIndex = i;
				}
				if (fMousePos == sStartPosition) {
					pos = BPoint(
						(int32)((sMainFrame.left + sMainFrame.right + 1) / 2),
						(int32)((sMainFrame.top + sMainFrame.bottom + 1) / 2));
					sStartPosition = pos;
					rule = "not moved since start, middle of the main screen";
				} else if (newIndex >= 0) {
					BRect from = sScreenFrames[oldIndex];
					BRect to = newFrames[newIndex];
					float x = fMousePos.x - from.left;
					float y = fMousePos.y - from.top;
					if (from.Width() > 0)
						x = x * to.Width() / from.Width();
					if (from.Height() > 0)
						y = y * to.Height() / from.Height();
					pos = BPoint((int32)(to.left + x), (int32)(to.top + y));
					rule = "same place on its screen";
				} else if (oldIndex >= 0) {
					pos = BPoint(
						(int32)((sMainFrame.left + sMainFrame.right + 1) / 2),
						(int32)((sMainFrame.top + sMainFrame.bottom + 1) / 2));
					rule = "its screen is gone, middle of the main screen";
				} else
					pos = fMousePos;
				pos.x = max_c(frame.left, min_c(frame.right, pos.x));
				pos.y = max_c(frame.top, min_c(frame.bottom, pos.y));
				syslog(LOG_INFO, "input_server: screen bounds %d,%d %dx%d,"
					" main %d,%d %dx%d, %d screen(s), pointer %d,%d -> %d,%d"
					" (%s)\n",
					(int)frame.left, (int)frame.top,
					(int)frame.IntegerWidth() + 1,
					(int)frame.IntegerHeight() + 1, (int)sMainFrame.left,
					(int)sMainFrame.top, (int)sMainFrame.IntegerWidth() + 1,
					(int)sMainFrame.IntegerHeight() + 1, (int)newCount,
					(int)fMousePos.x, (int)fMousePos.y, (int)pos.x, (int)pos.y,
					rule);
				fFrame = frame;
				for (int32 i = 0; i < newCount; i++) {
					sScreenFrames[i] = newFrames[i];
					sScreenIds[i] = newIds[i];
				}
				sScreenCount = newCount;
				if (sScaled)
					set.AddPoint(kRealWhereField, pos);
			}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (atomic_get(&fPointerGuarded) != 0)
				break;
// SPDX-SnippetEnd
			set.AddPoint("where", pos);
			HandleSetMousePosition(&set, NULL);
			break;
		}

		// device looper related
		case IS_FIND_DEVICES:
		case IS_WATCH_DEVICES:
		case IS_IS_DEVICE_RUNNING:
		case IS_START_DEVICE:
		case IS_STOP_DEVICE:
		case IS_CONTROL_DEVICES:
		case SYSTEM_SHUTTING_DOWN:
		case IS_METHOD_REGISTER:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Checked above; AddOnManager takes it because input_server
			// marks it (AddOnManager::PostMessage()), and the secret stays
			// in this looper.
			_RemoveStamp(message);
			// The Input preference changed the touchpad settings: a
			// touchpad that starts later and the padblocker filter get
			// them too (#5195).
			if (message->what == IS_CONTROL_DEVICES
				&& message->GetInt32("code", 0) == B_SET_TOUCHPAD_SETTINGS) {
				BMessage settings;
				if (message->FindMessage("message", &settings) == B_OK)
					_SetTouchpadSettings(settings);
			}
// SPDX-SnippetEnd
			fAddOnManager->PostMessage(message);
			return;

		case IS_SAVE_SETTINGS:
			fKeyboardSettings.Save();
			fMouseSettings.SaveSettings();
			return;

		case IS_SAVE_KEYMAP:
			_SaveKeymap();
			return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgSettingsUid:
			_SetSettingsUid((uid_t)message->GetInt32("uid", 0));
			return;
// SPDX-SnippetEnd

		case B_SOME_APP_LAUNCHED:
		{
			// The message contains a be:signature with the app signature
			// TODO: what's this for?
			return;
		}

		case kMsgAppServerStarted:
		{
			BApplication::MessageReceived(message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

			// The app_server that took the input stream still runs: there is
			// nothing to connect again (BApplication::_ReconnectToServer()
			// looks at the same).
			team_info appServer;
			{
				BAutolock _(sEventStateLocker);
				if (fAppServerTeam >= 0
					&& get_team_info(fAppServerTeam, &appServer) == B_OK) {
					return;
				}
			}
// SPDX-SnippetEnd

			BPrivate::AppServerLink link;
			link.StartMessage(AS_REGISTER_INPUT_SERVER);
			link.Flush();
			return;
		}

		default:
			return;
	}

	reply.AddInt32("status", status);
	message->SendReply(&reply);
}


void
InputServer::HandleSetMethod(BMessage* message)
{
	CALLED();
	int32 cookie;
	if (message->FindInt32("cookie", &cookie) != B_OK)
		return;
	if (cookie == gKeymapMethod.fOwner->Cookie()) {
		SetActiveMethod(&gKeymapMethod);
	} else {
		BAutolock lock(InputServer::gInputMethodListLocker);
		for (int32 i = 0; i < gInputMethodList.CountItems(); i++) {
			BInputServerMethod* method
				= (BInputServerMethod*)InputServer::gInputMethodList.ItemAt(i);
			if (method->fOwner->Cookie() == cookie) {
				PRINT(("%s cookie %" B_PRId32 "\n", __PRETTY_FUNCTION__,
					cookie));
				SetActiveMethod(method);
				break;
			}
		}
	}
}


status_t
InputServer::HandleGetSetKeyRepeatDelay(BMessage* message, BMessage* reply)
{
	bigtime_t delay;
	if (message->FindInt64("delay", &delay) == B_OK) {
		fKeyboardSettings.SetKeyboardRepeatDelay(delay);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_SETTINGS);
// SPDX-SnippetEnd

		BMessage msg(IS_CONTROL_DEVICES);
		msg.AddInt32("type", B_KEYBOARD_DEVICE);
		msg.AddInt32("code", B_KEY_REPEAT_DELAY_CHANGED);
		return fAddOnManager->PostMessage(&msg);
	}

	return reply->AddInt64("delay", fKeyboardSettings.KeyboardRepeatDelay());
}


status_t
InputServer::HandleGetKeyInfo(BMessage* message, BMessage* reply)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BAutolock _(sInputStateLocker);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Which keys are down: only for the person on screen, and never on
	// Sign in, the lock or the administrator prompt (audit R7).
	if (!_MaySeeKeys(message)) {
		key_info none;
		memset(&none, 0, sizeof(none));
		return reply->AddData("key_info", B_ANY_TYPE, &none, sizeof(none));
	}
// SPDX-SnippetEnd

	return reply->AddData("key_info", B_ANY_TYPE, &fKeyInfo, sizeof(fKeyInfo));
}


status_t
InputServer::HandleGetModifiers(BMessage* message, BMessage* reply)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BAutolock _(sInputStateLocker);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (!_MaySeeKeys(message))
		return reply->AddInt32("modifiers", 0);
// SPDX-SnippetEnd

	return reply->AddInt32("modifiers", fKeyInfo.modifiers);
}


status_t
InputServer::HandleGetModifierKey(BMessage* message, BMessage* reply)
{
	int32 modifier;

	if (message->FindInt32("modifier", &modifier) == B_OK) {
		switch (modifier) {
			case B_CAPS_LOCK:
				return reply->AddInt32("key", fKeys.caps_key);
			case B_NUM_LOCK:
				return reply->AddInt32("key", fKeys.num_key);
			case B_SCROLL_LOCK:
				return reply->AddInt32("key", fKeys.scroll_key);
			case B_LEFT_SHIFT_KEY:
				return reply->AddInt32("key", fKeys.left_shift_key);
			case B_RIGHT_SHIFT_KEY:
				return reply->AddInt32("key", fKeys.right_shift_key);
			case B_LEFT_COMMAND_KEY:
				return reply->AddInt32("key", fKeys.left_command_key);
			case B_RIGHT_COMMAND_KEY:
				return reply->AddInt32("key", fKeys.right_command_key);
			case B_LEFT_CONTROL_KEY:
				return reply->AddInt32("key", fKeys.left_control_key);
			case B_RIGHT_CONTROL_KEY:
				return reply->AddInt32("key", fKeys.right_control_key);
			case B_LEFT_OPTION_KEY:
				return reply->AddInt32("key", fKeys.left_option_key);
			case B_RIGHT_OPTION_KEY:
				return reply->AddInt32("key", fKeys.right_option_key);
			case B_MENU_KEY:
				return reply->AddInt32("key", fKeys.menu_key);
		}
	}
	return B_ERROR;
}


status_t
InputServer::HandleSetModifierKey(BMessage* message, BMessage* reply)
{
	int32 modifier, key;
	if (message->FindInt32("modifier", &modifier) == B_OK
		&& message->FindInt32("key", &key) == B_OK) {
		switch (modifier) {
			case B_CAPS_LOCK:
				fKeys.caps_key = key;
				break;
			case B_NUM_LOCK:
				fKeys.num_key = key;
				break;
			case B_SCROLL_LOCK:
				fKeys.scroll_key = key;
				break;
			case B_LEFT_SHIFT_KEY:
				fKeys.left_shift_key = key;
				break;
			case B_RIGHT_SHIFT_KEY:
				fKeys.right_shift_key = key;
				break;
			case B_LEFT_COMMAND_KEY:
				fKeys.left_command_key = key;
				break;
			case B_RIGHT_COMMAND_KEY:
				fKeys.right_command_key = key;
				break;
			case B_LEFT_CONTROL_KEY:
				fKeys.left_control_key = key;
				break;
			case B_RIGHT_CONTROL_KEY:
				fKeys.right_control_key = key;
				break;
			case B_LEFT_OPTION_KEY:
				fKeys.left_option_key = key;
				break;
			case B_RIGHT_OPTION_KEY:
				fKeys.right_option_key = key;
				break;
			case B_MENU_KEY:
				fKeys.menu_key = key;
				break;
			default:
				return B_ERROR;
		}

		// TODO: unmap the key ?

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_KEYMAP);
// SPDX-SnippetEnd

		BMessage msg(IS_CONTROL_DEVICES);
		msg.AddInt32("type", B_KEYBOARD_DEVICE);
		msg.AddInt32("code", B_KEY_MAP_CHANGED);
		return fAddOnManager->PostMessage(&msg);
	}

	return B_ERROR;
}


status_t
InputServer::HandleSetKeyboardLocks(BMessage* message, BMessage* reply)
{
	if (message->FindInt32("locks", (int32*)&fKeys.lock_settings) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_KEYMAP);
// SPDX-SnippetEnd

		BMessage msg(IS_CONTROL_DEVICES);
		msg.AddInt32("type", B_KEYBOARD_DEVICE);
		msg.AddInt32("code", B_KEY_LOCKS_CHANGED);
		return fAddOnManager->PostMessage(&msg);
	}

	return B_ERROR;
}


// #pragma mark - Mouse settings


status_t
InputServer::_PostMouseControlMessage(int32 code, const BString& mouseName)
{
	BMessage message(IS_CONTROL_DEVICES);
	message.AddInt32("code", code);
	if (mouseName.IsEmpty())
		message.AddInt32("type", B_POINTING_DEVICE);
	else
		message.AddString("device", mouseName);

	return fAddOnManager->PostMessage(&message);
}


void
InputServer::_DeviceStarted(InputDeviceListItem& item)
{
	if (item.Type() == B_POINTING_DEVICE && item.Running() && fRunningMouseListLocker.Lock()) {
		fRunningMouseList.Add(item.Name());
		fRunningMouseListLocker.Unlock();
	}
}


void
InputServer::_DeviceStopping(InputDeviceListItem& item)
{
	if (item.Type() == B_POINTING_DEVICE && fRunningMouseListLocker.Lock()) {
		fRunningMouseList.Remove(item.Name());
		fRunningMouseListLocker.Unlock();
	}
}


MouseSettings*
InputServer::_RunningMouseSettings()
{
	BAutolock lock(fRunningMouseListLocker);

	if (fRunningMouseList.IsEmpty())
		return &fDefaultMouseSettings;
	return _GetSettingsForMouse(fRunningMouseList.First());
}


void
InputServer::_RunningMiceSettings(BList& settings)
{
	BAutolock lock(fRunningMouseListLocker);

	int32 count = fRunningMouseList.CountStrings();
	for (int32 i = 0; i < count; i++)
		settings.AddItem(_GetSettingsForMouse(fRunningMouseList.StringAt(i)));
}


MouseSettings*
InputServer::_GetSettingsForMouse(BString mouseName)
{
	// We need something different for get and set requests when no mouse name
	// is specified, so leave that to the caller.
	if (mouseName.IsEmpty())
		return NULL;

	return fMouseSettings.AddMouseSettings(mouseName);
}


status_t
InputServer::HandleGetSetMouseType(BMessage* message, BMessage* reply)
{
	BString mouseName;
	message->FindString("mouse_name", &mouseName);

	MouseSettings* settings = _GetSettingsForMouse(mouseName);

	int32 type;
	if (message->FindInt32("mouse_type", &type) == B_OK) {
		if (settings == NULL) {
			BList allSettings;
			_RunningMiceSettings(allSettings);
			int count = allSettings.CountItems();
			for (int i = 0; i < count; i++)
				static_cast<MouseSettings*>(allSettings.ItemAt(i))->SetMouseType(type);
		} else {
			settings->SetMouseType(type);
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_SETTINGS);
// SPDX-SnippetEnd

		return _PostMouseControlMessage(B_MOUSE_TYPE_CHANGED, mouseName);
	}

	if (settings == NULL)
		settings = _RunningMouseSettings();
	return reply->AddInt32("mouse_type", settings->MouseType());
}


status_t
InputServer::HandleGetSetMouseAcceleration(BMessage* message, BMessage* reply)
{
	BString mouseName;
	message->FindString("mouse_name", &mouseName);

	MouseSettings* settings = _GetSettingsForMouse(mouseName);

	int32 factor;
	if (message->FindInt32("speed", &factor) == B_OK) {
		if (settings == NULL) {
			BList allSettings;
			_RunningMiceSettings(allSettings);
			int count = allSettings.CountItems();
			for (int i = 0; i < count; i++)
				static_cast<MouseSettings*>(allSettings.ItemAt(i))->SetAccelerationFactor(factor);
		} else {
			settings->SetAccelerationFactor(factor);
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_SETTINGS);
// SPDX-SnippetEnd

		return _PostMouseControlMessage(B_MOUSE_ACCELERATION_CHANGED, mouseName);
	}

	if (settings == NULL)
		settings = _RunningMouseSettings();
	return reply->AddInt32("speed", settings->AccelerationFactor());
}


status_t
InputServer::HandleGetSetMouseSpeed(BMessage* message, BMessage* reply)
{
	BString mouseName;
	message->FindString("mouse_name", &mouseName);

	MouseSettings* settings = _GetSettingsForMouse(mouseName);

	int32 speed;
	if (message->FindInt32("speed", &speed) == B_OK) {
		if (settings == NULL) {
			BList allSettings;
			_RunningMiceSettings(allSettings);
			int count = allSettings.CountItems();
			for (int i = 0; i < count; i++)
				static_cast<MouseSettings*>(allSettings.ItemAt(i))->SetMouseSpeed(speed);
		} else {
			settings->SetMouseSpeed(speed);
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_SETTINGS);
// SPDX-SnippetEnd

		return _PostMouseControlMessage(B_MOUSE_SPEED_CHANGED, mouseName);
	}

	if (settings == NULL)
		settings = _RunningMouseSettings();
	return reply->AddInt32("speed", settings->MouseSpeed());
}


status_t
InputServer::HandleGetSetMouseMap(BMessage* message, BMessage* reply)
{
	BString mouseName;
	message->FindString("mouse_name", &mouseName);

	MouseSettings* settings = _GetSettingsForMouse(mouseName);

	mouse_map *map;
	ssize_t size;
	if (message->FindData("mousemap", B_RAW_TYPE, (const void**)&map, &size) == B_OK) {
		if (size != sizeof(mouse_map))
			return B_BAD_VALUE;

		if (settings == NULL) {
			BList allSettings;
			_RunningMiceSettings(allSettings);
			int count = allSettings.CountItems();
			for (int i = 0; i < count; i++)
				static_cast<MouseSettings*>(allSettings.ItemAt(i))->SetMapping(*map);
		} else {
			settings->SetMapping(*map);
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_SETTINGS);
// SPDX-SnippetEnd

		return _PostMouseControlMessage(B_MOUSE_MAP_CHANGED, mouseName);
	}

	if (settings == NULL)
		settings = _RunningMouseSettings();
	mouse_map getmap;
	settings->Mapping(getmap);
	return reply->AddData("mousemap", B_RAW_TYPE, &getmap, sizeof(mouse_map));
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! The wheel of a mouse (#5670): how far a step scrolls, and which way.
status_t
InputServer::_HandleGetSetMouseWheel(BMessage* message, BMessage* reply)
{
	BString mouseName;
	message->FindString("mouse_name", &mouseName);

	MouseSettings* settings = _GetSettingsForMouse(mouseName);

	int32 speed;
	bool reverse;
	bool hasSpeed = message->FindInt32("r5:wheel_speed", &speed) == B_OK;
	bool hasReverse = message->FindBool("r5:wheel_reverse", &reverse) == B_OK;
	if (message->what == IS_R5_SET_MOUSE_WHEEL) {
		if (!hasSpeed && !hasReverse)
			return B_BAD_VALUE;

		BList allSettings;
		if (settings == NULL)
			_RunningMiceSettings(allSettings);
		else
			allSettings.AddItem(settings);
		for (int32 i = 0; i < allSettings.CountItems(); i++) {
			MouseSettings* item
				= static_cast<MouseSettings*>(allSettings.ItemAt(i));
			if (hasSpeed)
				item->SetWheelSpeed(speed);
			if (hasReverse)
				item->SetWheelReverse(reverse);
		}

		_SaveLater(IS_SAVE_SETTINGS);
		return _PostMouseControlMessage(B_R5_MOUSE_WHEEL_CHANGED, mouseName);
	}

	if (settings == NULL)
		settings = _RunningMouseSettings();
	if (settings == NULL)
		return B_ERROR;
	status_t status = reply->AddInt32("r5:wheel_speed",
		settings->WheelSpeed());
	if (status == B_OK)
		status = reply->AddBool("r5:wheel_reverse", settings->WheelReverse());
	return status;
}
// SPDX-SnippetEnd


status_t
InputServer::HandleGetSetClickSpeed(BMessage* message, BMessage* reply)
{
	BString mouseName;
	message->FindString("mouse_name", &mouseName);

	MouseSettings* settings = _GetSettingsForMouse(mouseName);

	bigtime_t clickSpeed;
	if (message->FindInt64("speed", &clickSpeed) == B_OK) {
		if (settings == NULL) {
			BList allSettings;
			_RunningMiceSettings(allSettings);
			int count = allSettings.CountItems();
			for (int i = 0; i < count; i++)
				static_cast<MouseSettings*>(allSettings.ItemAt(i))->SetClickSpeed(clickSpeed);
		} else {
			settings->SetClickSpeed(clickSpeed);
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_SETTINGS);
// SPDX-SnippetEnd

		return _PostMouseControlMessage(B_CLICK_SPEED_CHANGED, mouseName);
	}

	if (settings == NULL)
		settings = _RunningMouseSettings();
	return reply->AddInt64("speed", settings->ClickSpeed());
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
InputServer::_AdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* cookie)
{
	InputServer* self = static_cast<InputServer*>(cookie);
	if (request == NULL || self == NULL) {
		reply->AddInt32("status", B_BAD_VALUE);
		return;
	}
	if (request->what == IS_R5_SET_POINTER_GUARD) {
		if (sender.uid != 0) {
			reply->AddInt32("status", B_NOT_ALLOWED);
			return;
		}
		bool locked = request->GetBool("locked", false);
		// Under the lock _UpdateMouseAndKeys() decides with: an injected
		// event is either taken before the guard, and its button is let go
		// here, or dropped after it (review A, finding 1).
		bool releaseButtons = false;
		BPoint where;
		bool scaled = false;
		{
			BAutolock _(sInputStateLocker);
			scaled = sScaled;
			atomic_set(&self->fPointerGuarded, locked ? 1 : 0);
			if (locked && self->fInjectedButtons) {
				self->fInjectedButtons = false;
				releaseButtons = true;
				where = self->fMousePos;
			}
		}
		atomic_set(&self->fGuardKnown, 1);
		if (releaseButtons) {
			// A button an agent pressed is not held over the secure
			// screen: the app_server's last mouse state is what
			// r5_admin_new_input_filter() takes for a real click.
			BMessage* up = new(std::nothrow) BMessage(B_MOUSE_UP);
			if (up != NULL) {
				up->AddPoint("where", where);
				if (scaled)
					up->AddPoint(kRealWhereField, where);
				up->AddInt32("buttons", 0);
				if (self->EnqueueDeviceMessage(up) != B_OK)
					delete up;
			}
		}
		reply->AddInt32("status", B_OK);
		return;
	}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (request->what == IS_R5_SET_INPUT_METHOD_UID) {
		// Only Login (uid 0) says who is on screen.
		if (sender.uid != 0) {
			reply->AddInt32("status", B_NOT_ALLOWED);
			return;
		}
		int32 uid = request->GetInt32("uid", 0);
		self->_SetInputMethodUid(uid > 0 ? (uid_t)uid : 0);
		// The keymap and the touchpad follow the same person (home
		// layout, 9 Dec 2026), changed on the looper, like every other
		// use of the keymap. Login names whose keymap applies in
		// "keymap_uid": the person on screen, the locked person on the
		// lock, 0 on Sign in and while switching (review C follow-up).
		// Without it (an older Login) the person on screen.
		int32 keymapUid = request->GetInt32("keymap_uid", uid);
		BMessage settingsUid(kMsgSettingsUid);
		settingsUid.AddInt32("uid", keymapUid > 0 ? keymapUid : 0);
		self->_PostLocal(&settingsUid);
		reply->AddInt32("status", B_OK);
		return;
	}
	if (request->what == IS_R5_SET_SCREEN_SAVER_HOLD) {
		// Only the power service says who holds the screen on
		// (docs/design/KEEP-SCREEN-ON.md); not any other root program. A
		// list older than the last one is ignored: two sends may cross.
		if (sender.uid != 0
			|| !_TeamRuns(sender.team, "/boot/system/servers/power_daemon")) {
			syslog(LOG_WARNING, "input_server: screen saver holds refused "
				"from team %" B_PRId32 " (uid %d)\n", sender.team,
				(int)sender.uid);
			reply->AddInt32("status", B_NOT_ALLOWED);
			return;
		}
		int64 serial = request->GetInt64("serial", 0);
		std::set<uid_t> holds;
		int32 uid;
		for (int32 i = 0; request->FindInt32("uid", i, &uid) == B_OK; i++) {
			if (uid > 0)
				holds.insert((uid_t)uid);
		}
		BAutolock _(self->fInputMethodLineLock);
		if (serial > self->fScreenSaverHoldSerial) {
			if (holds != self->fScreenSaverHolds) {
				syslog(LOG_INFO, "input_server: screen saver held for %d "
					"accounts\n", (int)holds.size());
			}
			self->fScreenSaverHoldSerial = serial;
			self->fScreenSaverHoldTime = system_time();
			self->fScreenSaverHolds.swap(holds);
		}
		reply->AddInt32("status", B_OK);
		return;
	}
	if (request->what == B_R5_TOUCH_TARGET) {
		// Only app_server knows what is under a finger. The touch filter
		// reads it on the event loop, like every event.
		if (sender.uid != 0
			|| !_TeamRuns(sender.team, "/boot/system/servers/app_server")) {
			reply->AddInt32("status", B_NOT_ALLOWED);
			return;
		}
		BMessage* target = new(std::nothrow) BMessage(B_R5_TOUCH_TARGET);
		status_t status = B_NO_MEMORY;
		if (target != NULL) {
			target->AddInt32("serial", request->GetInt32("serial", 0));
			target->AddInt32("target",
				request->GetInt32("target", R5_TOUCH_CONTENT));
			status = self->EnqueueDeviceMessage(target);
			if (status != B_OK)
				delete target;
		}
		reply->AddInt32("status", status);
		return;
	}
	if (request->what == IS_R5_REGISTER_INPUT_AGENT) {
		reply->AddInt32("status", self->_RegisterInputAgent(request, sender));
		return;
	}
	if (request->what == IS_R5_INJECT_INPUT_EVENTS) {
		reply->AddInt32("status", self->_InjectEvents(request, sender));
		return;
	}
	if (request->what == IS_R5_RECORD_KEYS) {
		reply->AddInt32("status", self->_SetRecordKeys(request, sender));
		return;
	}
	if (request->what == IS_R5_CHECK_INPUT_EVENT) {
		// Any sender: the answer only says whether an event the sender
		// already holds is real, and the ids cannot be guessed.
		BMessage event;
		bool real = request->FindMessage("event", &event) == B_OK
			&& self->_IsRealEvent(&event);
		reply->AddInt32("status", real ? B_OK : B_NAME_NOT_FOUND);
		return;
	}
	if (_IsClientRequest(request->what)) {
		// libbe (_control_input_server_()) and app_server: the request
		// goes to the looper with the sender the kernel named, and runs
		// through the same checks as before (MessageReceived()).
		BMessage forward(*request);
		self->_StampSender(&forward, sender);
		BMessage answer;
		status_t status = BMessenger(self).SendMessage(&forward, &answer,
			5000000, 5000000);
		_RemoveStamp(&forward);
		if (status != B_OK) {
			reply->AddInt32("status", status);
			return;
		}
		*reply = answer;
		return;
	}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	reply->AddInt32("status", B_BAD_VALUE);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
InputServer::_SetInputMethodUid(uid_t uid)
{
	BAutolock _(fInputMethodLineLock);
	if (uid == fInputMethodUid)
		return;
	// The composition of the person who leaves the screen ends there; the
	// next one never sees it.
	if (fInputMethodLineShown) {
		InputAgent* agent = _InputAgentLocked();
		if (agent != NULL) {
			BMessage stopped(B_INPUT_METHOD_EVENT);
			stopped.AddInt32("be:opcode", B_INPUT_METHOD_STOPPED);
			stopped.AddData(kAgentTokenField, B_RAW_TYPE, agent->token,
				kAgentTokenSize);
			agent->messenger.SendMessage(&stopped, (BHandler*)NULL, 0);
		}
		fInputMethodLineShown = false;
	}
	_StopRecordKeysLocked();
	fInputMethodUid = uid;
}


/*!	The home whose keymap and touchpad settings apply: that of the last
	person on screen, as Login said (home layout, 9 Dec 2026). False until
	someone signs in, and when the account has no home: then uid 0's own
	settings apply.
*/
bool
InputServer::_SettingsHome(BString& home)
{
	if (fSettingsUid == 0)
		return false;

	struct passwd pwd;
	struct passwd* result = NULL;
	char buffer[1024];
	if (getpwuid_r(fSettingsUid, &pwd, buffer, sizeof(buffer), &result) != 0
		|| result == NULL || pwd.pw_dir == NULL || pwd.pw_dir[0] != '/') {
		return false;
	}
	home = pwd.pw_dir;
	return true;
}


/*!	Login says whose keymap applies (IS_R5_SET_INPUT_METHOD_UID,
	"keymap_uid"). A person gets their own keymap and touchpad settings,
	which their preferences wrote in their home: the person on screen, and
	on the lock the locked person, who types their password with their own
	keyboard layout. 0 (Sign in, switching people, before the first Sign in)
	is uid 0's own: the last person's layout never stays for the next one
	(review C follow-up).
*/
void
InputServer::_SetSettingsUid(uid_t uid)
{
	if (uid == fSettingsUid)
		return;
	fSettingsUid = uid;
	_RestoreKeymap();
	_ApplyTouchpadSettings();
	_ApplyTouchscreenSettings();
	_ApplyKeyboardMouseSettings();
}


/*!	The key repeat and the mouse settings (speed, acceleration, buttons,
	double-click speed, type) of _SettingsHome(), else uid 0's own (#5153).
	A save still waiting for the person before (_SaveLater()) is already
	done: it was posted to this looper before Login's message. The devices
	ask input_server for the new values, as after a change in a preference.
*/
void
InputServer::_ApplyKeyboardMouseSettings()
{
	BString home;
	bool person = _SettingsHome(home);
	fKeyboardSettings.SetHome(person ? home.String() : NULL);
	fMouseSettings.SetHome(person ? home.String() : NULL);

	BMessage keyboard(IS_CONTROL_DEVICES);
	keyboard.AddInt32("type", B_KEYBOARD_DEVICE);
	keyboard.AddInt32("code", B_KEY_REPEAT_DELAY_CHANGED);
	fAddOnManager->PostMessage(&keyboard);
	keyboard.ReplaceInt32("code", B_KEY_REPEAT_RATE_CHANGED);
	fAddOnManager->PostMessage(&keyboard);

	// Every mouse code makes a mouse read all its settings again
	// (MouseInputDevice::Control()).
	_PostMouseControlMessage(B_MOUSE_SPEED_CHANGED, BString());
}


/*!	Loads the keymap of _SettingsHome() (else the system keymap) and tells
	the keyboards and every program. IS_RESTORE_KEY_MAP does the same.
*/
status_t
InputServer::_RestoreKeymap()
{
	status_t status = _LoadKeymap();
	if (status != B_OK) {
		status = _LoadSystemKeymap();
		if (status != B_OK)
			return status;
	}

	BMessage msg(IS_CONTROL_DEVICES);
	msg.AddInt32("type", B_KEYBOARD_DEVICE);
	msg.AddInt32("code", B_KEY_MAP_CHANGED);
	status = fAddOnManager->PostMessage(&msg);

	if (status == B_OK) {
		BMessage appMsg(B_KEY_MAP_LOADED);
		be_roster->Broadcast(&appMsg);
	}

	return status;
}


/*!	Hands the touchpad settings of _SettingsHome() (the Input preference
	writes Touchpad_settings there) to the touchpads, the way the preference
	does (B_SET_TOUCHPAD_SETTINGS). Without a file, or with one that cannot
	be read, the defaults apply: the fields missing from the message keep
	kDefaultTouchpadSettings. A touchpad that starts later reads uid 0's
	file (MouseInputDevice) until the next change of person.
*/
void
InputServer::_ApplyTouchpadSettings()
{
	BMessage settings;
	_ReadTouchpadSettings(settings);
	_SetTouchpadSettings(settings);

	BMessage msg(IS_CONTROL_DEVICES);
	msg.AddInt32("type", B_POINTING_DEVICE);
	msg.AddInt32("code", B_SET_TOUCHPAD_SETTINGS);
	msg.AddMessage("message", &settings);
	fAddOnManager->PostMessage(&msg);
}


/*!	The touch screen settings of _SettingsHome(), else the defaults, as
	_ApplyTouchpadSettings(). At Sign in a touch screen always works.
*/
void
InputServer::_ApplyTouchscreenSettings()
{
	BString home;
	bool person = _SettingsHome(home);
	BMallocIO file;
	BMessage settings;
	if (person && (r5_admin_read_home_file(home.String(),
				kTouchscreenRelative, file, kMaxTouchpadSettingsSize) != B_OK
			|| settings.Unflatten(&file) != B_OK)) {
		settings.MakeEmpty();
	}
	_SetTouchscreenSettings(settings);
}


//! From the next finger or pen on (_SanitizeEvents()).
void
InputServer::_SetTouchscreenSettings(const BMessage& message)
{
	r5_touchscreen_settings settings;
	r5_read_touchscreen_settings(message, settings);
	syslog(LOG_INFO, "input_server: touch screens %s, hold %d ms, %s, %d"
		" with a screen of choice\n", settings.enabled ? "on" : "off",
		(int)settings.holdTime, settings.showCircle ? "circle" : "no circle",
		(int)settings.choiceCount);

	BAutolock _(sInputStateLocker);
	sTouchSettings = settings;
}


//! fInputMethodLineLock must be held. NULL on Sign in, the lock, or when
//! the person on screen has no agent.
InputServer::InputAgent*
InputServer::_InputAgentLocked()
{
	if (fInputMethodUid == 0)
		return NULL;
	std::map<uid_t, InputAgent>::iterator found
		= fInputAgents.find(fInputMethodUid);
	if (found == fInputAgents.end() || !found->second.messenger.IsValid())
		return NULL;
	return &found->second;
}


//! Never waits: the event thread must not block on a person's program.
void
InputServer::_SendToInputMethodLine(BMessage* event, bool starting)
{
	BAutolock _(fInputMethodLineLock);
	if (!starting && !fInputMethodLineShown)
		return;
	InputAgent* agent = _InputAgentLocked();
	if (agent == NULL || _SecureScreen())
		return;
	BMessage copy(*event);
	copy.AddData(kAgentTokenField, B_RAW_TYPE, agent->token,
		kAgentTokenSize);
	if (agent->messenger.SendMessage(&copy, (BHandler*)NULL, 0) == B_OK
		&& starting) {
		fInputMethodLineShown = true;
	}
}


void
InputServer::_StopInputMethodLine()
{
	BAutolock _(fInputMethodLineLock);
	if (!fInputMethodLineShown)
		return;
	InputAgent* agent = _InputAgentLocked();
	if (agent != NULL) {
		BMessage stopped(B_INPUT_METHOD_EVENT);
		stopped.AddInt32("be:opcode", B_INPUT_METHOD_STOPPED);
		stopped.AddData(kAgentTokenField, B_RAW_TYPE, agent->token,
			kAgentTokenSize);
		agent->messenger.SendMessage(&stopped, (BHandler*)NULL, 0);
	}
	fInputMethodLineShown = false;
}


/*!	A person registers the agent of their own session (input_agent): the
	uid is the one the kernel names, the messenger must be the sender's own
	team, and that team must run /boot/system/servers/input_agent, so
	nobody takes another person's composition text or shortcuts, and no
	other program of the person takes the agent's place. The shortcuts are
	plain data (InputServerTypes.h): input_server never makes an object
	from what a person sends (audit R3).
*/
status_t
InputServer::_RegisterInputAgent(BMessage* request,
	const r5_admin_sender& sender)
{
	BMessenger messenger;
	const void* token;
	ssize_t tokenSize;
	if (sender.uid == 0
		|| request->FindMessenger("messenger", &messenger) != B_OK
		|| messenger.Team() != sender.team
		|| !_TeamRuns(sender.team, "/boot/system/servers/input_agent")
		|| request->FindData(kAgentTokenField, B_RAW_TYPE, &token,
			&tokenSize) != B_OK
		|| tokenSize != kAgentTokenSize) {
		return B_NOT_ALLOWED;
	}

	InputAgent agent;
	agent.messenger = messenger;
	agent.team = sender.team;
	agent.serial = request->GetInt32("serial", 0);
	memcpy(agent.token, token, kAgentTokenSize);
	agent.saverFlags = request->GetInt32("saver_flags", 0);
	agent.saverBlankTime = request->GetInt64("saver_blank_time", 0);
	agent.saverBlankCorner = request->GetInt32("saver_blank_corner", -1);
	agent.saverNeverCorner = request->GetInt32("saver_never_corner", -1);

	int32 count = 0;
	type_code type;
	if (request->GetInfo("key", &type, &count) != B_OK)
		count = 0;
	if (count > kMaxShortcuts)
		return B_BAD_VALUE;
	agent.keys.reserve(count);
	agent.tables.reserve(count * kShortcutModifierTableSize);
	for (int32 i = 0; i < count; i++) {
		int32 key;
		const void* table;
		ssize_t tableSize;
		if (request->FindInt32("key", i, &key) != B_OK
			|| request->FindData("modifiers", B_RAW_TYPE, i, &table,
				&tableSize) != B_OK
			|| tableSize != kShortcutModifierTableSize) {
			return B_BAD_VALUE;
		}
		agent.keys.push_back(key);
		agent.tables.insert(agent.tables.end(), (const uint8*)table,
			(const uint8*)table + kShortcutModifierTableSize);
	}

	BAutolock _(fInputMethodLineLock);
	fInputAgents[sender.uid] = agent;
	return B_OK;
}


/*!	The events a shortcut made (typed keys, mouse moves), from the agent of
	the person on screen. They go through the whole event path like device
	events, but are not matched against the shortcuts again.
*/
status_t
InputServer::_InjectEvents(BMessage* request, const r5_admin_sender& sender)
{
	{
		BAutolock _(fInputMethodLineLock);
		InputAgent* agent = _InputAgentLocked();
		if (sender.uid == 0 || sender.uid != fInputMethodUid
			|| agent == NULL || agent->team != sender.team || _SecureScreen())
			return B_NOT_ALLOWED;
	}

	BMessage event;
	for (int32 i = 0; i < kMaxInjectedEvents
			&& request->FindMessage("event", i, &event) == B_OK; i++) {
		switch (event.what) {
			case B_KEY_DOWN:
			case B_KEY_UP:
			case B_UNMAPPED_KEY_DOWN:
			case B_UNMAPPED_KEY_UP:
			case B_MOUSE_DOWN:
			case B_MOUSE_UP:
			case B_MOUSE_MOVED:
				break;
			default:
				continue;
		}
		BMessage* copy = new(std::nothrow) BMessage(event);
		if (copy == NULL)
			return B_NO_MEMORY;
		copy->RemoveName(kShortcutInjectedField);
		copy->AddBool(kShortcutInjectedField, true);
		// The key states are input_server's own (_SanitizeEvents() adds
		// them): a program must not say which keys are held down.
		copy->RemoveName("states");
		if (EnqueueDeviceMessage(copy) != B_OK) {
			delete copy;
			return B_NO_MEMORY;
		}
	}
	return B_OK;
}


/*!	Starts or stops the recording of a key combination, for a program of the
	person on screen (IS_R5_RECORD_KEYS). The keys go to the active window as
	always; only the person's own shortcuts wait.
*/
status_t
InputServer::_SetRecordKeys(BMessage* request, const r5_admin_sender& sender)
{
	BAutolock _(fInputMethodLineLock);
	if (request->GetBool("record", false)) {
		if (sender.uid == 0 || sender.uid != fInputMethodUid
			|| _SecureScreen()) {
			return B_NOT_ALLOWED;
		}
		_StopRecordKeysLocked();
		fRecordTeam = sender.team;
		fRecordEnd = system_time() + kRecordKeysTimeout;
		return B_OK;
	}
	if (sender.team != fRecordTeam)
		return B_NOT_ALLOWED;
	// The recorded key is often still down: its repeats must not run the
	// shortcut either.
	if (fRecordKey != 0)
		fRecordStopping = true;
	else
		_StopRecordKeysLocked();
	return B_OK;
}


//! fInputMethodLineLock must be held.
void
InputServer::_StopRecordKeysLocked()
{
	fRecordTeam = -1;
	fRecordKey = 0;
	fRecordStopping = false;
}


/*!	Whether \a event, a key event, passes the shortcuts because a program
	records keys. fInputMethodLineLock must be held.
*/
bool
InputServer::_SkipRecordedKeyLocked(const BMessage* event)
{
	if (fRecordTeam < 0)
		return false;
	team_info info;
	if (_SecureScreen() || system_time() > fRecordEnd
		|| get_team_info(fRecordTeam, &info) != B_OK) {
		_StopRecordKeysLocked();
		return false;
	}

	int32 key = event->GetInt32("key", 0);
	if (event->what == B_KEY_DOWN || event->what == B_UNMAPPED_KEY_DOWN) {
		if (fRecordStopping && key != fRecordKey) {
			_StopRecordKeysLocked();
			return false;
		}
		fRecordKey = key;
	} else if (key == fRecordKey) {
		if (fRecordStopping)
			_StopRecordKeysLocked();
		fRecordKey = 0;
	}
	return true;
}


/*!	Key events that match a shortcut of the person on screen go to that
	person's agent, which runs the shortcut as the person (input_agent).
	Haiku did this in the shortcut_catcher filter, inside input_server.
	Nothing is matched on Sign in, the lock or the administrator prompt.
*/
void
InputServer::_MatchShortcuts(EventList& events)
{
	BAutolock _(fInputMethodLineLock);
	InputAgent* agent = _SecureScreen() ? NULL : _InputAgentLocked();

	for (int32 index = 0; index < events.CountItems(); index++) {
		BMessage* event = events.ItemAt(index);
		switch (event->what) {
			case B_KEY_DOWN:
			case B_KEY_UP:
			case B_UNMAPPED_KEY_DOWN:
			case B_UNMAPPED_KEY_UP:
				break;
			default:
				continue;
		}
		// The mark stays until _DispatchEvent(): an injected event never
		// sets the key states (_UpdateMouseAndKeys()).
		if (event->HasBool(kShortcutInjectedField))
			continue;
		if (_SkipRecordedKeyLocked(event))
			continue;
		if (agent == NULL || agent->keys.empty())
			continue;

		int32 key;
		int32 modifiers;
		if (event->FindInt32("key", &key) != B_OK
			|| event->FindInt32("modifiers", &modifiers) != B_OK)
			continue;
		uint32 state = r5_shortcut_modifier_index((uint32)modifiers);

		for (size_t i = 0; i < agent->keys.size(); i++) {
			const uint8* table = &agent->tables[i * kShortcutModifierTableSize];
			if (agent->keys[i] != key
				|| (table[state / 8] & (1 << (state % 8))) == 0)
				continue;

			BMessage shortcut(*event);
			shortcut.AddInt32(kShortcutIndexField, (int32)i);
			shortcut.AddInt32(kShortcutSerialField, agent->serial);
			{
				BAutolock stateLock(sInputStateLocker);
				shortcut.AddPoint(kShortcutWhereField,
					real_to_logical(fMousePos));
				shortcut.AddInt32(kShortcutButtonsField, sMouseButtons);
			}
			shortcut.AddData(kAgentTokenField, B_RAW_TYPE, agent->token,
				kAgentTokenSize);
			agent->messenger.SendMessage(&shortcut, (BHandler*)NULL, 0);

			// This is the real key, and what the agent gives back is not
			// trusted with the key states: they are taken from here.
			{
				BAutolock stateLock(sInputStateLocker);
				fKeyInfo.modifiers = (uint32)modifiers;
				const void* states;
				ssize_t size;
				if (event->FindData("states", B_UINT8_TYPE, &states, &size)
						== B_OK && size == sizeof(fKeyInfo.key_states)) {
					memcpy(fKeyInfo.key_states, states, size);
				}
			}

			// The agent gives back what the shortcut keeps or makes.
			events.RemoveItemAt(index--);
			delete event;
			break;
		}
	}
}


bool
InputServer::ShownScreenSaver(int32* flags, bigtime_t* blankTime,
	int32* blankCorner, int32* neverBlankCorner)
{
	BAutolock _(fInputMethodLineLock);
	InputAgent* agent = _SecureScreen() ? NULL : _InputAgentLocked();
	if (agent == NULL)
		return false;
	*flags = agent->saverFlags;
	*blankTime = agent->saverBlankTime;
	*blankCorner = agent->saverBlankCorner;
	*neverBlankCorner = agent->saverNeverCorner;
	return true;
}


//! Never waits, and never starts a program itself (audit R8).
status_t
InputServer::StartScreenSaver()
{
	BAutolock _(fInputMethodLineLock);
	InputAgent* agent = _SecureScreen() ? NULL : _InputAgentLocked();
	if (agent == NULL)
		return B_NOT_ALLOWED;
	BMessage start(IS_R5_START_SCREEN_SAVER);
	start.AddData(kAgentTokenField, B_RAW_TYPE, agent->token,
		kAgentTokenSize);
	return agent->messenger.SendMessage(&start, (BHandler*)NULL, 0);
}


bool
InputServer::ScreenSaverHeld()
{
	// The power service sends the list every few seconds while a hold
	// exists. Without a recent one (it quit or hangs) nothing holds.
	static const bigtime_t kHoldStale = 15000000;
	BAutolock _(fInputMethodLineLock);
	return !_SecureScreen()
		&& system_time() - fScreenSaverHoldTime < kHoldStale
		&& fScreenSaverHolds.find(fInputMethodUid) != fScreenSaverHolds.end();
}


extern "C" _EXPORT bool
_r5_input_server_screen_saver(int32* flags, bigtime_t* blankTime,
	int32* blankCorner, int32* neverBlankCorner)
{
	return gInputServer != NULL && gInputServer->ShownScreenSaver(flags,
		blankTime, blankCorner, neverBlankCorner);
}


extern "C" _EXPORT status_t
_r5_input_server_start_screen_saver()
{
	if (gInputServer == NULL)
		return B_NO_INIT;
	return gInputServer->StartScreenSaver();
}


//! For the screen_saver filter (docs/design/KEEP-SCREEN-ON.md).
extern "C" _EXPORT bool
_r5_input_server_screen_saver_held()
{
	return gInputServer != NULL && gInputServer->ScreenSaverHeld();
}


/*!	For the mouse add-on (#5195): the touchpad settings of the person on
	screen, else uid 0's, for a touchpad that starts after the person
	changed. Private to input_server and its add-ons, like the two above.
*/
extern "C" _EXPORT status_t
_r5_input_server_touchpad_settings(BMessage* settings)
{
	if (gInputServer == NULL || settings == NULL)
		return B_NO_INIT;
	return gInputServer->TouchpadSettings(settings);
}


/*!	For the padblocker filter (#5195): how long after a key a touchpad
	click is skipped, in milliseconds, for the person on screen; 0 is off.
*/
extern "C" _EXPORT int32
_r5_input_server_padblocker_threshold()
{
	if (gInputServer == NULL)
		return kDefaultTouchpadSettings.padblocker_threshold;
	return gInputServer->PadBlockerThreshold();
}


/*!	For the touch filter: an event for the event loop, as from a device. It
	belongs to input_server when this returns B_OK.
*/
extern "C" _EXPORT status_t
_r5_input_server_enqueue_event(BMessage* event)
{
	if (gInputServer == NULL || event == NULL)
		return B_NO_INIT;
	return gInputServer->EnqueueDeviceMessage(event);
}


status_t
InputServer::TouchpadSettings(BMessage* settings)
{
	BAutolock _(fTouchpadLock);
	*settings = fTouchpadSettings;
	return B_OK;
}


int32
InputServer::PadBlockerThreshold()
{
	return atomic_get(&fPadBlockerThreshold);
}


//! The Touchpad_settings of _SettingsHome(), else empty (the defaults).
void
InputServer::_ReadTouchpadSettings(BMessage& settings)
{
	BString home;
	bool person = _SettingsHome(home);
	BMallocIO file;
	settings.MakeEmpty();
	if (r5_admin_read_home_file(person ? home.String() : NULL,
			kTouchpadRelative, file, kMaxTouchpadSettingsSize) == B_OK
		&& settings.Unflatten(&file) != B_OK) {
		settings.MakeEmpty();
	}
}


/*!	Keeps \a settings (a B_SET_TOUCHPAD_SETTINGS message) as the touchpad
	settings in use: those of _SettingsHome() when the person changes, and
	those the Input preference sends when it changes them.
*/
void
InputServer::_SetTouchpadSettings(const BMessage& settings)
{
	int16 threshold;
	if (settings.FindInt16("padblocker_threshold", &threshold) != B_OK)
		threshold = kDefaultTouchpadSettings.padblocker_threshold;
	atomic_set(&fPadBlockerThreshold, threshold < 0 ? 0 : threshold);

	BAutolock _(fTouchpadLock);
	fTouchpadSettings = settings;
}


//! Sign in, the lock (nobody on screen), or the administrator prompt.
bool
InputServer::_SecureScreen()
{
	return atomic_get(&fPointerGuarded) != 0 || fInputMethodUid == 0;
}


/*!	Who sent \a message: the sender the kernel named on the admin port,
	stamped by _AdminRequest() with this start's secret. A message
	input_server posted to itself carries its own mark
	(r5_admin_mark_local()) and counts as uid 0. Anything else, everything
	that came straight to the public port, is nobody.
*/
bool
InputServer::_Sender(const BMessage* message, r5_admin_sender& sender)
{
	if (message == NULL)
		return false;
	const void* secret;
	ssize_t size;
	if (fStampReady && message->FindData(kStampSecretField, B_RAW_TYPE,
			&secret, &size) == B_OK && size == (ssize_t)sizeof(fStampSecret)) {
		uint8 difference = 0;
		for (size_t i = 0; i < sizeof(fStampSecret); i++)
			difference |= ((const uint8*)secret)[i] ^ fStampSecret[i];
		int32 uid;
		int32 gid;
		int32 team;
		if (difference == 0
			&& message->FindInt32(kStampUidField, &uid) == B_OK
			&& message->FindInt32(kStampGidField, &gid) == B_OK
			&& message->FindInt32(kStampTeamField, &team) == B_OK) {
			sender.uid = (uid_t)uid;
			sender.gid = (gid_t)gid;
			sender.team = team;
			return true;
		}
		return false;
	}
	if (r5_admin_is_local(message)) {
		sender.uid = 0;
		sender.gid = 0;
		sender.team = Team();
		return true;
	}
	return false;
}


bool
InputServer::_SenderIsSystem(const BMessage* message)
{
	r5_admin_sender sender;
	return _Sender(message, sender) && sender.uid == 0;
}


//! The keys and modifiers: uid 0, or the person on screen when it is not
//! the secure screen.
bool
InputServer::_MaySeeKeys(const BMessage* message)
{
	r5_admin_sender sender;
	if (!_Sender(message, sender))
		return false;
	if (sender.uid == 0)
		return true;
	return sender.uid == fInputMethodUid && !_SecureScreen();
}


//! The same rule for the settings of the keyboard and the mouse.
bool
InputServer::_MayChangeSettings(const BMessage* message)
{
	return _MaySeeKeys(message);
}


//! True when the program image of \a team is \a path.
/*static*/ bool
InputServer::_TeamRuns(team_id team, const char* path)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &info) == B_OK) {
		if (info.type == B_APP_IMAGE)
			return strcmp(info.name, path) == 0;
	}
	return false;
}


//! The requests of libbe and app_server that the admin port takes.
/*static*/ bool
InputServer::_IsClientRequest(uint32 what)
{
	switch (what) {
		case IS_GET_MOUSE_TYPE:
		case IS_SET_MOUSE_TYPE:
		case IS_GET_MOUSE_ACCELERATION:
		case IS_SET_MOUSE_ACCELERATION:
		case IS_GET_KEY_REPEAT_DELAY:
		case IS_SET_KEY_REPEAT_DELAY:
		case IS_GET_KEY_INFO:
		case IS_GET_MODIFIERS:
		case IS_GET_MODIFIER_KEY:
		case IS_SET_MODIFIER_KEY:
		case IS_SET_KEYBOARD_LOCKS:
		case IS_GET_MOUSE_SPEED:
		case IS_SET_MOUSE_SPEED:
		case IS_SET_MOUSE_POSITION:
		case IS_GET_MOUSE_MAP:
		case IS_SET_MOUSE_MAP:
		case IS_GET_KEYBOARD_ID:
		case IS_GET_CLICK_SPEED:
		case IS_SET_CLICK_SPEED:
		case IS_GET_KEY_REPEAT_RATE:
		case IS_SET_KEY_REPEAT_RATE:
		case IS_GET_KEY_MAP:
		case IS_RESTORE_KEY_MAP:
		case IS_FOCUS_IM_AWARE_VIEW:
		case IS_UNFOCUS_IM_AWARE_VIEW:
		case IS_SET_METHOD:
		case IS_METHOD_REGISTER:
		case IS_FIND_DEVICES:
		case IS_WATCH_DEVICES:
		case IS_IS_DEVICE_RUNNING:
		case IS_START_DEVICE:
		case IS_STOP_DEVICE:
		case IS_CONTROL_DEVICES:
		case IS_ACQUIRE_INPUT:
		case IS_RELEASE_INPUT:
		case IS_SCREEN_BOUNDS_UPDATED:
		case IS_R5_GET_MOUSE_WHEEL:
		case IS_R5_SET_MOUSE_WHEEL:
		case IS_R5_SET_TOUCHSCREEN_SETTINGS:
			return true;
	}
	return false;
}


void
InputServer::_StampSender(BMessage* message, const r5_admin_sender& sender)
{
	_RemoveStamp(message);
	if (!fStampReady)
		return;
	message->AddInt32(kStampUidField, (int32)sender.uid);
	message->AddInt32(kStampGidField, (int32)sender.gid);
	message->AddInt32(kStampTeamField, sender.team);
	message->AddData(kStampSecretField, B_RAW_TYPE, fStampSecret,
		sizeof(fStampSecret));
}


//! Before a request goes on (AddOnManager) or away: the secret stays here.
/*static*/ void
InputServer::_RemoveStamp(BMessage* message)
{
	message->RemoveName(kStampUidField);
	message->RemoveName(kStampGidField);
	message->RemoveName(kStampTeamField);
	message->RemoveName(kStampSecretField);
}


/*!	Fills \a buffer from /dev/urandom, read in blocks. Called with
	fRealEventLock held.
*/
bool
InputServer::_RandomBytes(uint8* buffer, size_t size)
{
	if (fRandomFD < 0 || size > sizeof(fRandomPool))
		return false;
	if (sizeof(fRandomPool) - fRandomUsed < size) {
		size_t done = 0;
		while (done < sizeof(fRandomPool)) {
			ssize_t bytes = read(fRandomFD, fRandomPool + done,
				sizeof(fRandomPool) - done);
			if (bytes <= 0)
				return false;
			done += bytes;
		}
		fRandomUsed = 0;
	}
	memcpy(buffer, fRandomPool + fRandomUsed, size);
	// A used id is not kept in the pool.
	memset(fRandomPool + fRandomUsed, 0, size);
	fRandomUsed += size;
	return true;
}


/*!	Gives a key or click event that a device made a new random id and keeps
	its fields (review A follow-up). A window of a uid 0 program takes a key
	or a click only when input_server says it is one of these
	(r5_admin_event_is_real()): another program can write any message to
	that window's port, but cannot know the id of an event it was not sent.
	Without randomness the event gets no id, and such windows refuse it.
*/
void
InputServer::_MarkRealEvent(BMessage* event)
{
	if (!event->HasInt64("when"))
		event->AddInt64("when", system_time());

	BAutolock _(fRealEventLock);
	uint8 id[kRealEventIdSize];
	if (!_RandomBytes(id, sizeof(id)))
		return;
	if (event->AddData(kRealEventField, B_RAW_TYPE, id, sizeof(id)) != B_OK)
		return;

	RealEvent& slot = fRealEvents[fNextRealEvent];
	fNextRealEvent = (fNextRealEvent + 1) % kMaxRealEvents;
	r5_real_event_copy_fields(*event, slot.fields);
	slot.sent = system_time();
}


/*!	True when \a event (fields copied with r5_real_event_copy_fields()) is
	one of the last real events, sent at most kRealEventMaxAge ago, with all
	its fields the same. A key that was let go before the window read it
	still counts.
*/
bool
InputServer::_IsRealEvent(const BMessage* event)
{
	const void* id = NULL;
	ssize_t size = 0;
	if (event->FindData(kRealEventField, B_RAW_TYPE, 0, &id, &size) != B_OK
		|| id == NULL || size != kRealEventIdSize) {
		return false;
	}
	BMessage fields;
	r5_real_event_copy_fields(*event, fields);

	BAutolock _(fRealEventLock);
	bigtime_t now = system_time();
	for (int32 i = 0; i < kMaxRealEvents; i++) {
		const RealEvent& slot = fRealEvents[i];
		if (slot.sent == 0 || now - slot.sent > kRealEventMaxAge)
			continue;
		const void* slotId = NULL;
		ssize_t slotSize = 0;
		if (slot.fields.FindData(kRealEventField, B_RAW_TYPE, 0, &slotId,
				&slotSize) != B_OK || slotSize != kRealEventIdSize
			|| memcmp(slotId, id, kRealEventIdSize) != 0) {
			continue;
		}
		return r5_real_event_fields_equal(slot.fields, fields);
	}
	return false;
}


void
InputServer::_PostLocal(BMessage* message)
{
	if (r5_admin_mark_local(message) == B_OK)
		PostMessage(message);
}


//! Saves the settings or the keymap in the looper, marked as our own.
void
InputServer::_SaveLater(uint32 what)
{
	BMessage message(what);
	_PostLocal(&message);
}
// SPDX-SnippetEnd


status_t
InputServer::HandleSetMousePosition(BMessage* message, BMessage* reply)
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (atomic_get(&fPointerGuarded) != 0) {
		syslog(LOG_WARNING, "input_server: refused set mouse position while "
			"pointer is guarded\n");
		return B_NOT_ALLOWED;
	}
// SPDX-SnippetEnd

	BPoint where;
	if (message->FindPoint("where", &where) != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		syslog(LOG_INFO, "input_server: set mouse position without a"
			" \"where\"\n");
// SPDX-SnippetEnd
		return B_BAD_VALUE;
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Rare (set_mouse_position(), a new screen layout): one line each, in
	// client coordinates (docs/DISPLAY-CORE.md).
	syslog(LOG_INFO, "input_server: set mouse position %d,%d\n",
		(int)where.x, (int)where.y);
// SPDX-SnippetEnd

	// create a new event for this and enqueue it to the event list just like any other

	BMessage* event = new BMessage(B_MOUSE_MOVED);
	if (event == NULL)
		return B_NO_MEMORY;

	event->AddPoint("where", where);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// from _DispatchMessage()'s new screens: the exact pixel
	BPoint realWhere;
	if (message->FindPoint(kRealWhereField, &realWhere) == B_OK)
		event->AddPoint(kRealWhereField, realWhere);
// SPDX-SnippetEnd
	event->AddBool("be:set_mouse", true);
	if (EnqueueDeviceMessage(event) != B_OK) {
		delete event;
		return B_NO_MEMORY;
	}

	return B_OK;
}


// #pragma mark - Keyboard settings


status_t
InputServer::HandleGetSetKeyboardID(BMessage* message, BMessage* reply)
{
	int16 id;
	if (message->FindInt16("id", &id) == B_OK) {
		fKeyboardID = (uint16)id;
		return B_OK;
	}
	return reply->AddInt16("id", fKeyboardID);
}


status_t
InputServer::HandleGetSetKeyRepeatRate(BMessage* message, BMessage* reply)
{
	int32 keyRepeatRate;
	if (message->FindInt32("rate", &keyRepeatRate) == B_OK) {
		fKeyboardSettings.SetKeyboardRepeatRate(keyRepeatRate);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_SaveLater(IS_SAVE_SETTINGS);
// SPDX-SnippetEnd

		BMessage msg(IS_CONTROL_DEVICES);
		msg.AddInt32("type", B_KEYBOARD_DEVICE);
		msg.AddInt32("code", B_KEY_REPEAT_RATE_CHANGED);
		return fAddOnManager->PostMessage(&msg);
	}

	return reply->AddInt32("rate", fKeyboardSettings.KeyboardRepeatRate());
}


status_t
InputServer::HandleGetSetKeyMap(BMessage* message, BMessage* reply)
{
	CALLED();

	status_t status;
	if (message->what == IS_GET_KEY_MAP) {
		status = reply->AddData("keymap", B_ANY_TYPE, &fKeys, sizeof(fKeys));
		if (status == B_OK)
			status = reply->AddData("key_buffer", B_ANY_TYPE, fChars, fCharsSize);

		return status;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The keymap of the person on screen (_RestoreKeymap(), also used when
	// that person changes).
	return _RestoreKeymap();
// SPDX-SnippetEnd
}


status_t
InputServer::HandleFocusUnfocusIMAwareView(BMessage* message,
	BMessage* reply)
{
	CALLED();

	BMessenger messenger;
	status_t status = message->FindMessenger("view", &messenger);
	if (status != B_OK)
		return status;

	// check if current view is ours

	if (message->what == IS_FOCUS_IM_AWARE_VIEW) {
		PRINT(("HandleFocusUnfocusIMAwareView : entering\n"));
		fInputMethodAware = true;
	} else {
		PRINT(("HandleFocusUnfocusIMAwareView : leaving\n"));
		fInputMethodAware = false;
	}

	return B_OK;
}


/*!	Enqueues the message into the event queue.
	The message must only be deleted in case this method returns an error.
*/
status_t
InputServer::EnqueueDeviceMessage(BMessage* message)
{
	CALLED();

	BAutolock _(fEventQueueLock);
	if (!fEventQueue.AddItem(message))
		return B_NO_MEMORY;

	if (fEventQueue.CountItems() == 1) {
		// notify event loop only if we haven't already done so
		write_port_etc(fEventLooperPort, 1, NULL, 0, B_RELATIVE_TIMEOUT, 0);
	}
	return B_OK;
}


/*!	Enqueues the message into the method queue.
	The message must only be deleted in case this method returns an error.
*/
status_t
InputServer::EnqueueMethodMessage(BMessage* message)
{
	CALLED();
	PRINT(("%s what:%c%c%c%c\n", __PRETTY_FUNCTION__,
		(char)(message->what >> 24), (char)(message->what >> 16),
		(char)(message->what >> 8), (char)message->what));

#ifdef DEBUG
	if (message->what == 'IMEV') {
		int32 code;
		message->FindInt32("be:opcode", &code);
		PRINT(("%s be:opcode %" B_PRId32 "\n", __PRETTY_FUNCTION__, code));
	}
#endif

	BAutolock _(fEventQueueLock);
	if (!fMethodQueue.AddItem(message))
		return B_NO_MEMORY;

	if (fMethodQueue.CountItems() == 1) {
		// notify event loop only if we haven't already done so
		write_port_etc(fEventLooperPort, 0, NULL, 0, B_RELATIVE_TIMEOUT, 0);
	}
	return B_OK;
}


status_t
InputServer::SetNextMethod(bool direction)
{
	BAutolock _(gInputMethodListLocker);

	int32 index = gInputMethodList.IndexOf(fActiveMethod);
	int32 oldIndex = index;

	index += (direction ? 1 : -1);

	if (index < -1)
		index = gInputMethodList.CountItems() - 1;
	if (index >= gInputMethodList.CountItems())
		index = -1;

	if (index == oldIndex)
		return B_BAD_INDEX;

	BInputServerMethod *method = &gKeymapMethod;

	if (index != -1)
		method = (BInputServerMethod *)gInputMethodList.ItemAt(index);

	SetActiveMethod(method);
	return B_OK;
}


void
InputServer::SetActiveMethod(BInputServerMethod* method)
{
	CALLED();
	if (fActiveMethod)
		fActiveMethod->fOwner->MethodActivated(false);

	fActiveMethod = method;

	if (fActiveMethod)
		fActiveMethod->fOwner->MethodActivated(true);
}


const BMessenger*
InputServer::MethodReplicant()
{
	return fReplicantMessenger;
}


void
InputServer::SetMethodReplicant(const BMessenger* messenger)
{
	fReplicantMessenger = messenger;
}


bool
InputServer::EventLoopRunning()
{
	return fEventLooperPort >= B_OK;
}


status_t
InputServer::GetDeviceInfo(const char* name, input_device_type *_type,
	bool *_isRunning)
{
    BAutolock lock(fInputDeviceListLocker);

	for (int32 i = fInputDeviceList.CountItems() - 1; i >= 0; i--) {
		InputDeviceListItem* item = (InputDeviceListItem*)fInputDeviceList.ItemAt(i);

		if (item->HasName(name)) {
			if (_type)
				*_type = item->Type();
			if (_isRunning)
				*_isRunning = item->Running();

			return B_OK;
		}
	}

	return B_NAME_NOT_FOUND;
}


status_t
InputServer::GetDeviceInfos(BMessage *msg)
{
	CALLED();
	BAutolock lock(fInputDeviceListLocker);

	for (int32 i = fInputDeviceList.CountItems() - 1; i >= 0; i--) {
		InputDeviceListItem* item = (InputDeviceListItem*)fInputDeviceList.ItemAt(i);
		msg->AddString("device", item->Name());
		msg->AddInt32("type", item->Type());
	}
	return B_OK;
}


status_t
InputServer::UnregisterDevices(BInputServerDevice& serverDevice,
	input_device_ref **devices)
{
    CALLED();
    BAutolock lock(fInputDeviceListLocker);

	if (devices != NULL) {
		// remove the devices as specified only
		input_device_ref *device = NULL;
		for (int32 i = 0; (device = devices[i]) != NULL; i++) {
			for (int32 j = fInputDeviceList.CountItems() - 1; j >= 0; j--) {
				InputDeviceListItem* item = (InputDeviceListItem*)fInputDeviceList.ItemAt(j);

				if (item->ServerDevice() == &serverDevice && item->HasName(device->name)) {
					_DeviceStopping(*item);
					item->Stop();
					if (fInputDeviceList.RemoveItem(j)) {
						BMessage message(IS_NOTIFY_DEVICE);
						message.AddBool("added", false);
						message.AddString("name", item->Name());
						message.AddInt32("type", item->Type());
						fAddOnManager->PostMessage(&message);
						delete item;
					}
					break;
				}
			}
		}
	} else {
		// remove all devices from this BInputServerObject
		for (int32 i = fInputDeviceList.CountItems() - 1; i >= 0; i--) {
			InputDeviceListItem* item = (InputDeviceListItem*)fInputDeviceList.ItemAt(i);

			if (item->ServerDevice() == &serverDevice) {
				_DeviceStopping(*item);
				item->Stop();
				if (fInputDeviceList.RemoveItem(i))
					delete item;
			}
		}
	}

    return B_OK;
}


status_t
InputServer::RegisterDevices(BInputServerDevice& serverDevice,
	input_device_ref** devices)
{
	if (devices == NULL)
		return B_BAD_VALUE;

	BAutolock lock(fInputDeviceListLocker);

	input_device_ref *device = NULL;
	for (int32 i = 0; (device = devices[i]) != NULL; i++) {
		if (device->type != B_POINTING_DEVICE
			&& device->type != B_KEYBOARD_DEVICE
			&& device->type != B_UNDEFINED_DEVICE)
			continue;

		// find existing input server device

		bool found = false;
		for (int32 j = fInputDeviceList.CountItems() - 1; j >= 0; j--) {
			InputDeviceListItem* item = (InputDeviceListItem*)fInputDeviceList.ItemAt(j);

			if (item->HasName(device->name)) {
debug_printf("InputServer::RegisterDevices() device_ref already exists: %s\n", device->name);
				PRINT(("RegisterDevices found %s\n", device->name));
				found = true;
				break;
			}
		}

		if (!found) {
			PRINT(("RegisterDevices not found %s\n", device->name));
			InputDeviceListItem* item = new (nothrow) InputDeviceListItem(serverDevice,
				*device);
			if (item != NULL && fInputDeviceList.AddItem(item)) {
				item->Start();
				_DeviceStarted(*item);
				BMessage message(IS_NOTIFY_DEVICE);
				message.AddBool("added", true);
				message.AddString("name", item->Name());
				message.AddInt32("type", item->Type());
				fAddOnManager->PostMessage(&message);
			} else {
				delete item;
				return B_NO_MEMORY;
			}
		}
	}

	return B_OK;
}


status_t
InputServer::StartStopDevices(const char* name, input_device_type type,
	bool doStart)
{
	CALLED();
	BAutolock lock(fInputDeviceListLocker);

	for (int32 i = fInputDeviceList.CountItems() - 1; i >= 0; i--) {
		InputDeviceListItem* item
			= (InputDeviceListItem*)fInputDeviceList.ItemAt(i);
		if (!item)
			continue;

		if (item->Matches(name, type)) {
			if (doStart == item->Running()) {
				if (name)
					return B_OK;
				else
					continue;
			}

			if (doStart) {
				item->Start();
				_DeviceStarted(*item);
			} else {
				_DeviceStopping(*item);
				item->Stop();
			}

			BMessage message(IS_NOTIFY_DEVICE);
			message.AddBool("started", doStart);
			message.AddString("name", item->Name());
			message.AddInt32("type", item->Type());
			fAddOnManager->PostMessage(&message);

			if (name)
				return B_OK;
		}
	}

	if (name) {
		// item not found
		return B_ERROR;
	}

	return B_OK;
}



status_t
InputServer::StartStopDevices(BInputServerDevice& serverDevice, bool doStart)
{
	CALLED();
	BAutolock lock(fInputDeviceListLocker);

	for (int32 i = fInputDeviceList.CountItems() - 1; i >= 0; i--) {
		InputDeviceListItem* item = (InputDeviceListItem*)fInputDeviceList.ItemAt(i);

		if (item->ServerDevice() != &serverDevice)
			continue;

		if (doStart == item->Running())
			continue;

		if (doStart) {
			item->Start();
			_DeviceStarted(*item);
		} else {
			_DeviceStopping(*item);
			item->Stop();
		}

		BMessage message(IS_NOTIFY_DEVICE);
		message.AddBool("started", doStart);
		message.AddString("name", item->Name());
		message.AddInt32("type", item->Type());
		fAddOnManager->PostMessage(&message);
	}

	return B_OK;
}


status_t
InputServer::ControlDevices(const char* name, input_device_type type,
	uint32 code, BMessage* message)
{
	CALLED();
	BAutolock lock(fInputDeviceListLocker);

	for (int32 i = fInputDeviceList.CountItems() - 1; i >= 0; i--) {
		InputDeviceListItem* item = (InputDeviceListItem*)fInputDeviceList.ItemAt(i);
		if (!item)
			continue;

		if (item->Matches(name, type)) {
			item->Control(code, message);

			if (name)
				return B_OK;
		}
	}

	if (name)
		return B_ERROR;

	return B_OK;
}


bool
InputServer::SafeMode()
{
	return __get_safemode_boolean(B_SAFEMODE_SAFE_MODE, false)
		|| __get_safemode_boolean(B_SAFEMODE_DISABLE_USER_ADD_ONS, false);
}


status_t
InputServer::_StartEventLoop()
{
	CALLED();
	fEventLooperPort = create_port(100, "input server events");
	if (fEventLooperPort < 0) {
		PRINTERR(("InputServer: create_port error: (0x%" B_PRIx32 ") %s\n",
			fEventLooperPort, strerror(fEventLooperPort)));
		return fEventLooperPort;
	}

	thread_id thread = spawn_thread(_EventLooper, "_input_server_event_loop_",
		B_REAL_TIME_DISPLAY_PRIORITY + 3, this);
	if (thread < B_OK || resume_thread(thread) < B_OK) {
		if (thread >= B_OK)
			kill_thread(thread);
		delete_port(fEventLooperPort);
		fEventLooperPort = -1;
		return thread < B_OK ? thread : B_ERROR;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	sEventLoopThread = thread;
// SPDX-SnippetEnd
	return B_OK;
}


status_t
InputServer::_EventLooper(void* arg)
{
	InputServer* self = (InputServer*)arg;
	self->_EventLoop();

	return B_OK;
}


void
InputServer::_EventLoop()
{
	while (true) {
		// Block until we find the size of the next message
		ssize_t length = port_buffer_size(fEventLooperPort);
		if (length < B_OK) {
			PRINT(("[Event Looper] port gone, exiting.\n"));
			return;
		}

		PRINT(("[Event Looper] BMessage Size = %lu\n", length));

		char buffer[length];
		int32 code;
		status_t err = read_port(fEventLooperPort, &code, buffer, length);
		if (err != length) {
			if (err >= 0) {
				PRINTERR(("InputServer: failed to read full packet "
					"(read %" B_PRIu32 " of %lu)\n", err, length));
			} else {
				PRINTERR(("InputServer: read_port error: (0x%" B_PRIx32
					") %s\n", err, strerror(err)));
			}
			continue;
		}

		EventList events;
		if (fEventQueueLock.Lock()) {
			// move the items to our own list to block the event queue as short
			// as possible
			events.AddList(&fEventQueue);
			fEventQueue.MakeEmpty();
			fEventQueueLock.Unlock();
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Every team may write to this port, and input_server only writes
		// empty wake-ups to it (EnqueueDeviceMessage(),
		// EnqueueMethodMessage()). An event in the message itself came
		// from another program: it would reach the focused window as a
		// real key or click and set the key states that the administrator
		// prompt trusts (review A, finding 1). It is dropped.
		if (length > 0) {
			PRINTERR(("InputServer: dropped an event written to the event "
				"port by another team\n"));
			length = 0;
		}
// SPDX-SnippetEnd

		if (length > 0) {
			BMessage* event = new BMessage;

			if ((err = event->Unflatten(buffer, length)) < 0) {
				PRINTERR(("[InputServer] Unflatten() error: (0x%" B_PRIx32
					") %s\n", err, strerror(err)));
				delete event;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				for (int32 i = 0; i < events.CountItems(); i++)
					delete events.ItemAt(i);
				events.MakeEmpty();
// SPDX-SnippetEnd
				continue;
			}

			events.AddItem(event);
		}

		// This is where the message should be processed.

		if (_SanitizeEvents(events)
			&& _MethodizeEvents(events)
			&& _FilterEvents(events)) {
			_UpdateMouseAndKeys(events);
			_DispatchEvents(events);
		}
	}
}


/*!	Updates the internal mouse position and keyboard info. */
void
InputServer::_UpdateMouseAndKeys(EventList& events)
{
	for (int32 index = 0; BMessage* event = (BMessage*)events.ItemAt(index);
			index++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Events an input agent gave back (_InjectEvents()) never set the
		// key states, which get_key_info() reports as the keys really held
		// down, and are dropped once Sign in, the lock or the administrator
		// prompt is on screen, also when they were queued before
		// (review A, finding 1).
		bool injected = event->HasBool(kShortcutInjectedField);
		if (injected && _SecureScreen()) {
			events.RemoveItemAt(index--);
			delete event;
			continue;
		}
// SPDX-SnippetEnd
		switch (event->what) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			case B_R5_TOUCH_POINTER:
			case B_PINCH_CHANGED:
			case B_TOUCH_CHANGED:
			{
				// to the pixel, as the pointer below
				BAutolock _(sInputStateLocker);
				BPoint where;
				for (int32 i = 0; sScaled
						&& event->FindPoint("where", i, &where) == B_OK; i++) {
					where = logical_to_real(where);
					where.ConstrainTo(fFrame);
					event->ReplacePoint("where", i, where);
				}
				break;
			}
			// SPDX-SnippetEnd

			case B_MOUSE_DOWN:
			case B_MOUSE_UP:
			case B_MOUSE_MOVED:
			{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				BAutolock _(sInputStateLocker);
				if (injected && _SecureScreen()) {
					// The guard came on since the check above.
					events.RemoveItemAt(index--);
					delete event;
					continue;
				}
				if (sScaled) {
					// Display scaling: after the filters, to the pixel for
					// app_server; the one the event came with, unless a
					// filter moved the pointer.
					BPoint where;
					BPoint real;
					if (event->FindPoint("where", &where) == B_OK) {
						if (event->FindPoint(kRealWhereField, &real) != B_OK
							|| real_to_logical(real) != where) {
							real = logical_to_real(where);
							real.ConstrainTo(fFrame);
						}
						set_point(event, "where", real);
					}
					event->RemoveName(kRealWhereField);
				}
				event->FindPoint("where", &fMousePos);
				if (event->FindInt32("buttons", &sMouseButtons) != B_OK
					&& event->what == B_MOUSE_UP)
					sMouseButtons = 0;
				fInjectedButtons = injected && sMouseButtons != 0;
// SPDX-SnippetEnd
				break;
			}

			case B_KEY_DOWN:
			case B_UNMAPPED_KEY_DOWN:
			{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				uint32 currentModifiers;
				{
					BAutolock _(sInputStateLocker);
					// update modifiers
					uint32 modifiers;
					if (!injected && event->FindInt32("modifiers",
							(int32*)&modifiers) == B_OK)
						fKeyInfo.modifiers = modifiers;

					// update key states
					const uint8 *data;
					ssize_t size;
					if (!injected && event->FindData("states", B_UINT8_TYPE,
							(const void**)&data, &size) == B_OK) {
						PRINT(("updated keyinfo\n"));
						if (size == sizeof(fKeyInfo.key_states))
							memcpy(fKeyInfo.key_states, data, size);
					}

					currentModifiers = fKeyInfo.modifiers;
					PRINT(("SanitizeEvents: %" B_PRIx32 ", %x\n", fKeyInfo.modifiers,
						fKeyInfo.key_states[KEY_Spacebar >> 3]));
				}

				{
					BAutolock _(gInputMethodListLocker);
					if (fActiveMethod == NULL)
						break;
				}
// SPDX-SnippetEnd

				// we scan for Alt+Space key down events which means we change
				// to next input method
				// (pressing "shift" will let us switch to the previous method)

				// If there is only one input method, SetNextMethod will return
				// B_BAD_INDEX and the event will be forwarded to the user.

				uint8 byte;
				if (event->FindInt8("byte", (int8*)&byte) < B_OK)
					byte = 0;

				if ((((currentModifiers & B_COMMAND_KEY) != 0 && byte == ' ')
						|| byte == B_HANKAKU_ZENKAKU)
					&& SetNextMethod((currentModifiers & B_SHIFT_KEY) == 0)
							== B_OK) {
					// this event isn't sent to the user
					events.RemoveItemAt(index);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
					index--;
// SPDX-SnippetEnd
					delete event;
					index--;
					continue;
				}
				break;
			}
		}
	}
}


/*!	Frees events from unwanted fields, adds missing fields, and removes
	unwanted events altogether.
*/
bool
InputServer::_SanitizeEvents(EventList& events)
{
	CALLED();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BAutolock _(sInputStateLocker);
// SPDX-SnippetEnd

	for (int32 index = 0; BMessage* event = (BMessage*)events.ItemAt(index);
			index++) {
		switch (event->what) {
	   		case B_MOUSE_MOVED:
	   		case B_MOUSE_DOWN:
	   		{
				int32 buttons;
	   			if (event->FindInt32("buttons", &buttons) != B_OK)
	   				event->AddInt32("buttons", 0);

	   			// supposed to fall through
	   		}
	   		case B_MOUSE_UP:
	   		{
	   			BPoint where;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				bool r5Pixels = false;
// SPDX-SnippetEnd
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// The screen a touch screen or its pen belongs to: the main
				// one for every other device.
				BRect r5Screen = sMainFrame;
				if (event->HasBool(R5_DIGITIZER_FIELD)
					&& !_R5DigitizerScreen(event, r5Screen)) {
					// it has none now: the panel is off
					events.RemoveItemAt(index--);
					delete event;
					break;
				}
				if (event->HasBool(R5_DIGITIZER_FIELD)
					&& sTouchSettings.penButton != B_SECONDARY_MOUSE_BUTTON) {
					// The tablet add-on reports the button on the pen as the
					// second one.
					int32 pressed = event->GetInt32("buttons", 0);
					if ((pressed & B_SECONDARY_MOUSE_BUTTON) != 0) {
						event->SetInt32("buttons", sTouchSettings.penButton
							| (pressed & ~B_SECONDARY_MOUSE_BUTTON));
					}
				}
				// SPDX-SnippetEnd
				int32 x, y;
				float absX, absY;

				if (event->FindInt32("x", &x) == B_OK
					&& event->FindInt32("y", &y) == B_OK) {
					where.x = fMousePos.x + x;
					where.y = fMousePos.y - y;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					if (sScaled) {
						where = r5_move_pointer(sScreenFrames, sScreenLogical,
							sScreenScales, sScreenCount, fMousePos, where);
					}
					r5Pixels = true;
// SPDX-SnippetEnd

					event->RemoveName("x");
					event->RemoveName("y");
					event->AddInt32("be:delta_x", x);
					event->AddInt32("be:delta_y", y);

					PRINT(("new position: %f, %f, %" B_PRId32 ", %" B_PRId32
						"\n", where.x, where.y, x, y));
				} else if (event->FindFloat("x", &absX) == B_OK
					&& event->FindFloat("y", &absY) == B_OK) {
					// The device gives us absolute screen coords in range 0..1;
					// convert them to absolute screen position
					// (the message is supposed to contain the original
					// absolute coordinates as "be:tablet_x/y").
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
					where.x = r5Screen.left + absX * r5Screen.Width();
					where.y = r5Screen.top + absY * r5Screen.Height();
					r5Pixels = true;
// SPDX-SnippetEnd

					event->RemoveName("x");
					event->RemoveName("y");
					PRINT(("new position : %f, %f\n", where.x, where.y));
				} else if (event->FindPoint("where", &where) == B_OK) {
					PRINT(("new position : %f, %f\n", where.x, where.y));
				}

				// Constrain and filter the mouse coords and add the final
				// point to the message.
				where.x = roundf(where.x);
				where.y = roundf(where.y);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// Display scaling: fFrame is in pixels. An event a program
				// or a filter made has a logical "where" and no pixel yet.
				if (sScaled) {
					BPoint real = where;
					if (!r5Pixels
						&& event->FindPoint(kRealWhereField, &real) != B_OK)
						real = logical_to_real(where);
					real.ConstrainTo(fFrame);
					set_point(event, kRealWhereField, real);
					where = real_to_logical(real);
				} else
					where.ConstrainTo(fFrame);
// SPDX-SnippetEnd
				if (event->ReplacePoint("where", where) != B_OK)
					event->AddPoint("where", where);

				if (!event->HasInt64("when"))
					event->AddInt64("when", system_time());

				event->AddInt32("modifiers", fKeyInfo.modifiers);
				break;
	   		}
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			case B_R5_PEN_NEAR:
				// "Away" always goes on: the choice can change in between.
				if (!sTouchSettings.penIgnoresFingers
					&& event->GetBool("near", false)) {
					events.RemoveItemAt(index--);
					delete event;
				}
				break;

			case B_R5_TOUCH_FRAME:
			{
				// Where each finger is, on the screen of this touch screen
				BRect screen = sMainFrame;
				_R5DigitizerScreen(event, screen);
				event->SetInt64(R5_TOUCH_HOLD_FIELD,
					sTouchSettings.holdTime * 1000LL);
				event->SetBool(R5_TOUCH_CIRCLE_FIELD,
					sTouchSettings.showCircle);
				event->RemoveName("where");
				float x, y;
				for (int32 i = 0; event->FindFloat("x", i, &x) == B_OK
						&& event->FindFloat("y", i, &y) == B_OK; i++) {
					BPoint where(roundf(screen.left + x * screen.Width()),
						roundf(screen.top + y * screen.Height()));
					where.ConstrainTo(fFrame);
					if (sScaled)
						where = real_to_logical(where);
					event->AddPoint("where", where);
				}
				break;
			}
			// SPDX-SnippetEnd
			case B_KEY_DOWN:
			case B_UNMAPPED_KEY_DOWN:
				// add modifiers
				if (!event->HasInt32("modifiers"))
					event->AddInt32("modifiers", fKeyInfo.modifiers);

				// add key states
				if (!event->HasData("states", B_UINT8_TYPE)) {
					event->AddData("states", B_UINT8_TYPE, fKeyInfo.key_states,
						sizeof(fKeyInfo.key_states));
				}
				break;
		}
	}

	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Finds the screen for an event of a digitizer that is part of a display and
	tells the touch filter how many units a millimeter is there. Returns
	false when it has no screen: its panel is off. Fingers have none either
	while the person does not use the touch screen. A release and the fingers
	are always let through (marked, so that they click nothing), or something
	stayed pressed.
	The caller holds sInputStateLocker.
*/
bool
InputServer::_R5DigitizerScreen(BMessage* event, BRect& _screen)
{
	BPoint size(0, 0);
	event->FindPoint(R5_DIGITIZER_SIZE_FIELD, &size);
	int32 choice = r5_find_touch_choice(sTouchSettings,
		event->GetString(R5_DIGITIZER_NAME_FIELD, NULL), size);
	int32 index = r5_find_touch_screen(sTouchScreens, sScreenCount, sMainFrame,
		event->GetBool(R5_DIGITIZER_BUILT_IN_FIELD, false), size,
		choice < 0 ? NULL : sTouchSettings.choices[choice].key);
	if (!sTouchSettings.enabled && event->what == B_R5_TOUCH_FRAME)
		index = R5_TOUCH_NO_SCREEN;
	if (index == R5_TOUCH_NO_SCREEN) {
		if (event->what != B_MOUSE_UP && event->what != B_R5_TOUCH_FRAME)
			return false;
		if (!event->HasBool(R5_TOUCH_CANCELED_FIELD))
			event->AddBool(R5_TOUCH_CANCELED_FIELD, true);
		return true;
	}
	if (index < 0)
		return true;

	_screen = sScreenFrames[index];
	if (size.x > 0) {
		float units = (sScreenLogical[index].Width() + 1) / size.x;
		if (event->ReplaceFloat(R5_TOUCH_UNITS_FIELD, units) != B_OK)
			event->AddFloat(R5_TOUCH_UNITS_FIELD, units);
	}
	return true;
}
// SPDX-SnippetEnd


/*!	Applies the filters of the active input method to the
	incoming events. It will also move the events in the method
	queue to the event list.
*/
bool
InputServer::_MethodizeEvents(EventList& events)
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	{
		BAutolock _(gInputMethodListLocker);
		if (fActiveMethod == NULL)
			return true;

		int32 count = events.CountItems();
		for (int32 i = 0; i < count;) {
			_FilterEvent(fActiveMethod, events, i, count);
		}
	}
// SPDX-SnippetEnd

	{
		// move the method events into the event queue - they are not
		// "methodized" either
		BAutolock _(fEventQueueLock);
		events.AddList(&fMethodQueue);
		fMethodQueue.MakeEmpty();
	}

	if (!fInputMethodAware) {
		// special handling for non-input-method-aware views

		int32 newCount = events.CountItems();
			// we may add new events in this loop that don't need to be checked again

		for (int32 i = 0; i < newCount; i++) {
			BMessage* event = events.ItemAt(i);

			if (event->what != B_INPUT_METHOD_EVENT)
				continue;

			SERIAL_PRINT(("IME received\n"));

			bool removeEvent = true;

			int32 opcode;
			if (event->FindInt32("be:opcode", &opcode) == B_OK) {
				bool inlineOnly;
				if (event->FindBool("be:inline_only", &inlineOnly) != B_OK)
					inlineOnly = false;

				if (inlineOnly) {
					BMessage translated;
					bool confirmed;
					if (opcode == B_INPUT_METHOD_CHANGED
						&& event->FindBool("be:confirmed", &confirmed) == B_OK && confirmed
						&& event->FindMessage("be:translated", &translated) == B_OK) {
						// translate event for the non-aware view
						*event = translated;
						removeEvent = false;
					}
				} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					// input_server is uid 0 and stays on its own desktop, so
					// a BottomlineWindow here was never seen after Sign in.
					// The agent of the person on screen (input_agent) shows
					// the text; the confirmed text is typed from here,
					// also when there is no line.
					if (opcode != B_INPUT_METHOD_STOPPED) {
						_SendToInputMethodLine(event,
							opcode == B_INPUT_METHOD_STARTED);
					}

					EventList newEvents;
					BottomlineWindow::ConfirmedKeyEvents(event, newEvents);
					if (!newEvents.IsEmpty()) {
						events.AddList(&newEvents);
						opcode = B_INPUT_METHOD_STOPPED;
					}

					if (opcode == B_INPUT_METHOD_STOPPED)
						_StopInputMethodLine();
// SPDX-SnippetEnd
				}
			}

			if (removeEvent) {
				// the inline/bottom window has eaten the event
				events.RemoveItemAt(i--);
				delete event;
				newCount--;
			}
		}
	}

	return events.CountItems() > 0;
}


/*!	This method applies all defined filters to each event in the
	supplied list.  The supplied list is modified to reflect the
	output of the filters.
	The method returns true if the filters were applied to all
	events without error and false otherwise.
*/
bool
InputServer::_FilterEvents(EventList& events)
{
	CALLED();
	BAutolock _(gInputFilterListLocker);

	int32 count = gInputFilterList.CountItems();
	int32 eventCount = events.CountItems();

	for (int32 i = 0; i < count; i++) {
		BInputServerFilter* filter = (BInputServerFilter*)gInputFilterList.ItemAt(i);

		// Apply the current filter to all available event messages.

		for (int32 eventIndex = 0; eventIndex < eventCount;) {
			_FilterEvent(filter, events, eventIndex, eventCount);
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The person's shortcuts, after the filters, where Haiku's
	// shortcut_catcher filter was.
	_MatchShortcuts(events);
	eventCount = events.CountItems();
// SPDX-SnippetEnd

	return eventCount != 0;
}


void
InputServer::_DispatchEvents(EventList& events)
{
	CALLED();

	int32 count = events.CountItems();

	for (int32 i = 0; i < count; i++) {
		BMessage* event = events.ItemAt(i);

		// now we must send each event to the app_server
		_DispatchEvent(event);
		delete event;
	}

	events.MakeEmpty();
}


/*!	Applies the given filter to the event list.
	For your convenience, it also alters the \a index and \a count arguments
	ready for the next call to this method.
*/
void
InputServer::_FilterEvent(BInputServerFilter* filter, EventList& events,
	int32& index, int32& count)
{
	BMessage* event = events.ItemAt(index);

	BList newEvents;
	filter_result result = filter->Filter(event, &newEvents);

	if (result == B_SKIP_MESSAGE || newEvents.CountItems() > 0) {
		// we no longer need the current event
		events.RemoveItemAt(index);
		delete event;

		if (result == B_DISPATCH_MESSAGE) {
			EventList addedEvents;
			EventList::Private(&addedEvents).AsBList()->AddList(&newEvents);
			_SanitizeEvents(addedEvents);
			// add the new events - but don't methodize them again
			events.AddList(&addedEvents, index);
			index += newEvents.CountItems();
			count = events.CountItems();
		} else
			count--;
	} else
		index++;
}


status_t
InputServer::_DispatchEvent(BMessage* event)
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// An injected event (_InjectEvents()) gets the key states but never
	// sets them; the mark is input_server's own and is not sent on.
	bool injected = event->HasBool(kShortcutInjectedField);
	event->RemoveName(kShortcutInjectedField);
	// Only input_server gives an event its real-event id, and only to one
	// a device made: an agent may have copied one into what it gave back.
	event->RemoveName(kRealEventField);

	switch (event->what) {
		case B_MOUSE_MOVED:
		case B_MOUSE_DOWN:
		case B_MOUSE_UP:
		{
			// A finger has no arrow: app_server shows where it is
			// (B_R5_TOUCH_POINTER), and without a new place here no tooltip
			// comes up for an arrow that is not there.
			if (event->HasInt32(R5_TOUCH_FIELD))
				break;

			BPoint mousePos;
			{
				BAutolock _(sInputStateLocker);
				mousePos = fMousePos;
			}

			BAutolock _(sEventStateLocker);
			if (fCursorBuffer != NULL) {
				// Signed 16-bit halves (EventStream.cpp reads them back as
				// int16): in client coordinates a screen left of or above
				// the main screen is negative (docs/DISPLAY-CORE.md).
				atomic_set((int32*)&fCursorBuffer->pos,
					(int32)((uint32)(uint16)(int16)mousePos.x << 16UL
					| (uint32)(uint16)(int16)mousePos.y));
				if (atomic_or(&fCursorBuffer->read, 1) == 0)
					release_sem(fCursorSem);
			}
			break;
		}

		case B_KEY_DOWN:
		case B_KEY_UP:
		case B_UNMAPPED_KEY_DOWN:
		case B_UNMAPPED_KEY_UP:
		case B_MODIFIERS_CHANGED:
		{
			BAutolock _(sInputStateLocker);
			// update or add modifiers
			uint32 modifiers;
			if (event->FindInt32("modifiers", (int32*)&modifiers) == B_OK) {
				if (!injected)
					fKeyInfo.modifiers = modifiers;
			} else
				event->AddInt32("modifiers", fKeyInfo.modifiers);

			// update or add key states
			const uint8 *data;
			ssize_t size;
			if (event->FindData("states", B_UINT8_TYPE,
					(const void**)&data, &size) == B_OK) {
				PRINT(("updated keyinfo\n"));
				if (!injected && size == sizeof(fKeyInfo.key_states))
					memcpy(fKeyInfo.key_states, data, size);
			} else {
				event->AddData("states", B_UINT8_TYPE, fKeyInfo.key_states,
					sizeof(fKeyInfo.key_states));
			}

			break;
		}

		default:
			break;
	}

	if (!injected && (event->what == B_KEY_DOWN
			|| event->what == B_UNMAPPED_KEY_DOWN
			|| event->what == B_MOUSE_DOWN)) {
		_MarkRealEvent(event);
	}

	port_id appServerPort;
	team_id appServerTeam;
	{
		BAutolock _(sEventStateLocker);
		appServerPort = fAppServerPort;
		appServerTeam = fAppServerTeam;
	}
	if (appServerPort < 0)
		return B_BAD_PORT_ID;

	// app_server reads its port all the time, but can be late when it is
	// busy. A release or a key that got lost then would leave a button or a key
	// down (#6505), so this waits for room, except for what comes again
	// anyway. When app_server hangs, it waits only once. Only the event loop
	// comes here.
	static bool sWait = true;
	bigtime_t timeout = sWait ? 1000000 : 0;
	if (event->what == B_MOUSE_MOVED || event->what == B_MOUSE_IDLE
		|| event->what == B_MOUSE_WHEEL_CHANGED)
		timeout = 0;

	BMessenger reply;
	BMessage::Private messagePrivate(event);
	status_t status = messagePrivate.SendMessage(appServerPort, appServerTeam,
		0, timeout, false, reply);
	if (status == B_OK)
		sWait = true;
	else if (timeout > 0)
		sWait = false;
	return status;
// SPDX-SnippetEnd
}


//	#pragma mark -


extern "C" void
RegisterDevices(input_device_ref** devices)
{
	CALLED();
}


BView *
instantiate_deskbar_item()
{
	return new MethodReplicant(INPUTSERVER_SIGNATURE);
}


//	#pragma mark -


int
main(int /*argc*/, char** /*argv*/)
{
	InputServer	*inputServer = new InputServer;

	inputServer->Run();
	delete inputServer;

	return 0;
}
