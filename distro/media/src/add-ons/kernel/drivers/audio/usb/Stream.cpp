/*
 *	Driver for USB Audio Device Class devices.
 *	Copyright (c) 2009-13 S.Zharski <imker@gmx.li>
 *	Distributed under the terms of the MIT license.
 */


#include "Stream.h"

#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>
#include <driver_settings.h>
#include <kernel.h>
#include <usb/USB_audio.h>

#include "Device.h"
#include "Driver.h"
#include "Settings.h"
#include "UsbAudioFormat.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <usb/R5USBSpeed.h>
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Transfers that fail in a row before the callback stops the stream.
static const int32 kMaxTransferErrors = 32;
// SPDX-SnippetEnd


Stream::Stream(Device* device, size_t interface, usb_interface_list* List)
	:
	AudioStreamingInterface(&device->AudioControl(), interface, List),
	fDevice(device),
	fStatus(B_NO_INIT),
	fStreamEndpoint(0),
	fConfig(NULL),
	fIsRunning(false),
	fArea(-1),
	fKernelArea(-1),
	fAreaSize(0),
	fDescriptors(NULL),
	fDescriptorsCount(0),
	fCurrentBuffer(0),
	fSamplesCount(0),
	fConfiguredFrames(0),
	fRealTime(0),
	fStartingFrame(0),
	fProcessedBuffers(0),
	fInsideNotify(0),
	fQueueStopped(0),
	fTransferErrors(0),
	fRegionBytes(0),
	fCarry(NULL),
	fCarryFrames(0),
	fActualBytes(NULL),
	fPadded(0),
	fDropped(0),
	fClockId(0),
	fFeedbackPipe(0),
	fFeedbackSample(0),
	fFeedbackError(0),
	fFeedbackFrame(0),
	fPlayScratch(NULL),
	fPlayCarry(NULL),
	fPlayCarryFrames(0)
{
	memset(&fPlan, 0, sizeof(fPlan));
}


Stream::~Stream()
{
	delete_area(fArea);
	delete_area(fKernelArea);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// fDescriptors comes from new[].
	delete[] fDescriptors;
	free(fCarry);
	free(fActualBytes);
	free(fPlayScratch);
	free(fPlayCarry);
// SPDX-SnippetEnd
}


static uint8
layout_channels()
{
	void* handle = load_driver_settings(DRIVER_NAME);
	if (handle == NULL)
		return 0;

	const char* item = get_driver_parameter(handle, "channel_layout", NULL, NULL);
	uint8 channels = 0;
	if (item != NULL && strcmp(item, "auto") != 0) {
		char* end = NULL;
		unsigned long value = strtoul(item, &end, 0);
		if (end != item && end != NULL && *end == '\0'
			&& value >= 1 && value <= 16) {
			channels = (uint8)value;
		}
	}
	unload_driver_settings(handle);
	return channels;
}


status_t
Stream::_ChooseAlternate()
{
	// Automatic keeps the widest layout. A saved channel_layout prefers
	// that count, then the nearest one the device actually has.
	uint8 wanted = layout_channels();
	uint16 bestScore = 0;
	for (int i = 0; i < fAlternates.Count(); i++) {
		if (fAlternates[i]->Interface() == 0) {
			TRACE(INF, "Ignore alternate %d - zero interface description.\n", i);
			continue;
		}

		if (fAlternates[i]->Format() == 0) {
			TRACE(INF, "Ignore alternate %d - zero format description.\n", i);
			continue;
		}

		if (fAlternates[i]->Endpoint() == 0) {
			TRACE(ERR, "Ignore alternate %d - zero endpoint description.\n", i);
			continue;
		}

		if (fAlternates[i]->Format()->fFormatType
				!= USB_AUDIO_FORMAT_TYPE_I) {
			TRACE(ERR, "Ignore alternate %d - format type %#02x "
				"is not supported.\n", i, fAlternates[i]->Format()->fFormatType);
			continue;
		}

		switch (fAlternates[i]->Interface()->fFormatTag) {
			case USB_AUDIO_FORMAT_PCM:
			case USB_AUDIO_FORMAT_PCM8:
			case USB_AUDIO_FORMAT_IEEE_FLOAT:
		//	case USB_AUDIO_FORMAT_ALAW:
		//	case USB_AUDIO_FORMAT_MULAW:
				break;
			default:
				TRACE(ERR, "Ignore alternate %d - format %#04x is not "
					"supported.\n", i, fAlternates[i]->Interface()->fFormatTag);
			continue;
		}

		TypeIFormatDescriptor* format
			= static_cast<TypeIFormatDescriptor*>(fAlternates[i]->Format());

		if (format->fNumChannels < 1
			|| format->fNumChannels > kUsbAudioMaxChannels) {
			TRACE(ERR, "Ignore alternate %d - channel count %d "
				"is not supported.\n", i, format->fNumChannels);
			continue;
		}

		if (fAlternates[i]->Interface()->fFormatTag == USB_AUDIO_FORMAT_PCM) {
			switch(format->fBitResolution) {
				default:
				TRACE(ERR, "Ignore alternate %d - bit resolution %d "
					"is not supported.\n", i, format->fBitResolution);
					continue;
				case 8: case 16: case 18: case 20: case 24: case 32:
					break;
			}

			switch(format->fSubframeSize) {
				case 1: case 2: case 3: case 4:
					// 3 bytes is packed 24-bit. hmulti_audio writes that width
					// when the stride is not a multiple of 4 (Haiku #20267).
					break;
				default:
					TRACE(ERR, "Ignore alternate %d - subframe size %d is not supported.\n", i,
						format->fSubframeSize);
					continue;
			}
		}

		uint16 score = format->fBitResolution;
		if (wanted == 0)
			score = format->fNumChannels * 100 + format->fBitResolution;
		else {
			uint8 distance = format->fNumChannels > wanted
				? format->fNumChannels - wanted : wanted - format->fNumChannels;
			score = 5000 - distance * 100 - format->fNumChannels
				+ format->fBitResolution;
		}
		if (score > bestScore) {
			bestScore = score;
			fActiveAlternate = i;
		}
	}

	if (bestScore <= 0) {
		TRACE(ERR, "No compatible alternate found. "
			"Stream initialization failed.\n");
		return B_NO_INIT;
	}

	const ASEndpointDescriptor* endpoint
		= fAlternates[fActiveAlternate]->Endpoint();
	fIsInput = (endpoint->fEndpointAddress & USB_ENDPOINT_ADDR_DIR_IN)
		== USB_ENDPOINT_ADDR_DIR_IN;

	if (fIsInput)
		fCurrentBuffer = (size_t)-1;

	TRACE(INF, "Alternate %d EP:%x selected for %s!\n",
		fActiveAlternate, endpoint->fEndpointAddress,
		fIsInput ? "recording" : "playback");

	return B_OK;
}


