/*
 *	Driver for USB Audio Device Class devices.
 *	Copyright (c) 2009-13 S.Zharski <imker@gmx.li>
 *	Distributed under the terms of the MIT license.
 *
 */


#include "Device.h"

#include <string.h>

#include <kernel.h>
#include <usb/USB_audio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/AutoLock.h>
// SPDX-SnippetEnd

#include "Driver.h"
#include "Settings.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Upper bounds for counts that come from a caller of the ioctls.
static const int32 kMaxMixItems = 1024;
static const int32 kMaxBufferDescs = 32;
static const int32 kMaxDescribedChannels = 128;
static const size_t kEnableBitBytes = kMaxEnabledChannels / 8;
// Longest wait for a buffer. The largest buffer is 8192 frames, 186 ms at
// 44.1 kHz.
static const bigtime_t kBufferExchangeTimeout = 1000000;
// SPDX-SnippetEnd


Device::Device(usb_device device)
	:
	fStatus(B_ERROR),
	fOpen(false),
	fRemoved(false),
	fDevice(device),
	fNonBlocking(false),
	fAudioControl(this),
	fBuffersReadySem(-1)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_init(&fStreamLock, DRIVER_NAME "_streams");
	// SPDX-SnippetEnd
	fProductName[0] = '\0';
	const usb_device_descriptor* deviceDescriptor
		= gUSBModule->get_device_descriptor(device);

	if (deviceDescriptor == NULL) {
		TRACE(ERR, "Error of getting USB device descriptor.\n");
		return;
	}

	fVendorID = deviceDescriptor->vendor_id;
	fProductID = deviceDescriptor->product_id;
	fUSBVersion = deviceDescriptor->usb_version;
	fProductName[0] = '\0';
	if (deviceDescriptor->product != 0) {
		_ReadProductString(device, deviceDescriptor->product, fProductName,
			sizeof(fProductName));
	}

	fBuffersReadySem = create_sem(0, DRIVER_NAME "_buffers_ready");
	if (fBuffersReadySem < B_OK) {
		TRACE(ERR, "Error of creating ready "
			"buffers semaphore:%#010x\n", fBuffersReadySem);
		return;
	}

	if (_SetupEndpoints() != B_OK)
		return;

	// must be set in derived class constructor
	fStatus = B_OK;
}


Device::~Device()
{
	for (Vector<Stream*>::Iterator I = fStreams.Begin();
			I != fStreams.End(); I++)
		delete *I;

	fStreams.MakeEmpty();

	if (fBuffersReadySem > B_OK)
		delete_sem(fBuffersReadySem);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_destroy(&fStreamLock);
	// SPDX-SnippetEnd
}


status_t
Device::Open(uint32 flags)
{
	if (fOpen)
		return B_BUSY;
	if (fRemoved)
		return B_ERROR;

	status_t result = StartDevice();
	if (result != B_OK)
		return result;

	// TODO: are we need this???
	fNonBlocking = (flags & O_NONBLOCK) == O_NONBLOCK;
	fOpen = true;
	return result;
}


