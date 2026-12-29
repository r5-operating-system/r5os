/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * Bluetooth Classic HID host (docs/BLUETOOTH.md, step 4): the L2CAP
 * control (PSM 0x11) and interrupt (PSM 0x13) channels of a paired HID
 * device, fed into the bluetooth_hid driver (<R5BluetoothHID.h>).
 */
#ifndef R5_HID_HOST_H
#define R5_HID_HOST_H


#include <Locker.h>
#include <ObjectList.h>
#include <OS.h>

#include <bluetooth/bluetooth.h>


class HIDHost {
public:
								HIDHost();
								~HIDHost();

			status_t			Start();
			void				Stop();

	// From SDPClient, after encryption is on: the device is paired and
	// its SDP record has this report descriptor (attribute 0x0206).
	// deviceOpens: the device paged us and reconnects by itself
	// (HIDReconnectInitiate); its own channels are waited for first.
			void				DeviceReady(const bdaddr_t& address,
									const uint8* descriptor, size_t length,
									bool deviceOpens);

	// Whether a Classic device is paired (has a link key). The server's
	// check takes its device lock, so HIDHost calls it without fLock.
	// Without a check every incoming channel is refused.
	typedef	bool				(*PairedCheck)(const bdaddr_t& address,
									void* cookie);
			void				SetPairedCheck(PairedCheck check,
									void* cookie);

	// The ACL link of a device went down, or its encryption went off: its
	// channels close and its report descriptor goes. Only the next
	// encrypted link brings it back, through DeviceReady(); a device that
	// takes the address of a paired keyboard after it left gets nothing
	// (N4 of the network audit, Dec 2026).
			void				LinkDown(const bdaddr_t& address);

	// From SDPClient, before DeviceReady(): the vendor and product ID of
	// the SDP Device ID record and the device's name, handed to the driver
	// for R5_JOYSTICK_GET_INFO (docs/GAME-CONTROLLERS.md, step 8).
			void				SetDeviceInfo(const bdaddr_t& address,
									uint16 vendorID, uint16 productID,
									uint16 version, const char* name);

	// The battery of a connected Classic HID device in percent, from the
	// Battery Strength of its input reports (R5_BTHID_GET_BATTERY); -1
	// when it is not connected or its reports have none.
			int32				Battery(const bdaddr_t& address);

	// The SDP HIDDescriptorList (attribute 0x0206, without its outer
	// sequence header, as SDPDataIO keeps it): the first report
	// descriptor. Bounds-checked; returns false on anything malformed.
	static	bool				FindReportDescriptor(const uint8* list,
									size_t listLength, const uint8** _start,
									size_t* _length);

	// BLE HID over GATT (LEManager, step 6): the same driver node. The
	// output hook gets the reports the driver has for an LE device
	// (keyboard lights), report ID first.
	typedef	void				(*LEOutputHook)(int32 id, const uint8* data,
									size_t length, void* cookie);
			int32				CreateLEDevice(const uint8* descriptor,
									size_t length, uint32* _handlers);
			void				LEInput(int32 id, const uint8* data,
									size_t length);
			void				DestroyLEDevice(int32 id);
	// The PnP ID of the Device Information service and the name, for
	// R5_JOYSTICK_GET_INFO, as SetDeviceInfo() does for Classic.
			void				SetLEDeviceInfo(int32 id, uint16 vendorID,
									uint16 productID, uint16 version,
									const char* name);
			void				SetLEOutputHook(LEOutputHook hook,
									void* cookie);

private:
			struct Session;
			struct ActiveReader;

	static	int32				_ListenThread(void* data);
	static	int32				_ConnectThread(void* data);
	static	int32				_ReadThread(void* data);
	static	int32				_OutputThread(void* data);

			void				_Listen(uint16 psm);
			void				_Connect(Session* session);
			void				_Read(Session* session, bool interrupt, int fd);
			void				_Output();

			Session*			_FindLocked(const bdaddr_t& address);
			Session*			_FindByKernelIDLocked(int32 id);
			Session*			_FindOrAddLocked(const bdaddr_t& address);
			void				_TryStartLocked(Session* session);
			void				_CloseLocked(Session* session);

			BLocker				fLock;
			BObjectList<Session, true> fSessions;
			BObjectList<ActiveReader, true> fActiveReaders;
			int					fControlNode;
			int					fListenSockets[2];
			thread_id			fListenThreads[2];
			thread_id			fOutputThread;
	volatile bool				fQuitting;
			LEOutputHook		fLEOutputHook;
			void*				fLEOutputCookie;
			PairedCheck			fPairedCheck;
			void*				fPairedCookie;
};


#endif // R5_HID_HOST_H