status_t
Stream::Init()
{
	fStatus = _ChooseAlternate();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fStatus == B_OK && fControlInterface != NULL
		&& fControlInterface->SpecReleaseNumber() >= 0x0200) {
		_QueryClockRates();
	}
// SPDX-SnippetEnd
	return fStatus;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// UAC 2.0 has no rate list in the format descriptor. The clock source that
// drives this stream answers a RANGE request on its sampling frequency
// control (UAC 2.0 § 5.2.5.1.1). Before this, every UAC 2.0 stream offered
// 44.1-96 kHz whatever the device could do, and SET_CUR went to the
// terminal's clock entity even when that was a selector.
void
Stream::_QueryClockRates()
{
	_AudioControl* terminal = fControlInterface->Find(TerminalLink());
	uint8 clock = terminal != NULL
		? fControlInterface->ResolveClockSource(terminal->ClockSourceId()) : 0;
	fClockId = clock;
	if (clock == 0) {
		dprintf("usb_audio: %s stream has no clock source, keeping the "
			"default rates\n", fIsInput ? "record" : "play");
		return;
	}

	// wNumSubRanges first, then the whole answer (two steps, as Linux does,
	// for devices that stall on a long wLength).
	uint8 range[2 + 12 * 16];
	size_t actualLength = 0;
	uint16 value = USB_AUDIO_SAMPLING_FREQ_CONTROL << 8;
	uint16 index = (clock << 8) | (fControlInterface->InterfaceNumber() & 0xff);
	status_t status = gUSBModule->send_request(fDevice->fDevice,
		USB_REQTYPE_INTERFACE_IN | USB_REQTYPE_CLASS, 0x02, value, index, 2,
		range, &actualLength);
	if (status == B_OK && actualLength == 2) {
		uint16 count = (uint16)range[0] | ((uint16)range[1] << 8);
		if (count > 16)
			count = 16;
		size_t length = 2 + (size_t)count * 12;
		status = gUSBModule->send_request(fDevice->fDevice,
			USB_REQTYPE_INTERFACE_IN | USB_REQTYPE_CLASS, 0x02, value, index,
			length, range, &actualLength);
	} else if (status == B_OK)
		status = B_BAD_DATA;

	usb_audio_parsed_format parsed;
	if (status != B_OK
		|| usb_audio_parse_rate_range(range, actualLength, &parsed) == 0) {
		dprintf("usb_audio: clock %u gave no sample rates (%s), keeping the "
			"default rates\n", clock, strerror(status));
		return;
	}

	for (int i = 0; i < fAlternates.Count(); i++) {
		_ASFormatDescriptor* base = fAlternates[i]->Format();
		if (base == NULL || base->fFormatType != USB_AUDIO_FORMAT_TYPE_I)
			continue;
		// Only alternates whose terminal runs from this clock get its
		// rates. In practice all of them do, but that was not checked.
		if (fAlternates[i]->Interface() != NULL) {
			_AudioControl* other = fControlInterface->Find(
				fAlternates[i]->Interface()->fTerminalLink);
			uint8 otherClock = other != NULL
				? fControlInterface->ResolveClockSource(other->ClockSourceId())
				: 0;
			if (otherClock != 0 && otherClock != clock)
				continue;
		}
		TypeIFormatDescriptor* format
			= static_cast<TypeIFormatDescriptor*>(base);
		format->fSampleFrequencyType = parsed.rateCount;
		format->fSampleFrequencies.MakeEmpty();
		for (uint8 r = 0; r < parsed.rateCount; r++)
			format->fSampleFrequencies.PushBack(parsed.rates[r]);
	}
	dprintf("usb_audio: clock %u offers %u sample rates, %" B_PRIu32 " to %"
		B_PRIu32 " Hz\n", clock, parsed.rateCount, parsed.rates[0],
		parsed.rates[parsed.rateCount - 1]);
}
// SPDX-SnippetEnd


void
Stream::OnRemove()
{
	// the transfer callback schedule traffic - so we must ensure that we are
	// not inside the callback anymore before returning, as we would otherwise
	// violate the promise not to use any of the pipes after returning from the
	// removed callback
	atomic_set(&fQueueStopped, 1);
	fIsRunning = false;
	while (atomic_get(&fInsideNotify) != 0)
		snooze(100);

	gUSBModule->cancel_queued_transfers(fStreamEndpoint);
	if (fFeedbackPipe != 0)
		gUSBModule->cancel_queued_transfers(fFeedbackPipe);
	while (atomic_get(&fInsideNotify) != 0)
		snooze(100);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// They belong to the USB device, which is deleted after this.
	fStreamEndpoint = 0;
	fFeedbackPipe = 0;
	fConfig = NULL;
	// SPDX-SnippetEnd
}


static uint32
latency_frames(bool input)
{
	void* handle = load_driver_settings(DRIVER_NAME);
	if (handle == NULL)
		return 0;

	const char* key = input ? "record_buffer_frames" : "play_buffer_frames";
	const char* item = get_driver_parameter(handle, key, NULL, NULL);
	uint32 frames = 0;
	if (item != NULL) {
		char* end = NULL;
		unsigned long value = strtoul(item, &end, 0);
		if (end != item && end != NULL && *end == '\0'
			&& value >= 32 && value <= 8192) {
			frames = (uint32)value;
		}
	}
	unload_driver_settings(handle);
	return frames;
}