status_t
Device::Close()
{
	if (fRemoved) {
		fOpen = false;
		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	{
		MutexLocker locker(fStreamLock);
		for (int i = 0; i < fStreams.Count(); i++)
			fStreams[i]->Stop();
	}
	// SPDX-SnippetEnd

	fOpen = false;

	return StopDevice();
}


status_t
Device::Free()
{
	return B_OK;
}


status_t
Device::Read(uint8* buffer, size_t* numBytes)
{
	*numBytes = 0;
	return B_IO_ERROR;
}


status_t
Device::Write(const uint8* buffer, size_t* numBytes)
{
	*numBytes = 0;
	return B_IO_ERROR;
}


status_t
Device::Control(uint32 op, void* buffer, size_t length)
{
	switch (op) {
		case B_MULTI_GET_DESCRIPTION:
		{
			multi_description description;
			multi_channel_info* originalChannels;

			if (user_memcpy(&description, buffer, sizeof(multi_description))
					!= B_OK)
				return B_BAD_ADDRESS;

			originalChannels = description.channels;
			if (description.request_channel_count > kMaxDescribedChannels)
				description.request_channel_count = kMaxDescribedChannels;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// A negative count would become a huge copy below, and the
			// channel list goes back to user memory only.
			if (description.request_channel_count < 0)
				description.request_channel_count = 0;
			if (description.request_channel_count > 0
				&& !IS_USER_ADDRESS(originalChannels)) {
				return B_BAD_ADDRESS;
			}
// SPDX-SnippetEnd

			multi_channel_info* channels = NULL;
			if (description.request_channel_count > 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// Zeroed: only the channels the card has are filled in, and
				// the whole array goes back to the caller.
				channels = (multi_channel_info*)calloc(
					description.request_channel_count,
					sizeof(multi_channel_info));
// SPDX-SnippetEnd
				if (channels == NULL)
					return B_NO_MEMORY;
			}
			description.channels = channels;

			status_t status = _MultiGetDescription(&description);
			description.channels = originalChannels;
			if (status != B_OK) {
				free(channels);
				return status;
			}

			if (user_memcpy(buffer, &description, sizeof(multi_description))
					!= B_OK) {
				free(channels);
				return B_BAD_ADDRESS;
			}
			status = user_memcpy(originalChannels, channels,
				sizeof(multi_channel_info) * description.request_channel_count);
			free(channels);
			return status;
		}
		case B_MULTI_GET_EVENT_INFO:
			TRACE(ERR, "B_MULTI_GET_EVENT_INFO n/i\n");
			return B_ERROR;

		case B_MULTI_SET_EVENT_INFO:
			TRACE(ERR, "B_MULTI_SET_EVENT_INFO n/i\n");
			return B_ERROR;

		case B_MULTI_GET_EVENT:
			TRACE(ERR, "B_MULTI_GET_EVENT n/i\n");
			return B_ERROR;

		case B_MULTI_GET_ENABLED_CHANNELS:
		{
			multi_channel_enable enable;
			uchar enable_bits[kEnableBitBytes];
			uchar* orig_enable_bits;
			memset(enable_bits, 0, sizeof(enable_bits));

			if (user_memcpy(&enable, buffer, sizeof(enable)) != B_OK
					|| !IS_USER_ADDRESS(enable.enable_bits)) {
				return B_BAD_ADDRESS;
			}

			orig_enable_bits = enable.enable_bits;
			enable.enable_bits = enable_bits;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			uint32 channels = 0;
			status_t status = _MultiGetEnabledChannels(&enable, &channels);
			if (status != B_OK)
				return status;

			// The caller's bitmap is sized for this card's channels, as in
			// Haiku. Write only those bytes, not the whole kernel bitmap.
			enable.enable_bits = orig_enable_bits;
			if (user_memcpy(enable.enable_bits, enable_bits,
					(channels + 7) / 8) != B_OK
				|| user_memcpy(buffer, &enable,
					sizeof(multi_channel_enable)) != B_OK) {
				return B_BAD_ADDRESS;
			}
// SPDX-SnippetEnd

			return B_OK;
		}
		case B_MULTI_SET_ENABLED_CHANNELS:
		{
			multi_channel_enable enable;
			uchar enable_bits[kEnableBitBytes];
			uchar* orig_enable_bits;
			memset(enable_bits, 0, sizeof(enable_bits));

			if (user_memcpy(&enable, buffer, sizeof(enable)) != B_OK
				|| !IS_USER_ADDRESS(enable.enable_bits)) {
				return B_BAD_ADDRESS;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Read only the bytes this card's channels use: a caller sized
			// for 8 channels passes one byte.
			multi_channel_enable count;
			uchar scratch[kEnableBitBytes];
			memset(scratch, 0, sizeof(scratch));
			uint32 channels = 0;
			count.enable_bits = scratch;
			if (_MultiGetEnabledChannels(&count, &channels) != B_OK)
				return B_ERROR;

			orig_enable_bits = enable.enable_bits;
			if (user_memcpy(enable_bits, orig_enable_bits,
					(channels + 7) / 8) != B_OK)
				return B_BAD_ADDRESS;
// SPDX-SnippetEnd
			enable.enable_bits = enable_bits;
			status_t status = _MultiSetEnabledChannels(&enable);
			if (status != B_OK)
				return status;

			enable.enable_bits = orig_enable_bits;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Write back only the bytes that were read: the caller's bitmap
			// is sized for this card, not for kMaxEnabledChannels.
			if (user_memcpy(enable.enable_bits, enable_bits,
					(channels + 7) / 8) < B_OK
// SPDX-SnippetEnd
				|| user_memcpy(buffer, &enable, sizeof(multi_channel_enable))
					< B_OK) {
				return B_BAD_ADDRESS;
			}

			return B_OK;
		}
		case B_MULTI_GET_GLOBAL_FORMAT:
		{
			multi_format_info info;
			if (user_memcpy(&info, buffer, sizeof(multi_format_info)) != B_OK)
				return B_BAD_ADDRESS;

			status_t status = _MultiGetGlobalFormat(&info);
			if (status != B_OK)
				return status;
			if (user_memcpy(buffer, &info, sizeof(multi_format_info)) != B_OK)
				return B_BAD_ADDRESS;
			return B_OK;
		}
		case B_MULTI_SET_GLOBAL_FORMAT:
		{
			multi_format_info info;
			if (user_memcpy(&info, buffer, sizeof(multi_format_info)) != B_OK)
				return B_BAD_ADDRESS;

			status_t status = _MultiSetGlobalFormat(&info);
			if (status != B_OK)
				return status;
			return user_memcpy(buffer, &info, sizeof(multi_format_info));
		}
		case B_MULTI_GET_CHANNEL_FORMATS:
			TRACE(ERR, "B_MULTI_GET_CHANNEL_FORMATS n/i\n");
			return B_ERROR;

		case B_MULTI_SET_CHANNEL_FORMATS:
			TRACE(ERR, "B_MULTI_SET_CHANNEL_FORMATS n/i\n");
			return B_ERROR;

		case B_MULTI_GET_MIX:
		case B_MULTI_SET_MIX: {
			multi_mix_value_info info;
			if (user_memcpy(&info, buffer, sizeof(multi_mix_value_info)) != B_OK)
				return B_BAD_ADDRESS;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The count comes from the caller. It used to size an alloca on
			// the kernel stack, and the pointer was not checked.
			if (info.item_count < 0 || info.item_count > kMaxMixItems)
				return B_BAD_VALUE;
			if (info.item_count == 0)
				return B_OK;
			if (!IS_USER_ADDRESS(info.values))
				return B_BAD_ADDRESS;

			multi_mix_value* originalValues = info.values;
			size_t mixValueSize
				= (size_t)info.item_count * sizeof(multi_mix_value);
			multi_mix_value* values = (multi_mix_value*)malloc(mixValueSize);
			if (values == NULL)
				return B_NO_MEMORY;
			if (user_memcpy(values, originalValues, mixValueSize) != B_OK) {
				free(values);
				return B_BAD_ADDRESS;
			}
			info.values = values;

			status_t status;
			if (op == B_MULTI_GET_MIX)
				status = _MultiGetMix(&info);
			else
				status = _MultiSetMix(&info);
			// the multi_mix_value_info is not modified
			if (status == B_OK
				&& user_memcpy(originalValues, values, mixValueSize) != B_OK) {
				status = B_BAD_ADDRESS;
			}
			free(values);
			return status;
// SPDX-SnippetEnd
		}

		case B_MULTI_LIST_MIX_CHANNELS:
			TRACE(ERR, "B_MULTI_LIST_MIX_CHANNELS n/i\n");
			return B_ERROR;

		case B_MULTI_LIST_MIX_CONTROLS:
		{
			multi_mix_control_info info;
			multi_mix_control* original_controls;
			size_t allocSize;
			multi_mix_control *controls;

			if (user_memcpy(&info, buffer, sizeof(multi_mix_control_info))
				!= B_OK) {
				return B_BAD_ADDRESS;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Cap the caller's count before it sizes the allocation.
			if (info.control_count <= 0 || info.control_count > kMaxMixItems)
				return B_BAD_VALUE;
// SPDX-SnippetEnd
			original_controls = info.controls;
			allocSize = sizeof(multi_mix_control) * info.control_count;
			controls = (multi_mix_control *)malloc(allocSize);
			if (controls == NULL)
				return B_NO_MEMORY;

			if (!IS_USER_ADDRESS(info.controls)
				|| user_memcpy(controls, info.controls, allocSize) < B_OK) {
				free(controls);
				return B_BAD_ADDRESS;
			}
			info.controls = controls;

			status_t status = _MultiListMixControls(&info);
			if (status != B_OK) {
				free(controls);
				return status;
			}

			info.controls = original_controls;
			status = user_memcpy(info.controls, controls, allocSize);
			if (status == B_OK) {
				status = user_memcpy(buffer, &info,
					sizeof(multi_mix_control_info));
			}
			if (status != B_OK)
				status = B_BAD_ADDRESS;
			free(controls);
			return status;
		}
		case B_MULTI_LIST_MIX_CONNECTIONS:
			TRACE(ERR, "B_MULTI_LIST_MIX_CONNECTIONS n/i\n");
			return B_ERROR;

		case B_MULTI_GET_BUFFERS:
			// Fill out the struct for the first time; doesn't start anything.
		{
			multi_buffer_list list;
			if (user_memcpy(&list, buffer, sizeof(multi_buffer_list)) != B_OK)
				return B_BAD_ADDRESS;
			buffer_desc **original_playback_descs = list.playback_buffers;
			buffer_desc **original_record_descs = list.record_buffers;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// These counts sized arrays on the kernel stack. Each stream
			// writes kSamplesBufferCount entries, so a smaller request is
			// refused in Stream::GetBuffers.
			if (list.request_playback_buffers < 0
				|| list.request_playback_buffers > kMaxBufferDescs
				|| list.request_record_buffers < 0
				|| list.request_record_buffers > kMaxBufferDescs) {
				return B_BAD_VALUE;
			}
			buffer_desc *playback_descs[kMaxBufferDescs];
			buffer_desc *record_descs[kMaxBufferDescs];
// SPDX-SnippetEnd

			if (!IS_USER_ADDRESS(list.playback_buffers)
				|| user_memcpy(playback_descs, list.playback_buffers,
					sizeof(buffer_desc*) * list.request_playback_buffers)
					< B_OK
				|| !IS_USER_ADDRESS(list.record_buffers)
				|| user_memcpy(record_descs, list.record_buffers,
					sizeof(buffer_desc*) * list.request_record_buffers)
					< B_OK) {
				return B_BAD_ADDRESS;
			}

			list.playback_buffers = playback_descs;
			list.record_buffers = record_descs;
			status_t status = _MultiGetBuffers(&list);
			if (status != B_OK)
				return status;

			list.playback_buffers = original_playback_descs;
			list.record_buffers = original_record_descs;

			if (user_memcpy(buffer, &list, sizeof(multi_buffer_list)) < B_OK
				|| user_memcpy(original_playback_descs, playback_descs,
					sizeof(buffer_desc*) * list.request_playback_buffers)
					< B_OK
				|| user_memcpy(original_record_descs, record_descs,
					sizeof(buffer_desc*) * list.request_record_buffers)
					< B_OK) {
				status = B_BAD_ADDRESS;
			}

			return status;
		}

		case B_MULTI_SET_BUFFERS:
			// Set what buffers to use, if the driver supports soft buffers.
			TRACE(ERR, "B_MULTI_SET_BUFFERS n/i\n");
			return B_ERROR; /* we do not support soft buffers */

		case B_MULTI_SET_START_TIME:
			// When to actually start
			TRACE(ERR, "B_MULTI_SET_START_TIME n/i\n");
			return B_ERROR;

		case B_MULTI_BUFFER_EXCHANGE:
			// stop and go are derived from this being called
			return _MultiBufferExchange((multi_buffer_info*)buffer);

		case B_MULTI_BUFFER_FORCE_STOP:
			// force stop of playback, nothing in data
			return _MultiBufferForceStop();

		default:
			TRACE(ERR, "Unhandled IOCTL catched: %#010x\n", op);
	}

	return B_DEV_INVALID_IOCTL;
}


void
Device::Removed()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker locker(fStreamLock);
	// SPDX-SnippetEnd
	fRemoved = true;

	for (int i = 0; i < fStreams.Count(); i++)
		fStreams[i]->OnRemove();
}


status_t
Device::SetupDevice(bool deviceReplugged)
{
	return B_OK;
}


status_t
Device::CompareAndReattach(usb_device device)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A second device of the same kind is not the one that is there already.
	if (!fRemoved)
		return B_BAD_VALUE;
	// SPDX-SnippetEnd

	const usb_device_descriptor* deviceDescriptor
		= gUSBModule->get_device_descriptor(device);

	if (deviceDescriptor == NULL) {
		TRACE(ERR, "Error of getting USB device descriptor.\n");
		return B_ERROR;
	}

	if (deviceDescriptor->vendor_id != fVendorID
		|| deviceDescriptor->product_id != fProductID)
		// this certainly isn't the same device
		return B_BAD_VALUE;

	// this is the same device that was replugged - clear the removed state,
	// re- setup the endpoints and transfers and open the device if it was
	// previously opened
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t result;
	{
		MutexLocker locker(fStreamLock);
		fDevice = device;
		result = _Reattach();
		if (result != B_OK)
			return result;
		fRemoved = false;
	}
	// SPDX-SnippetEnd

	// we need to setup hardware on device replug
	result = SetupDevice(true);
	if (result != B_OK)
		return result;

	if (fOpen) {
		fOpen = false;
		result = Open(fNonBlocking ? O_NONBLOCK : 0);
	}

	return result;
}


void
Device::_ReadProductString(usb_device device, uint8 index, char* output,
	size_t outputMax)
{
	output[0] = '\0';
	if (device == 0 || index == 0 || outputMax < 2)
		return;

	size_t actualLength = 0;
	uint8 tmp[4];
	status_t status = gUSBModule->get_descriptor(device, USB_DESCRIPTOR_STRING,
		0, 0, tmp, 4, &actualLength);
	if (status < B_OK || actualLength != 4 || tmp[1] != USB_DESCRIPTOR_STRING)
		return;

	uint16 langID = tmp[2] | (tmp[3] << 8);
	status = gUSBModule->get_descriptor(device, USB_DESCRIPTOR_STRING, index,
		langID, tmp, 2, &actualLength);
	if (status < B_OK || actualLength != 2 || tmp[1] != USB_DESCRIPTOR_STRING)
		return;

	uint8 length = tmp[0];
	if (length < 2)
		return;

	// A descriptor length is one byte, so it always fits in raw.
	uint8 raw[256];
	status = gUSBModule->get_descriptor(device, USB_DESCRIPTOR_STRING, index,
		langID, raw, length, &actualLength);
	if (status < B_OK || actualLength < 2)
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The string is UTF-16LE. Taking the low byte of each character made a
	// name with é or ü invalid UTF-8 in Media. A surrogate pair becomes '?'.
	size_t chars = (actualLength - 2) / 2;
	size_t used = 0;
	for (size_t i = 0; i < chars; i++) {
		uint16 c = raw[2 + i * 2] | ((uint16)raw[3 + i * 2] << 8);
		if (c >= 0xd800 && c <= 0xdfff)
			c = '?';
		size_t need = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
		if (used + need > outputMax - 1)
			break;
		if (need == 1)
			output[used++] = (char)c;
		else if (need == 2) {
			output[used++] = (char)(0xc0 | (c >> 6));
			output[used++] = (char)(0x80 | (c & 0x3f));
		} else {
			output[used++] = (char)(0xe0 | (c >> 12));
			output[used++] = (char)(0x80 | ((c >> 6) & 0x3f));
			output[used++] = (char)(0x80 | (c & 0x3f));
		}
	}
	output[used] = '\0';
// SPDX-SnippetEnd
}


status_t
Device::_MultiGetDescription(multi_description* multiDescription)
{
	multi_description Description;
	if (user_memcpy(&Description, multiDescription,
			sizeof(multi_description)) != B_OK)
		return B_BAD_ADDRESS;

	Description.interface_version = B_CURRENT_INTERFACE_VERSION;
	Description.interface_minimum = B_CURRENT_INTERFACE_VERSION;

	strlcpy(Description.friendly_name,
		fProductName[0] != '\0' ? fProductName : "USB Audio",
		sizeof(Description.friendly_name));

	strlcpy(Description.vendor_info, "S.Zharski",
		sizeof(Description.vendor_info));

	Description.output_channel_count = 0;
	Description.input_channel_count = 0;
	Description.output_bus_channel_count = 0;
	Description.input_bus_channel_count = 0;
	Description.aux_bus_channel_count = 0;

	Description.output_rates = 0;
	Description.input_rates = 0;

	Description.min_cvsr_rate = 0;
	Description.max_cvsr_rate = 0;

	Description.output_formats = 0;
	Description.input_formats = 0;
	Description.lock_sources = B_MULTI_LOCK_INTERNAL;
	Description.timecode_sources = 0;
	Description.interface_flags = 0;
	Description.start_latency = 3000;

	Description.control_panel[0] = '\0';

	Vector<multi_channel_info> Channels;

	// channels (USB I/O terminals) are already in fStreams in outputs->inputs order.
	for (int i = 0; i < fStreams.Count(); i++) {
		Vector<_AudioControl*> USBTerminal;
		USBTerminal.PushBack(fAudioControl.Find(fStreams[i]->TerminalLink()));

		fAudioControl.GetChannelsDescription(Channels, &Description, USBTerminal,
			fStreams[i]->IsInput(), fStreams[i]->FormatChannels());
		fStreams[i]->GetFormatsAndRates(&Description);
	}

	fAudioControl.GetBusChannelsDescription(Channels, &Description);

	// Description.request_channel_count = channels + bus_channels;

	TraceMultiDescription(&Description, Channels);

	if (user_memcpy(multiDescription, &Description,
			sizeof(multi_description)) != B_OK)
		return B_BAD_ADDRESS;

	if (user_memcpy(multiDescription->channels,
			&Channels[0], sizeof(multi_channel_info) * min_c(Channels.Count(),
			Description.request_channel_count)) != B_OK)
		return B_BAD_ADDRESS;

	return B_OK;
}


void
Device::TraceMultiDescription(multi_description* Description,
		Vector<multi_channel_info>& Channels)
{
	TRACE(API, "interface_version:%d\n", Description->interface_version);
	TRACE(API, "interface_minimum:%d\n", Description->interface_minimum);
	TRACE(API, "friendly_name:%s\n", Description->friendly_name);
	TRACE(API, "vendor_info:%s\n", Description->vendor_info);
	TRACE(API, "output_channel_count:%d\n", Description->output_channel_count);
	TRACE(API, "input_channel_count:%d\n", Description->input_channel_count);
	TRACE(API, "output_bus_channel_count:%d\n",
		Description->output_bus_channel_count);
	TRACE(API, "input_bus_channel_count:%d\n",
		Description->input_bus_channel_count);
	TRACE(API, "aux_bus_channel_count:%d\n", Description->aux_bus_channel_count);
	TRACE(API, "output_rates:%#08x\n", Description->output_rates);
	TRACE(API, "input_rates:%#08x\n", Description->input_rates);
	TRACE(API, "min_cvsr_rate:%f\n", Description->min_cvsr_rate);
	TRACE(API, "max_cvsr_rate:%f\n", Description->max_cvsr_rate);
	TRACE(API, "output_formats:%#08x\n", Description->output_formats);
	TRACE(API, "input_formats:%#08x\n", Description->input_formats);
	TRACE(API, "lock_sources:%d\n", Description->lock_sources);
	TRACE(API, "timecode_sources:%d\n", Description->timecode_sources);
	TRACE(API, "interface_flags:%#08x\n", Description->interface_flags);
	TRACE(API, "start_latency:%d\n", Description->start_latency);
	TRACE(API, "control_panel:%s\n", Description->control_panel);

	// multi_channel_info* Channels = Description->channels;
	// for (int i = 0; i < Description->request_channel_count; i++) {
	for (int i = 0; i < Channels.Count(); i++) {
		TRACE(API, " channel_id:%d\n", Channels[i].channel_id);
		TRACE(API, "  kind:%#02x\n", Channels[i].kind);
		TRACE(API, "  designations:%#08x\n", Channels[i].designations);
		TRACE(API, "  connectors:%#08x\n", Channels[i].connectors);
	}

	TRACE(API, "request_channel_count:%d\n\n",
		Description->request_channel_count);
}


status_t
Device::_MultiGetEnabledChannels(multi_channel_enable* Enable,
	uint32* count)
{
	status_t status = B_OK;

	Enable->lock_source = B_MULTI_LOCK_INTERNAL;

	uint32 offset = 0;
	for (int i = 0; i < fStreams.Count() && status == B_OK; i++)
		status = fStreams[i]->GetEnabledChannels(offset, Enable);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (count != NULL)
		*count = offset;
// SPDX-SnippetEnd
	return status;
}


status_t
Device::_MultiSetEnabledChannels(multi_channel_enable* Enable)
{
	status_t status = B_OK;
	uint32 offset = 0;
	for (int i = 0; i < fStreams.Count() && status == B_OK; i++)
		status = fStreams[i]->SetEnabledChannels(offset, Enable);

	return status;
}


status_t
Device::_MultiGetGlobalFormat(multi_format_info* Format)
{
	status_t status = B_OK;

	Format->output_latency = 0;
	Format->input_latency = 0;
	Format->timecode_kind = 0;

	// uint32 offset = 0;
	for (int i = 0; i < fStreams.Count() && status == B_OK; i++)
		status = fStreams[i]->GetGlobalFormat(Format);

	return status;
}


status_t
Device::_MultiSetGlobalFormat(multi_format_info* Format)
{
	status_t status = B_OK;

	TRACE(API, "output_latency:%lld\n", Format->output_latency);
	TRACE(API, "input_latency:%lld\n",  Format->input_latency);
	TRACE(API, "timecode_kind:%#08x\n", Format->timecode_kind);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker locker(fStreamLock);
	// SPDX-SnippetEnd
	// uint32 offset = 0;
	for (int i = 0; i < fStreams.Count() && status == B_OK; i++)
		status = fStreams[i]->SetGlobalFormat(Format);

	return status;
}


status_t
Device::_MultiGetBuffers(multi_buffer_list* List)
{
	status_t status = B_OK;

	TRACE(API, "info_size:%d\n"
	"request_playback_buffers:%d\n"
	"request_playback_channels:%d\n"
	"request_playback_buffer_size:%d\n"
	"request_record_buffers:%d\n"
	"request_record_channels:%d\n"
	"request_record_buffer_size:%d\n",
		List->info_size,
		List->request_playback_buffers,
		List->request_playback_channels,
		List->request_playback_buffer_size,
		List->request_record_buffers,
		List->request_record_channels,
		List->request_record_buffer_size);

	List->flags = 0;
	List->return_playback_channels = 0;
	List->return_record_channels = 0;

	for (int i = 0; i < fStreams.Count() && status == B_OK; i++)
		status = fStreams[i]->GetBuffers(List);

	TRACE(API, "flags:%#x\n"
	"return_playback_buffers:%d\n"
	"return_playback_channels:%d\n"
	"return_playback_buffer_size:%d\n"
	"return_record_buffers:%d\n"
	"return_record_channels:%d\n"
	"return_record_buffer_size:%d\n",
		List->flags,
		List->return_playback_buffers,
		List->return_playback_channels,
		List->return_playback_buffer_size,
		List->return_record_buffers,
		List->return_record_channels,
		List->return_record_buffer_size);

#if 0
	TRACE(API, "playback buffers\n");
	for (int32_t b = 0; b <  List->return_playback_buffers; b++)
		for (int32 c = 0; c < List->return_playback_channels; c++)
			TRACE(API, "%d:%d %08x:%d\n", b, c, List->playback_buffers[b][c].base,
				List->playback_buffers[b][c].stride);

	TRACE(API, "record buffers:\n");
	for (int32_t b = 0; b <  List->return_record_buffers; b++)
		for (int32 c = 0; c < List->return_record_channels; c++)
			TRACE(API, "%d:%d %08x:%d\n", b, c, List->record_buffers[b][c].base,
				List->record_buffers[b][c].stride);
#endif
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// A stream that refused the request (too few buffers or channels, a bad
	// address) used to be reported as success with half-filled lists.
	return status;
// SPDX-SnippetEnd
}


status_t
Device::_MultiBufferExchange(multi_buffer_info* multiInfo)
{
	multi_buffer_info Info;
	if (!IS_USER_ADDRESS(multiInfo)
		|| user_memcpy(&Info, multiInfo, sizeof(multi_buffer_info)) != B_OK) {
		return B_BAD_ADDRESS;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	{
		MutexLocker locker(fStreamLock);
		// It was pulled out. The caller tries again, and plays on when it is
		// plugged in again, or when it is back after a sleep.
		if (fRemoved)
			return B_DEV_NOT_READY;

		_ArmStreams();

		for (int i = 0; i < fStreams.Count(); i++) {
			if (!fStreams[i]->IsRunning())
				fStreams[i]->Start();
		}
	}
	// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// A stream that is stopped from another thread (a format or latency
	// change) or whose transfers stop completing never releases the
	// semaphore. Without a timeout this call then waited forever, and the
	// next exchange, which starts the stream again, never came.
	status_t status = acquire_sem_etc(fBuffersReadySem, 1,
		B_CAN_INTERRUPT | B_RELATIVE_TIMEOUT, kBufferExchangeTimeout);
	if (status != B_OK) {
		if (status == B_TIMED_OUT)
			TRACE(ERR, "Timeout during buffers exchange.\n");
		return status;
	}
// SPDX-SnippetEnd

	status = B_ERROR;
	for (int i = 0; i < fStreams.Count(); i++) {
		if (fStreams[i]->ExchangeBuffer(&Info)) {
			status = B_OK;
			break;
		}
	}

	if (status != B_OK) {
		TRACE(ERR, "Error processing buffers:%08x.\n", status);
		return status;
	}

	if (user_memcpy(multiInfo, &Info, sizeof(multi_buffer_info)) != B_OK)
		return B_BAD_ADDRESS;

	return status;
}


void
Device::_ArmStreams()
{
	// Park every UAC 2.0 interface, program each clock once, then select the
	// active alternates, and only then does the caller queue a transfer.
	// Doing this one stream at a time parks the second interface while the
	// first is already streaming on the same clock. RenkuOS a842555ed6.
	if (fAudioControl.SpecReleaseNumber() < 0x0200 || fStreams.Count() == 0)
		return;

	for (int i = 0; i < fStreams.Count(); i++) {
		if (fStreams[i]->IsRunning())
			return;
	}

	for (int i = 0; i < fStreams.Count(); i++)
		fStreams[i]->SelectAlternate(0);

	uint8 programmed[8];
	int programmedCount = 0;
	for (int i = 0; i < fStreams.Count(); i++) {
		uint8 clockId = fStreams[i]->ClockId();
		bool done = false;
		for (int j = 0; j < programmedCount; j++)
			done = done || programmed[j] == clockId;
		if (done && clockId != 0)
			continue;
		if (clockId != 0 && programmedCount < 8)
			programmed[programmedCount++] = clockId;
		fStreams[i]->ProgramClock();
	}

	for (int i = 0; i < fStreams.Count(); i++) {
		const usb_configuration_info* config = fStreams[i]->fConfig;
		if (config != NULL)
			fStreams[i]->OnSetConfiguration(fDevice, config);
	}
}


status_t
Device::_MultiBufferForceStop()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker locker(fStreamLock);
	// SPDX-SnippetEnd
	for (int i = 0; i < fStreams.Count(); i++)
		fStreams[i]->Stop();
	return B_OK;
}


status_t
Device::_MultiGetMix(multi_mix_value_info* Info)
{
	return fAudioControl.GetMix(Info);
}


status_t
Device::_MultiSetMix(multi_mix_value_info* Info)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker locker(fStreamLock);
	// SPDX-SnippetEnd
	return fAudioControl.SetMix(Info);
}


