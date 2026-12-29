/*
 * Copyright 2007 Oliver Ruiz Dorantes, oliver.ruiz.dorantes_at_gmail.com
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef _BLUETOOTH_SERVER_APP_H
#define _BLUETOOTH_SERVER_APP_H

#include <stdlib.h>

#include <Application.h>
#include <Locker.h>
#include <ObjectList.h>
#include <OS.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd

#include <bluetooth/bluetooth.h>
#include <bluetooth/HCI/btHCI.h>
#include <bluetooth/HCI/btHCI_transport.h>
#include <bluetooth/HCI/btHCI_command.h>

#include "DeviceManager.h"
#include "HCIDelegate.h"
#include "LocalDeviceImpl.h"
#include "SDPServer.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "HIDHost.h"
// SPDX-SnippetEnd
#include "SDPClient.h"

#include <PortListener.h>

#define BT "bluetooth_server: "

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Private to the server: posted to itself at the end of ReadyToRun().
static const uint32 kMsgReportStarted = 'r5bs';
static const uint32 kMsgR5LEPulse = 'r5lp';

// B_SYSTEM_SETTINGS_DIRECTORY/bluetooth: the radio switch and the pairing
// keys, root's alone (mode 0700). create makes it and sets that mode.
class BPath;
status_t r5_bluetooth_settings_path(BPath& path, bool create);
// SPDX-SnippetEnd

typedef enum {
	BLACKBOARD_GENERAL = 0,
	BLACKBOARD_DEVICEMANAGER,
	BLACKBOARD_KIT,
	BLACKBOARD_SDP,
	// more blackboards
	BLACKBOARD_END
} BluetoothServerBlackBoardIndex;

#define BLACKBOARD_LD(X) (BLACKBOARD_END+X-HCI_DEVICE_INDEX_OFFSET)

typedef BObjectList<LocalDeviceImpl> LocalDevicesList;
typedef BObjectList<BMessenger> WatchersList;
typedef PortListener<struct hci_event_header, 
	HCI_MAX_EVENT_SIZE, // Event Body can hold max 255 + 2 header
	24					// Some devices have sent chunks of 24 events(inquiry result)
	> BluetoothPortListener;

class BluetoothServer : public BApplication
{
public:

	BluetoothServer();

	virtual bool QuitRequested(void);
	virtual void ArgvReceived(int32 argc, char **argv);
	virtual void ReadyToRun(void);


	virtual void AppActivated(bool act);
	virtual void MessageReceived(BMessage *message);

	static int32 SDPServerThread(void* data);
	
	/* Messages reply */
	status_t	HandleLocalDevicesCount(BMessage* message, BMessage* reply);
	status_t    HandleAcquireLocalDevice(BMessage* message, BMessage* reply);
	
	status_t    HandleGetProperty(BMessage* message, BMessage* reply);
	status_t    HandleSimpleRequest(BMessage* message, BMessage* reply);

	void		NotifyWatchers(BMessage* notice);
	void		DiscoverServices(ServerRemoteDevice* rd);
	void		NotifyServices(ServerRemoteDevice* rd);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// DiscoverServices() on a thread of its own, by address: the record
	// is looked up again under the devices lock when SDP ends. delay: how
	// long the thread waits before the first query.
	void		R5DiscoverServices(hci_id hid, ServerRemoteDevice* rd,
					bigtime_t delay);
	static status_t _SDPThread(void* data);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Step 7a: the RFCOMM server channel of a service class (for HFP the
	// Hands-Free unit, 0x111E) in SDP records as SDPClient keeps them; 0
	// when there is none. R5FindRFCOMMChannel() looks up a device by
	// address on every radio, under fDevicesLock; RFCOMMLink::Connect()
	// then opens it.
	static uint8 R5RFCOMMChannel(const BMessage& services,
					uint16 serviceClass);
	status_t	R5FindRFCOMMChannel(const bdaddr_t& address,
					uint16 serviceClass, uint8* _channel);
	// Step 7b: whether a Classic device has its link, for HFPGateway
	// (takes fDevicesLock).
	static bool	_R5DeviceConnected(const bdaddr_t& address, void* cookie);
	// Whether a Classic device has a link key, for HIDHost (takes
	// fDevicesLock).
	static bool	_R5DevicePaired(const bdaddr_t& address, void* cookie);
	// Step 7c: the voice path is on (bt_voice in the h2generic driver
	// settings, read once), and the HFPGateway voice callback.
	static bool	_R5VoiceEnabled();
	static status_t _R5Voice(const bdaddr_t& address, int codec, bool open,
					void* cookie);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Classic HID (step 4); NULL until ReadyToRun().
	HIDHost*	GetHIDHost() { return fHIDHost; }
	// HFP Audio Gateway (step 7b); NULL after the server quits.
	class HFPGateway* GetHFPGateway() { return fHFPGateway; }
	// SPDX-SnippetEnd

    LocalDeviceImpl*    LocateLocalDeviceImpl(hci_id hid);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	void		DispatchToDevice(hci_id hid, struct hci_event_header* header,
					size_t size);
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The radio switch (BT_MSG_R5_SET_RADIO). Read under fDevicesLock, which
	// both MessageReceived() and the port listener thread hold.
	bool		RadioEnabled() const { return fRadioEnabled; }
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// bluetooth_audio streams (BT_MSG_R5_AUDIO_STREAMING) and its team
	// lives: scans wait. LEManager asks this before it scans.
	bool		AudioStreaming() const;
	// The radio switch and bluetooth_audio's requests, from the admin port
	// (libr5admin.so) with the sender the kernel named.
	status_t	R5AdminRequest(BMessage* message, BMessage& reply,
					const r5_admin_sender& sender);
	// SPDX-SnippetEnd

private:

	LocalDeviceImpl*	LocateDelegateFromMessage(BMessage* message);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	static bool			_FindAddress(BMessage* message,
							const bdaddr_t** _address);

	// Held by MessageReceived() and by the port listener thread
	// (DispatchToDevice); guards the local devices and the watchers.
	BLocker				fDevicesLock;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	bool				_RadioRequestAllowed(BMessage* message) const;
	void				_LoadRadioSetting();
	status_t			_SaveRadioSetting() const;
	status_t			_SetRadioEnabled(bool enabled);

	bool				fRadioEnabled;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The team of bluetooth_audio while it streams (BT_MSG_R5_AUDIO_STREAMING),
	// -1 otherwise; scans are refused while that team lives.
	team_id				fAudioTeam;
	port_id				fAdminPort;
	// SPDX-SnippetEnd

	void 				ShowWindow(BWindow* pWindow);

	void				_InstallDeskbarIcon();
	void				_RemoveDeskbarIcon();

	LocalDevicesList   	fLocalDevicesList;
	WatchersList		fWatchersList;


	// Notification system
	BluetoothPortListener*	fEventListener2;
	
	DeviceManager*			fDeviceManager;
	
	BPoint 					fCenter;
	
	SDPServer*              fSDPServer;
	SDPClient*				fSDPClient;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	HIDHost*				fHIDHost;
	class HFPGateway*		fHFPGateway;
	class BMessageRunner*	fLEPulse;
	// SPDX-SnippetEnd
};

#endif