status_t
Stream::_SetupBuffers()
{
	TypeIFormatDescriptor* format = static_cast<TypeIFormatDescriptor*>(
		fAlternates[fActiveAlternate]->Format());
	const ASEndpointDescriptor* endpoint
		= fAlternates[fActiveAlternate]->Endpoint();

	uint32 samplingRate = fAlternates[fActiveAlternate]->GetSamplingRate();
	uint32 sampleSize = format->fNumChannels * format->fSubframeSize;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// One ISO descriptor is one service interval of the endpoint: 1 ms at
	// full speed, 125 us at high speed (times 2^(bInterval-1)). The old code
	// sized every packet for 1 ms and clamped it to wMaxPacketSize, which on
	// high speed sent 7 frames per microframe to a 48 kHz device, and at
	// 44.1 kHz sent 44 frames per ms. usb_audio_packets.h gives each packet
	// its share of an exact frame count per buffer.
	uint16 uacVersion = fControlInterface != NULL
		? fControlInterface->SpecReleaseNumber() : 0x0100;
	// Ask the bus manager for the speed the device runs at. Only a stack
	// without that request falls back to the guess, which took every UAC 2.0
	// device for high speed and got some full-speed USB-C adapters wrong.
	bool highSpeed;
	uint32 speed = (uint32)fDevice->fDevice;
	if (gUSBModule->usb_ioctl(B_USB_IOCTL_GET_DEVICE_SPEED, &speed,
			sizeof(speed)) == B_OK) {
		highSpeed = speed >= B_USB_SPEED_HIGH;
	} else {
		highSpeed = usb_audio_high_speed(uacVersion, samplingRate, sampleSize,
			endpoint->fMaxPacketSize);
	}

	// 0 keeps the historical 2048 frames per buffer. A Media preference
	// writes 256 or 128. The count is rounded up to whole packets with an
	// exact number of frames.
	uint32 frames = latency_frames(fIsInput);
	uint32 wantFrames = frames != 0 ? frames : kSamplesBufferSize;

	usb_audio_packet_plan plan;
	if (!usb_audio_plan_packets(samplingRate, sampleSize,
			endpoint->fMaxPacketSize, endpoint->fInterval, highSpeed,
			wantFrames, fIsInput, &plan)) {
		dprintf("usb_audio: %s alternate cannot carry %" B_PRIu32 " Hz in "
			"%u-byte packets (frame %" B_PRIu32 " bytes, bInterval %u)\n",
			fIsInput ? "record" : "play", samplingRate,
			(unsigned)(endpoint->fMaxPacketSize & 0x7ff), sampleSize,
			(unsigned)endpoint->fInterval);
		return B_BAD_VALUE;
	}

	if (fArea != -1) {
		Stop();
		delete_area(fArea);
		delete_area(fKernelArea);
		fArea = fKernelArea = -1;
		delete[] fDescriptors;
		fDescriptors = NULL;
	}
	free(fCarry);
	fCarry = NULL;
	free(fActualBytes);
	fActualBytes = NULL;
	free(fPlayScratch);
	fPlayScratch = NULL;
	free(fPlayCarry);
	fPlayCarry = NULL;
	fCarryFrames = 0;
	fPlayCarryFrames = 0;
	fFeedbackError = 0;
	fPadded = fDropped = 0;

	fPlan = plan;
	fRegionBytes = plan.regionBytes;
	fAreaSize = fRegionBytes * kSamplesBufferCount;
	TRACE(INF, "estimate fAreaSize:%d\n", fAreaSize);
// SPDX-SnippetEnd

	// round up to B_PAGE_SIZE and create area
	fAreaSize = (fAreaSize + (B_PAGE_SIZE - 1)) &~ (B_PAGE_SIZE - 1);
	TRACE(INF, "rounded up fAreaSize:%d\n", fAreaSize);

	fArea = create_area(fIsInput ? DRIVER_NAME "_record_area"
		: DRIVER_NAME "_playback_area", (void**)&fBuffers,
		B_ANY_ADDRESS, fAreaSize, B_NO_LOCK,
		B_READ_AREA | B_WRITE_AREA);
	if (fArea < 0) {
		TRACE(ERR, "Error of creating %#x - "
			"bytes size buffer area:%#010x\n", fAreaSize, fArea);
		fStatus = fArea;
		return fStatus;
	}

	// The kernel is not allowed to touch userspace areas, so we clone our
	// area into kernel space.
	fKernelArea = clone_area("usb_audio cloned area", (void**)&fKernelBuffers,
		B_ANY_ADDRESS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, fArea);
	if (fKernelArea < 0) {
		fStatus = fKernelArea;
		return fStatus;
	}

	TRACE(INF, "Created area id:%d at addr:%#010x size:%#010lx\n",
		fArea, fDescriptors, fAreaSize);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fDescriptorsCount = (size_t)plan.packetsPerBuffer * kSamplesBufferCount;
	fDescriptors = new(std::nothrow) usb_iso_packet_descriptor[fDescriptorsCount];
	if (fDescriptors == NULL)
		return B_NO_MEMORY;
	if (fIsInput) {
		fActualBytes = (uint32*)malloc(sizeof(uint32) * plan.packetsPerBuffer);
		fCarry = (uint8*)malloc(
			((size_t)plan.framesPerBuffer + 1) * sampleSize);
		if (fActualBytes == NULL || fCarry == NULL)
			return B_NO_MEMORY;
	} else {
		// Room for the client's buffer plus a few frames held back or pulled
		// forward when a feedback endpoint is pacing playback.
		fPlayScratch = (uint8*)malloc(
			(fRegionBytes + 8 * sampleSize) * kSamplesBufferCount);
		fPlayCarry = (uint8*)malloc(8 * sampleSize);
		if (fPlayScratch == NULL || fPlayCarry == NULL)
			return B_NO_MEMORY;
	}
	TRACE(INF, "descriptorsCount:%d\n", fDescriptorsCount);

	fSamplesCount = (size_t)plan.framesPerBuffer * kSamplesBufferCount;
	fConfiguredFrames = frames;
	dprintf("usb_audio: %s buffer %" B_PRIu32 " frames (setting %" B_PRIu32
		"), %" B_PRIu32 " packets of up to %" B_PRIu32 " frames, %" B_PRIu32
		" packets/s, %s speed\n", fIsInput ? "record" : "play",
		plan.framesPerBuffer, frames, plan.packetsPerBuffer,
		fIsInput ? plan.requestFrames : plan.nominalMaxFrames,
		plan.packetsPerSecond, highSpeed ? "high" : "full");
	TRACE(INF, "samplesCount:%d\n", fSamplesCount);

	// Playback packets carry their share of the buffer's frames. Recording
	// packets ask for as many frames as wMaxPacketSize holds; the device
	// sends what its clock needs and the callback joins them.
	for (size_t i = 0; i < fDescriptorsCount; i++) {
		uint32 packetFrames = fIsInput ? plan.requestFrames
			: usb_audio_packet_frames(&plan, i % plan.packetsPerBuffer);
		fDescriptors[i].request_length = (int16)(packetFrames * sampleSize);
		fDescriptors[i].actual_length = 0;
		fDescriptors[i].status = B_OK;
	}
// SPDX-SnippetEnd

	return fStatus;
}


