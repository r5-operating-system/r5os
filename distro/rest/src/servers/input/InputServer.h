/*
 * Copyright 2001-2013 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef INPUT_SERVER_APP_H
#define INPUT_SERVER_APP_H


#include <stdlib.h>
#include <string.h>
#include <unistd.h>

//#define DEBUG 1

#include <Application.h>
#include <Debug.h>
#include <FindDirectory.h>
#include <InputServerDevice.h>
#include <InputServerFilter.h>
#include <InputServerMethod.h>
#include <InterfaceDefs.h>
#include <Locker.h>
#include <Message.h>
#include <ObjectList.h>
#include <OS.h>
#include <Screen.h>
#include <StringList.h>
#include <SupportDefs.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Messenger.h>
#include <String.h>

#include <map>
#include <set>
#include <vector>

#include <R5Admin.h>

#include "InputServerTypes.h"
// SPDX-SnippetEnd

#include <shared_cursor_area.h>

#include "AddOnManager.h"
#include "KeyboardSettings.h"
#include "MouseSettings.h"
#include "PathList.h"


#define INPUTSERVER_SIGNATURE "application/x-vnd.Be-input_server"
	// use this when target should replace R5 input_server

typedef BObjectList<BMessage> EventList;

class BottomlineWindow;

class InputDeviceListItem {
	public:
		InputDeviceListItem(BInputServerDevice& serverDevice,
			const input_device_ref& device);
		~InputDeviceListItem();

		void Start();
		void Stop();
		void Control(uint32 code, BMessage* message);

		const char* Name() const { return fDevice.name; }
		input_device_type Type() const { return fDevice.type; }
		bool Running() const { return fRunning; }

		bool HasName(const char* name) const;
		bool HasType(input_device_type type) const;
		bool Matches(const char* name, input_device_type type) const;

		BInputServerDevice* ServerDevice() { return fServerDevice; }

	private:
		BInputServerDevice* fServerDevice;
		input_device_ref   	fDevice;
		bool 				fRunning;
};

namespace BPrivate {

class DeviceAddOn {
public:
								DeviceAddOn(BInputServerDevice* device);
								~DeviceAddOn();

			bool				HasPath(const char* path) const;
			status_t			AddPath(const char* path);
			status_t			RemovePath(const char* path);
			int32				CountPaths() const;

			BInputServerDevice*	Device() { return fDevice; }

private:
			BInputServerDevice*	fDevice;
			PathList			fMonitoredPaths;
};

}	// namespace BPrivate

class _BMethodAddOn_ : private BLocker {
	public:
		_BMethodAddOn_(BInputServerMethod *method, const char* name,
			const uchar* icon);
		~_BMethodAddOn_();

		status_t SetName(const char* name);
		status_t SetIcon(const uchar* icon);
		status_t SetMenu(const BMenu* menu, const BMessenger& messenger);
		status_t MethodActivated(bool activate);
		status_t AddMethod();

		int32 Cookie() const { return fCookie; }

	private:
		BInputServerMethod* fMethod;
		BString fName;
		uchar fIcon[16*16*1];
		const BMenu* fMenu;
		BMessenger fMessenger;
		int32 fCookie;
};

class KeymapMethod : public BInputServerMethod {
	public:
		KeymapMethod();
		~KeymapMethod();
};

class InputServer : public BApplication {
	public:
		InputServer();
		virtual ~InputServer();

		virtual void ArgvReceived(int32 argc, char** argv);

		virtual bool QuitRequested();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		virtual void DispatchMessage(BMessage* message, BHandler* handler);
// SPDX-SnippetEnd
		virtual void ReadyToRun();
		virtual void MessageReceived(BMessage* message);

		void HandleSetMethod(BMessage* message);
		status_t HandleGetSetMouseType(BMessage* message, BMessage* reply);
		status_t HandleGetSetMouseAcceleration(BMessage* message, BMessage* reply);
		status_t HandleGetSetKeyRepeatDelay(BMessage* message, BMessage* reply);
		status_t HandleGetKeyInfo(BMessage* message, BMessage* reply);
		status_t HandleGetModifiers(BMessage* message, BMessage* reply);
		status_t HandleGetModifierKey(BMessage* message, BMessage* reply);
		status_t HandleSetModifierKey(BMessage* message, BMessage* reply);
		status_t HandleSetKeyboardLocks(BMessage* message, BMessage* reply);
		status_t HandleGetSetMouseSpeed(BMessage* message, BMessage* reply);
		status_t HandleSetMousePosition(BMessage* message, BMessage* reply);
		status_t HandleGetSetMouseMap(BMessage* message, BMessage* reply);
		status_t HandleGetSetKeyboardID(BMessage* message, BMessage* reply);
		status_t HandleGetSetClickSpeed(BMessage* message, BMessage* reply);
		status_t HandleGetSetKeyRepeatRate(BMessage* message, BMessage* reply);
		status_t HandleGetSetKeyMap(BMessage* message, BMessage* reply);
		status_t HandleFocusUnfocusIMAwareView(BMessage* message, BMessage* reply);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		status_t _HandleGetSetMouseWheel(BMessage* message, BMessage* reply);
// SPDX-SnippetEnd

		status_t EnqueueDeviceMessage(BMessage* message);
		status_t EnqueueMethodMessage(BMessage* message);
		status_t SetNextMethod(bool direction);
		void SetActiveMethod(BInputServerMethod* method);
		const BMessenger* MethodReplicant();
		void SetMethodReplicant(const BMessenger *replicant);
		bool EventLoopRunning();

		status_t GetDeviceInfo(const char* name, input_device_type *_type,
					bool *_isRunning = NULL);
		status_t GetDeviceInfos(BMessage *msg);
		status_t UnregisterDevices(BInputServerDevice& serverDevice,
					input_device_ref** devices = NULL);
		status_t RegisterDevices(BInputServerDevice& serverDevice,
					input_device_ref** devices);
		status_t StartStopDevices(const char* name, input_device_type type,
					bool doStart);
		status_t StartStopDevices(BInputServerDevice& serverDevice, bool start);
		status_t ControlDevices(const char *name, input_device_type type,
					uint32 code, BMessage* message);

		bool SafeMode();

		::AddOnManager* AddOnManager() { return fAddOnManager; }
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// For the screen_saver filter: the settings of the person on screen,
		// and starting their screen saver through their agent.
		bool ShownScreenSaver(int32* flags, bigtime_t* blankTime,
					int32* blankCorner, int32* neverBlankCorner);
		status_t StartScreenSaver();
		// True while the person on screen holds the screen on (the power
		// service's IS_R5_SET_SCREEN_SAVER_HOLD); never on the secure
		// screen (docs/design/KEEP-SCREEN-ON.md).
		bool ScreenSaverHeld();
		// For a touchpad that starts and the padblocker filter (#5195): the
		// touchpad settings of the person on screen (else uid 0's), as the
		// touchpads got them last, and their pad blocker threshold in ms.
		status_t TouchpadSettings(BMessage* settings);
		int32 PadBlockerThreshold();
// SPDX-SnippetEnd

		static BList gInputFilterList;
		static BLocker gInputFilterListLocker;

		static BList gInputMethodList;
		static BLocker gInputMethodListLocker;

		static KeymapMethod gKeymapMethod;

		BRect& ScreenFrame() { return fFrame; }

	private:
		typedef BApplication _inherited;

		status_t _LoadKeymap();
		status_t _LoadSystemKeymap();
		status_t _SaveKeymap(bool isDefault = false);
		void _InitKeyboardMouseStates();

		MouseSettings* _RunningMouseSettings();
		void _RunningMiceSettings(BList& settings);
		void _DeviceStarted(InputDeviceListItem& item);
		void _DeviceStopping(InputDeviceListItem& item);
		MouseSettings* _GetSettingsForMouse(BString mouseName);
		status_t _PostMouseControlMessage(int32 code, const BString& mouseName);

		status_t _StartEventLoop();
		void _EventLoop();
		static status_t _EventLooper(void *arg);

		void _UpdateMouseAndKeys(EventList& events);
		bool _SanitizeEvents(EventList& events);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		bool _R5DigitizerScreen(BMessage* event, BRect& _screen);
		// SPDX-SnippetEnd
		bool _MethodizeEvents(EventList& events);
		bool _FilterEvents(EventList& events);
		void _DispatchEvents(EventList& events);

		void _FilterEvent(BInputServerFilter* filter, EventList& events,
					int32& index, int32& count);
		status_t _DispatchEvent(BMessage* event);

		status_t _AcquireInput(BMessage& message, BMessage& reply);
		void _ReleaseInput(BMessage* message);

	private:
		uint16			fKeyboardID;

		BList			fInputDeviceList;
		BLocker 		fInputDeviceListLocker;

		KeyboardSettings fKeyboardSettings;
		MultipleMouseSettings	fMouseSettings;
		MouseSettings	fDefaultMouseSettings;
		BStringList		fRunningMouseList;
		BLocker 		fRunningMouseListLocker;

		BPoint			fMousePos;		// current mouse position
		key_info		fKeyInfo;		// current key info
		key_map			fKeys;			// current key_map
		char*			fChars;			// current keymap chars
		uint32			fCharsSize;		// current keymap char count

		port_id      	fEventLooperPort;

		::AddOnManager*	fAddOnManager;

		BScreen			fScreen;
		BRect			fFrame;

		BLocker			fEventQueueLock;
		EventList 		fEventQueue;

		BInputServerMethod*	fActiveMethod;
		EventList			fMethodQueue;
		const BMessenger*	fReplicantMessenger;
		BottomlineWindow*	fInputMethodWindow;
		bool				fInputMethodAware;

		sem_id 			fCursorSem;
		port_id			fAppServerPort;
		team_id			fAppServerTeam;
		area_id			fCursorArea;
		shared_cursor*	fCursorBuffer;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		port_id			fAdminPort;
		int32			fPointerGuarded;
		static void		_AdminRequest(BMessage* request,
							const struct r5_admin_sender& sender,
							BMessage* reply, void* cookie);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The input agent of each signed-in person (input_agent, runs as
		// that person; docs/MULTIUSER.md), and who is on screen (from
		// Login; 0 for Sign in and the lock). Input method events and
		// shortcuts go only to the agent of that uid, never on the secure
		// screen.
		struct InputAgent {
			BMessenger			messenger;
			team_id				team;
			int32				serial;
			uint8				token[kAgentTokenSize];
			std::vector<int32>	keys;
			std::vector<uint8>	tables;
			int32				saverFlags;
			bigtime_t			saverBlankTime;
			int32				saverBlankCorner;
			int32				saverNeverCorner;
		};

		void			_SetInputMethodUid(uid_t uid);
		InputAgent*		_InputAgentLocked();
		void			_SendToInputMethodLine(BMessage* event,
							bool starting);
		void			_StopInputMethodLine();
		status_t		_RegisterInputAgent(BMessage* request,
							const struct r5_admin_sender& sender);
		status_t		_InjectEvents(BMessage* request,
							const struct r5_admin_sender& sender);
		void			_MatchShortcuts(EventList& events);
		status_t		_SetRecordKeys(BMessage* request,
							const struct r5_admin_sender& sender);
		void			_StopRecordKeysLocked();
		bool			_SkipRecordedKeyLocked(const BMessage* event);
		bool			_SecureScreen();

		// Who sent a request, as the kernel named it on the admin port
		// (libbe's _control_input_server_() and app_server send there;
		// _AdminRequest() stamps the sender with fStampSecret and hands
		// the request to the looper). False for a message on the public
		// port that input_server did not post itself.
		bool			_Sender(const BMessage* message,
							struct r5_admin_sender& sender);
		bool			_SenderIsSystem(const BMessage* message);
		static bool		_IsClientRequest(uint32 what);
		void			_StampSender(BMessage* message,
							const struct r5_admin_sender& sender);
		static void		_RemoveStamp(BMessage* message);
		bool			_MaySeeKeys(const BMessage* message);
		bool			_MayChangeSettings(const BMessage* message);
		static bool		_TeamRuns(team_id team, const char* path);
		void			_PostLocal(BMessage* message);
		void			_SaveLater(uint32 what);

		BLocker			fInputMethodLineLock;
		uid_t			fInputMethodUid;
		bool			fInputMethodLineShown;
		std::map<uid_t, InputAgent> fInputAgents;
		// The accounts that hold the screen on, from the power service, its
		// serial and when it came.
		std::set<uid_t>	fScreenSaverHolds;
		int64			fScreenSaverHoldSerial;
		bigtime_t		fScreenSaverHoldTime;
		// The program that records keys (IS_R5_RECORD_KEYS), or -1; until
		// when; the key held down; and whether only its release is waited
		// for.
		team_id			fRecordTeam;
		bigtime_t		fRecordEnd;
		int32			fRecordKey;
		bool			fRecordStopping;
		// Login has not yet said whether the pointer is guarded (start, or
		// a restart of input_server): a program may not move it.
		int32			fGuardKnown;
		// Random per start; no stamp is trusted without it.
		uint8			fStampSecret[32];
		bool			fStampReady;
		// The last mouse event that set a button came from an input
		// agent; under sInputStateLocker (review A, finding 1).
		bool			fInjectedButtons;

		// The last real key and click events, for the windows of uid 0
		// programs (IS_R5_CHECK_INPUT_EVENT, review A follow-up). Under
		// fRealEventLock.
		struct RealEvent {
			BMessage	fields;
			bigtime_t	sent;
		};
		void			_MarkRealEvent(BMessage* event);
		bool			_IsRealEvent(const BMessage* event);
		bool			_RandomBytes(uint8* buffer, size_t size);

		BLocker			fRealEventLock;
		RealEvent		fRealEvents[kMaxRealEvents];
		int32			fNextRealEvent;
		int				fRandomFD;
		uint8			fRandomPool[256];
		size_t			fRandomUsed;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The keymap and the touchpad settings are those of the person Login
		// names (IS_R5_SET_INPUT_METHOD_UID "keymap_uid": the person on
		// screen, or the locked person on the lock); 0, on Sign in and while
		// switching, is uid 0's own. Only the looper uses it.
		bool			_SettingsHome(BString& home);
		void			_SetSettingsUid(uid_t uid);
		status_t		_RestoreKeymap();
		void			_ApplyTouchpadSettings();
		void			_ApplyTouchscreenSettings();
		void			_SetTouchscreenSettings(const BMessage& message);
		void			_ApplyKeyboardMouseSettings();

		uid_t			fSettingsUid;
		// The touchpad settings the touchpads got last (#5195), for the
		// device and filter threads.
		void			_ReadTouchpadSettings(BMessage& settings);
		void			_SetTouchpadSettings(const BMessage& settings);
		BLocker			fTouchpadLock;
		BMessage		fTouchpadSettings;
		int32			fPadBlockerThreshold;
// SPDX-SnippetEnd
};

extern InputServer* gInputServer;

#if DEBUG >= 1
#	if DEBUG == 2
#		undef PRINT
		inline void _iprint(const char *fmt, ...) {
			FILE* log = fopen("/var/log/input_server.log", "a");
			char buf[1024];
			va_list ap;
			va_start(ap, fmt);
			vsprintf(buf, fmt, ap);
			va_end(ap);
			fputs(buf, log);
			fflush(log);
			fclose(log);
        }
#		define PRINT(x)	_iprint x
#	else
#		undef PRINT
#		define PRINT(x)	SERIAL_PRINT(x)
#	endif
#	define PRINTERR(x)		PRINT(x)
#	define EXIT()          PRINT(("EXIT %s\n", __PRETTY_FUNCTION__))
#	define CALLED()        PRINT(("CALLED %s\n", __PRETTY_FUNCTION__))
#else
#	define EXIT()          ((void)0)
#	define CALLED()        ((void)0)
#	define PRINTERR(x)		SERIAL_PRINT(x)
#endif

#endif	/* INPUT_SERVER_APP_H */
