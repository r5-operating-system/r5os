/*
 *	Driver for USB Audio Device Class devices.
 *	Copyright (c) 2009-13 S.Zharski <imker@gmx.li>
 *	Distributed under the terms of the MIT license.
 *
 */
#ifndef _USB_AUDIO_DEVICE_H_
#define _USB_AUDIO_DEVICE_H_


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <lock.h>
// SPDX-SnippetEnd

#include "AudioControlInterface.h"
#include "Stream.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The enable bitmap of B_MULTI_GET/SET_ENABLED_CHANNELS holds this many
// channels (16 bytes). A stream stops at this channel, so several
// 64-channel streams cannot write past it.
static const uint32 kMaxEnabledChannels = 128;
// SPDX-SnippetEnd


class Device {
	friend	class			Stream;

public:
							Device(usb_device device);
	virtual					~Device();

			status_t		InitCheck() { return fStatus; };

			status_t		Open(uint32 flags);
			bool			IsOpen() { return fOpen; };

			status_t		Close();
			status_t		Free();

			status_t		Read(uint8* buffer, size_t* numBytes);
			status_t		Write(const uint8* buffer, size_t* numBytes);
			status_t		Control(uint32 op, void* buffer, size_t length);

			void			Removed();
			bool			IsRemoved() { return fRemoved; };

			status_t		CompareAndReattach(usb_device device);
	virtual	status_t		SetupDevice(bool deviceReplugged);

			usb_device		USBDevice() { return fDevice; }

			AudioControlInterface&
							AudioControl() { return fAudioControl; }

private:
			status_t		_SetupEndpoints();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		_Reattach();
			// SPDX-SnippetEnd
			static void		_ReadProductString(usb_device device, uint8 index,
								char* output, size_t outputMax);

// protected:
	virtual	status_t		StartDevice() { return B_OK; }
	virtual	status_t		StopDevice();

			void			TraceMultiDescription(multi_description* Description,
								Vector<multi_channel_info>& Channels);
			void			TraceListMixControls(multi_mix_control_info* Info);

		// state tracking
			status_t		fStatus;
			bool			fOpen;
			bool			fRemoved;
			usb_device		fDevice;
			uint16			fUSBVersion;
			uint16			fVendorID;
			uint16			fProductID;
	const	char*			fDescription;
			bool			fNonBlocking;

			AudioControlInterface	fAudioControl;
			Vector<Stream*>	fStreams;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// held while the streams are set up, started or stopped, so that the
			// device is not taken away meanwhile
			mutex			fStreamLock;
			// SPDX-SnippetEnd

// protected:
			status_t		_MultiGetDescription(multi_description* Description);
			status_t		_MultiGetEnabledChannels(multi_channel_enable* Enable,
								uint32* count = NULL);
			status_t		_MultiSetEnabledChannels(multi_channel_enable* Enable);
			status_t		_MultiGetBuffers(multi_buffer_list* List);
			status_t		_MultiGetGlobalFormat(multi_format_info* Format);
			status_t		_MultiSetGlobalFormat(multi_format_info* Format);
			status_t		_MultiGetMix(multi_mix_value_info* Info);
			status_t		_MultiSetMix(multi_mix_value_info* Info);
			status_t		_MultiListMixControls(multi_mix_control_info* Info);
			status_t		_MultiBufferExchange(multi_buffer_info* Info);
			void			_ArmStreams();
			status_t		_MultiBufferForceStop();

			sem_id			fBuffersReadySem;

			char			fProductName[64];
};


#endif // _USB_AUDIO_DEVICE_H_