status_t
Stream::OnSetConfiguration(usb_device device,
		const usb_configuration_info* config)
{
	if (config == NULL) {
		TRACE(ERR, "NULL configuration. Not set.\n");
		return B_ERROR;
	}
	fConfig = config;

	// The replugged configuration may not have this interface or alternate.
	// Indexing a missing alt[] is a small non-NULL pointer, so a NULL check
	// on that address does not catch it. RenkuOS 428e08cd07.
	if (fInterface >= config->interface_count
		|| fActiveAlternate >= config->interface[fInterface].alt_count
		|| config->interface[fInterface].alt == NULL) {
		TRACE(ERR, "No alternate %" B_PRIuSIZE " of interface %" B_PRIuSIZE
			" in this configuration. Not set.\n", fActiveAlternate, fInterface);
		return B_ERROR;
	}

	usb_interface_info* interface
		= &config->interface[fInterface].alt[fActiveAlternate];
	if (fAlternates[fActiveAlternate]->Endpoint() == NULL) {
		TRACE(ERR, "NULL endpoint. Not set.\n");
		return B_ERROR;
	}

	status_t status = gUSBModule->set_alt_interface(device, interface);
	uint8 address = fAlternates[fActiveAlternate]->Endpoint()->fEndpointAddress;

	TRACE(INF, "set_alt_interface %x\n", status);

	for (size_t i = 0; i < interface->endpoint_count; i++) {
		if (interface->endpoint[i].descr == NULL)
			continue;
		if (address == interface->endpoint[i].descr->endpoint_address) {
			fStreamEndpoint = interface->endpoint[i].handle;
			TRACE(INF, "%s Stream Endpoint [address %#04x] handle is: %#010x.\n",
				fIsInput ? "Input" : "Output", address, fStreamEndpoint);
		}
		// Usage type feedback is bits 5:4 == 01.
		if ((interface->endpoint[i].descr->attributes & 0x30) == 0x10)
			fFeedbackPipe = interface->endpoint[i].handle;
	}

	if (fStreamEndpoint != 0)
		return B_OK;

	TRACE(INF, "%s Stream Endpoint [address %#04x] was not found.\n",
		fIsInput ? "Input" : "Output", address);
	return B_ERROR;
}


status_t
Stream::SelectAlternate(size_t alternate)
{
	if (fConfig == NULL || fDevice == NULL)
		return B_NO_INIT;
	if (fInterface >= fConfig->interface_count
		|| fConfig->interface[fInterface].alt == NULL
		|| alternate >= fConfig->interface[fInterface].alt_count) {
		return B_ERROR;
	}
	return gUSBModule->set_alt_interface(fDevice->fDevice,
		&fConfig->interface[fInterface].alt[alternate]);
}


status_t
Stream::ProgramClock()
{
	uint32 samplingRate = fAlternates[fActiveAlternate]->GetSamplingRate();
	size_t actualLength = 0;
	status_t status = B_OK;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fControlInterface->SpecReleaseNumber() >= 0x0200) {
		uint8 clock = fClockId;
		if (clock == 0) {
			_AudioControl* control = fControlInterface->Find(TerminalLink());
			clock = control != NULL ? fControlInterface->ResolveClockSource(
				control->ClockSourceId()) : 0;
		}
		if (clock == 0) {
			dprintf("usb_audio: no clock source to set %" B_PRIu32 " Hz on\n",
				samplingRate);
			return B_ERROR;
		}
		uint32 rate = samplingRate;
		status = gUSBModule->send_request(fDevice->fDevice,
			USB_REQTYPE_CLASS | USB_REQTYPE_INTERFACE_OUT,
			USB_AUDIO_SET_CUR, USB_AUDIO_SAMPLING_FREQ_CONTROL << 8,
			(clock << 8) | (fControlInterface->InterfaceNumber() & 0xff),
			sizeof(rate), &rate, &actualLength);
		TRACE(status == B_OK ? INF : ERR, "UAC2 set_speed %lu clock %u: %s\n",
			samplingRate, clock, strerror(status));
		return status;
	}
// SPDX-SnippetEnd

	usb_audio_sampling_freq freq = _ASFormatDescriptor::GetSamFreq(samplingRate);
	uint8 address = fAlternates[fActiveAlternate]->Endpoint()->fEndpointAddress;
	status = gUSBModule->send_request(fDevice->fDevice,
		USB_REQTYPE_CLASS | USB_REQTYPE_ENDPOINT_OUT,
		USB_AUDIO_SET_CUR, USB_AUDIO_SAMPLING_FREQ_CONTROL << 8,
		address, sizeof(freq), &freq, &actualLength);
	TRACE(status == B_OK ? INF : ERR, "set_speed %02x%02x%02x for ep %#x %d: %s\n",
		freq.bytes[0], freq.bytes[1], freq.bytes[2],
		address, actualLength, strerror(status));
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Sets the rate that a program chose, if one did, on a device that forgot
	it.
