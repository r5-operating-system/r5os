/*
 * Copyright 2026 John Davis. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _HYPERV_HID_DEVICE_H_
#define _HYPERV_HID_DEVICE_H_

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <condition_variable.h>
#include <device_manager.h>
#include <kernel.h>
#include <lock.h>
#include <fs/devfs.h>

#include <hyperv.h>

#include "HIDParser.h"
#include "HyperVHIDProtocol.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <joystick_driver.h>
// SPDX-SnippetEnd

class ProtocolHandler;

class HIDDevice {
public:
									HIDDevice(hyperv_device_interface* hyperv,
										hyperv_device hyperv_cookie);
									~HIDDevice();

			status_t				InitCheck() const { return fStatus; }
			bool					IsOpen() const { return fOpenCount > 0; }
			status_t				Open(ProtocolHandler* handler, uint32 flags);
			status_t				Close(ProtocolHandler* handler);
			int32					OpenCount() const { return fOpenCount; }

			void					Removed();
			bool					IsRemoved() const { return fRemoved; }

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The last three are for a driver that waits in here.
			status_t				MaybeScheduleTransfer(HIDReport* report,
										int32* value = NULL, int32 mask = 0,
										int32 expected = 0);
			void					WakeListeners();
			// SPDX-SnippetEnd
			status_t				SendReport(HIDReport* report);
			HIDParser&				Parser() { return fParser; }
			ProtocolHandler*		ProtocolHandlerAt(uint32 index) const;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// R5_JOYSTICK_GET_INFO, called by hid_shared, which this driver
			// shares with usb_hid. The Hyper-V mouse is not a game
			// controller: the bus and IDs stay unknown.
			void					GetJoystickInfo(r5_joystick_info& info)
										const
									{
										(void)info;
									}

			// R5_JOYSTICK_SEND_REPORT, R5_JOYSTICK_GET_REPORT and
			// R5_JOYSTICK_GET_DESCRIPTOR: no game controller here.
			status_t				R5SendReport(uint8 type,
										const uint8* data, size_t length)
									{ return B_NOT_SUPPORTED; }
			status_t				R5GetReport(uint8 type, uint8 id,
										uint8* data, size_t capacity,
										size_t* length, bigtime_t* when)
									{ return B_NOT_SUPPORTED; }
			status_t				R5GetDescriptor(uint8* data,
										size_t capacity, size_t* length) const
									{ return B_NOT_SUPPORTED; }
			// SPDX-SnippetEnd

private:
	static	void					_CallbackHandler(void* data);
			void					_Callback();
			void					_HandleInputReport(hv_hid_msg_input_report* reportMessage);
			status_t				_Connect();
			status_t				_AddWheelHIDItem(HIDReport* report);

private:
			status_t				fStatus;

			int32					fOpenCount;
			bool					fRemoved;

			HIDParser				fParser;
			uint32					fProtocolHandlerCount;
			ProtocolHandler*		fProtocolHandlerList;

			hyperv_device_interface*		fHyperV;
			hyperv_device					fHyperVCookie;
			hv_hid_msg_protocol_response	fProtocolResponse;
			hv_hid_msg_initial_dev_info*	fDeviceInfo;
			uint32							fDeviceInfoLength;

			ConditionVariable		fProtocolRespEvent;
			ConditionVariable		fDeviceInfoEvent;
			uint8*					fPacket;
			uint16					fLastX;
			uint16					fLastY;
};


#endif // _HYPERV_HID_DEVICE_H_