status_t
Device::_MultiListMixControls(multi_mix_control_info* Info)
{
	status_t status = fAudioControl.ListMixControls(Info);
	TraceListMixControls(Info);
	return status;
}


void
Device::TraceListMixControls(multi_mix_control_info* Info)
{
	TRACE(MIX, "control_count:%d\n.", Info->control_count);

	int32 i = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// This loop runs even with tracing off. Stop at the filled count
	// instead of reading past the allocation when no entry has id 0.
	while (i < Info->control_count && Info->controls[i].id > 0) {
// SPDX-SnippetEnd
		multi_mix_control &c = Info->controls[i];
		TRACE(MIX, "id:%#08x\n",		c.id);
		TRACE(MIX, "flags:%#08x\n",	c.flags);
		TRACE(MIX, "master:%#08x\n", c.master);
		TRACE(MIX, "parent:%#08x\n", c.parent);
		TRACE(MIX, "string:%d\n",	c.string);
		TRACE(MIX, "name:%s\n",		c.name);
		i++;
	}
}


status_t
Device::_SetupEndpoints()
{
	const usb_configuration_info* config
		= gUSBModule->get_nth_configuration(fDevice, 0);

	if (config == NULL) {
		TRACE(ERR, "Error of getting USB device configuration.\n");
		return B_ERROR;
	}

	if (config->interface_count <= 0) {
		TRACE(ERR, "Error:no interfaces found in USB device configuration\n");
		return B_ERROR;
	}

	for (size_t i = 0; i < config->interface_count; i++) {
		usb_interface_info* Interface = config->interface[i].active;
		if (Interface == NULL || Interface->descr == NULL)
			continue;
		if (Interface->descr->interface_class != USB_AUDIO_INTERFACE_AUDIO_CLASS)
			continue;

		switch (Interface->descr->interface_subclass) {
			case USB_AUDIO_INTERFACE_AUDIOCONTROL_SUBCLASS:
				fAudioControl.Init(i, Interface);
				break;
			case USB_AUDIO_INTERFACE_AUDIOSTREAMING_SUBCLASS:
				{
					Stream* stream = new(std::nothrow) Stream(this, i,
						&config->interface[i]);
					if (stream != NULL && stream->Init() == B_OK) {
						// put the stream in the correct order:
						// first output that input ones.
						if (stream->IsInput())
							fStreams.PushBack(stream);
						else
							fStreams.PushFront(stream);
					} else
						delete stream;
				}
				break;
			default:
				TRACE(ERR, "Ignore interface of unsupported subclass %#x.\n",
					Interface->descr->interface_subclass);
				break;
		}
	}

	if (fAudioControl.InitCheck() == B_OK && fStreams.Count() > 0) {
		TRACE(INF, "Found device %#06x:%#06x\n", fVendorID, fProductID);

		status_t status = gUSBModule->set_configuration(fDevice, config);
		if (status != B_OK)
			return status;

		for (int i = 0; i < fStreams.Count(); i++)
			fStreams[i]->OnSetConfiguration(fDevice, config);

		return B_OK;
	}

	return B_NO_INIT;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The same device is there again, after it was plugged in again or after a
	sleep. The streams and controls keep what they know of it, and the program
	that plays keeps its buffers; the device itself forgot everything. The
	caller holds fStreamLock.
*/
status_t
Device::_Reattach()
{
	const usb_configuration_info* config
		= gUSBModule->get_nth_configuration(fDevice, 0);
	if (config == NULL)
		return B_ERROR;

	status_t status = gUSBModule->set_configuration(fDevice, config);
	if (status != B_OK)
		return status;

	for (int i = 0; i < fStreams.Count(); i++) {
		status = fStreams[i]->OnSetConfiguration(fDevice, config);
		if (status != B_OK)
			return status;
	}

	// (_ArmStreams() does this for UAC 2.0, before it starts the streams)
	if (fAudioControl.SpecReleaseNumber() < 0x0200) {
		for (int i = 0; i < fStreams.Count(); i++)
			fStreams[i]->RestoreClock();
	}

	fAudioControl.RestoreMix();
	return B_OK;
}
// SPDX-SnippetEnd



status_t
Device::StopDevice()
{
	status_t result = B_OK;

	if (result != B_OK)
		TRACE(ERR, "Error of writing %#04x RX Control:%#010x\n", 0, result);

	//TRACE_RET(result);
	return result;
}