*/
void
Stream::RestoreClock()
{
	if (fAlternates[fActiveAlternate]->GetSamplingRate() != 0)
		ProgramClock();
}
// SPDX-SnippetEnd


status_t
Stream::Start()
{
	status_t result = B_BUSY;
	if (!fIsRunning) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// A stream the callback stopped after repeated errors may still have
		// a transfer queued. Cancel it so both buffers are not queued twice.
		if (fStreamEndpoint != 0)
			Stop();
		// Buffer 0 is queued first, so its completion must be the first one
		// the callback handles. Values left from before the stop pointed the
		// callback at the buffer still in flight, and the carries held
		// frames from the old run.
		fCurrentBuffer = fIsInput ? (size_t)-1 : 0;
		atomic_set(&fProcessedBuffers, 0);
		fCarryFrames = 0;
		fPlayCarryFrames = 0;
		fFeedbackError = 0;
// SPDX-SnippetEnd
		atomic_set(&fQueueStopped, 0);
		atomic_set(&fTransferErrors, 0);
		for (size_t i = 0; i < kSamplesBufferCount; i++)
			result = _QueueNextTransfer(i, i == 0);
		fIsRunning = result == B_OK;
		if (fIsRunning && !fIsInput)
			_QueueFeedback();
	}
	return result;
}


status_t
Stream::Stop()
{
	atomic_set(&fQueueStopped, 1);
	fIsRunning = false;
	while (atomic_get(&fInsideNotify) != 0)
		snooze(100);
	gUSBModule->cancel_queued_transfers(fStreamEndpoint);
	if (fFeedbackPipe != 0)
		gUSBModule->cancel_queued_transfers(fFeedbackPipe);
	while (atomic_get(&fInsideNotify) != 0)
		snooze(100);

	return B_OK;
}


status_t
Stream::_QueueNextTransfer(size_t queuedBuffer, bool start)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// A region is the bytes of one buffer's packets: exactly one buffer of
	// frames for playback, room for the largest packets for recording.
	size_t bufferSize = fRegionBytes;
	size_t packetsCount = fPlan.packetsPerBuffer;
// SPDX-SnippetEnd

	TRACE(DTA, "buffers:%#010x[%#x]\ndescrs:%#010x[%#x]\n",
		fKernelBuffers + bufferSize * queuedBuffer, bufferSize,
		fDescriptors + queuedBuffer * packetsCount, packetsCount);

	if (!fIsInput && fFeedbackPipe != 0 && fPlayScratch != NULL)
		return _QueuePlayback(queuedBuffer);

	status_t status = gUSBModule->queue_isochronous(fStreamEndpoint,
		fKernelBuffers + bufferSize * queuedBuffer, bufferSize,
		fDescriptors + queuedBuffer * packetsCount, packetsCount,
		&fStartingFrame, USB_ISO_ASAP,
		Stream::_TransferCallback, this);

	TRACE(DTA, "frame:%#010x\n", fStartingFrame);
	return status;
}


status_t
Stream::_QueuePlayback(size_t queuedBuffer)
{
	// The client's buffer is one exact buffer of frames. A feedback sample
	// moves one frame into or out of fPlayCarry so the packets follow the
	// device clock without reading past that buffer.
	const uint32 fb = fPlan.frameBytes;
	const uint32 want = fPlan.framesPerBuffer;
	uint8* client = fKernelBuffers + fRegionBytes * queuedBuffer;

	int32 sample = atomic_get(&fFeedbackSample);
	if (sample > 0 && fPlan.packetsPerSecond != 0) {
		int32 nominal = (int32)(((uint64)fPlan.rate << 16)
			/ fPlan.packetsPerSecond);
		fFeedbackError += (sample - nominal) * (int32)fPlan.packetsPerBuffer;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// A device that runs fast can only be followed while frames are
		// held back. Cap the error so it cannot grow for an hour and wrap
		// the int32 round to the other sign.
		if (fFeedbackError > 4 * 65536)
			fFeedbackError = 4 * 65536;
		else if (fFeedbackError < -4 * 65536)
			fFeedbackError = -4 * 65536;
// SPDX-SnippetEnd
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// fPlayCarry holds 8 frames. Hold one more back only while there is
	// room, or the frame past the eighth would be dropped.
	int32 adjust = 0;
	if (fFeedbackError > 65536 && fPlayCarryFrames > 0)
		adjust = 1;
	else if (fFeedbackError < -65536 && want > 1 && fPlayCarryFrames < 8)
		adjust = -1;
	// The extra frame goes in the last packet. When wMaxPacketSize has no
	// room for it, do not take it from the carry: it used to be clamped off
	// and lost while the error was already counted down.
	const uint32 packetLimit = fPlan.maxPacketBytes / fb;
	if (adjust == 1 && fPlan.packetsPerBuffer > 0
		&& usb_audio_packet_frames(&fPlan, fPlan.packetsPerBuffer - 1) + 1
			> packetLimit) {
		adjust = 0;
	}
// SPDX-SnippetEnd

	uint32 sent = (uint32)((int32)want + adjust);
	uint32 have = fPlayCarryFrames + want;
	if (sent > have)
		sent = have;
	if (adjust != 0)
		fFeedbackError -= adjust * 65536;

	const size_t stride = fRegionBytes + 8 * fb;
	uint8* scratch = fPlayScratch + queuedBuffer * stride;
	if (fPlayCarryFrames > 0)
		memcpy(scratch, fPlayCarry, (size_t)fPlayCarryFrames * fb);
	uint32 fromClient = sent > fPlayCarryFrames ? sent - fPlayCarryFrames : 0;
	if (fromClient > want)
		fromClient = want;
	if (fromClient > 0) {
		memcpy(scratch + (size_t)fPlayCarryFrames * fb,
			client, (size_t)fromClient * fb);
	}
	uint32 left = want - fromClient;
	if (left > 8)
		left = 8;
	if (left > 0)
		memcpy(fPlayCarry, client + (size_t)fromClient * fb, (size_t)left * fb);
	fPlayCarryFrames = left;

	uint32 accounted = 0;
	usb_iso_packet_descriptor* descriptors
		= fDescriptors + queuedBuffer * fPlan.packetsPerBuffer;
	for (uint32 i = 0; i < fPlan.packetsPerBuffer; i++) {
		uint32 frames = usb_audio_packet_frames(&fPlan, i);
		if (i + 1 == fPlan.packetsPerBuffer && sent > accounted)
			frames = sent - accounted;
		if (frames > packetLimit)
			frames = packetLimit;
		accounted += frames;
		descriptors[i].request_length = (int16)(frames * fb);
		descriptors[i].actual_length = 0;
		descriptors[i].status = B_OK;
	}

	size_t queuedBytes = 0;
	for (uint32 i = 0; i < fPlan.packetsPerBuffer; i++)
		queuedBytes += (size_t)descriptors[i].request_length;

	return gUSBModule->queue_isochronous(fStreamEndpoint, scratch,
		queuedBytes, descriptors, fPlan.packetsPerBuffer,
		&fStartingFrame, USB_ISO_ASAP, Stream::_TransferCallback, this);
}


void
Stream::_QueueFeedback()
{
	if (fFeedbackPipe == 0 || fIsInput)
		return;
	fFeedbackPacket.request_length = 4;
	fFeedbackPacket.actual_length = 0;
	fFeedbackPacket.status = B_OK;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The stack may write the starting frame after this call returns, so
	// it is a member, not a local.
	fFeedbackFrame = 0;
// SPDX-SnippetEnd
	status_t status = gUSBModule->queue_isochronous(fFeedbackPipe,
		fFeedbackBytes, 4, &fFeedbackPacket, 1, &fFeedbackFrame, USB_ISO_ASAP,
		Stream::_FeedbackCallback, this);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Without feedback, pace at the nominal rate instead of following the
	// last sample for the rest of the stream.
	if (status != B_OK)
		atomic_set(&fFeedbackSample, 0);
// SPDX-SnippetEnd
}


void
Stream::_FeedbackCallback(void* cookie, status_t status, void* data,
	size_t actualLength)
{
	Stream* stream = (Stream*)cookie;
	atomic_add(&stream->fInsideNotify, 1);
	if (status == B_CANCELED || atomic_get(&stream->fQueueStopped) != 0
		|| !stream->fIsRunning) {
		atomic_add(&stream->fInsideNotify, -1);
		return;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// A failed or short sample is not used, and the next one is queued: the
	// feedback used to stop after the first error. A value is accepted only
	// within 1/8 of nominal, as Linux does. A full-speed device that sends
	// 16.16 instead of 10.14 is recognised by that range.
	int32 perPacket = 0;
	if (status == B_OK && actualLength >= 3 && data != NULL
		&& stream->fPlan.packetsPerSecond != 0) {
		uint32 raw = 0;
		memcpy(&raw, data, actualLength < 4 ? actualLength : 4);
		int64 nominal = ((int64)stream->fPlan.rate << 16)
			/ stream->fPlan.packetsPerSecond;
		int64 candidates[2];
		if (stream->fPlan.packetsPerSecond > 1000) {
			uint32 micros = 8000 / stream->fPlan.packetsPerSecond;
			candidates[0] = (int64)raw * micros;
			candidates[1] = candidates[0];
		} else {
			uint32 frames = 1000 / stream->fPlan.packetsPerSecond;
			if (frames == 0)
				frames = 1;
			candidates[0] = ((int64)(raw & 0x00ffffff) << 2) * frames;
			candidates[1] = (int64)raw * frames;
		}
		for (int i = 0; i < 2 && perPacket == 0; i++) {
			if (candidates[i] >= nominal - nominal / 8
				&& candidates[i] <= nominal + nominal / 8) {
				perPacket = (int32)candidates[i];
			}
		}
	}
	atomic_set(&stream->fFeedbackSample, perPacket);
// SPDX-SnippetEnd

	if (atomic_get(&stream->fQueueStopped) == 0 && stream->fIsRunning)
		stream->_QueueFeedback();
	atomic_add(&stream->fInsideNotify, -1);
}


void
Stream::_TransferCallback(void* cookie, status_t status, void* data,
	size_t actualLength)
{
	Stream* stream = (Stream*)cookie;

	TRACE(status == B_OK ? DTA : ERR,
		"stream:%010x: status:%#010x, data:%#010x, len:%d\n",
		stream->fStreamEndpoint, status, data, actualLength);

	atomic_add(&stream->fInsideNotify, 1);
	if (status == B_CANCELED || atomic_get(&stream->fQueueStopped) != 0
		|| stream->fDevice->fRemoved || !stream->fIsRunning) {
		TRACE(ERR, "Cancelled: c:%p st:%#010x, data:%#010x, len:%d\n",
			cookie, status, data, actualLength);
		atomic_add(&stream->fInsideNotify, -1);
		return;
	}

#if 0
	stream->_DumpDescriptors();
#endif

	if (atomic_add(&stream->fProcessedBuffers, 1) > (int32)kSamplesBufferCount)
		TRACE(ERR, "Processed buffers overflow:%d\n", stream->fProcessedBuffers);
	stream->fRealTime = system_time();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Recording: join the packets of the buffer that just completed into
	// exactly one buffer of frames before the reader is woken. The buffer
	// that completed is the one after fCurrentBuffer.
	// A short capture stays in the carry and does not wake the reader. The
	// next transfer finishes the buffer. An empty packet was already turned
	// into nominal silence, so a missed interval still advances.
	if (stream->fIsInput
		&& !stream->_JoinRecorded(
			(stream->fCurrentBuffer + 1) % kSamplesBufferCount)) {
		atomic_add(&stream->fProcessedBuffers, -1);
		stream->fCurrentBuffer
			= (stream->fCurrentBuffer + 1) % kSamplesBufferCount;
		stream->_QueueNextTransfer(stream->fCurrentBuffer, false);
		atomic_add(&stream->fInsideNotify, -1);
		return;
	}
// SPDX-SnippetEnd

	release_sem_etc(stream->fDevice->fBuffersReadySem, 1, B_DO_NOT_RESCHEDULE);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// This callback runs in the USB stack's finisher thread, so it must not
	// sleep: a snooze here held up every other transfer on the controller.
	// An error that keeps coming straight back (babble, missed service,
	// Haiku #18842) now stops the stream after kMaxTransferErrors in a row
	// instead of looping. The next buffer exchange starts it again.
	if (status != B_OK) {
		if (atomic_add(&stream->fTransferErrors, 1) + 1 >= kMaxTransferErrors) {
			dprintf("usb_audio: %s stream stopped after %" B_PRId32
				" transfer errors in a row (last %#" B_PRIx32 ")\n",
				stream->fIsInput ? "record" : "play", kMaxTransferErrors,
				status);
			atomic_set(&stream->fQueueStopped, 1);
			stream->fIsRunning = false;
			atomic_add(&stream->fInsideNotify, -1);
			return;
		}
	} else
		atomic_set(&stream->fTransferErrors, 0);
// SPDX-SnippetEnd

	stream->fCurrentBuffer = (stream->fCurrentBuffer + 1) % kSamplesBufferCount;
	status_t queued = stream->_QueueNextTransfer(stream->fCurrentBuffer, false);
	if (queued != B_OK) {
		TRACE(ERR, "queue next failed:%#010x\n", queued);
	}

	atomic_add(&stream->fInsideNotify, -1);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
bool
Stream::_JoinRecorded(size_t buffer)
{
	if (fActualBytes == NULL || fCarry == NULL || fPlan.packetsPerBuffer == 0)
		return false;

	usb_iso_packet_descriptor* descriptors
		= fDescriptors + buffer * fPlan.packetsPerBuffer;
	const uint32 frameBytes = fPlan.frameBytes;
	uint8* region = fKernelBuffers + fRegionBytes * buffer;
	const uint32 paddedBefore = fPadded;
	for (uint32 i = 0; i < fPlan.packetsPerBuffer; i++) {
		if (descriptors[i].status == B_OK && descriptors[i].actual_length > 0) {
			fActualBytes[i] = (uint32)descriptors[i].actual_length;
			continue;
		}
		// A missed service interval. Silence of the nominal size keeps the
		// following audio in time. A short but present packet is left short.
		uint32 frames = usb_audio_packet_frames(&fPlan, i);
		uint32 bytes = frames * frameBytes;
		uint32 slot = fPlan.requestFrames * frameBytes;
		if (bytes > slot)
			bytes = slot;
		memset(region + (size_t)i * slot, 0, bytes);
		fActualBytes[i] = bytes;
		// Count the silence put in, so a haltering capture shows in the log.
		fPadded += bytes / frameBytes;
	}

	uint32 before = fDropped;
	bool ready = usb_audio_compact_record(&fPlan, region, fActualBytes, fCarry,
		&fCarryFrames, &fPadded, &fDropped);
	if (fPlan.rate != 0 && fDropped / fPlan.rate != before / fPlan.rate) {
		dprintf("usb_audio: record clock drift, %" B_PRIu32
			" frames dropped so far\n", fDropped);
	}
	if (fPlan.rate != 0 && fPadded / fPlan.rate != paddedBefore / fPlan.rate) {
		dprintf("usb_audio: missed record packets, %" B_PRIu32
			" frames of silence so far\n", fPadded);
	}
	return ready;
}
// SPDX-SnippetEnd


void
Stream::_DumpDescriptors()
{
	for (size_t i = 0; i < fDescriptorsCount; i++)
		TRACE(ISO, "%d:req_len:%d; act_len:%d; stat:%#010x\n", i,
			fDescriptors[i].request_length,	fDescriptors[i].actual_length,
			fDescriptors[i].status);
}


status_t
Stream::GetEnabledChannels(uint32& offset, multi_channel_enable* Enable)
{
	AudioChannelCluster* cluster = ChannelCluster();
	if (cluster == 0)
		return B_ERROR;

	for (size_t i = 0; i < cluster->ChannelsCount(); i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (offset >= kMaxEnabledChannels)
			break;
// SPDX-SnippetEnd
		B_SET_CHANNEL(Enable->enable_bits, offset++, true);
		TRACE(INF, "Report channel %d as enabled.\n", offset);
	}

	return B_OK;
}


status_t
Stream::SetEnabledChannels(uint32& offset, multi_channel_enable* Enable)
{
	AudioChannelCluster* cluster = ChannelCluster();
	if (cluster == 0)
		return B_ERROR;

	for (size_t i = 0; i < cluster->ChannelsCount()
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			&& offset < kMaxEnabledChannels;
// SPDX-SnippetEnd
			i++, offset++) {
		TRACE(INF, "%s channel %d.\n",
			(B_TEST_CHANNEL(Enable->enable_bits, offset)
			? "Enable" : "Disable"), offset + 1);
	}

	return B_OK;
}


status_t
Stream::GetGlobalFormat(multi_format_info* Format)
{
	_multi_format* format = fIsInput ? &Format->input : &Format->output;
	format->cvsr = fAlternates[fActiveAlternate]->GetSamplingRate();
	format->rate = fAlternates[fActiveAlternate]->GetSamplingRateId(0);
	format->format = fAlternates[fActiveAlternate]->GetFormatId();
	TRACE(INF, "%s.rate:%d cvsr:%f format:%#08x\n",
		fIsInput ? "input" : "ouput",
		format->rate, format->cvsr, format->format);
	return B_OK;
}


status_t
Stream::SetGlobalFormat(multi_format_info* Format)
{
	_multi_format* format = fIsInput ? &Format->input : &Format->output;
	AudioStreamAlternate* alternate = fAlternates[fActiveAlternate];
	if (format->rate == alternate->GetSamplingRateId(0)
			&& format->format == alternate->GetFormatId()
			&& latency_frames(fIsInput) == fConfiguredFrames) {
		TRACE(INF, "No changes required\n");
		return B_OK;
	}

	if (format->rate == alternate->GetSamplingRateId(0)
			&& format->format == alternate->GetFormatId()) {
		Stop();
		return _SetupBuffers();
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// A shared UAC 2.0 clock is locked while another stream of this device
	// runs. Rewriting it then is what silences a UMC204HD for the whole
	// capture. This used to set up buffers for the new rate and report
	// success while the device kept the old rate; now the change is refused
	// and nothing is changed.
	if (fControlInterface != NULL
		&& fControlInterface->SpecReleaseNumber() >= 0x0200) {
		for (int i = 0; i < fDevice->fStreams.Count(); i++) {
			Stream* other = fDevice->fStreams[i];
			if (other != this && other->IsRunning()
				&& (other->ClockId() == fClockId || fClockId == 0)) {
				dprintf("usb_audio: %s rate change refused, the clock is used "
					"by a running stream\n", fIsInput ? "record" : "play");
				return B_BUSY;
			}
		}
	}
// SPDX-SnippetEnd

	alternate->SetSamplingRateById(format->rate);
	alternate->SetFormatId(format->format);
	TRACE(INF, "%s.rate:%d cvsr:%f format:%#08x\n",
		fIsInput ? "input" : "ouput",
		format->rate, format->cvsr, format->format);

	// cancel data flow - it will be rewaked at next buffer exchange call
	Stop();

	// TODO: wait for cancelling?

	// layout of buffers should be adjusted after changing sampling rate/format
	status_t status = _SetupBuffers();

	if (status != B_OK)
		return status;

	return ProgramClock();
}


status_t
Stream::GetBuffers(multi_buffer_list* List)
{
	if (fAreaSize == 0)
		return B_NO_INIT;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The loop below fills kSamplesBufferCount entries of the caller's array.
	if ((fIsInput ? List->request_record_buffers
			: List->request_playback_buffers) < (int32)kSamplesBufferCount) {
		return B_BAD_VALUE;
	}
// SPDX-SnippetEnd

	int32 startChannel = List->return_playback_channels;
	buffer_desc** Buffers = List->playback_buffers;

	if (fIsInput) {
		List->flags |= B_MULTI_BUFFER_RECORD;
		List->return_record_buffer_size = fSamplesCount / kSamplesBufferCount;
		List->return_record_buffers = kSamplesBufferCount;
		startChannel = List->return_record_channels;
		Buffers = List->record_buffers;

		TRACE(DTA, "flags:%#10x\nreturn_record_buffer_size:%#010x\n"
			"return_record_buffers:%#010x\n", List->flags,
			List->return_record_buffer_size, List->return_record_buffers);
	} else {
		List->flags |= B_MULTI_BUFFER_PLAYBACK;
		List->return_playback_buffer_size = fSamplesCount / kSamplesBufferCount;
		List->return_playback_buffers = kSamplesBufferCount;

		TRACE(DTA, "flags:%#10x\nreturn_playback_buffer_size:%#010x\n"
			"return_playback_buffers:%#010x\n", List->flags,
			List->return_playback_buffer_size, List->return_playback_buffers);
	}

	TypeIFormatDescriptor* format = static_cast<TypeIFormatDescriptor*>(
		fAlternates[fActiveAlternate]->Format());

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// This stream's channels follow the channels of the streams before it
	// in the caller's array. The old loop started at startChannel inside a
	// local array of this stream's size and copied that array to the start
	// of the caller's: a second stream in one direction overwrote the
	// first, and sent uninitialised stack bytes to user space.
	int32 requested = fIsInput ? List->request_record_channels
		: List->request_playback_channels;
	if (startChannel < 0
		|| startChannel + (int32)format->fNumChannels > requested) {
		return B_BAD_VALUE;
	}
// SPDX-SnippetEnd

	// [buffer][channel] init buffers
	for (size_t buffer = 0; buffer < kSamplesBufferCount; buffer++) {
		TRACE(DTA, "%s buffer #%d:\n", fIsInput ? "input" : "output", buffer + 1);

		struct buffer_desc descs[format->fNumChannels];
		for (size_t channel = 0;
				channel < format->fNumChannels; channel++) {
			// init stride to the same for all buffers
			uint32 stride = format->fSubframeSize * format->fNumChannels;
			descs[channel].stride = stride;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Buffers start one region apart. A recording region is larger
			// than its frames; the frames are joined at its start.
			size_t bufferSize = fRegionBytes;
// SPDX-SnippetEnd
			descs[channel].base = (char*)fBuffers;
			descs[channel].base += buffer * bufferSize;
			descs[channel].base += channel * format->fSubframeSize;

			TRACE(DTA, "%d:%d: base:%#010x; stride:%#010x\n", buffer, channel,
				descs[channel].base, descs[channel].stride);
		}
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The copy does not start where the program's buffer does.
		if (!is_user_address_range(Buffers[buffer],
					(startChannel + format->fNumChannels) * sizeof(descs[0]))
				|| user_memcpy(Buffers[buffer] + startChannel, descs,
					sizeof(descs)) < B_OK) {
			return B_BAD_ADDRESS;
		}
		// SPDX-SnippetEnd
	}

	if (fIsInput) {
		List->return_record_channels += format->fNumChannels;
		TRACE(MIX, "return_record_channels:%#010x\n",
			List->return_record_channels);
	} else {
		List->return_playback_channels += format->fNumChannels;
		TRACE(MIX, "return_playback_channels:%#010x\n",
			List->return_playback_channels);
	}

	return B_OK;
}


bool
Stream::ExchangeBuffer(multi_buffer_info* Info)
{
	if (atomic_get(&fProcessedBuffers) <= 0)
		return false;

	if (fIsInput) {
		Info->recorded_real_time = fRealTime;
		Info->recorded_frames_count += fSamplesCount / kSamplesBufferCount;
		Info->record_buffer_cycle = fCurrentBuffer;
	} else {
		Info->played_real_time = fRealTime;
		Info->played_frames_count += fSamplesCount / kSamplesBufferCount;
		Info->playback_buffer_cycle = fCurrentBuffer;
	}

	atomic_add(&fProcessedBuffers, -1);

	return true;
}
